#include "definc.h"
//

#include "render.h"

#include <string.h>
#include "window.h"
#include "ui_bar.h"
#include "media.h"
#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
   Flicker-free rendering pipeline.

   Two off-screen DIBs the size of the client area:

     stage   - the scene being composed (background, control-bar band, text)
     visible - the scene that is currently on screen

   render_stage() only ever touches the stage buffer. render_commit() publishes
   it with one memcpy and copies it to the window with one BitBlt, so there is
   never a half-drawn frame on screen: the visible buffer changes atomically.

   Counters (composite / commit / blit) make the pipeline observable to the
   self-test suite: "exactly one render pass" is an assertion, not a guess.

   The composited buffer is stored as 32-bit BGRA (native DIB layout); the
   public Frame type is RGBA.
   -------------------------------------------------------------------------- */

static HBITMAP        g_dib_visible = NULL;
static HBITMAP        g_dib_stage   = NULL;
static unsigned char* g_bits        = NULL;   /* what the window shows       */
static unsigned char* g_stage       = NULL;   /* what is being composed      */
static HDC            g_dc_visible  = NULL;
static HDC            g_dc_stage    = NULL;

static int            g_buf_w       = 0;
static int            g_buf_h       = 0;
static int            g_pending     = 0;      /* a staged scene awaits commit */

static long long      g_composite_count = 0;
static long long      g_commit_count    = 0;
static long long      g_blit_count      = 0;
static long long      g_refine_rows     = 0;
static long long      g_refine_cells    = 0;
static long long      g_refine_aborts   = 0;

static HFONT          g_font      = NULL;
static int            g_font_size = 0;        /* device px the font was built for */
static char*          g_font_name = NULL;     /* name the current g_font came from */

static char*          g_status    = NULL;     /* heap allocated, no fixed length */

static size_t buffer_bytes(void)
{
    return (size_t)g_buf_w * (size_t)g_buf_h * 4;
}

static HBITMAP make_dib(HDC ref_dc, unsigned char** out_bits)
{
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = g_buf_w;
    bmi.bmiHeader.biHeight      = -g_buf_h;   /* top-down */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    return CreateDIBSection(ref_dc, &bmi, DIB_RGB_COLORS, (void**)out_bits, NULL, 0);
}

static void destroy_buffer(void)
{
    if (g_dc_visible) { DeleteDC(g_dc_visible);    g_dc_visible = NULL; }
    if (g_dc_stage)   { DeleteDC(g_dc_stage);     g_dc_stage   = NULL; }
    if (g_dib_visible){ DeleteObject(g_dib_visible); g_dib_visible = NULL; }
    if (g_dib_stage)  { DeleteObject(g_dib_stage);   g_dib_stage  = NULL; }
    g_bits   = NULL;
    g_stage  = NULL;
    g_buf_w  = g_buf_h = 0;
    g_pending = 0;
}

static int create_buffer(int w, int h)
{
    if (w <= 0 || h <= 0) return 0;

    HWND hwnd = window_handle();
    HDC  ref  = GetDC(hwnd);

    g_buf_w = w;
    g_buf_h = h;

    g_dib_visible = make_dib(ref, &g_bits);

    /* The compatible DCs must be created before the reference DC is released:
       a DC built from a released handle is invalid and silently breaks GDI
       text calls (GetTextExtentPoint32W returns 0). */
    g_dc_visible = CreateCompatibleDC(ref);

    if (g_dib_visible && g_dc_visible) {
        SelectObject(g_dc_visible, g_dib_visible);
        g_dib_stage = make_dib(ref, &g_stage);
        g_dc_stage  = CreateCompatibleDC(ref);
        if (g_dib_stage && g_dc_stage) SelectObject(g_dc_stage, g_dib_stage);
    }

    ReleaseDC(hwnd, ref);

    if (!g_bits || !g_stage || !g_dc_visible || !g_dc_stage) {
        util_set_error("could not allocate the %dx%d render buffers", w, h);
        destroy_buffer();
        return 0;
    }
    return 1;
}

/* Font heights are logical pixels scaled by the window's DPI; the font is
   rebuilt whenever the configured face, size or the DPI changes. */
