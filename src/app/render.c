#include "definc.h"
//

#include "render.h"

#include <string.h>
#include "window.h"
#include "ui_bar.h"
#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
   Off-screen buffer. Stored as 32-bit BGRA (the native DIB layout); the
   public Frame type is RGBA.
   -------------------------------------------------------------------------- */

static HBITMAP        g_dib      = NULL;
static unsigned char* g_bits     = NULL;
static HDC            g_mem_dc   = NULL;
static int            g_buf_w    = 0;
static int            g_buf_h    = 0;

static HFONT          g_font     = NULL;
static int            g_font_size = 0;   /* device pixels the font was built for */
static char*          g_font_name = NULL;/* name the current g_font was built from */

static char*          g_status = NULL;   /* heap allocated, no fixed length */

static void destroy_buffer(void)
{
    if (g_mem_dc) { DeleteDC(g_mem_dc); g_mem_dc = NULL; }
    if (g_dib)    { DeleteObject(g_dib); g_dib = NULL; }
    g_bits = NULL;
    g_buf_w = g_buf_h = 0;
}

static int create_buffer(int w, int h)
{
    if (w <= 0 || h <= 0) return 0;

    HWND hwnd = window_handle();
    HDC  dc   = GetDC(hwnd);

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h;          /* top-down */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    g_dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, (void**)&g_bits, NULL, 0);

    /* The compatible DC must be created before the reference DC is released;
       a DC built from a released handle is invalid and silently breaks GDI
       text calls (GetTextExtentPoint32W returns 0). */
    g_mem_dc = CreateCompatibleDC(dc);
    ReleaseDC(hwnd, dc);

    if (!g_dib || !g_bits || !g_mem_dc) {
        util_set_error("CreateDIBSection/CreateCompatibleDC failed for %dx%d buffer", w, h);
        return 0;
    }

    SelectObject(g_mem_dc, g_dib);

    g_buf_w = w;
    g_buf_h = h;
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
    g_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, wide ? wide : L"Consolas");
    free(wide);

    if (!g_font)
        g_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, L"Courier New");

    g_font_size = size;
    free(g_font_name);
    g_font_name = heap_strdup(name);
    return g_font;
}

static void fill_band(int y0, int y1, unsigned char r, unsigned char g, unsigned char b)
{
    if (y0 < 0) y0 = 0;
    if (y1 > g_buf_h) y1 = g_buf_h;
    if (y0 >= y1) return;

    /* one row of the target colour, memcpy'd down the band */
    unsigned char* row = g_bits + (size_t)y0 * (size_t)g_buf_w * 4;
    for (int x = 0; x < g_buf_w; ++x) {
        row[x * 4 + 0] = b;   /* BGRA */
        row[x * 4 + 1] = g;
        row[x * 4 + 2] = r;
        row[x * 4 + 3] = 0xFF;
    }
    for (int y = y0 + 1; y < y1; ++y)
        memcpy(g_bits + (size_t)y * (size_t)g_buf_w * 4, row, (size_t)g_buf_w * 4);
}

/* Called for every window: a window can be closed and recreated inside one
   process, so the previous buffer (if any) has to go first or its DC and DIB
   leak. */
void render_init(void)
{
    int w, h;
    window_get_client_size(&w, &h);
    destroy_buffer();
    create_buffer(w, h);
    ensure_font();
    if (!g_status) g_status = heap_strdup("no media loaded");
}

void render_shutdown(void)
{
    destroy_buffer();
    if (g_font) { DeleteObject(g_font); g_font = NULL; g_font_size = 0; }
    free(g_font_name);
    g_font_name = NULL;
    free(g_status);
    g_status = NULL;
}

void render_resize(int w, int h)
{
    destroy_buffer();
    create_buffer(w, h);
}

void render_set_status_text(const char* utf8)
{
    if (!utf8) {
        free(g_status);
        g_status = NULL;
        return;
    }
    free(g_status);
    g_status = heap_strdup(utf8);
}

void render_composite(void)
{
    if (!g_bits) return;

    const Config* c = config();
    fill_band(0, g_buf_h, c->display_bg[0], c->display_bg[1], c->display_bg[2]);

    int bar_h = ui_bar_height();
    int bar_top = g_buf_h - bar_h;
    if (bar_h > 0) {
        ui_bar_layout(g_buf_w, bar_top);
        fill_band(bar_top, g_buf_h, c->bar_bg[0], c->bar_bg[1], c->bar_bg[2]);
    }

    if (g_status && g_status[0] && bar_h < g_buf_h) {
        wchar_t* wide = wide_from_utf8(g_status);
        if (!wide) return;

        HDC dc = g_mem_dc;
        SelectObject(dc, ensure_font());
        SetTextColor(dc, RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2]));
        SetBkMode(dc, TRANSPARENT);

        int len = (int)wcslen(wide);
        SIZE sz;
        GetTextExtentPoint32W(dc, wide, len, &sz);
        int cx = (g_buf_w - sz.cx) / 2;
        int cy = (bar_top - sz.cy) / 2;
        if (cx < 0) cx = 0;
        if (cy < 0) cy = 0;
        TextOutW(dc, cx, cy, wide, len);
        free(wide);
    }
}

void render_paint(HDC dc)
{
    if (!g_bits || !dc) return;
    BitBlt(dc, 0, 0, g_buf_w, g_buf_h, g_mem_dc, 0, 0, SRCCOPY);
}

void ui_invalidate(void)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;

    int w, h;
    window_get_client_size(&w, &h);
    if (w != g_buf_w || h != g_buf_h) render_resize(w, h);

    render_composite();

    HDC win_dc = GetDC(hwnd);
    render_paint(win_dc);
    ReleaseDC(hwnd, win_dc);

    /* The composite paints the whole client area, so child controls need an
       explicit repaint to re-appear on top of it (they are clipped out of
       the parent's painting, never overpainted by us). */
    ui_bar_repaint();
}

/* The composited off-screen buffer *is* the client-area content: ui_invalidate
   copies it to the window with a single BitBlt. Reading it back is both
   flicker-free and works for a window that the harness never shows. */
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
