#include "definc.h"
//

#include "media.h"

#include <string.h>

#include "window.h"
#include "render.h"
#include "ui_bar.h"
#include "input.h"
#include "config.h"
#include "util.h"
#include "image.h"
#include "loader.h"
#include "loaderthread.h"
#include "mediatype.h"
#include "dec_svg.h"
#include "vieworder.h"
#include "split.h"
#include "transform.h"
#include "scale.h"
#include "media_paint.h"
#include "media_overlay.h"
#include "anim.h"
#include "textview.h"

/* --------------------------------------------------------------------------
   One media item at a time: its decoded pixels or the reason it has none.

   The pixels are produced on the loader thread. The UI thread asks for a file
   (media_load_request) and never waits for it; on its next composite pass it
   takes whatever stage the loader published (media_poll). A stage is an
   embedded preview, the finished media, or the reason it failed.

   media_load() decodes on the calling thread through the same lifecycle -
   probe, open (header only), load, first frame, close - and is used where a
   result is needed synchronously.

   A media item with a .txt of the same name directly beside it in the view
   order is one unit (split.c): the media fills one pane of the media area, the
   description the other. media_load_request queues the description first and
   the media after it, so the pane holds its text while a large media is still
decoding; the description's stage goes to the pane, not to the item.

   | what is on screen          | how it got there                          |
   |----------------------------|-------------------------------------------|
   | the current item's pixels  | media_poll applied a stage                |
   | the description pane       | a companion stage handed over its document|
   | an embedded preview        | a preview stage arrived before the media  |
   | "Loading..."               | a decode passed 10 ms and nothing else to |
   |                            | show was already on screen                |
   | an error text and a button | a stage carried no pixels                 |
   -------------------------------------------------------------------------- */

static Image     g_item;                /* the pixels currently displayed      */
static char*     g_error  = NULL;       /* why the item has no pixels          */
static char*     g_path    = NULL;
static MediaFormat g_format = FMT_UNKNOWN;
static MediaKind   g_kind   = KIND_UNKNOWN;

static const Loader* g_loader  = NULL;  /* the handler that served this item    */
static int         g_frames    = 0;     /* frames the file has: 1 for a still   */
static int         g_loops     = 0;     /* 0 = forever, 1 = once, N = N passes  */

static Request*    g_request  = NULL;   /* the newest load the UI asked for     */
static Request*    g_text_request = NULL; /* the .txt beside it, for a split unit */
static char*       g_queued_media = NULL; /* the file the media pane is asking for */
static bool      g_preview  = false;    /* on-screen pixels came from a preview */

static int       g_rect_x0 = 0, g_rect_y0 = 0;
static int       g_rect_x1 = 0, g_rect_y1 = 0;

static long long g_content_gen = 0;      /* bumped whenever g_item's pixels change */

/* The text pane of the unit on screen. This module owns the object: it is made
   when a document needs a pane and destroyed with the item that filled it, and
   every event that reaches the pane is passed to it here. */
static TextView* g_textview = NULL;

/* A raster-per-paint item (SVG): the handler keeps the parsed geometry and each
   paint rasterizes the region it shows. `g_vec_raster` is the scratch it paints
   from - one buffer, the size of the media area. */
static LoaderCtx* g_vec_ctx   = NULL;
static int        g_vec_w     = 0;
static int        g_vec_h     = 0;
static Image      g_vec_raster;

/* --------------------------------------------------------------------------
    The composited scene, so a slide of the view can reuse it.

    The composite buffer is a world DIB (render.c) and the client area is a
    viewport into it. A view that only moves the media rect by whole device
    pixels is a rigid shift of what is already composited: the viewport slides
    inside the world and only the newly exposed strips are painted. The scene is
    reusable while the pixels, the displayed size, the kernel, the window, the
    media background and the bar colour all stay the same.
    -------------------------------------------------------------------------- */

static bool            g_scene_valid = false;
static const unsigned char* g_scene_px  = NULL;
static long long       g_scene_gen   = 0;
static int             g_scene_dw = 0, g_scene_dh = 0;
static int             g_scene_w = 0, g_scene_h = 0, g_scene_bottom = 0;
static int             g_scene_mx = 0, g_scene_my = 0, g_scene_mw = 0, g_scene_mh = 0;
static int             g_scene_bg_mode = 0, g_scene_tile = 0;
static unsigned char   g_scene_bg[3], g_scene_bar[3];
static long long         g_scene_anchor_x = 0, g_scene_anchor_y = 0;

void media_scene_reset(void)
{
    g_scene_valid = false;
}

/* --------------------------------------------------------------------------
   Cache of the displayed cells.

   A linear downsample averages many source pixels per destination cell. The grid
   covers exactly the visible destination rect and holds a byte per cell marking
   the cells whose value is the exact average. It is keyed on the item's pixels,
   the zoom and that rect: a pan keeps the cells still on screen and drops the
   ones scrolled away. Its size is bounded by the window, not by the media.
   -------------------------------------------------------------------------- */