static HFONT ensure_font(void)
{
    const Config* c = config();
    int size = dpi_scale(c->font_size, window_dpi());
    const char* name = c->font_name ? c->font_name : "Consolas";

    if (g_font && g_font_size == size && g_font_name && strcmp(g_font_name, name) == 0)
        return g_font;

    if (g_font) DeleteObject(g_font);

    wchar_t* wide = wide_from_utf8(name);
    g_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                         wide ? wide : L"Consolas");
    free(wide);

    if (!g_font)
        g_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, L"Courier New");

    g_font_size = size;
    free(g_font_name);
    g_font_name = heap_strdup(name);
    return g_font;
}

/* The text font every module that draws into the stage uses: config font, DPI
   scaled. render_set_status_text and the media error view share it. */
HFONT render_text_font(void)
{
    return ensure_font();
}

static void fill_band(unsigned char* dst, int w, int h, int y0, int y1,
                      unsigned char r, unsigned char g, unsigned char b)
{
    if (y0 < 0) y0 = 0;
    if (y1 > h) y1 = h;
    if (y0 >= y1) return;

    /* one row of the target colour, memcpy'd down the band */
    unsigned char* row = dst + (size_t)y0 * (size_t)w * 4;
    for (int x = 0; x < w; ++x) {
        row[x * 4 + 0] = b;   /* BGRA */
        row[x * 4 + 1] = g;
        row[x * 4 + 2] = r;
        row[x * 4 + 3] = 0xFF;
    }
    for (int y = y0 + 1; y < y1; ++y)
        memcpy(dst + (size_t)y * (size_t)w * 4, row, (size_t)w * 4);
}

/* Called for every window: a window can be closed and recreated inside one
   process, so the previous buffers (if any) have to go first or their DIBs
   and DCs leak. */
void render_init(void)
{
    int w, h;
    window_get_client_size(&w, &h);
    destroy_buffer();
    create_buffer(w, h);
    ensure_font();
    if (!g_status) g_status = heap_strdup("no media loaded");
    render_stage();
    render_commit();
    render_refine();
}

void render_shutdown(void)
{
    destroy_buffer();
    if (g_font) { DeleteObject(g_font); g_font = NULL; g_font_size = 0; }
    free(g_font_name);
    g_font_name = NULL;
    free(g_status);
    g_status = NULL;

    g_composite_count = 0;
    g_commit_count    = 0;
    g_blit_count      = 0;
    g_refine_rows     = 0;
    g_refine_cells    = 0;
    g_refine_aborts   = 0;
}

void render_resize(int w, int h)
{
    /* A zero-size client area (window minimised) keeps the last usable
       buffer; there is nothing to composite into. */
    if (w <= 0 || h <= 0) return;
    if (w == g_buf_w && h == g_buf_h) return;

    destroy_buffer();
    /* The new buffers are zero-filled; render_stage() paints them completely
       on the next redraw. Resizing never composites by itself, so "one resize
       = exactly one render pass" stays true for the caller. */
    create_buffer(w, h);
}

void render_set_status_text(const char* utf8)
{
    free(g_status);
    g_status = utf8 ? heap_strdup(utf8) : NULL;
}

