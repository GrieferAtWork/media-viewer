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
#include "transform.h"
#include "scale.h"
#include "media_paint.h"
#include "media_overlay.h"
#include "media_refine.h"
#include "anim.h"
#include "textview.h"

/* --------------------------------------------------------------------------
   One media item at a time: its decoded pixels or the reason it has none.

   The pixels are produced by the item's own loader thread. The UI thread asks
   for a file (media_load_request) and never waits for it; on its next composite
   pass it takes whatever stage the loader published (media_poll). A stage is an
   embedded preview, the finished media, or the reason it failed.

   media_load() decodes on the calling thread through the same lifecycle - probe,
   open (header only), load, first frame, close - and is used where a result is
   needed synchronously.

   | what is on screen          | how it got there                          |
   |----------------------------|-------------------------------------------|
   | the item's pixels          | media_poll applied a stage                |
   | an embedded preview        | a preview stage arrived before the media  |
   | "Loading..."               | a decode passed 10 ms and nothing else to |
   |                            | show was already on screen                |
   | an error text and a button | a stage carried no pixels                 |
   -------------------------------------------------------------------------- */

struct Media {
    HWND                _window;          /* [1..1] the window the item is shown in */
    LoaderThread        _loader;          /* the thread that decodes this item      */

    Image               _pixels;          /* the pixels currently displayed         */
    char*               _error;           /* [0..1] why the item has no pixels      */
    char*               _path;            /* [0..1] the file the pixels came from   */
    MediaFormat         _format;
    MediaKind           _kind;

    const Loader*       _handler;         /* [0..1] the handler that served the item */
    int                 _frames;          /* frames the file has: 1 for a still      */
    int                 _loops;           /* 0 = forever, 1 = once, N = N passes     */
    LoaderThreadRequest* _request;        /* [0..1] the newest load queued           */
    bool                _preview;         /* on-screen pixels came from a preview    */

    int                 _rect_x0, _rect_y0;
    int                 _rect_x1, _rect_y1;

    long long           _content_gen;     /* bumped whenever _pixels' pixels change */

    TextView*           _textview;        /* [0..1] the pane of a text item          */
    Transform           _view;            /* the zoom/pan of the pane                */
    MediaOverlay        _overlay;         /* loading text, error view, its button    */

    Anim*               _anim;            /* [0..1] [lock(_anim_lock)] the playback  */
    SRWLOCK             _anim_lock;       /* the decode thread reads the pointer     */

    /* A raster-per-paint item (SVG): the handler keeps the parsed geometry and each
       paint rasterizes the region it shows. `_vec_raster` is the scratch it paints
       from - one buffer, the size of the pane. */
    LoaderCtx*          _vec_ctx;         /* [0..1]                                  */
    int                 _vec_w, _vec_h;
    Image               _vec_raster;

    /* The composited scene, so a slide of the view can reuse it: the composite
       buffer is a world DIB and the client area a viewport into it. A view that
       only moves the media rect by whole device pixels is a rigid shift of what
       is already composited; only the newly exposed strips are painted. The scene
       is reusable while the pixels, the displayed size, the kernel, the window,
       the media background and the bar colour all stay the same. */
    bool                _scene_valid;
    const unsigned char* _scene_px;
    long long           _scene_gen;
    int                 _scene_dw, _scene_dh;
    int                 _scene_w, _scene_h, _scene_bottom;
    int                 _scene_mx, _scene_my, _scene_mw, _scene_mh;
    int                 _scene_bg_mode, _scene_tile;
    unsigned char       _scene_bg[3], _scene_bar[3];
    long long           _scene_anchor_x, _scene_anchor_y;
};

/* The title bar names the item the viewer is on: the one on screen, or the one
   whose decode has just started. With neither it carries the message the empty
   media area shows. */
static void note_window_title(const char* path)
{
    window_set_title(path && path[0] ? path_basename(path) : NO_MEDIA_MESSAGE);
}

/* The pane object for a text item, made the first time a document needs one.
   NULL when the pane could not be created. */
static TextView* text_pane(Media* m)
{
    if (!m->_textview) m->_textview = textview_create(m->_window);
    return m->_textview;
}

Media* media_create(HWND window)
{
    if (!window) return NULL;

    Media* m = (Media*)heap_alloc(sizeof(Media));
    if (!m) return NULL;

    memset(m, 0, sizeof(*m));
    m->_window = window;
    image_init(&m->_pixels);
    image_init(&m->_vec_raster);
    transform_init(&m->_view);
    media_overlay_init(&m->_overlay);

    if (!loader_thread_init(&m->_loader, m, window)) {
        media_destroy(m);
        return NULL;
    }
    return m;
}

