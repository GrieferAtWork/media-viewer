#include "definc.h"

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
#include "watch.h"

/* --------------------------------------------------------------------------
   One media item: its decoded pixels, its vector geometry, or the reason it has
   neither. The pixels come from the item's own loader thread; the UI thread never
   waits, it applies whatever stage that thread published during media_poll. A
   stage is an embedded preview, the finished media, or the failure reason.
   Behaviour: doc/media.md.
   -------------------------------------------------------------------------- */

struct Media {
    Window*             _owner_window;    /* [1..1] [const] the window the item is shown in */
    LoaderThread        _loader;          /* [owned] [valid_if(_has_loader)] the thread that decodes this item */
    bool                _has_loader;      /* _loader is prepared: a video item has no loader thread at all */

    Image               _pixels;          /* the pixels currently displayed: this item's own
                                           buffer, or _video's frame while _video is set      */
    char*               _error;           /* [0..1] [owned] why the item has no pixels      */
    char*               _path;            /* [0..1] [owned] the file the pixels came from   */
    WatchHandle*        _watch;           /* [0..1] [owned] this item's file registered in the window's
                                           change-watch manager; NULL when monitoring is off */
    MediaFormat         _format;          /* FMT_UNKNOWN while nothing is decoded           */
    MediaKind           _kind;            /* KIND_UNKNOWN likewise                          */

    const Loader*       _handler;         /* [0..1] the handler that served the item: a
                                           static table entry, not owned here               */
    int                 _frames;          /* frames the file has: 1 for a still,
                                           0 while the count is unknown                    */
    int                 _loops;           /* 0 = forever, 1 = once, N = N passes           */
    bool                _preview;         /* on-screen pixels came from a preview          */

    Video*              _video;           /* [0..1] [owned] playback of a video item; the
                                           displayed pixels are a view of its frame          */

    int                 _rect_x0, _rect_y0;  /* on-screen rect of the media, all zero
                                              while nothing is displayed                   */
    int                 _rect_x1, _rect_y1;

    long long           _content_gen;     /* bumped whenever _pixels' pixels change       */

    TextView            _textview;        /* [valid_if(_kind == KIND_TEXT)] [owned] the
                                           pane of a text item                          */
    Transform           _view;            /* the zoom/pan of the pane                      */
    bool                _inherited;       /* _view was taken over from the object this one
                                           replaces; cleared by the first stage            */
    MediaOverlay        _overlay;         /* [owned] loading text, error view, its button  */
    MediaRefine         _refine;          /* [owned] the cell cache and the exact averages
                                           the last composite left outstanding             */

    Anim*               _anim;            /* [0..1] [lock(_anim_lock)] [owned] the playback
                                           of an animated item                             */
    SRWLOCK             _anim_lock;       /* guards _anim: the decode thread reads it too  */

    /* A raster-per-paint item (SVG): the handler keeps the parsed geometry and each
       paint rasterizes the region it shows. `_vec_raster` is the scratch it paints
       from - one buffer, the size of the pane. */
    LoaderCtx*          _vec_ctx;         /* [0..1] [owned] the parsed drawing             */
    int                 _vec_w, _vec_h;   /* [valid_if(_vec_ctx)] natural size of the drawing */
    Image               _vec_raster;      /* [owned] the window-sized scratch one paint fills */

    /* The composited scene, reusable when a view only slides the media rect by whole
       device pixels: the composite buffer is a world DIB, the client area a viewport,
       so only the newly exposed strips are painted. Reusable while the pixels,
       displayed size, kernel, window, media background and bar colour stay the same. */
    bool                _scene_valid;     /* every field below describes a real composite */
    const unsigned char* _scene_px;       /* [valid_if(_scene_valid)] the media's own
                                           pixel buffer the scene was painted from         */
    long long           _scene_gen;       /* [valid_if(_scene_valid)] content generation of those pixels */
    int                 _scene_dw, _scene_dh;      /* [valid_if(_scene_valid)] displayed media size */
    int                 _scene_w, _scene_h, _scene_bottom;   /* [valid_if(_scene_valid)] window geometry */
    int                 _scene_mx, _scene_my, _scene_mw, _scene_mh;  /* [valid_if(_scene_valid)] media rect */
    int                 _scene_bg_mode, _scene_tile;         /* [valid_if(_scene_valid)] media background */
    unsigned char       _scene_bg[3], _scene_bar[3];         /* [valid_if(_scene_valid)] colours used */
    long long           _scene_anchor_x, _scene_anchor_y;    /* [valid_if(_scene_valid)] world origin of the scene */
};