void render_stage(void)
{
    if (!g_stage) return;

    /* A decode that finished since the last composite becomes the media item
       here. Only this thread composites, so the stage is taken on the thread
       that owns the window. */
    media_poll();

    const Config* c = config();
    int w = g_buf_w, h = g_buf_h;

    /* The text is converted before anything is drawn, so a status string that
       cannot be converted can never produce a half-composed frame. It is still
       a complete scene without the text: blanking the stage would freeze the
       window on whatever was visible before. */
    wchar_t* wide = NULL;
    if (g_status && g_status[0]) {
        wide = wide_from_utf8(g_status);
        if (!wide)
            util_set_error("could not decode the status text \"%s\"", g_status);
    }

    /* Everything that is not media or UI is the display background. */
    fill_band(g_stage, w, h, 0, h, c->display_bg[0], c->display_bg[1], c->display_bg[2]);

    /* Control-bar band: clamped to the client area, so a degenerate window
       (1x1) still renders instead of drawing outside its buffer. */
    int bar_top = ui_bar_composite_band(w, h);

    if (bar_top >= 0)
        fill_band(g_stage, w, h, bar_top, h, c->bar_bg[0], c->bar_bg[1], c->bar_bg[2]);

    /* The media area is everything above the band - the whole client area when
       the bar is hidden (visibility "never", or fullscreen). Placeholder and
       error text belongs to the media area either way. */
    int media_bottom = (bar_top >= 0) ? bar_top : h;

    /* The media item owns the area above the band: its pixels, or the error
       view that stands in for them. The status text is what shows when there
       is no media at all. */
    int media_painted = media_composite(g_dc_stage, g_stage, w, media_bottom);

    if (!media_painted && wide && media_bottom > 0) {
        HDC dc = g_dc_stage;
        SelectObject(dc, ensure_font());
        SetTextColor(dc, RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2]));
        SetBkMode(dc, TRANSPARENT);

        /* The media area is a hard boundary: when the window is shorter than
           the font the text is clipped at the band instead of painting over it. */
        SelectClipRgn(dc, NULL);
        IntersectClipRect(dc, 0, 0, w, media_bottom);

        int len = (int)wcslen(wide);
        SIZE sz;
        GetTextExtentPoint32W(dc, wide, len, &sz);
        int cx = (w - sz.cx) / 2;
        int cy = (media_bottom - sz.cy) / 2;
        if (cx < 0) cx = 0;
        if (cy < 0) cy = 0;
        TextOutW(dc, cx, cy, wide, len);

        SelectClipRgn(dc, NULL);
    }
    free(wide);

    g_composite_count++;
    g_pending = 1;
}

/* Publish the staged scene: one memcpy makes the visible buffer the new scene
   in a single step, then one BitBlt puts it on the window. */
void render_commit(void)
{
    if (!g_bits) return;

    if (g_pending) {
        memcpy(g_bits, g_stage, buffer_bytes());
        g_pending = 0;
        g_commit_count++;
    }

    HWND hwnd = window_handle();
    if (!hwnd) return;

    HDC dc = GetDC(hwnd);
    if (dc) {
        BitBlt(dc, 0, 0, g_buf_w, g_buf_h, g_dc_visible, 0, 0, SRCCOPY);
        ReleaseDC(hwnd, dc);
        g_blit_count++;
    }
}

void render_paint(HDC dc)
{
    if (!g_bits || !dc) return;
    BitBlt(dc, 0, 0, g_buf_w, g_buf_h, g_dc_visible, 0, 0, SRCCOPY);
    g_blit_count++;
}

/* --------------------------------------------------------------------------
   Progressive refinement of a linear downsample.

   media_composite() paints the nearest sample when the configured kernel is the
   linear downsample, because averaging thousands of source pixels per screen
   pixel is far slower than the user is willing to wait for. The exact averages
   are then produced one complete screen row at a time, in the stage buffer: the
   window sees the fast picture until the pass is finished, and the finished
   picture is published by a single render_commit(). Nothing is ever drawn
   half-way on screen.

   Before every row the pass asks whether UI input is waiting: if it is, the pass
   stops, the message loop handles the input, and the next repaint resumes it with
   the camera the user just moved. Cells the previous view already sampled are
   reused, so a pan only costs the cells that were off-screen.
   -------------------------------------------------------------------------- */

int render_input_pending(void)
{
    MSG msg;
    if (PeekMessageW(&msg, NULL, 0, (UINT)-1,
                     PM_NOREMOVE | PM_QS_INPUT | PM_QS_PAINT |
                     PM_QS_SENDMESSAGE | PM_QS_POSTMESSAGE))
        return 1;
    return 0;
}