static CellGrid             g_cells;
static const unsigned char* g_cells_src;      /* the pixels the grid came from */
static long long            g_cells_gen;      /* content generation of those pixels */
static long long            g_cells_zn, g_cells_zd;

static void cells_release(void)
{
    free(g_cells.cells);
    free(g_cells.exact);
    g_cells.cells = NULL;
    g_cells.exact = NULL;
    g_cells.x0 = g_cells.y0 = 0;
    g_cells.grid_w = g_cells.grid_h = 0;
    g_cells_src = NULL;
    g_cells_gen = 0;
    g_cells_zn = g_cells_zd = 0;
}

/* Copy every cell the two grids share, values and exact flags together. */
static void cells_copy_overlap(const CellGrid* from, const CellGrid* to)
{
    int x0 = from->x0 > to->x0 ? from->x0 : to->x0;
    int x1 = (from->x0 + from->grid_w) < (to->x0 + to->grid_w)
             ? from->x0 + from->grid_w : to->x0 + to->grid_w;
    int y0 = from->y0 > to->y0 ? from->y0 : to->y0;
    int y1 = (from->y0 + from->grid_h) < (to->y0 + to->grid_h)
             ? from->y0 + from->grid_h : to->y0 + to->grid_h;

    if (x1 <= x0 || y1 <= y0) return;              /* the rects do not touch */

    for (int y = y0; y < y1; ++y) {
        const unsigned char* s = from->cells +
            ((size_t)(y - from->y0) * from->grid_w + (size_t)(x0 - from->x0)) * 4;
        unsigned char* d = to->cells +
            ((size_t)(y - to->y0) * to->grid_w + (size_t)(x0 - to->x0)) * 4;
        memcpy(d, s, (size_t)(x1 - x0) * 4);

        const unsigned char* sf = from->exact +
            (size_t)(y - from->y0) * from->grid_w + (size_t)(x0 - from->x0);
        unsigned char* df = to->exact +
            (size_t)(y - to->y0) * to->grid_w + (size_t)(x0 - to->x0);
        memcpy(df, sf, (size_t)(x1 - x0));
    }
}

/* The grid covering destination rect [dx0,dx1) x [dy0,dy1) for this item and
   zoom: rebuilt when any of them changes, carrying over the cells the old rect
   and the new one share. Returns false when the grid cannot be allocated, in which
   case the refinement averages each row without a cache. */
static bool cells_for(const Image* im, long long zn, long long zd,
                      int dx0, int dy0, int dx1, int dy1)
{
    int w = dx1 - dx0, h = dy1 - dy0;
    if (w <= 0 || h <= 0) { cells_release(); return false; }

    if (g_cells.cells && g_cells_src == im->bgra && g_cells_gen == g_content_gen &&
        g_cells_zn == zn && g_cells_zd == zd && g_cells.x0 == dx0 && g_cells.y0 == dy0 &&
        g_cells.grid_w == w && g_cells.grid_h == h)
        return true;

    CellGrid old = g_cells;
    bool carry = old.cells && g_cells_src == im->bgra &&
                 g_cells_gen == g_content_gen && g_cells_zn == zn && g_cells_zd == zd;

    size_t n = (size_t)w * (size_t)h;
    CellGrid fresh;
    fresh.cells  = (unsigned char*)heap_alloc(n * 4);
    fresh.exact  = (unsigned char*)heap_alloc_zero(n);
    fresh.x0     = dx0; fresh.y0 = dy0;
    fresh.grid_w = w;   fresh.grid_h = h;

    if (!fresh.cells || !fresh.exact) {
        free(fresh.cells);
        free(fresh.exact);
        cells_release();
        return false;
    }

    if (carry) cells_copy_overlap(&old, &fresh);
    free(old.cells);
    free(old.exact);

    g_cells     = fresh;
    g_cells_src = im->bgra;
    g_cells_gen = g_content_gen;
    g_cells_zn  = zn;
    g_cells_zd  = zd;
    return true;
}

/* The cached cell at destination (dx, dy) of the current grid. */
static unsigned char* cell_at(int dx, int dy)
{
    return g_cells.cells + ((size_t)(dy - g_cells.y0) * (size_t)g_cells.grid_w +
                            (size_t)(dx - g_cells.x0)) * 4;
}

const char*  media_current_path(void) { return g_path; }
const Image* test_media_image(void)        { return &g_item; }
const char*  media_error_text(void)   { return error_get(g_error); }
bool         media_has_pixels(void)   { return image_is_valid(&g_item); }
MediaFormat  test_media_format(void)       { return g_format; }
MediaKind    media_kind(void)         { return g_kind; }

