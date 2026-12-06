#include "definc.h"
//

#include "render.h"

#include <string.h>
#include "window.h"
#include "ui_bar.h"
#include "media.h"
#include "media_overlay.h"
#include "media_paint.h"
#include "media_refine.h"
#include "split.h"
#include "vieworder.h"
#include "scale.h"
#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
   Flicker-free rendering pipeline.

   One off-screen world DIB holds the scene: the client area plus PAN_MARGIN
   pixels of scene on every side. The client area is a viewport into it, so a
   view that only slides the scene keeps the pixels already composited and paints
   only the newly exposed strips.

   render_stage() composes it; render_commit() copies the viewport to the window
   with one BitBlt, which is the only place the window's pixels change.

   This module owns the display pipelines of the window: one per view-order entry,
   each holding the item and the description file beside it. The media pane is
   painted by the pipeline that has something to show; a navigation builds a new
   pipeline and abandons the decode of the one it replaced, which keeps painting
   until the new one has pixels of its own.

   Every dirty pixel is written once per stage: the control-bar band takes the
   bar colour, and the media pipeline paints everything above it - the display
   background where there is no media, media blended over the media background
   where there is.

   Counters (composite / commit / blit) make the pipeline observable to the
   self-test suite: "exactly one render pass" is an assertion, not a guess.

   Every buffer pixel is BGRA - the layout GDI reads a 32-bit DIB with - so
   media and its background meet in one pass without a channel shuffle.
   -------------------------------------------------------------------------- */

/* Device px of scene the world DIB keeps around the viewport. */
#define PAN_MARGIN 256

static HBITMAP        g_dib   = NULL;
static unsigned char* g_bits  = NULL;         /* the world scene, BGRA       */
static HDC            g_dc    = NULL;

static int            g_buf_w       = 0;      /* the viewport: the client area */
static int            g_buf_h       = 0;
static int            g_world_w     = 0;
static int            g_world_h     = 0;
static int            g_view_x      = 0;      /* viewport origin inside the world */
static int            g_view_y      = 0;
static bool           g_pending     = false;  /* a staged scene awaits commit    */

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

/* The display pipelines this window owns. A pipeline is the media objects of
   one view-order entry: the entry itself, plus the description file beside it
   when the order has one. A navigation builds a new pipeline; the one it
   replaced keeps painting until the new one has something to show. */
static MediaSplit*  g_current;     /* [0..1] the pipeline the cursor is on  */
static MediaSplit*  g_previous;    /* [0..1] the pipeline it replaced       */

/* A pipeline has something in the media area: its media, or its description when
   the item is a text file with no media of its own. */
static bool pipeline_paints(MediaSplit* s)
{
    if (!s) return false;
    Media* media = split_media(s);
    if (media) return media_item_present(media);
    return media_item_present(split_text_media(s));
}

/* The pipeline painting the media area: the newest one that has something to
   show, so a decode in flight never blanks the window. */
static MediaSplit* pane_pipeline(void)
{
    if (pipeline_paints(g_current))  return g_current;
    if (pipeline_paints(g_previous)) return g_previous;
    return g_current;
}

/* The Media that paints the media pane. */
static Media* pane_media(void)
{
    MediaSplit* p = pane_pipeline();
    if (!p) return NULL;

    Media* media = split_media(p);
    return media ? media : split_text_media(p);
}

/* The decode the media area is waiting for: the media side of the pipeline the
   cursor is on, or its description side when the item is a text file. */
static bool pane_is_decoding(void)
{
    LoaderThread* loader = media_loader(split_media(g_current));
    if (!loader) loader = media_loader(split_text_media(g_current));
    return loader && loader_overlay_armed(loader);
}

/* A pipeline that no longer paints holds nothing worth keeping: its media
   objects, their decode threads, their playback and their panes go with it. */
static void retire_previous_pipeline(void)
{
    if (g_previous && pipeline_paints(g_current)) {
        split_destroy(g_previous);
        g_previous = NULL;
    }
}

Media* render_media(void) { return pane_media(); }

MediaSplit* render_split(void) { return g_current; }

/* The description pane of the pipeline that paints the media area. */
TextView* render_textview(void)
{
    MediaSplit* p = pane_pipeline();
    return p ? media_textview(split_text_media(p)) : NULL;
}

/* The unit under the cursor can appear at any pass: the view order fills in
   lazily, so a pair only becomes a unit once both of its entries are in it.
   Returns whether any pipeline took a finished decode. */
bool render_poll(void)
{
    bool harvested = false;
    MediaSplit* pipelines[2] = { g_current, g_previous };

    for (int i = 0; i < 2; ++i) {
        MediaSplit* p = pipelines[i];
        if (!p) continue;
        if (split_refresh(p)) harvested = true;
        if (media_poll(split_media(p)))      harvested = true;
        if (media_poll(split_text_media(p))) harvested = true;
    }
    return harvested;
}