static Media* media_new(Window* owner_window)
{
    Media* m = (Media*)heap_alloc(sizeof(Media));
    if (!m) return NULL;

    memset(m, 0, sizeof(*m));
    InitializeSRWLock(&m->_anim_lock);
    m->_owner_window = owner_window;
    image_init(&m->_pixels);
    image_init(&m->_vec_raster);
    transform_init(&m->_view);
    media_overlay_init(&m->_overlay);
    media_refine_init(&m->_refine);
    return m;
}

/* Retire everything the item currently holds, leaving the object usable. Private
   to media.c: the self-test suite reaches it through test_media_clear. */
static void media_clear(Media* m)   // [lock]
{
    app_assert(m != NULL);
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

    /* A pane belongs to the item that filled it. */
    if (m->_kind == KIND_TEXT) textview_fini(&m->_textview);

    /* A video item's pixels belong to its playback object; a frame buffer of a
       decoded still belongs to the item. */
    if (m->_video) {
        video_destroy(m->_video);
        m->_video = NULL;
        image_init(&m->_pixels);
    } else {
        image_clear(&m->_pixels);
    }
    image_clear(&m->_vec_raster);
    if (m->_vec_ctx) {
        if (m->_handler) m->_handler->close(m->_vec_ctx);
        m->_vec_ctx = NULL;
    }
    m->_vec_w = m->_vec_h = 0;
    error_clear(&m->_error);
    error_clear(&m->_path);
    media_refine_release(&m->_refine);
    m->_format = FMT_UNKNOWN;
    m->_kind   = KIND_UNKNOWN;
    m->_handler = NULL;
    m->_frames  = 0;
    m->_loops   = 0;
    m->_preview = false;
    m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;

    media_overlay_hide_error_buttons(&m->_overlay);
}

/* The watch callback of an item's file, running on the watch thread of that
   file's directory: the notification becomes a message to the window the item
   is shown in. */
static void media_watch_notice(void* cookie, WatchAction action, const char* path)
{
    Media* m = (Media*)cookie;
    HWND hwnd = window_handle(m->_owner_window);
    if (hwnd) PostMessageW(hwnd, WM_CHANGE_WATCH, (WPARAM)action, (LPARAM)heap_strdup(path));
}

Media* media_create(Window* owner_window, const char* path)
{
    app_assert(owner_window != NULL);
    app_assert(path != NULL);
    app_assert(path[0] != '\0');

    Media* m = media_new(owner_window);
    if (!m) { util_set_error("out of memory"); return NULL; }

    /* The file is registered with its directory's watch before the decode starts,
       so a change while the loader thread is reading it is noticed. */
    if (config()->watch_changes)
        m->_watch = watch_manager_add(window_change_manager(owner_window), path,
                                      media_watch_notice, m);

    /* A video is decoded by its own thread, never by a loader thread: the type
       sniff decides who serves the file. */
    MediaProbe probe;
    memset(&probe, 0, sizeof(probe));
    if (mediatype_probe_file(path, &probe) && probe.kind == KIND_VIDEO) {
        m->_kind   = KIND_VIDEO;
        m->_format = probe.format;
        m->_path   = heap_strdup(path);
        mediatype_probe_free(&probe);

        m->_video = video_create(owner_window, path);
        if (!m->_video) m->_error = heap_strdup(util_last_error());
        return m;
    }

    /* The loader takes the sniff over: its open handle is the decoder's. */
    if (!loader_thread_init(&m->_loader, m, owner_window, path, &probe)) {
        mediatype_probe_free(&probe);
        media_destroy(m);
        return NULL;
    }
    m->_has_loader = true;

    return m;
}