/* A file whose decode failed shows its error text, not media: there is nothing
   to pan or zoom in that state. */
bool         media_can_display(void)  { return g_path && error_get(g_error)[0] == 0; }

/* Something is on screen: pixels, or the error text that replaced them. */
bool media_item_present(void)
{
    return g_path != NULL || error_get(g_error)[0] != 0;
}

/* A handler walks frames only if it can; the frame count of a file the loader
   cannot seek is discovered while it is read, so it starts at 0. */
bool media_is_animated(void)  { return anim_active(); }
bool media_is_vector(void)    { return g_vec_ctx != NULL; }
int  test_media_frame_count(void)  { return g_frames; }
int  test_media_loops(void)        { return g_loops; }

void test_media_image_size(int* w, int* h)
{
    if (w) *w = media_is_vector() ? g_vec_w : g_item.w;
    if (h) *h = media_is_vector() ? g_vec_h : g_item.h;
}

void test_media_display_rect(int* x0, int* y0, int* x1, int* y1)
{
    if (x0) *x0 = g_rect_x0;
    if (y0) *y0 = g_rect_y0;
    if (x1) *x1 = g_rect_x1;
    if (y1) *y1 = g_rect_y1;
}

/* How many destination cells the refinement cache holds: the visible rect, never
   the whole displayed image. 0 when nothing is cached. */
int test_media_cell_cache_cells(void)
{
    return g_cells.cells ? g_cells.grid_w * g_cells.grid_h : 0;
}

/* Drops the outstanding refinement pass (defined with the refine state below). */
static void refine_clear(void);

/* The title bar names the item the viewer is on: the one on screen, or the one
   whose decode has just started. With neither it carries the message the empty
   media area shows. */
static void note_window_title(const char* path)
{
    window_set_title(path && path[0] ? path_basename(path) : NO_MEDIA_MESSAGE);
}

/* The pane object for the unit on screen, made the first time a document needs
   one. NULL when the pane could not be created. */
static TextView* text_pane(void)
{
    if (!g_textview) g_textview = textview_create(window_handle());
    return g_textview;
}

TextView* media_textview(void) { return g_textview; }

bool media_textview_handle_notify(LPARAM lp)
{
    return textview_handle_notify(g_textview, lp);
}

void media_textview_forward_message(UINT msg, WPARAM wp, LPARAM lp)
{
    textview_forward_message(g_textview, msg, wp, lp);
}

bool media_textview_is_focused(void)
{
    return textview_is_focused(g_textview);
}

void media_textview_clear_focus(void)
{
    textview_clear_focus(g_textview);
}

void media_clear(void)
{
    ++g_content_gen;
    anim_close();                 /* the playback state owns the frame buffers */
    textview_destroy(g_textview); /* a pane belongs to the item that filled it */
    g_textview = NULL;
    image_free(&g_item);
    image_free(&g_vec_raster);
    if (g_vec_ctx) {
        if (g_loader) g_loader->close(g_vec_ctx);
        g_vec_ctx = NULL;
    }
    g_vec_w = g_vec_h = 0;
    error_clear(&g_error);
    error_clear(&g_path);
    cells_release();
    refine_clear();
    g_format = FMT_UNKNOWN;
    g_kind   = KIND_UNKNOWN;
    g_loader = NULL;
    g_frames = 0;
    g_loops  = 0;
    g_preview = false;
    g_rect_x0 = g_rect_y0 = g_rect_x1 = g_rect_y1 = 0;

    media_hide_open_button();
    note_window_title(NULL);
}

/* The frame on screen is new: everything keyed on those pixels is stale. The
   composite that follows uses the fresh pixels. */
void media_frame_changed(void)
{
    ++g_content_gen;
}

/* ------------------------------------------------------- request and harvest */

/* Queue a decode on the loader thread. Returns the request handle, or NULL. */
Request* media_load_request(const char* path)
{
    /* The entry decides the unit it belongs to: with a description file of the
       same name directly beside it in the view order, the media side fills the
       media pane. */
    split_set_item(path);
    const char* media = split_media_path();

    /* The description is queued first: it decodes before the media, so the pane
       holds its text while a large media is still reading. */
    loader_request_close(g_text_request);
    g_text_request = split_text_path() ? loader_request_companion(split_text_path()) : NULL;
    if (!g_text_request) loader_clear_companion();

    Request* r = loader_request(media ? media : path);
    if (!r) {
        /* Nothing was queued: the attempt and the reason are shown in place of
           the media, as any other failed load is. */
        media_clear();
        error_set(&g_error, "could not start loading \"%s\": %s",
                  path_basename(path), util_last_error());
    }

    /* The title names the file the decode is on from the moment it is queued,
       whether it is running, waiting or already failed. */
    note_window_title(media ? media : path);

    if (!r) return NULL;

    /* The previous request is closed; only the newest one is asked about. */
    loader_request_close(g_request);
    g_request = r;

    free(g_queued_media);
    g_queued_media = heap_strdup(media ? media : path);

    return r;
}