void media_destroy(Media* media)
{
    if (!media) return;

    loader_thread_fini(&media->_loader);   /* the decode stops before the item goes */

    loader_request_close(&media->_loader, media->_request);
    media->_request = NULL;

    media_clear(media);
    media_overlay_fini(&media->_overlay);  /* the button goes with the item   */

    free(media);
}

/* ---------------------------------------------------------------- observables
   Every one of these takes the "nothing is there" answer for a NULL item, so a
   window whose pipelines are not up yet asks the same question safely. */

const char*  media_current_path(Media* m) { return m ? m->_path : NULL; }
const Image* test_media_image(Media* m)   { return m ? &m->_pixels : NULL; }
const char*  media_error_text(Media* m)   { return m ? error_get(m->_error) : ""; }
bool         media_has_pixels(Media* m)   { return m && image_is_valid(&m->_pixels); }
MediaFormat  test_media_format(Media* m)  { return m ? m->_format : FMT_UNKNOWN; }
MediaKind    media_kind(Media* m)         { return m ? m->_kind : KIND_UNKNOWN; }

/* A file whose decode failed shows its error text, not media: there is nothing
   to pan or zoom in that state. */
bool media_can_display(Media* m) { return m && m->_path && error_get(m->_error)[0] == 0; }

/* Something is on screen: pixels, or the error text that replaced them. */
bool media_item_present(Media* m)
{
    return m && (m->_path != NULL || error_get(m->_error)[0] != 0);
}

/* A handler walks frames only if it can; the frame count of a file the loader
   cannot seek is discovered while it is read, so it starts at 0. */
bool media_is_animated(Media* m) { return m && media_anim(m) != NULL; }
bool media_is_vector(Media* m)   { return m && m->_vec_ctx != NULL; }
int  test_media_frame_count(Media* m) { return m ? m->_frames : 0; }
int  test_media_loops(Media* m)       { return m ? m->_loops : 0; }

void test_media_image_size(Media* m, int* w, int* h)
{
    int vw = 0, vh = 0;
    if (m) {
        vw = media_is_vector(m) ? m->_vec_w : m->_pixels.w;
        vh = media_is_vector(m) ? m->_vec_h : m->_pixels.h;
    }
    if (w) *w = vw;
    if (h) *h = vh;
}

void test_media_display_rect(Media* m, int* x0, int* y0, int* x1, int* y1)
{
    if (x0) *x0 = m ? m->_rect_x0 : 0;
    if (y0) *y0 = m ? m->_rect_y0 : 0;
    if (x1) *x1 = m ? m->_rect_x1 : 0;
    if (y1) *y1 = m ? m->_rect_y1 : 0;
}

Transform*      media_view(Media* m)      { return m ? &m->_view : NULL; }
MediaOverlay*   media_overlay(Media* m)   { return m ? &m->_overlay : NULL; }
LoaderThread*   media_loader(Media* m)    { return m ? &m->_loader : NULL; }
TextView*       media_textview(Media* m)  { return m ? m->_textview : NULL; }

/* The playback object of the item: only the UI thread writes `_anim`, so
   `media_anim` - the UI thread's handle - reads it plainly. The decode thread
   takes a reference through `media_anim_ref`, which is why every write of the
   pointer goes under `_anim_lock`. */
Anim* media_anim(Media* m)   // [lock]
{
    if (!m) return NULL;
    AcquireSRWLockShared(&m->_anim_lock);
    Anim* anim = m->_anim;
    ReleaseSRWLockShared(&m->_anim_lock);
    return anim;
}

Anim* media_anim_ref(Media* m)   // [lock]
{
    if (!m) return NULL;
    AcquireSRWLockExclusive(&m->_anim_lock);
    Anim* anim = anim_retain(m->_anim);
    ReleaseSRWLockExclusive(&m->_anim_lock);
    return anim;
}

void media_scene_reset(Media* m) { if (m) m->_scene_valid = false; }

