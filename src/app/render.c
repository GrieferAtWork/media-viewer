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

   A pipeline is an instance: render_init() builds its buffers for the window it
   belongs to and render_fini() releases them. Each instance owns its display
   pipeline: one MediaSplit, holding the unit the cursor is on and, per pane, the
   media object of the unit that pane's side replaced. A pane is painted by its
   own side as soon as that side has something to show, and by the backdrop while
   it does not.

   Every dirty pixel is written once per stage: the control-bar band takes the
   bar colour, and the media pipeline paints everything above it - the display
   background where there is no media, media blended over the media background
   where there is.

   Counters (composite / commit / blit) make the pipeline observable to the
   self-test suite: "exactly one render pass" is an assertion, not a guess.

   Every buffer pixel is BGRA - the layout GDI reads a 32-bit DIB with - so
   media and its background meet in one pass without a channel shuffle.
   -------------------------------------------------------------------------- */

/* The split this pipeline composes: NULL until the first item is shown. */
static MediaSplit* pipeline_of(Render* r) { return r->_pipeline_up ? &r->_pipeline : NULL; }

/* The viewport's first pixel inside the world buffer. */
static unsigned char* view_bits(const Render* r)
{
    return r->_scene_bits + (size_t)r->_viewport_y * (size_t)r->_world_width * 4
                         + (size_t)r->_viewport_x * 4;
}

/* The title bar names the media the pipeline is on by its basename: the file of
   the media pane - the item itself, or the media it is paired with. Media objects
   never write it, so a backdrop retired by a navigation cannot blank it. An empty
   pipeline carries the message the empty media area shows. */
static void note_window_title(Render* r)
{
    MediaSplit* p = pipeline_of(r);
    const char* media = p ? split_side_a_path(p) : NULL;
    window_set_title(media && media[0] ? path_basename(media) : NO_MEDIA_MESSAGE);
}

Media* render_media(Render* r) { return split_shown_a(pipeline_of(r)); }

MediaSplit* render_split(Render* r) { return pipeline_of(r); }

/* The text pane currently on screen. */
TextView* render_textview(Render* r) { return media_textview(split_shown_pane(pipeline_of(r))); }

/* The unit under the cursor can appear at any pass: the view order fills in
   lazily, so a pair only becomes a unit once both of its entries are in it. */
bool render_poll(Render* r) { return split_poll(pipeline_of(r)); }

/* Every decode the pipeline holds is at rest. */
bool test_render_wait_idle(Render* r, int timeout_ms)
{
    return test_split_wait_idle(pipeline_of(r), timeout_ms);
}

/* Put the view-order entry `path` on the pipeline: the media objects of its unit
   decode on their own loader threads, and the sides of the unit it replaces keep
   painting their panes until the new ones have something to show. */
void render_show(Render* r, const char* path)
{
    if (!path || !path[0]) return;

    if (!r->_pipeline_up) {
        if (!split_init(&r->_pipeline, window_handle(), window_view_order())) {
            render_set_status_text(r, util_last_error());
            return;
        }
        r->_pipeline_up = true;
    }
    split_show(&r->_pipeline, path);
    note_window_title(r);
}

/* Step along the view-order. A navigation puts a different unit on the pipeline:
   the sides it leaves behind have their decodes abandoned at their next unit of
   work and keep painting their panes until the sides that replace them are ready.

   A unit is stepped over as a whole: landing on the .txt beside the media means
   the step continues to the entry beyond it. */
static const char* step_unit(Render* r, int delta)
{
    ViewOrder* order = window_view_order();
    int start = test_vo_index(order);
    const char* path = vo_move(order, delta);

    if (path && split_item_in_unit(pipeline_of(r), path)) {
        const char* beyond = vo_move(order, delta);
        if (beyond && !split_item_in_unit(pipeline_of(r), beyond)) return beyond;

        /* Nothing beyond this unit: the cursor goes back where it started. */
        vo_set_index(order, start);
        return NULL;
    }
    return path;
}

void render_go_prev(Render* r) { const char* path = step_unit(r, -1); if (path) render_show(r, path); }
void render_go_next(Render* r) { const char* path = step_unit(r, +1); if (path) render_show(r, path); }

/* A synchronous display for the self-test suite: the pipeline comes up, its
   decodes are waited for, and their stages are applied before the call returns. */