/* Every loader of every pipeline of the window is at rest. */
bool test_render_wait_idle(int timeout_ms)
{
    MediaSplit* pipelines[2] = { g_current, g_previous };

    for (int i = 0; i < 2; ++i) {
        MediaSplit* p = pipelines[i];
        if (!p) continue;

        Media* sides[2] = { split_media(p), split_text_media(p) };
        for (int side = 0; side < 2; ++side) {
            LoaderThread* loader = media_loader(sides[side]);
            if (loader && !loader_wait_idle(loader, timeout_ms)) return false;
        }
    }
    return true;
}

/* A pipeline is no longer the item the cursor is on: nothing it decodes from
   here on is wanted. */
static void abandon_pipeline(MediaSplit* s)
{
    if (!s) return;
    loader_abandon(media_loader(split_media(s)));
    loader_abandon(media_loader(split_text_media(s)));
}

/* Put the view-order entry `path` on screen: a fresh pipeline for it, decoded on
   its own loader threads. An entry that is already part of the pipeline on screen
   keeps the one it has. */
void render_show(const char* path)
{
    if (!path || !path[0]) return;
    if (g_current && split_item_in_unit(g_current, path)) return;

    MediaSplit* next = split_create(window_handle(), window_view_order(), path);
    if (!next) {
        render_set_status_text(util_last_error());
        return;
    }

    /* Of the pipelines in place, the one with something on screen stays as the
       fallback; the others are gone. */
    MediaSplit* keep = pipeline_paints(g_current) ? g_current : g_previous;
    if (g_current  && g_current  != keep) split_destroy(g_current);
    if (g_previous && g_previous != keep) split_destroy(g_previous);
    abandon_pipeline(keep);

    g_previous = keep;
    g_current  = next;
}

/* Step along the view-order. A navigation replaces the pipeline: the decode of
   the item it left behind is abandoned at its next unit of work, and that item
   stays on screen until the new one is ready.

   A unit is stepped over as a whole: landing on the .txt beside the media means
   the step continues to the entry beyond it. */
static const char* step_unit(int delta)
{
    ViewOrder* order = window_view_order();
    int start = test_vo_index(order);
    const char* path = vo_move(order, delta);

    if (path && split_item_in_unit(g_current, path)) {
        const char* beyond = vo_move(order, delta);
        if (beyond && !split_item_in_unit(g_current, beyond)) return beyond;

        /* Nothing beyond this unit: the cursor goes back where it started. */
        vo_set_index(order, start);
        return NULL;
    }
    return path;
}

void render_go_prev(void) { const char* path = step_unit(-1); if (path) render_show(path); }
void render_go_next(void) { const char* path = step_unit(+1); if (path) render_show(path); }

/* A synchronous display for the self-test suite: the pipeline comes up, its
   decodes are waited for, and their stages are applied before the call returns. */
bool render_load(const char* path)
{
    if (!path || !path[0]) return false;

    render_show(path);

    MediaSplit* pipelines[2] = { g_current, g_previous };
    for (int i = 0; i < 2; ++i) {
        MediaSplit* p = pipelines[i];
        if (!p) continue;
        for (int side = 0; side < 2; ++side) {
            Media* media = side ? split_text_media(p) : split_media(p);
            if (!media) continue;
            test_media_wait_loaded(media, 4000);
            while (test_loader_pending_stages(media_loader(media)) > 0) media_poll(media);
        }
    }

    Media* pane = pane_media();
    return media_has_pixels(pane) || media_is_vector(pane) || media_kind(pane) == KIND_TEXT;
}

/* Nothing is displayed: no pipeline, no item, no pane. */
void render_clear_display(void)
{
    split_destroy(g_current);  g_current  = NULL;
    split_destroy(g_previous); g_previous = NULL;
}

static HBITMAP make_dib(HDC ref_dc, unsigned char** out_bits)
{
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = g_world_w;
    bmi.bmiHeader.biHeight      = -g_world_h;   /* top-down */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    return CreateDIBSection(ref_dc, &bmi, DIB_RGB_COLORS, (void**)out_bits, NULL, 0);
}

static void destroy_buffer(void)
{
    if (g_dc)  { DeleteDC(g_dc);       g_dc  = NULL; }
    if (g_dib) { DeleteObject(g_dib);  g_dib = NULL; }
    g_bits    = NULL;
    g_buf_w   = g_buf_h = 0;
    g_world_w = g_world_h = 0;
    g_view_x  = g_view_y = 0;
    g_pending = false;
}

/* A new buffer holds no composited scene. */
static void reset_scenes(void)
{
    MediaSplit* pipelines[2] = { g_current, g_previous };

    for (int i = 0; i < 2; ++i) {
        media_scene_reset(split_media(pipelines[i]));
        media_scene_reset(split_text_media(pipelines[i]));
    }
}