void media_clear(Media* m)   // [lock]
{
    if (!m) return;
    ++m->_content_gen;

    AcquireSRWLockExclusive(&m->_anim_lock);
    Anim* retired = m->_anim;
    m->_anim = NULL;
    ReleaseSRWLockExclusive(&m->_anim_lock);

    if (retired) {
        /* Playback owns the frame buffers of the item: the object frees them
           once the decode thread has let go of it too. */
        anim_retire(retired);
        anim_release(retired);
    }

    textview_destroy(m->_textview); /* a pane belongs to the item that filled it */
    m->_textview = NULL;

    image_free(&m->_pixels);
    image_free(&m->_vec_raster);
    if (m->_vec_ctx) {
        if (m->_handler) m->_handler->close(m->_vec_ctx);
        m->_vec_ctx = NULL;
    }
    m->_vec_w = m->_vec_h = 0;
    error_clear(&m->_error);
    error_clear(&m->_path);
    media_refine_release();
    m->_format = FMT_UNKNOWN;
    m->_kind   = KIND_UNKNOWN;
    m->_handler = NULL;
    m->_frames  = 0;
    m->_loops   = 0;
    m->_preview = false;
    m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;

    media_overlay_hide_open_button(&m->_overlay);
    note_window_title(NULL);
}

/* The frame on screen is new: everything keyed on those pixels is stale. The
   composite that follows uses the fresh pixels. */
void media_frame_changed(Media* m)
{
    if (!m) return;
    ++m->_content_gen;
}

/* ------------------------------------------------------- request and harvest */

LoaderThreadRequest* media_load_request(Media* m, const char* path)
{
    if (!m || !path || !path[0]) return NULL;

    LoaderThreadRequest* r = loader_request(&m->_loader, path);
    if (!r) {
        /* Nothing was queued: the attempt and the reason are shown in place of
           the media, as any other failed load is. */
        media_clear(m);
        error_set(&m->_error, "could not start loading \"%s\": %s",
                  path_basename(path), util_last_error());
        return NULL;
    }

    /* The previous request is closed; only the newest one is asked about. */
    loader_request_close(&m->_loader, m->_request);
    m->_request = r;

    note_window_title(path);
    return r;
}

/* The stage's path, error text and pixel buffer become the item's: the buffers
   move, they are not copied. */
static void media_apply_stage(Media* m, MediaStage* s)   // [lock]
{
    /* A preview promoted to the full media keeps the view; a different file
       starts from the configured default zoom. */
    bool same_file = m->_path && s->path && strcmp(m->_path, s->path) == 0;
    /* A preview stage never opened playback, so "was playing" means "this file
       would have autoplayed". */
    Anim* previous = media_anim(m);
    bool was_playing = anim_active(previous) ? anim_playing(previous) : config()->autoplay;

    media_clear(m);

    m->_path    = s->path;  s->path = NULL;
    m->_error   = s->error; s->error = NULL;
    m->_pixels  = s->pixels; image_init(&s->pixels);

    m->_format   = s->format;
    m->_kind     = s->kind;
    m->_handler  = s->loader;
    if (s->text.data) {
        TextView* tv = text_pane(m);
        if (!tv || !textview_set_text(tv, &s->text)) {
            m->_error = heap_format("could not display \"%s\": %s",
                                    path_basename(m->_path), util_last_error());
        }
        free(s->text.data);
        s->text.data = NULL;
        s->text.len  = 0;
    }

    m->_frames  = s->info.frames;
    m->_loops   = s->info.loops;
    m->_preview = s->is_thumbnail;

    if (s->ctx && m->_handler && m->_handler->raster) {
        m->_vec_ctx = s->ctx;  s->ctx = NULL;
        m->_vec_w   = s->info.width;
        m->_vec_h   = s->info.height;
    }

    if (!same_file) transform_reset(&m->_view);

    /* A promoted preview of the same file keeps the playing state. */
    if (!same_file) ui_bar_restart_play_state();

    /* The object is published before the pump it wakes can reach it. */
    AcquireSRWLockExclusive(&m->_anim_lock);
    m->_anim = anim_create(m, s, &m->_pixels, same_file ? was_playing : config()->autoplay);
    ReleaseSRWLockExclusive(&m->_anim_lock);

    note_window_title(m->_path);
}

bool media_poll(Media* m)
{
    if (!m) return false;
    bool changed = false;
    MediaStage stage;

    while (loader_take_stage(&m->_loader, &stage)) {
        if (loader_request_is_active(&m->_loader, stage.request_id)) {
            media_apply_stage(m, &stage);
            loader_clear_stage(&stage);
            changed = true;
            break;
        }
        loader_clear_stage(&stage);
    }

    if (anim_harvest(media_anim(m))) changed = true;
    return changed;
}