void media_destroy(Media* media)
{
    app_assert(media != NULL);

    if (media->_has_loader) loader_thread_fini(&media->_loader);  /* the decode stops before the item goes */
    if (media->_watch) {                   /* its file stops being watched          */
        watch_manager_remove(window_change_manager(media->_owner_window), media->_watch);
        media->_watch = NULL;
    }

    media_clear(media);
    media_refine_fini(&media->_refine);   /* the cached cells go with the item     */
    media_overlay_fini(&media->_overlay); /* the buttons go with the item        */

    free(media);
}

/* ---------------------------------------------------------------- observables
   Every one of these takes the item it is asked about: a caller whose pipeline
   holds no item decides that before the call. */

const char*  media_current_path(Media* m) { app_assert(m != NULL); return m->_path; }
MediaKind    media_kind(Media* m)         { app_assert(m != NULL); return m->_kind; }
const char*  media_error_text(Media* m)   { app_assert(m != NULL); return error_get(m->_error); }
bool         media_has_pixels(Media* m)   { app_assert(m != NULL); return image_is_valid(&m->_pixels); }

/* A file whose decode failed shows its error text, not media: there is nothing
   to pan or zoom in that state. */
bool media_can_display(Media* m) { app_assert(m != NULL); return m->_path && error_get(m->_error)[0] == 0; }

/* Something is on screen: pixels, or the error text that replaced them. */
bool media_item_present(Media* m)
{
    app_assert(m != NULL);
    return m->_path != NULL || error_get(m->_error)[0] != 0;
}

/* A handler walks frames only if it can; the frame count of a file the loader
   cannot seek is discovered while it is read, so it starts at 0. A video always
   has successive frames. */
bool media_is_animated(Media* m) { app_assert(m != NULL); return media_anim(m) != NULL || m->_video != NULL; }
bool media_is_vector(Media* m)   { app_assert(m != NULL); return m->_vec_ctx != NULL; }

Transform*      media_view(Media* m)      { app_assert(m != NULL); return &m->_view; }

/* The zoom, the pan and the zoom rule of the object this one replaces: a file
   read again displays exactly as it did. */
void media_inherit_view(Media* m, const Media* replaced)
{
    app_assert(m != NULL);
    if (!replaced) return;
    transform_copy(&m->_view, &replaced->_view);
    m->_inherited = true;
}
MediaOverlay*   media_overlay(Media* m)   { app_assert(m != NULL); return &m->_overlay; }
LoaderThread*   media_loader(Media* m)    { app_assert(m != NULL); return m->_has_loader ? &m->_loader : NULL; }
TextView*       media_textview(Media* m)  { app_assert(m != NULL); return m->_kind == KIND_TEXT ? &m->_textview : NULL; }
MediaRefine*    media_refine(Media* m)    { app_assert(m != NULL); return &m->_refine; }

/* The playback object of the item: only the UI thread writes `_anim`, so
   `media_anim` - the UI thread's handle - reads it plainly. The decode thread
   takes a reference through `media_anim_ref`, which is why every write of the
   pointer goes under `_anim_lock`. */
Anim* media_anim(Media* m)   // [lock]
{
    app_assert(m != NULL);
    AcquireSRWLockShared(&m->_anim_lock);
    Anim* anim = m->_anim;
    ReleaseSRWLockShared(&m->_anim_lock);
    return anim;
}

Anim* media_anim_ref(Media* m)   // [lock]
{
    app_assert(m != NULL);
    AcquireSRWLockExclusive(&m->_anim_lock);
    Anim* anim = m->_anim ? anim_retain(m->_anim) : NULL;
    ReleaseSRWLockExclusive(&m->_anim_lock);
    return anim;
}

Video* media_video(Media* m)   { app_assert(m != NULL); return m->_video; }

void media_scene_reset(Media* m) { app_assert(m != NULL); m->_scene_valid = false; }

/* The frame on screen is new: everything keyed on those pixels is stale. The
   composite that follows uses the fresh pixels. */
void media_frame_changed(Media* m)
{
    app_assert(m != NULL);
    ++m->_content_gen;
}

/* ---------------------------------------------------------- stage harvest */