/* The document of the unit's .txt, or the reason it has none. */
static void apply_text_stage(MediaStage* s)
{
    if (s->error) {
        split_set_text_error(heap_format("%s: %s", path_basename(s->path), s->error));
        return;
    }
    if (s->text.data) split_set_text(s->text);
    s->text.data = NULL;
    s->text.len  = 0;
}

/* The stage's path, error text and pixel buffer become the media item's: the
   buffers move, they are not copied. */
static void media_apply_stage(MediaStage* s)
{
    /* A preview promoted to the full media keeps the view; a different file
       starts from the configured default zoom. */
    bool same_file = g_path && s->path && strcmp(g_path, s->path) == 0;
    /* A preview stage never opened playback, so "was playing" means "this file
       would have autoplayed". */
    bool was_playing = anim_active() ? anim_playing() : config()->autoplay;

    media_clear();

    g_path   = s->path;   s->path = NULL;
    g_error  = s->error;  s->error = NULL;
    g_item   = s->pixels; image_init(&s->pixels);

    g_format  = s->format;
    g_kind    = s->kind;
    g_loader  = s->loader;
    if (s->text.data) {
        TextView* tv = text_pane();
        if (!tv || !textview_set_text(tv, &s->text)) {
            g_error = heap_format("could not display \"%s\": %s",
                                  path_basename(g_path), util_last_error());
        }
        free(s->text.data);
        s->text.data = NULL;
        s->text.len  = 0;
    }

    g_frames  = s->info.frames;
    g_loops   = s->info.loops;
    g_preview = s->is_thumbnail;

    if (s->ctx && g_loader && g_loader->raster) {
        g_vec_ctx = s->ctx;  s->ctx = NULL;
        g_vec_w   = s->info.width;
        g_vec_h   = s->info.height;
    }

    if (!same_file) transform_reset();

    /* A promoted preview of the same file keeps the playing state. */
    if (!same_file) ui_bar_restart_play_state();

    anim_open(s, &g_item, same_file ? was_playing : config()->autoplay);
    note_window_title(g_path);
}

/* true when the screen's content changed: a stage became the item, or playback
   delivered a frame. Stages of abandoned requests are dropped. */
bool media_poll(void)
{
    bool changed = false;
    MediaStage stage;

    /* The view order fills in lazily: a pair becomes a unit only when both of
       its entries are in the order, so the unit is re-read on every pass. */
    if (split_refresh()) {
        const char* media = split_media_path();

        if (media && (!g_queued_media || strcmp(g_queued_media, media) != 0)) {
            media_load_request(split_item_path());
            changed = true;
        } else if (split_text_path()) {
            loader_request_close(g_text_request);
            g_text_request = loader_request_companion(split_text_path());
        }
    }

    while (loader_take_stage(&stage)) {
        if (loader_request_is_active(stage.request_id)) {
            if (g_text_request && stage.request_id == loader_request_id(g_text_request))
                apply_text_stage(&stage);
            else
                media_apply_stage(&stage);

            loader_clear_stage(&stage);
            changed = true;
            break;
        }
        loader_clear_stage(&stage);
    }

    if (anim_harvest(&g_item)) changed = true;
    return changed;
}

/* Waits for the newest request to reach a final state: loaded, failed or
   abandoned. Blocks on the loader's state event; timeout_ms bounds the wait. */
bool test_media_wait_loaded(int timeout_ms)
{
    if (!g_request) return true;
    return test_loader_wait_terminal(g_request, timeout_ms);
}

bool test_media_loading(void)
{
    if (test_loader_is_running()) return true;
    return g_request && test_loader_status(g_request) == REQUEST_PENDING;
}

bool test_media_displayed_is_preview(void) { return g_preview; }

/* The request this module last queued, or NULL. The handle belongs to media.c:
   a caller that wants to keep using it takes its own reference. */
Request* test_media_current_request(void) { return g_request; }

/* The request queued for the unit's description, or NULL when there is none. */
Request* test_media_text_request(void) { return g_text_request; }

/* ----------------------------------------------------------- navigation */

/* Step along the view-order. A navigation request supersedes the decode in
   flight: the loader thread abandons it at its next unit of work, and the item
   already on screen stays there until the new one is ready.

   A unit is stepped over as a whole: landing on the .txt beside the media means
   the step continues to the entry beyond it. */
static const char* step_unit(int delta)
{
    int start = test_vo_index();
    const char* path = vo_move(delta);

    if (path && split_item_in_unit(path)) {
        const char* beyond = vo_move(delta);
        if (beyond && !split_item_in_unit(beyond)) return beyond;

        /* Nothing beyond this unit: the cursor goes back where it started. */
        vo_set_index(start);
        return NULL;
    }
    return path;
}