bool render_load(Render* r, const char* path)
{
    if (!path || !path[0]) return false;

    render_show(r, path);
    test_split_wait_loaded(pipeline_of(r));

    Media* pane = render_media(r);
    return media_has_pixels(pane) || media_is_vector(pane) || media_kind(pane) == KIND_TEXT;
}

/* Nothing is displayed: no pipeline, no item, no pane. */
void render_clear_display(Render* r)
{
    split_fini(&r->_pipeline);
    r->_pipeline_up = false;
    note_window_title(r);
}

static HBITMAP make_dib(HDC ref_dc, int w, int h, unsigned char** out_bits)
{
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h;           /* top-down */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    return CreateDIBSection(ref_dc, &bmi, DIB_RGB_COLORS, (void**)out_bits, NULL, 0);
}

static void destroy_buffer(Render* r)
{
    if (r->_scene_dc)     { DeleteDC(r->_scene_dc);         r->_scene_dc     = NULL; }
    if (r->_scene_bitmap) { DeleteObject(r->_scene_bitmap); r->_scene_bitmap = NULL; }
    r->_scene_bits        = NULL;
    r->_viewport_width = r->_viewport_height = 0;
    r->_world_width    = r->_world_height    = 0;
    r->_viewport_x     = r->_viewport_y      = 0;
    r->_scene_pending  = false;
}

/* A new buffer holds no composited scene. */
static void reset_scenes(Render* r) { split_reset_scenes(pipeline_of(r)); }

static bool create_buffer(Render* r, int w, int h)
{
    if (w <= 0 || h <= 0) return false;

    HWND hwnd = window_handle();
    HDC  ref  = GetDC(hwnd);

    r->_viewport_width  = w;
    r->_viewport_height = h;
    r->_world_width     = w + 2 * PAN_MARGIN;
    r->_world_height    = h + 2 * PAN_MARGIN;
    r->_viewport_x      = r->_viewport_y = PAN_MARGIN;

    reset_scenes(r);

    r->_scene_bitmap = make_dib(ref, r->_world_width, r->_world_height, &r->_scene_bits);

    /* The compatible DC must be created before the reference DC is released:
       a DC built from a released handle is invalid and silently breaks GDI
       text calls (GetTextExtentPoint32W returns 0). */
    r->_scene_dc = CreateCompatibleDC(ref);
    if (r->_scene_bitmap && r->_scene_dc) SelectObject(r->_scene_dc, r->_scene_bitmap);

    ReleaseDC(hwnd, ref);

    if (!r->_scene_bits || !r->_scene_dc) {
        util_set_error("could not allocate the %dx%d render buffer", w, h);
        destroy_buffer(r);
        return false;
    }
    return true;
}

/* Font heights are logical pixels scaled by the window's DPI; the font is
   rebuilt whenever the configured face, size or the DPI changes. */
static HFONT ensure_font(Render* r)
{
    const Config* c = config();
    int size = dpi_scale(c->font_size, window_dpi());
    const char* name = c->font_name ? c->font_name : "Consolas";

    if (r->_text_font && r->_text_font_size == size && r->_text_font_name &&
        strcmp(r->_text_font_name, name) == 0)
        return r->_text_font;

    if (r->_text_font) DeleteObject(r->_text_font);

    wchar_t* wide = wide_from_utf8(name);
    r->_text_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                wide ? wide : L"Consolas");
    free(wide);

    if (!r->_text_font)
        r->_text_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, L"Courier New");

    r->_text_font_size = size;
    free(r->_text_font_name);
    r->_text_font_name = heap_strdup(name);
    return r->_text_font;
}

/* The text font every module that draws into the stage uses: config font, DPI
   scaled. render_set_status_text and the media error view share it. */
HFONT render_text_font(Render* r)
{
    return ensure_font(r);
}

/* Build this pipeline for the window it belongs to: its buffers come up at the
   current client size and the first scene is composited and published before the
   call returns. false when the buffer cannot be allocated; the reason is then in
   util_last_error(). */
bool render_init(Render* r)
{
    memset(r, 0, sizeof(*r));

    int w, h;
    window_get_client_size(&w, &h);
    if (!create_buffer(r, w, h)) return false;

    ensure_font(r);
    r->_status_text = heap_strdup(NO_MEDIA_MESSAGE);

    render_stage(r);
    render_commit(r);
    render_refine(r);
    return true;
}