/* The stage's path, error text and pixel buffer become the item's: the buffers
   move, they are not copied. */
static void media_apply_stage(Media* m, MediaStage* s)   // [lock]
{
    app_assert(m != NULL);
    app_assert(s != NULL);
    /* An embedded preview promoted to the full media of the same file keeps the
    view and the playback state; the item's first stage starts from the
    configured default zoom. */
    bool first_stage = m->_path == NULL;
    Anim* previous = media_anim(m);
    bool was_playing = (previous && anim_active(previous)) ? anim_playing(previous)
                                                          : config()->autoplay;

    media_clear(m);

    m->_path    = s->path;  s->path = NULL;
    m->_error   = s->error; s->error = NULL;
    m->_pixels  = s->pixels; image_init(&s->pixels);

    m->_format   = s->format;
    m->_kind     = s->kind;
    m->_handler  = s->loader;
    if (m->_kind == KIND_TEXT && s->text.data) {
        TextView* tv = &m->_textview;
        if (!textview_init(tv, m->_owner_window) ||
        !textview_set_text(tv, &s->text)) {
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

    if (first_stage) {
        /* A rebuilt object keeps the view of the one it replaces; an item that
           has never been on screen starts at the configured default zoom. */
        if (m->_inherited) m->_inherited = false;
        else               transform_reset(&m->_view);
        ui_bar_restart_play_state(window_bar(m->_owner_window));
    }

    /* The object is published before the pump it wakes can reach it. */
    AcquireSRWLockExclusive(&m->_anim_lock);
    m->_anim = anim_create(m, s, &m->_pixels, m->_owner_window, was_playing);
    ReleaseSRWLockExclusive(&m->_anim_lock);
}

bool media_poll(Media* m)
{
    app_assert(m != NULL);
    bool changed = false;

    if (m->_video) {
        /* A video has no stages: its decoder thread publishes a state and fills
           the frame buffer the composite reads. */
        if (video_failed(m->_video) && error_get(m->_error)[0] == 0) {
            error_set(&m->_error, "%s", video_error(m->_video));
            media_scene_reset(m);
            return true;
        }
        if (video_harvest(m->_video)) {
            const Image* frame = video_frame(m->_video);
            if (frame) {
                m->_pixels = *frame;    /* a view: the pixels belong to the video */
                media_frame_changed(m);
            }
            changed = true;
        }
        return changed;
    }

    if (!m->_has_loader) return false;    /* a video whose decoder never came up has no stages */

    MediaStage stage;

    while (loader_take_stage(&m->_loader, &stage)) {
        media_apply_stage(m, &stage);
        loader_clear_stage(&stage);
        changed = true;
        break;
    }

    Anim* anim = media_anim(m);
    if (anim && anim_harvest(anim)) changed = true;
    return changed;
}

/* ---------------------------------------------------------------- composite */

/* The overlay belongs to the decode in flight, not to the item on screen. It is off
   when the pixels already shown are that decode's own embedded preview. */
bool media_overlay_wanted(Media* m)
{
    app_assert(m != NULL);
    if (!m->_has_loader) return false;   /* no decode in flight: nothing to overlay */
    if (!loader_overlay_armed(&m->_loader)) return false;
    if (m->_preview && loader_running(&m->_loader)) return false;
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
    app_assert(m != NULL);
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
static void pane_background(const Config* c, Window* window, MediaBg* bg)
{
    bg->mode   = c->media_bg_mode;
    bg->rgb[0] = c->media_bg[0];
    bg->rgb[1] = c->media_bg[1];
    bg->rgb[2] = c->media_bg[2];
    bg->tile   = dpi_scale(c->checker_tile, window_dpi(window));
}

/* A vector paints from a raster of the whole media area: the buffer is
   window-sized and allocated once, the zoom decides only what the rasterizer
   puts into it. Pixels outside the media rect stay the display background. */
static bool composite_vector(Media* m, HDC dc, unsigned char* dst, int world_w, int world_h,
                             int* view_x, int* view_y, int client_w, int client_h,
                             int media_bottom, const Config* c, bool loading,
                             const PaneRect* pane)
{
    app_assert(m != NULL);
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
        media_overlay_hide_error_buttons(&m->_overlay);
        return true;
    }

    MediaBg bg;
    pane_background(c, m->_owner_window, &bg);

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
        media_overlay_draw_error(&m->_overlay, m->_owner_window, dc,
                                   pane->w, pane->h, vx + pane->x, vy + pane->y,
                                   media_error_text(m));
        return true;
    }

    if (x1 > x0 && y1 > y0) {
        m->_rect_x0 = x0; m->_rect_y0 = y0;
        m->_rect_x1 = x1; m->_rect_y1 = y1;
    } else {
        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
    }

    if (loading) media_draw_loading(m, dc, pane, vx, vy);
    media_overlay_hide_error_buttons(&m->_overlay);
    return true;
}

/* The Scintilla pane of a text item: hidden when it holds no document. */
void media_place_pane(Media* m, const PaneRect* pane)
{
    app_assert(m != NULL);
    if (m->_kind != KIND_TEXT) return;
    TextView* tv = &m->_textview;
    if (!textview_has_document(tv)) { textview_hide(tv); return; }
    textview_layout(tv, pane->x, pane->y, pane->w, pane->h);
}

/* The "Loading..." text of a decode not yet on screen, centred in the pane it will
   fill. Not drawn while the decode is under the 10 ms mark or while the item's own
   embedded preview is already showing. */
void media_draw_loading(Media* m, HDC dc, const PaneRect* pane, int view_x, int view_y)
{
    app_assert(m != NULL);
    app_assert(pane != NULL);
    if (!dc || pane->w <= 0 || pane->h <= 0) return;
    if (!media_overlay_wanted(m)) return;
    media_overlay_draw_loading(m->_owner_window, dc, pane->w, pane->h,
                                 view_x + pane->x, view_y + pane->y);
}

bool media_composite(Media* m, HDC dc, unsigned char* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h,
                     int media_bottom, const PaneRect* pane)
{
    app_assert(m != NULL);

    /* The refinement belongs to the view being composited. A client with no media area
       paints nothing and must not leave the previous view's rows queued: they index
       a buffer that no longer has them. */
    media_refine_clear(&m->_refine);

    if (!dc || !dst || client_w <= 0 || client_h <= 0 ||
        world_w < client_w || world_h < client_h) return false;
    if (media_bottom < 0) media_bottom = 0;
    app_assert(pane != NULL);
    const Config* c = config();
    bool loading = media_overlay_wanted(m);
    int area_h = media_bottom;

    if (m->_vec_ctx) {
        media_scene_reset(m);
        return composite_vector(m, dc, dst, world_w, world_h, view_x, view_y,
                                client_w, client_h, media_bottom, c, loading, pane);
    }

    /* A text media is the pane: the composite fills the area it sits on and the
       pane's own pixels come from Scintilla. */
    if (media_kind(m) == KIND_TEXT && textview_has_document(&m->_textview)) {
        int vx = (world_w - client_w) / 2;
        int vy = (world_h - client_h) / 2;
        *view_x = vx; *view_y = vy;
        unsigned char* vb = dst + (size_t)vy * (size_t)world_w * 4 + (size_t)vx * 4;

        paint_band(vb, world_w, client_w, media_bottom, client_h, c);
        paint_area_background(vb, world_w, client_w, area_h, 0, 0, 0, 0, c);
        media_place_pane(m, pane);

        if (loading) media_draw_loading(m, dc, pane, vx, vy);

        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
        media_overlay_hide_error_buttons(&m->_overlay);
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
            media_draw_loading(m, dc, pane, vx, vy);
            m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
            media_overlay_hide_error_buttons(&m->_overlay);
            return true;
        }

        if (media_error_text(m)[0]) {
            media_overlay_draw_error(&m->_overlay, m->_owner_window, dc,
                                       pane->w, pane->h, vx + pane->x, vy + pane->y,
                                       media_error_text(m));
            m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
            return true;
        }

        media_overlay_hide_error_buttons(&m->_overlay);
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
    pane_background(c, m->_owner_window, &bg);

    ScaleSource source = SCALE_IMAGE;
    if (media_kind(m) == KIND_VIDEO)      source = SCALE_VIDEO;
    else if (media_is_animated(m))        source = SCALE_ANIMATION;

    ScaleKernel kernel = scale_method_for(c, source, im->w, im->h, view.dw, view.dh);

    /* A video frame is scaled by this thread with the nearest kernel: the decoder
       hands out frames at source size and the pre-scale is not implemented yet. */
    if (m->_video) kernel = KERNEL_NEAREST;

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
                media_refine_cells(&m->_refine, im, zn, zd, dx0, dy0, dx1, dy1, m->_content_gen);
            if (have_grid) {
                CellGrid* grid = media_refine_grid(&m->_refine);
                for (int y = y0; y < y1; ++y) {
                    int dy = y - view.y0;
                    scale_grid_nearest(im, view.dw, view.dh, grid, dy, dx0, dx1);
                    scale_blend_cells(media_refine_cell(&m->_refine, dx0, dy), dx1 - dx0,
                                     vb, world_w, x0, y, &bg);
                }
            } else {
                scale_composite(im, view.dw, view.dh, refine ? KERNEL_NEAREST : kernel,
                                vb, world_w, view.x0, view.y0, x0, y0, x1, y1, &bg);
            }
            if (refine) media_refine_start(&m->_refine, im, &view, &bg, x0, y0, x1, y1);
        }
    }

    if (x1 > x0 && y1 > y0) {
        m->_rect_x0 = x0; m->_rect_y0 = y0;
        m->_rect_x1 = x1; m->_rect_y1 = y1;
    } else {
        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
    }

    if (loading) media_draw_loading(m, dc, pane, vx, vy);

    media_overlay_hide_error_buttons(&m->_overlay);
    return true;
}