Request* media_go_prev(void)
{
    const char* path = step_unit(-1);
    return path ? media_load_request(path) : NULL;
}

Request* media_go_next(void)
{
    const char* path = step_unit(+1);
    return path ? media_load_request(path) : NULL;
}

bool media_load(const char* path)
{
    /* A synchronous load owns the screen: nothing in the queue may publish a
       stage over it afterwards. */
    loader_cancel_pending();
    loader_wait_idle(2000);

    split_set_item(path);
    media_clear();

    if (!path || !path[0]) {
        error_set(&g_error, "no media file was given");
        return false;
    }

    /* A stage left over from an earlier request must not be applied. */
    MediaStage stale;
    if (loader_take_stage(&stale)) loader_clear_stage(&stale);

    MediaStage stage;
    loader_decode_now(path, &stage);
    media_apply_stage(&stage);
    loader_clear_stage(&stage);

    return media_has_pixels() || media_is_vector() || media_kind() == KIND_TEXT;
}


/* ---------------------------------------------------------------- composite */

/* The overlay belongs to the decode in flight, not to the item on screen. It is
   off when the pixels already shown are that request's own embedded preview:
   then there is nothing to hide while the rest of the file is read. */
static bool overlay_wanted(void)
{
    if (!loader_overlay_armed()) return false;

    int running = loader_running_request_id();
    if (running <= 0) return false;
    if (g_preview && g_request && loader_request_id(g_request) == running) return false;
    return true;
}

/* ---------------------------------------------------------------- refinement
    The composite paints the nearest source sample for every cell of a linear
    downsample and schedules the exact averages as a row-by-row pass. The pass
    works on the cells cached in g_cells and writes the blended result into
    render.c's composite buffer. */
static MediaRect g_refine_view;
static MediaBg   g_refine_bg;
static int       g_refine_x0, g_refine_y0, g_refine_x1, g_refine_y1;
static int       g_refine_next;          /* first row of the job not yet drawn */
static bool      g_refine_pending = false;

/* The refinement job belongs to the composite just drawn; refine_clear()
   drops it. */
static void refine_clear(void)
{
    g_refine_pending = false;
    g_refine_x0 = g_refine_y0 = g_refine_x1 = g_refine_y1 = 0;
    g_refine_next = 0;
}

bool media_refine_range(int* x0, int* y0, int* x1, int* y1)
{
    if (!g_refine_pending) return false;
    if (x0) *x0 = g_refine_x0;
    if (y0) *y0 = g_refine_next;
    if (x1) *x1 = g_refine_x1;
    if (y1) *y1 = g_refine_y1;
    return g_refine_next < g_refine_y1 && g_refine_x1 > g_refine_x0;
}

/* Draws row y of the job into `bits` (stride `stride`, the visible row is
   row_w wide). Returns the number of cells sampled: a cell the previous view
   already computed is copied, not recalculated. */
int media_refine_row(int y, unsigned char* bits, int stride, int row_w)
{
    if (!g_refine_pending || !bits || row_w <= 0) return 0;
    if (y < g_refine_next || y >= g_refine_y1) return 0;
    g_refine_next = y + 1;

    /* A resize may have made the buffer narrower than the queued row: the
       extra columns are skipped. */
    int x0 = g_refine_x0;
    int x1 = g_refine_x1 > row_w ? row_w : g_refine_x1;
    if (x1 <= x0) return 0;

    int dy  = y - g_refine_view.y0;
    int dx0 = x0 - g_refine_view.x0;
    int dx1 = x1 - g_refine_view.x0;

    if (!g_cells.cells) {                   /* no grid: averages straight to bits */
        scale_composite_row(&g_item, g_refine_view.dw, g_refine_view.dh,
                            KERNEL_LINEAR, bits, stride,
                            g_refine_view.x0, g_refine_view.y0,
                            y, x0, x1, &g_refine_bg);
        return dx1 - dx0;
    }

    int sampled = scale_grid_exact(&g_item, g_refine_view.dw, g_refine_view.dh,
                                  &g_cells, dy, dx0, dx1);
    if (sampled)
        scale_blend_cells(cell_at(dx0, dy), dx1 - dx0,
                          bits, stride, x0, y, &g_refine_bg);
    return sampled;
}

/* Everything but the media rect's position is unchanged between the composited
   scene and this view. An alpha-carrying item over a checkerboard is the
   exception: the tiles are anchored to the client origin, so a slid viewport
   would move them with the media. */