void render_fini(Render* r)
{
    render_clear_display(r);
    destroy_buffer(r);

    if (r->_text_font) { DeleteObject(r->_text_font); r->_text_font = NULL; r->_text_font_size = 0; }
    free(r->_text_font_name);
    r->_text_font_name = NULL;
    free(r->_status_text);
    r->_status_text = NULL;

    r->_composite_count      = 0;
    r->_commit_count         = 0;
    r->_blit_count           = 0;
    r->_refine_rows_sampled  = 0;
    r->_refine_cells_sampled = 0;
    r->_refine_abort_count   = 0;
}

void render_resize(Render* r, int w, int h)
{
    /* A zero-size client area (window minimised) keeps the last usable
       buffer; there is nothing to composite into. */
    if (w <= 0 || h <= 0) return;
    if (w == r->_viewport_width && h == r->_viewport_height) return;

    destroy_buffer(r);
    /* The new buffers are zero-filled; render_stage() paints them completely
       on the next redraw. Resizing never composites by itself, so "one resize
       = exactly one render pass" stays true for the caller. */
    create_buffer(r, w, h);
}

void render_set_status_text(Render* r, const char* utf8)
{
    free(r->_status_text);
    r->_status_text = utf8 ? heap_strdup(utf8) : NULL;
}

void render_stage(Render* r)
{
    if (!r->_scene_bits) return;

    /* Decodes that finished since the last composite become the items on screen
       here. Only this thread composites, so the stages are taken on the thread
       that owns the window. */
    render_poll(r);

    const Config* c = config();
    int w = r->_viewport_width, h = r->_viewport_height;

    /* The text is converted before anything is drawn, so a status string that
       cannot be converted can never produce a half-composed frame. It is still
       a complete scene without the text: blanking the stage would freeze the
       window on whatever was visible before. */
    wchar_t* wide = NULL;
    if (r->_status_text && r->_status_text[0]) {
        wide = wide_from_utf8(r->_status_text);
        if (!wide)
            util_set_error("could not decode the status text \"%s\"", r->_status_text);
    }

    /* Control-bar band: clamped to the client area, so a degenerate window
       (1x1) still renders instead of drawing outside its buffer. */

    int bar_top = ui_bar_composite_band(window_bar(), w, h);

    /* The area above the band is the media pane: its pixels over the media
       background, or the display background with the error/placeholder text on
       top. The pipeline painting it also paints the band. A unit divides the
       area into the media pane and the description pane. */
    int media_bottom = (bar_top >= 0) ? bar_top : h;
    MediaSplit* split = pipeline_of(r);
    bool media_painted = split &&
        split_composite(split, r->_scene_dc, r->_scene_bits, r->_world_width, r->_world_height,
                        &r->_viewport_x, &r->_viewport_y, w, h, media_bottom);

    if (!media_painted) {
        /* No pipeline paints the area: it is the display background, with the
           control-bar band below it. */
        unsigned char* vb = view_bits(r);
        paint_band(vb, r->_world_width, w, media_bottom, h, c);
        paint_area_background(vb, r->_world_width, w, media_bottom, 0, 0, 0, 0, c);
    }

    if (!media_painted && wide && media_bottom > 0) {
        HDC dc = r->_scene_dc;
        SelectObject(dc, ensure_font(r));
        SetTextColor(dc, RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2]));
        SetBkMode(dc, TRANSPARENT);

        /* The media area is a hard boundary: when the window is shorter than
           the font the text is clipped at the band instead of painting over it.
           The buffer is the world DIB, so the area is offset by the viewport. */
        SelectClipRgn(dc, NULL);
        IntersectClipRect(dc, r->_viewport_x, r->_viewport_y,
                          r->_viewport_x + w, r->_viewport_y + media_bottom);

        int len = (int)wcslen(wide);
        SIZE sz;
        GetTextExtentPoint32W(dc, wide, len, &sz);
        int cx = r->_viewport_x + (w - sz.cx) / 2;
        int cy = r->_viewport_y + (media_bottom - sz.cy) / 2;
        if (cx < r->_viewport_x) cx = r->_viewport_x;
        if (cy < r->_viewport_y) cy = r->_viewport_y;
        TextOutW(dc, cx, cy, wide, len);

        SelectClipRgn(dc, NULL);
    }
    free(wide);

    r->_composite_count++;
    r->_scene_pending = true;
}