/* Waits for the newest request to reach a final state: loaded, failed or
   abandoned. Blocks on the loader's state event; timeout_ms bounds the wait. */
bool test_media_wait_loaded(Media* m, int timeout_ms)
{
    if (!m || !m->_request) return true;
    return test_loader_wait_terminal(&m->_loader, m->_request, timeout_ms);
}

bool test_media_loading(Media* m)
{
    if (!m) return false;
    if (test_loader_is_running(&m->_loader)) return true;
    return m->_request && test_loader_status(&m->_loader, m->_request) == REQUEST_PENDING;
}

bool test_media_displayed_is_preview(Media* m) { return m && m->_preview; }

LoaderThreadRequest* test_media_current_request(Media* m) { return m ? m->_request : NULL; }

bool media_load(Media* m, const char* path)
{
    if (!m) return false;
    /* A synchronous load owns the screen: nothing in the queue may publish a
       stage over it afterwards. */
    loader_cancel_pending(&m->_loader);
    loader_wait_idle(&m->_loader, 2000);

    media_clear(m);

    if (!path || !path[0]) {
        error_set(&m->_error, "no media file was given");
        return false;
    }

    /* A stage left over from an earlier request must not be applied. */
    MediaStage stale;
    if (loader_take_stage(&m->_loader, &stale)) loader_clear_stage(&stale);

    MediaStage stage;
    loader_decode_now(path, &stage);
    media_apply_stage(m, &stage);
    loader_clear_stage(&stage);

    note_window_title(path);

    return media_has_pixels(m) || media_is_vector(m) || media_kind(m) == KIND_TEXT;
}

/* ---------------------------------------------------------------- composite */

/* The overlay belongs to the decode in flight, not to the item on screen. It is
   off when the pixels already shown are that request's own embedded preview:
   then there is nothing to hide while the rest of the file is read. */
static bool overlay_wanted(Media* m)
{
    if (!loader_overlay_armed(&m->_loader)) return false;

    int running = loader_running_request_id(&m->_loader);
    if (running <= 0) return false;
    if (m->_preview && m->_request && loader_request_id(m->_request) == running) return false;
    return true;
}

/* Everything but the media rect's position is unchanged between the composited
   scene and this view. An alpha-carrying item over a checkerboard is the
   exception: the tiles are anchored to the client origin, so a slid viewport
   would move them with the media. */
static bool scene_matches(const Media* m, const MediaRect* view, const Image* im,
                          const MediaBg* bg, const Config* c, bool refine, bool loading,
                          int client_w, int client_h, int media_bottom,
                          const PaneRect* pane)
{
    if (!m->_scene_valid || refine || loading) return false;
    if (m->_scene_px != im->bgra || m->_scene_gen != m->_content_gen) return false;
    if (m->_scene_dw != view->dw || m->_scene_dh != view->dh) return false;
    if (m->_scene_w != client_w || m->_scene_h != client_h || m->_scene_bottom != media_bottom)
        return false;
    if (m->_scene_mx != pane->x || m->_scene_my != pane->y ||
        m->_scene_mw != pane->w || m->_scene_mh != pane->h) return false;
    if (m->_scene_bg_mode != bg->mode || m->_scene_tile != bg->tile) return false;
    if (memcmp(m->_scene_bg, bg->rgb, 3) != 0 || memcmp(m->_scene_bar, c->bar_bg, 3) != 0)
        return false;
    if (im->has_alpha && bg->mode != MEDIA_BG_SOLID) return false;
    return true;
}

/* The media background of the pane: solid, or the checkerboard of the config. */
static void pane_background(const Config* c, MediaBg* bg)
{
    bg->mode   = c->media_bg_mode;
    bg->rgb[0] = c->media_bg[0];
    bg->rgb[1] = c->media_bg[1];
    bg->rgb[2] = c->media_bg[2];
    bg->tile   = dpi_scale(c->checker_tile, window_dpi());
}

/* A vector paints from a raster of the whole media area: the buffer is
   window-sized and allocated once, the zoom decides only what the rasterizer
   puts into it. Pixels outside the media rect stay the display background. */