static bool scene_matches(const MediaRect* view, const Image* im, const MediaBg* bg,
                          const Config* c, bool refine, bool loading,
                          int client_w, int client_h, int media_bottom,
                          const PaneRect* pane)
{
    if (!g_scene_valid || refine || loading) return false;
    if (g_scene_px != im->bgra || g_scene_gen != g_content_gen) return false;
    if (g_scene_dw != view->dw || g_scene_dh != view->dh) return false;
    if (g_scene_w != client_w || g_scene_h != client_h || g_scene_bottom != media_bottom)
        return false;
    if (g_scene_mx != pane->x || g_scene_my != pane->y ||
        g_scene_mw != pane->w || g_scene_mh != pane->h) return false;
    if (g_scene_bg_mode != bg->mode || g_scene_tile != bg->tile) return false;
    if (memcmp(g_scene_bg, bg->rgb, 3) != 0 || memcmp(g_scene_bar, c->bar_bg, 3) != 0)
        return false;
    if (im->has_alpha && bg->mode != MEDIA_BG_SOLID) return false;
    return true;
}

/* A vector paints from a raster of the whole media area: the buffer is
   window-sized and allocated once, the zoom decides only what the rasterizer
   puts into it. Pixels outside the media rect stay the display background. */
static bool composite_vector(HDC dc, unsigned char* dst, int world_w, int world_h,
                             int* view_x, int* view_y, int client_w, int client_h,
                             int media_bottom, const Config* c, bool loading,
                             const PaneRect* pane)
{
    MediaRect view;
    transform_note_media(g_vec_w, g_vec_h, SVG_RASTERIZER_RANGE);
    transform_note_area(pane->w, pane->h);
    transform_rect(&view);

    int vx = (world_w - client_w) / 2;
    int vy = (world_h - client_h) / 2;
    *view_x = vx; *view_y = vy;
    unsigned char* vb = dst + (size_t)vy * (size_t)world_w * 4 + (size_t)vx * 4;

    /* view is pane-local; the composite works in client coordinates. */
    int ox = view.x0 + pane->x;
    int oy = view.y0 + pane->y;
    int x0 = ox > 0 ? ox : 0;
    int y0 = oy > 0 ? oy : 0;
    int rx1 = view.x1 + pane->x, ry1 = view.y1 + pane->y;
    int x1 = rx1 < client_w ? rx1 : client_w;
    int y1 = ry1 < media_bottom ? ry1 : media_bottom;

    paint_band(vb, world_w, client_w, media_bottom, client_h, c);
    paint_area_background(vb, world_w, client_w, media_bottom, x0, y0, x1, y1, c);

    /* The pane has no area: there is nothing to rasterize. */
    if (pane->w <= 0 || pane->h <= 0) {
        g_rect_x0 = g_rect_y0 = g_rect_x1 = g_rect_y1 = 0;
        media_hide_open_button();
        return true;
    }

    MediaBg bg;
    bg.mode  = c->media_bg_mode;
    bg.rgb[0] = c->media_bg[0];
    bg.rgb[1] = c->media_bg[1];
    bg.rgb[2] = c->media_bg[2];
    bg.tile  = dpi_scale(c->checker_tile, window_dpi());

    long long zn, zd;
    transform_zoom_rational(&zn, &zd);
    double zoom = zn > 0 && zd > 0 ? (double)zn / (double)zd : 1.0;

    RasterRequest req;
    req.zoom  = zoom;
    req.dst_w = pane->w;
    req.dst_h = pane->h;
    req.sub_x = -(double)view.x0 / zoom;
    req.sub_y = -(double)view.y0 / zoom;

    if (g_loader && g_loader->raster &&
        g_loader->raster(g_vec_ctx, &g_vec_raster, &req, NULL, NULL) == LOAD_OK) {
        if (x1 > x0 && y1 > y0)
            scale_composite(&g_vec_raster, pane->w, pane->h, KERNEL_NEAREST,
                            vb, world_w, pane->x, pane->y, x0, y0, x1, y1, &bg);
    } else {
        error_set(&g_error, "%s", util_last_error());
        g_rect_x0 = g_rect_y0 = g_rect_x1 = g_rect_y1 = 0;
        media_draw_error_view(dc, pane->w, pane->h, vx + pane->x, vy + pane->y);
        return true;
    }

    if (x1 > x0 && y1 > y0) {
        g_rect_x0 = x0; g_rect_y0 = y0;
        g_rect_x1 = x1; g_rect_y1 = y1;
    } else {
        g_rect_x0 = g_rect_y0 = g_rect_x1 = g_rect_y1 = 0;
    }

    if (loading) media_draw_loading_overlay(dc, pane->w, pane->h, vx + pane->x, vy + pane->y);
    media_hide_open_button();
    return true;
}

/* The description pane of the unit on screen. Scintilla draws its own pixels:
   the composite only fills the area the pane sits on. */