void render_refine(void)
{
    int x0, y0, x1, y1;
    if (!media_refine_range(&x0, &y0, &x1, &y1)) return;

    /* The rows are addresses into the buffer the pass was composited into; a
       resize can only have made that buffer smaller, so the rows are clipped
       here and the columns inside media_refine_row. */
    if (y1 > g_buf_h) y1 = g_buf_h;

    long long sampled = 0;

    for (int y = y0; y < y1; ++y) {
        if (render_input_pending()) {
            g_refine_aborts++;
            return;
        }

        int cells = media_refine_row(y, g_stage, g_buf_w);
        if (cells) {
            g_refine_rows++;
            sampled += cells;
        }
    }

    g_refine_cells += sampled;

    /* Every cell of the picture is exact: publish it in one go. */
    if (sampled) {
        g_pending = 1;
        render_commit();
    }
}

void ui_invalidate(void)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;

    int w, h;
    window_get_client_size(&w, &h);
    if (w != g_buf_w || h != g_buf_h) render_resize(w, h);

    render_stage();
    render_commit();
    render_refine();

    /* The composite paints the whole client area, so child controls need an
       explicit repaint to re-appear on top of it (they are clipped out of the
       parent's painting, never overpainted by us). */
    ui_bar_repaint();
}

int render_composite_count(void) { return (int)g_composite_count; }
int render_commit_count(void)    { return (int)g_commit_count; }
int render_blit_count(void)      { return (int)g_blit_count; }
int render_pending(void)         { return g_pending; }
int render_refine_rows(void)     { return (int)g_refine_rows; }
int render_refine_cells(void)    { return (int)g_refine_cells; }
int render_refine_aborts(void)   { return (int)g_refine_aborts; }

void render_buffer_size(int* w, int* h)
{
    if (w) *w = g_buf_w;
    if (h) *h = g_buf_h;
}

/* The composited *visible* buffer *is* the client-area content: ui_invalidate
   copies it to the window with a single BitBlt. Reading it back is both
   flicker-free and works for a window the harness never shows. */
Frame* frame_capture(void)
{
    HWND hwnd = window_handle();
    if (!hwnd) {
        util_set_error("frame_capture: no window");
        return NULL;
    }

    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) {
        util_set_error("frame_capture: client area is %dx%d", w, h);
        return NULL;
    }

    if (w != g_buf_w || h != g_buf_h) render_resize(w, h);
    if (!g_bits) {
        util_set_error("frame_capture: no composite buffer for %dx%d", w, h);
        return NULL;
    }

    Frame* f = (Frame*)malloc(sizeof(Frame));
    if (!f) return NULL;
    f->w = w;
    f->h = h;
    f->rgba = (unsigned char*)malloc((size_t)w * h * 4);
    if (!f->rgba) {
        free(f);
        util_set_error("frame_capture: out of memory for a %dx%d frame", w, h);
        return NULL;
    }

    const unsigned char* src = (const unsigned char*)g_bits;
    for (size_t i = 0; i < (size_t)w * h; ++i) {
        f->rgba[i * 4 + 0] = src[i * 4 + 2];   /* R */
        f->rgba[i * 4 + 1] = src[i * 4 + 1];   /* G */
        f->rgba[i * 4 + 2] = src[i * 4 + 0];   /* B */
        f->rgba[i * 4 + 3] = 0xFF;             /* A (DIBs are opaque) */
    }

    return f;
}

void frame_free(Frame* f)
{
    if (!f) return;
    free(f->rgba);
    free(f);
}

int frame_px(const Frame* f, int x, int y, int* r, int* g, int* b, int* a)
{
    if (!f || x < 0 || y < 0 || x >= f->w || y >= f->h) return 0;
    size_t i = ((size_t)y * (size_t)f->w + (size_t)x) * 4;
    if (r) *r = f->rgba[i + 0];
    if (g) *g = f->rgba[i + 1];
    if (b) *b = f->rgba[i + 2];
    if (a) *a = f->rgba[i + 3];
    return 1;
}

int frame_region_is(const Frame* f, int x0, int y0, int x1, int y1,
                    int r, int g, int b, int a)
{
    if (!f || x1 < x0 || y1 < y0) return 0;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            int pr, pg, pb, pa;
            if (!frame_px(f, x, y, &pr, &pg, &pb, &pa)) return 0;
            if (pr != r || pg != g || pb != b || pa != a) return 0;
        }
    return 1;
}