#ifndef WITHOUT_TESTS
/* Drop the current item: pixels, error text, pane, playback. A harness call on a
   pipeline that holds no item does nothing. */
void test_media_clear(Media* media) { if (media) media_clear(media); }

/* The item, with its decode waited for and its stages applied. */
Media* test_media_create(Window* owner_window, const char* path)
{
    Media* m = media_create(owner_window, path);
    if (!m) return NULL;

    test_media_wait_loaded(m, 4000);
    while (media_poll(m)) {}
    return m;
}

const Image* test_media_image(Media* m)   { app_assert(m != NULL); return &m->_pixels; }
MediaFormat  test_media_format(Media* m)  { app_assert(m != NULL); return m->_format; }

int  test_media_frame_count(Media* m) { app_assert(m != NULL); return m->_frames; }
int  test_media_loops(Media* m)       { app_assert(m != NULL); return m->_loops; }

void test_media_image_size(Media* m, int* w, int* h)
{
    app_assert(m != NULL);
    int vw = media_is_vector(m) ? m->_vec_w : m->_pixels.w;
    int vh = media_is_vector(m) ? m->_vec_h : m->_pixels.h;
    if (w) *w = vw;
    if (h) *h = vh;
}

void test_media_display_rect(Media* m, int* x0, int* y0, int* x1, int* y1)
{
    app_assert(m != NULL);
    if (x0) *x0 = m->_rect_x0;
    if (y0) *y0 = m->_rect_y0;
    if (x1) *x1 = m->_rect_x1;
    if (y1) *y1 = m->_rect_y1;
}

/* Waits for this item's decode to reach a final state. Blocks on the loader's
   state event; timeout_ms bounds the wait. */
bool test_media_wait_loaded(Media* m, int timeout_ms)
{
    app_assert(m != NULL);
    if (m->_video) return test_video_wait_terminal(m->_video, timeout_ms);
    if (!m->_has_loader) return true;    /* the item is terminal: it carries its error text */
    return test_loader_wait_terminal(&m->_loader, timeout_ms);
}

bool test_media_loading(Media* m)
{
    app_assert(m != NULL);
    if (m->_video) return !video_ready(m->_video) && !video_failed(m->_video);
    if (!m->_has_loader) return false;
    return !loader_idle(&m->_loader);
}

bool test_media_displayed_is_preview(Media* m) { app_assert(m != NULL); return m->_preview; }
#endif // !WITHOUT_TESTS