static void place_description_pane(const PaneRect* text)
{
    TextView* tv = text_pane();
    const TextDoc* doc = split_text_doc();
    if (!tv || !doc) { if (tv) textview_hide(tv); return; }

    if (!textview_has_document(tv) && !textview_set_text(tv, doc)) {
        split_set_text_error(heap_format("could not display \"%s\": %s",
                                         path_basename(split_text_path()),
                                         util_last_error()));
        textview_hide(tv);
        return;
    }

    textview_layout(tv, text->x, text->y, text->w, text->h);
}

bool media_composite(HDC dc, unsigned char* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h,
                     int media_bottom)
{
    /* The refinement belongs to the view being composited. A client with no
       media area (a window no taller than the control band) paints nothing and
       must not leave the previous view's rows queued: they index a buffer that
       no longer has those rows. */
    refine_clear();

    if (!dc || !dst || client_w <= 0 || client_h <= 0 ||
        world_w < client_w || world_h < client_h) return false;
    if (media_bottom < 0) media_bottom = 0;

    const Config* c = config();
    bool loading = overlay_wanted();
    int area_h = media_bottom;

    PaneRect pane, text;
    bool split = split_rects(client_w, media_bottom, &pane, &text);
    if (split) place_description_pane(&text);

    if (g_vec_ctx) {
        media_scene_reset();
        return composite_vector(dc, dst, world_w, world_h, view_x, view_y,
                                client_w, client_h, media_bottom, c, loading, &pane);
    }

    /* A text media is the pane: the composite fills the area it sits on and
       the pane's own pixels come from Scintilla. */
    if (media_kind() == KIND_TEXT && textview_has_document(g_textview)) {
        int vx = (world_w - client_w) / 2;
        int vy = (world_h - client_h) / 2;
        *view_x = vx; *view_y = vy;
        unsigned char* vb = dst + (size_t)vy * (size_t)world_w * 4 + (size_t)vx * 4;

        paint_band(vb, world_w, client_w, media_bottom, client_h, c);
        paint_area_background(vb, world_w, client_w, area_h, 0, 0, 0, 0, c);
        textview_layout(g_textview, 0, 0, client_w, area_h);

        if (loading) media_draw_loading_overlay(dc, client_w, area_h, vx, vy);

        g_rect_x0 = g_rect_y0 = g_rect_x1 = g_rect_y1 = 0;
        media_hide_open_button();
        return true;
    }

    if (!media_has_pixels()) {
        int vx = (world_w - client_w) / 2;
        int vy = (world_h - client_h) / 2;
        *view_x = vx; *view_y = vy;
        unsigned char* vb = dst + (size_t)vy * (size_t)world_w * 4 + (size_t)vx * 4;

        paint_band(vb, world_w, client_w, media_bottom, client_h, c);
        paint_area_background(vb, world_w, client_w, area_h, 0, 0, 0, 0, c);

        if (loading) {
            /* No pixels yet: the overlay covers the media pane. */
            media_draw_loading_overlay(dc, pane.w, pane.h, vx + pane.x, vy + pane.y);
            g_rect_x0 = g_rect_y0 = g_rect_x1 = g_rect_y1 = 0;
            media_hide_open_button();
            return true;
        }

        if (media_error_text()[0]) {
            media_draw_error_view(dc, pane.w, pane.h, vx + pane.x, vy + pane.y);
            g_rect_x0 = g_rect_y0 = g_rect_x1 = g_rect_y1 = 0;
            return true;
        }

        media_hide_open_button();
        return false;
    }

    const Image* im = &g_item;
    MediaRect view;

    transform_note_media(im->w, im->h, DISPLAY_LIMIT);
    transform_note_area(pane.w, pane.h);
    transform_rect(&view);

    /* view is pane-local: from here on it is in client coordinates. */
    int dw = view.dw, dh = view.dh;
    view.x0 += pane.x; view.y0 += pane.y;
    view.x1  = view.x0 + dw;
    view.y1  = view.y0 + dh;

    int x0 = view.x0 > 0 ? view.x0 : 0;
    int y0 = view.y0 > 0 ? view.y0 : 0;
    int x1 = view.x1 < client_w ? view.x1 : client_w;
    int y1 = view.y1 < media_bottom ? view.y1 : media_bottom;

    MediaBg bg;
    bg.mode = c->media_bg_mode;
    bg.rgb[0] = c->media_bg[0];
    bg.rgb[1] = c->media_bg[1];
    bg.rgb[2] = c->media_bg[2];
    bg.tile = dpi_scale(c->checker_tile, window_dpi());

    ScaleSource source = SCALE_IMAGE;
    if (media_kind() == KIND_VIDEO)      source = SCALE_VIDEO;
    else if (media_is_animated())        source = SCALE_ANIMATION;

    ScaleKernel kernel = scale_method_for(c, source, im->w, im->h, view.dw, view.dh);

    /* Averaging source pixels is the only step slow enough to be worth painting
       the nearest sample now and the exact average afterwards. The cell grid is
       never bigger than the media it came from. */
    bool refine = kernel == KERNEL_LINEAR && (view.dw < im->w || view.dh < im->h) &&
                  (long long)view.dw * (long long)view.dh <=
                  (long long)im->w * (long long)im->h;

    /* The viewport slides inside the world buffer while the media rect keeps its
       world position, so a pure shift of the view needs no recompositing over the
       part of the scene already drawn. */
    int vx = *view_x, vy = *view_y;
    int shx = 0, shy = 0;
    bool slid = false;
    if (scene_matches(&view, im, &bg, c, refine, loading, client_w, client_h,
                      media_bottom, &pane)) {
        long long nx = g_scene_anchor_x - (long long)view.x0;
        long long ny = g_scene_anchor_y - (long long)view.y0;
        if (nx >= 0 && nx + client_w <= world_w &&
            ny >= 0 && ny + client_h <= world_h) {
            shx = vx - (int)nx;
            shy = vy - (int)ny;
            vx  = (int)nx;
            vy  = (int)ny;
            slid = true;
        }
    }
    if (!slid) {
        vx = (world_w - client_w) / 2;
        vy = (world_h - client_h) / 2;
    }
    *view_x = vx;
    *view_y = vy;

    g_scene_valid   = true;
    g_scene_px      = im->bgra;
    g_scene_gen     = g_content_gen;
    g_scene_dw      = view.dw;
    g_scene_dh      = view.dh;
    g_scene_w       = client_w;
    g_scene_h       = client_h;
    g_scene_bottom  = media_bottom;
    g_scene_mx      = pane.x;
    g_scene_my      = pane.y;
    g_scene_mw      = pane.w;
    g_scene_mh      = pane.h;
    g_scene_bg_mode = bg.mode;
    g_scene_tile    = bg.tile;
    memcpy(g_scene_bg, bg.rgb, 3);
    memcpy(g_scene_bar, c->bar_bg, 3);
    g_scene_anchor_x = (long long)view.x0 + vx;
    g_scene_anchor_y = (long long)view.y0 + vy;

    unsigned char* vb = dst + (size_t)vy * (size_t)world_w * 4 + (size_t)vx * 4;

    if (slid) {
        /* paint_exposed walks every viewport row: the shifted control band is
           part of the region it repaints. */
        paint_exposed(vb, world_w, client_w, client_h, media_bottom, shx, shy,
                      c, im, &view, kernel, &bg, x0, y0, x1, y1);
    } else {
        paint_band(vb, world_w, client_w, media_bottom, client_h, c);
        paint_area_background(vb, world_w, client_w, area_h, x0, y0, x1, y1, c);

        if (x1 > x0 && y1 > y0) {
            long long zn, zd;
            transform_zoom_rational(&zn, &zd);

            int dx0 = x0 - view.x0, dy0 = y0 - view.y0;
            int dx1 = x1 - view.x0, dy1 = y1 - view.y0;

            bool have_grid = refine && cells_for(im, zn, zd, dx0, dy0, dx1, dy1);
            if (have_grid) {
                for (int y = y0; y < y1; ++y) {
                    int dy = y - view.y0;
                    scale_grid_nearest(im, view.dw, view.dh, &g_cells, dy, dx0, dx1);
                    scale_blend_cells(cell_at(dx0, dy), dx1 - dx0,
                                      vb, world_w, x0, y, &bg);
                }
            } else {
                scale_composite(im, view.dw, view.dh, refine ? KERNEL_NEAREST : kernel,
                                vb, world_w, view.x0, view.y0, x0, y0, x1, y1, &bg);
            }

            if (refine) {
                g_refine_view    = view;
                g_refine_bg      = bg;
                g_refine_x0      = x0; g_refine_y0 = y0;
                g_refine_x1      = x1; g_refine_y1 = y1;
                g_refine_next    = y0;
                g_refine_pending = true;
            }
        }
    }

    if (x1 > x0 && y1 > y0) {
        g_rect_x0 = x0; g_rect_y0 = y0;
        g_rect_x1 = x1; g_rect_y1 = y1;
    } else {
        g_rect_x0 = g_rect_y0 = g_rect_x1 = g_rect_y1 = 0;
    }

    if (loading) media_draw_loading_overlay(dc, pane.w, pane.h, vx + pane.x, vy + pane.y);

    media_hide_open_button();
    return true;
}

void media_shutdown(void)
{
    loader_request_close(g_request);
    g_request = NULL;
    loader_request_close(g_text_request);
    g_text_request = NULL;
    free(g_queued_media);
    g_queued_media = NULL;

    media_clear();
    media_overlays_shutdown();
    split_shutdown();
}