static bool composite_vector(Media* m, HDC dc, unsigned char* dst, int world_w, int world_h,
                             int* view_x, int* view_y, int client_w, int client_h,
                             int media_bottom, const Config* c, bool loading,
                             const PaneRect* pane)
{
    MediaRect view;
    transform_note_media(&m->_view, m->_vec_w, m->_vec_h, SVG_RASTERIZER_RANGE);
    transform_note_area(&m->_view, pane->w, pane->h);
    transform_rect(&m->_view, &view);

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
        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
        media_overlay_hide_open_button(&m->_overlay);
        return true;
    }

    MediaBg bg;
    pane_background(c, &bg);

    long long zn, zd;
    transform_zoom_rational(&m->_view, &zn, &zd);
    double zoom = zn > 0 && zd > 0 ? (double)zn / (double)zd : 1.0;

    RasterRequest req;
    req.zoom  = zoom;
    req.dst_w = pane->w;
    req.dst_h = pane->h;
    req.sub_x = -(double)view.x0 / zoom;
    req.sub_y = -(double)view.y0 / zoom;

    if (m->_handler && m->_handler->raster &&
        m->_handler->raster(m->_vec_ctx, &m->_vec_raster, &req, NULL, NULL) == LOAD_OK) {
        if (x1 > x0 && y1 > y0)
            scale_composite(&m->_vec_raster, pane->w, pane->h, KERNEL_NEAREST,
                            vb, world_w, pane->x, pane->y, x0, y0, x1, y1, &bg);
    } else {
        error_set(&m->_error, "%s", util_last_error());
        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
        media_overlay_draw_error(&m->_overlay, dc, pane->w, pane->h,
                                 vx + pane->x, vy + pane->y,
                                 media_error_text(m), m->_window);
        return true;
    }

    if (x1 > x0 && y1 > y0) {
        m->_rect_x0 = x0; m->_rect_y0 = y0;
        m->_rect_x1 = x1; m->_rect_y1 = y1;
    } else {
        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
    }

    if (loading) media_overlay_draw_loading(dc, pane->w, pane->h, vx + pane->x, vy + pane->y);
    media_overlay_hide_open_button(&m->_overlay);
    return true;
}

/* The Scintilla pane of a text item: hidden when it holds no document. */
void media_place_pane(Media* m, const PaneRect* pane)
{
    if (!m) return;
    TextView* tv = m->_textview;
    if (!tv) return;
    if (!textview_has_document(tv)) { textview_hide(tv); return; }
    textview_layout(tv, pane->x, pane->y, pane->w, pane->h);
}