static bool create_buffer(int w, int h)
{
    if (w <= 0 || h <= 0) return false;

    HWND hwnd = window_handle();
    HDC  ref  = GetDC(hwnd);

    g_buf_w   = w;
    g_buf_h   = h;
    g_world_w = w + 2 * PAN_MARGIN;
    g_world_h = h + 2 * PAN_MARGIN;
    g_view_x  = g_view_y = PAN_MARGIN;

    /* A new buffer holds no composited scene. */
    reset_scenes();

    g_dib = make_dib(ref, &g_bits);

    /* The compatible DC must be created before the reference DC is released:
       a DC built from a released handle is invalid and silently breaks GDI
       text calls (GetTextExtentPoint32W returns 0). */
    g_dc = CreateCompatibleDC(ref);
    if (g_dib && g_dc) SelectObject(g_dc, g_dib);

    ReleaseDC(hwnd, ref);

    if (!g_bits || !g_dc) {
        util_set_error("could not allocate the %dx%d render buffer", w, h);
        destroy_buffer();
        return false;
    }
    return true;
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

/* The viewport's first pixel inside the world buffer. */
static unsigned char* view_bits(void)
{
    return g_bits + (size_t)g_view_y * (size_t)g_world_w * 4 + (size_t)g_view_x * 4;
}

/* Called for every window: a window can be closed and recreated inside one
   process, so the previous buffers (if any) have to go first or their DIBs
   and DCs leak. */
bool render_init(void)
{
    int w, h;
    window_get_client_size(&w, &h);
    destroy_buffer();
    if (!create_buffer(w, h)) return false;
    ensure_font();
    if (!g_status) g_status = heap_strdup(NO_MEDIA_MESSAGE);
    render_stage();
    render_commit();
    render_refine();
    return true;
}

void render_shutdown(void)
{
    render_clear_display();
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
    if (!g_bits) return;

    /* Decodes that finished since the last composite become the items on screen
       here. Only this thread composites, so the stages are taken on the thread
       that owns the window. */
    render_poll();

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

    /* Control-bar band: clamped to the client area, so a degenerate window
       (1x1) still renders instead of drawing outside its buffer. */

    int bar_top = ui_bar_composite_band(w, h);

    /* The area above the band is the media pane: its pixels over the media
       background, or the display background with the error/placeholder text on
       top. The pipeline painting it also paints the band. A unit divides the
       area into the media pane and the description pane. */
    int media_bottom = (bar_top >= 0) ? bar_top : h;
    MediaSplit* pipeline = pane_pipeline();
    retire_previous_pipeline();

    /* A pipeline that is not a unit paints the media area whole: split_composite
       divides it only when the unit is shown side by side. */
    bool media_painted = pipeline &&
        split_composite(pipeline, g_dc, g_bits, g_world_w, g_world_h,
                        &g_view_x, &g_view_y, w, h, media_bottom);

    /* The item the cursor is on is still being decoded while another pipeline's
       media fills the area: its "Loading..." text sits on top of what is shown. */
    if (pipeline && pipeline != g_current && media_bottom > 0 && pane_is_decoding()) {
        PaneRect media_pane, text_pane;
        split_rects(pipeline, w, media_bottom, &media_pane, &text_pane);
        media_overlay_draw_loading(g_dc, media_pane.w, media_pane.h,
                                   g_view_x + media_pane.x, g_view_y + media_pane.y);
    }

    if (!media_painted) {
        /* No pipeline paints the area: it is the display background, with the
           control-bar band below it. */
        unsigned char* vb = view_bits();
        paint_band(vb, g_world_w, w, media_bottom, h, c);
        paint_area_background(vb, g_world_w, w, media_bottom, 0, 0, 0, 0, c);
    }

    if (!media_painted && wide && media_bottom > 0) {
        HDC dc = g_dc;
        SelectObject(dc, ensure_font());
        SetTextColor(dc, RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2]));
        SetBkMode(dc, TRANSPARENT);

        /* The media area is a hard boundary: when the window is shorter than
           the font the text is clipped at the band instead of painting over it.
           The buffer is the world DIB, so the area is offset by the viewport. */
        SelectClipRgn(dc, NULL);
        IntersectClipRect(dc, g_view_x, g_view_y, g_view_x + w, g_view_y + media_bottom);

        int len = (int)wcslen(wide);
        SIZE sz;
        GetTextExtentPoint32W(dc, wide, len, &sz);
        int cx = g_view_x + (w - sz.cx) / 2;
        int cy = g_view_y + (media_bottom - sz.cy) / 2;
        if (cx < g_view_x) cx = g_view_x;
        if (cy < g_view_y) cy = g_view_y;
        TextOutW(dc, cx, cy, wide, len);

        SelectClipRgn(dc, NULL);
    }
    free(wide);

    g_composite_count++;
    g_pending = true;
}