/* The composed scene reaches the window with a single BitBlt. */
void render_commit(Render* r)
{
    if (!r->_scene_pending || !r->_scene_bits) return;

    HWND hwnd = window_handle();
    if (!hwnd) return;

    HDC dc = GetDC(hwnd);
    if (dc) {
        BitBlt(dc, 0, 0, r->_viewport_width, r->_viewport_height,
               r->_scene_dc, r->_viewport_x, r->_viewport_y, SRCCOPY);
        ReleaseDC(hwnd, dc);
        r->_blit_count++;
    }
    r->_scene_pending = false;
    r->_commit_count++;
}

void render_paint(Render* r, HDC dc)
{
    if (!r->_scene_bits || !dc) return;
    BitBlt(dc, 0, 0, r->_viewport_width, r->_viewport_height,
           r->_scene_dc, r->_viewport_x, r->_viewport_y, SRCCOPY);
    r->_blit_count++;
}

/* --------------------------------------------------------------------------
   Progressive refinement of a linear downsample.

   media_composite() paints the nearest sample of a linear downsample and queues
   the exact averages of the media item's MediaRefine, produced one screen row at
   a time into the composite buffer. A finished pass is published by a single
   render_commit(); an interrupted one is recomposited by the next repaint,
   reusing the cells the previous view already sampled.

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

void render_refine(Render* r)
{
    MediaRefine* refine = media_refine(render_media(r));
    int x0, y0, x1, y1;
    if (!refine || !media_refine_range(refine, &x0, &y0, &x1, &y1)) return;

    /* The rows are addresses into the buffer the pass was composited into; a
       resize can only have made that buffer smaller, so the rows are clipped
       here and the columns inside media_refine_row. */
    if (y1 > r->_viewport_height) y1 = r->_viewport_height;

    long long sampled = 0;

    for (int y = y0; y < y1; ++y) {
        if (render_input_pending()) {
            r->_refine_abort_count++;
            return;
        }

        int cells = media_refine_row(refine, y, view_bits(r), r->_world_width, r->_viewport_width);
        if (cells) {
            r->_refine_rows_sampled++;
            sampled += cells;
        }
    }

    r->_refine_cells_sampled += sampled;

    /* Every cell of the picture is exact: publish it in one go. */
    if (sampled) {
        r->_scene_pending = true;
        render_commit(r);
    }
}

void ui_invalidate(Render* r)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;

    int w, h;
    window_get_client_size(&w, &h);
    if (w != r->_viewport_width || h != r->_viewport_height) render_resize(r, w, h);
    render_stage(r);
    render_commit(r);
    render_refine(r);
    ui_bar_repaint(window_bar());
}

int test_render_composite_count(Render* r) { return (int)r->_composite_count; }
int test_render_commit_count(Render* r)    { return (int)r->_commit_count; }
int test_render_blit_count(Render* r)      { return (int)r->_blit_count; }
bool test_render_pending(Render* r)        { return r->_scene_pending; }
int test_render_refine_rows(Render* r)     { return (int)r->_refine_rows_sampled; }
int test_render_refine_cells(Render* r)    { return (int)r->_refine_cells_sampled; }
int test_render_refine_aborts(Render* r)   { return (int)r->_refine_abort_count; }

void test_render_buffer_size(Render* r, int* w, int* h)
{
    if (w) *w = r->_viewport_width;
    if (h) *h = r->_viewport_height;
}

/* The composited *visible* buffer *is* the client-area content: ui_invalidate
   copies it to the window with a single BitBlt. Reading it back is both
   flicker-free and works for a window the harness never shows. */
Frame* test_frame_capture(Render* r)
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

    if (w != r->_viewport_width || h != r->_viewport_height) render_resize(r, w, h);
    if (!r->_scene_bits) {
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

    const unsigned char* src = view_bits(r);
    for (int y = 0; y < h; ++y)
        memcpy(f->bgra + (size_t)y * (size_t)w * 4,
               src + (size_t)y * (size_t)r->_world_width * 4, (size_t)w * 4);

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