bool media_composite(Media* m, HDC dc, unsigned char* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h,
                     int media_bottom, const PaneRect* pane)
{
    if (!m) return false;

    /* The refinement belongs to the view being composited. A client with no
       media area (a window no taller than the control band) paints nothing and
       must not leave the previous view's rows queued: they index a buffer that
       no longer has those rows. */
    media_refine_clear();

    if (!dc || !dst || client_w <= 0 || client_h <= 0 ||
        world_w < client_w || world_h < client_h) return false;
    if (media_bottom < 0) media_bottom = 0;
    if (!pane) return false;
    const Config* c = config();
    bool loading = overlay_wanted(m);
    int area_h = media_bottom;

    if (m->_vec_ctx) {
        media_scene_reset(m);
        return composite_vector(m, dc, dst, world_w, world_h, view_x, view_y,
                                client_w, client_h, media_bottom, c, loading, pane);
    }

    /* A text media is the pane: the composite fills the area it sits on and the
       pane's own pixels come from Scintilla. */
    if (media_kind(m) == KIND_TEXT && textview_has_document(m->_textview)) {
        int vx = (world_w - client_w) / 2;
        int vy = (world_h - client_h) / 2;
        *view_x = vx; *view_y = vy;
        unsigned char* vb = dst + (size_t)vy * (size_t)world_w * 4 + (size_t)vx * 4;

        paint_band(vb, world_w, client_w, media_bottom, client_h, c);
        paint_area_background(vb, world_w, client_w, area_h, 0, 0, 0, 0, c);
        media_place_pane(m, pane);

        if (loading) media_overlay_draw_loading(dc, client_w, area_h, vx, vy);

        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
        media_overlay_hide_open_button(&m->_overlay);
        return true;
    }

    if (!media_has_pixels(m)) {
        int vx = (world_w - client_w) / 2;
        int vy = (world_h - client_h) / 2;
        *view_x = vx; *view_y = vy;
        unsigned char* vb = dst + (size_t)vy * (size_t)world_w * 4 + (size_t)vx * 4;

        paint_band(vb, world_w, client_w, media_bottom, client_h, c);
        paint_area_background(vb, world_w, client_w, area_h, 0, 0, 0, 0, c);

        if (loading) {
            /* No pixels yet: the overlay covers the pane. */
            media_overlay_draw_loading(dc, pane->w, pane->h, vx + pane->x, vy + pane->y);
            m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
            media_overlay_hide_open_button(&m->_overlay);
            return true;
        }

        if (media_error_text(m)[0]) {
            media_overlay_draw_error(&m->_overlay, dc, pane->w, pane->h,
                                     vx + pane->x, vy + pane->y,
                                     media_error_text(m), m->_window);
            m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
            return true;
        }

        media_overlay_hide_open_button(&m->_overlay);
        return false;
    }
    const Image* im = &m->_pixels;
    MediaRect view;

    transform_note_media(&m->_view, im->w, im->h, DISPLAY_LIMIT);
    transform_note_area(&m->_view, pane->w, pane->h);
    transform_rect(&m->_view, &view);

    /* view is pane-local: from here on it is in client coordinates. */
    int dw = view.dw, dh = view.dh;
    view.x0 += pane->x; view.y0 += pane->y;
    view.x1  = view.x0 + dw;
    view.y1  = view.y0 + dh;

    int x0 = view.x0 > 0 ? view.x0 : 0;
    int y0 = view.y0 > 0 ? view.y0 : 0;
    int x1 = view.x1 < client_w ? view.x1 : client_w;
    int y1 = view.y1 < media_bottom ? view.y1 : media_bottom;

    MediaBg bg;
    pane_background(c, &bg);

    ScaleSource source = SCALE_IMAGE;
    if (media_kind(m) == KIND_VIDEO)      source = SCALE_VIDEO;
    else if (media_is_animated(m))        source = SCALE_ANIMATION;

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
    if (scene_matches(m, &view, im, &bg, c, refine, loading, client_w, client_h,
                      media_bottom, pane)) {
        long long nx = m->_scene_anchor_x - (long long)view.x0;
        long long ny = m->_scene_anchor_y - (long long)view.y0;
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

    m->_scene_valid     = true;
    m->_scene_px        = im->bgra;
    m->_scene_gen       = m->_content_gen;
    m->_scene_dw        = view.dw;
    m->_scene_dh        = view.dh;
    m->_scene_w         = client_w;
    m->_scene_h         = client_h;
    m->_scene_bottom    = media_bottom;
    m->_scene_mx        = pane->x;
    m->_scene_my        = pane->y;
    m->_scene_mw        = pane->w;
    m->_scene_mh        = pane->h;
    m->_scene_bg_mode   = bg.mode;
    m->_scene_tile      = bg.tile;
    memcpy(m->_scene_bg, bg.rgb, 3);
    memcpy(m->_scene_bar, c->bar_bg, 3);
    m->_scene_anchor_x = (long long)view.x0 + vx;
    m->_scene_anchor_y = (long long)view.y0 + vy;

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
            transform_zoom_rational(&m->_view, &zn, &zd);

            int dx0 = x0 - view.x0, dy0 = y0 - view.y0;
            int dx1 = x1 - view.x0, dy1 = y1 - view.y0;
            bool have_grid = refine &&
                media_refine_cells(im, zn, zd, dx0, dy0, dx1, dy1, m->_content_gen);
            if (have_grid) {
                CellGrid* grid = media_refine_grid();
                for (int y = y0; y < y1; ++y) {
                    int dy = y - view.y0;
                    scale_grid_nearest(im, view.dw, view.dh, grid, dy, dx0, dx1);
                    scale_blend_cells(media_refine_cell(dx0, dy), dx1 - dx0,
                                     vb, world_w, x0, y, &bg);
                }
            } else {
                scale_composite(im, view.dw, view.dh, refine ? KERNEL_NEAREST : kernel,
                                vb, world_w, view.x0, view.y0, x0, y0, x1, y1, &bg);
            }
            if (refine) media_refine_start(im, &view, &bg, x0, y0, x1, y1);
        }
    }

    if (x1 > x0 && y1 > y0) {
        m->_rect_x0 = x0; m->_rect_y0 = y0;
        m->_rect_x1 = x1; m->_rect_y1 = y1;
    } else {
        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
    }

    if (loading) media_overlay_draw_loading(dc, pane->w, pane->h, vx + pane->x, vy + pane->y);

    media_overlay_hide_open_button(&m->_overlay);
    return true;
}