/* The composed scene reaches the window with a single BitBlt. */
void render_commit(void)
{
    if (!g_pending || !g_bits) return;

    HWND hwnd = window_handle();
    if (!hwnd) return;

    HDC dc = GetDC(hwnd);
    if (dc) {
        BitBlt(dc, 0, 0, g_buf_w, g_buf_h, g_dc, g_view_x, g_view_y, SRCCOPY);
        ReleaseDC(hwnd, dc);
        g_blit_count++;
    }
    g_pending = false;
    g_commit_count++;
}

void render_paint(HDC dc)
{
    if (!g_bits || !dc) return;
    BitBlt(dc, 0, 0, g_buf_w, g_buf_h, g_dc, g_view_x, g_view_y, SRCCOPY);
    g_blit_count++;
}

/* --------------------------------------------------------------------------
   Progressive refinement of a linear downsample.

   media_composite() paints the nearest sample of a linear downsample and queues
   the exact averages, produced one screen row at a time into the composite
   buffer. A finished pass is published by a single render_commit(); an
   interrupted one is recomposited by the next repaint, reusing the cells the
   previous view already sampled.

   Each row checks whether UI input is waiting: if it is, the pass stops, the
   message loop handles the input, and the next repaint resumes it with the camera
   the user just moved. Cells the previous view already sampled are reused.
   -------------------------------------------------------------------------- */

bool render_input_pending(void)
{
    MSG msg;
    if (PeekMessageW(&msg, NULL, 0, (UINT)-1,
                     PM_NOREMOVE | PM_QS_INPUT | PM_QS_PAINT |
                     PM_QS_SENDMESSAGE | PM_QS_POSTMESSAGE))
        return true;
    return false;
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

        int cells = media_refine_row(y, view_bits(), g_world_w, g_buf_w);
        if (cells) {
            g_refine_rows++;
            sampled += cells;
        }
    }

    g_refine_cells += sampled;

    /* Every cell of the picture is exact: publish it in one go. */
    if (sampled) {
        g_pending = true;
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
    ui_bar_repaint();
}

int test_render_composite_count(void) { return (int)g_composite_count; }
int test_render_commit_count(void)    { return (int)g_commit_count; }
int test_render_blit_count(void)      { return (int)g_blit_count; }
bool test_render_pending(void)         { return g_pending; }
int test_render_refine_rows(void)     { return (int)g_refine_rows; }
int test_render_refine_cells(void)    { return (int)g_refine_cells; }
int test_render_refine_aborts(void)   { return (int)g_refine_aborts; }

void test_render_buffer_size(int* w, int* h)
{
    if (w) *w = g_buf_w;
    if (h) *h = g_buf_h;
}

/* The composited *visible* buffer *is* the client-area content: ui_invalidate
   copies it to the window with a single BitBlt. Reading it back is both
   flicker-free and works for a window the harness never shows. */
Frame* test_frame_capture(void)
{
    HWND hwnd = window_handle();
    if (!hwnd) {
        util_set_error("test_frame_capture: no window");
        return NULL;
    }

    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) {
        util_set_error("test_frame_capture: client area is %dx%d", w, h);
        return NULL;
    }

    if (w != g_buf_w || h != g_buf_h) render_resize(w, h);
    if (!g_bits) {
        util_set_error("test_frame_capture: no composite buffer for %dx%d", w, h);
        return NULL;
    }

    Frame* f = (Frame*)heap_alloc(sizeof(Frame));
    if (!f) return NULL;
    f->w = w;
    f->h = h;
    f->bgra = (unsigned char*)heap_alloc((size_t)w * h * 4);
    if (!f->bgra) {
        free(f);
        util_set_error("test_frame_capture: out of memory for a %dx%d frame", w, h);
        return NULL;
    }

    const unsigned char* src = view_bits();
    for (int y = 0; y < h; ++y)
        memcpy(f->bgra + (size_t)y * (size_t)w * 4,
               src + (size_t)y * (size_t)g_world_w * 4, (size_t)w * 4);

    return f;
}

void test_frame_free(Frame* f)
{
    if (!f) return;
    free(f->bgra);
    free(f);
}

bool test_frame_px(const Frame* f, int x, int y, int* r, int* g, int* b, int* a)
{
    if (!f || x < 0 || y < 0 || x >= f->w || y >= f->h) return false;
    size_t i = ((size_t)y * (size_t)f->w + (size_t)x) * 4;
    if (r) *r = f->bgra[i + 2];
    if (g) *g = f->bgra[i + 1];
    if (b) *b = f->bgra[i + 0];
    if (a) *a = f->bgra[i + 3];
    return true;
}
