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
#include "dynlib/ffmpeg.h"
#include "loader.h"
#include "loaderthread.h"
#include "mediatype.h"
#include "posstore.h"
#include "decoder/dec_svg.h"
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
   neither. Every item has its own loader thread, which sniffs the file and either
   decodes it through a format handler or plays it as a video. The UI thread never
   waits: media_poll applies the stages that thread published, media_harvest_frame
   takes the frames its playback produced. A stage is an embedded preview, the
   finished media, or the failure reason. Behaviour: doc/media.md.
   -------------------------------------------------------------------------- */

struct Media {
    Window*             _owner_window;    /* [1..1] [const] the window the item is shown in */
    LoaderThread        _loader;          /* [owned] the thread that decodes and plays this item */

    Image               _pixels;          /* the pixels currently displayed: this item's own
                                           buffer, empty while a video shows a frame */
    const AVFrame*      _video_frame;     /* [0..1] the frame a video item displays: a view of
                                           the picture its playback object last queued. It
                                           replaces _pixels for such an item */
    SwsContext*         _sws;            /* [0..1] [owned] the scale that turned the last video
                                           frame into the scene buffer */
    int                 _sws_src_w, _sws_src_h;  /* [valid_if(_sws)] the source crop it reads */
    int                 _sws_dst_w, _sws_dst_h;  /* [valid_if(_sws)] the rect it writes */
    enum AVPixelFormat  _sws_fmt;        /* [valid_if(_sws)] the frame's pixel format */
    int                 _sws_flags;      /* [valid_if(_sws)] the kernel the context uses */
    char*               _error;           /* [0..1] [owned] why the item has no pixels */
    char*               _path;            /* [0..1] [owned] the file the pixels came from */
    WatchHandle*        _watch;           /* [0..1] [owned] this item's file registered in the window's
                                           change-watch manager; NULL when monitoring is off */
    MediaFormat         _format;          /* FMT_UNKNOWN while nothing is decoded */
    MediaKind           _kind;            /* KIND_UNKNOWN likewise */

    const Loader*       _handler;         /* [0..1] the handler that served the item: a
                                           static table entry, not owned here */
    int                 _frames;          /* frames the file has: 1 for a still,
                                           0 while the count is unknown */
    int                 _loops;           /* 0 = forever, 1 = once, N = N passes */
    bool                _preview;         /* on-screen pixels came from a preview */
    int                 _preview_w, _preview_h;  /* the media's own resolution, as the
                                            preview stage reports it: the preview is
                                            displayed at that size, not at the size of
                                            its pixels */

    int                 _rect_x0, _rect_y0;  /* on-screen rect of the media, all zero
                                              while nothing is displayed */
    int                 _rect_x1, _rect_y1;

    long long           _content_gen;     /* bumped whenever _pixels' pixels change */

    TextView            _textview;        /* [valid_if(_kind == KIND_TEXT)] [owned] the
                                           pane of a text item */
    TextDoc             _text;            /* [0..1] [owned] the document a text item
                                           decoded while it was only in the preload
                                           cache; empty once the pane holds it */
    Transform           _view;            /* the zoom/pan of the pane */
    bool                _inherited;       /* _view was taken over from the object this one
                                           replaces; cleared by the first stage */
    bool                _text_pending;    /* the saved reading place is put back as soon
                                           as the pane has its on-screen size */
    MediaOverlay        _overlay;         /* [owned] loading text, error view, its button */
    MediaRefine         _refine;          /* [owned] the cell cache and the exact averages
                                           the last composite left outstanding */

    Anim*               _anim;            /* [0..1] [owned] the playback of an animated item:
                                           the UI thread reads it plainly, every other thread
                                           only through media_anim_ref [lock(_anim_lock)] */
    SRWLOCK             _anim_lock;       /* guards _anim for the reads off the UI thread */

    /* A raster-per-paint item (SVG): the handler keeps the parsed geometry and each
       paint rasterizes the region it shows. `_vec_raster` is the scratch it paints
       from - one buffer, the size of the pane. */
    LoaderCtx*          _vec_ctx;         /* [0..1] [owned] the parsed drawing */
    int                 _vec_w, _vec_h;   /* [valid_if(_vec_ctx)] natural size of the drawing */
    Image               _vec_raster;      /* [owned] the window-sized scratch one paint fills */

    /* The backdrop this item last painted: the display background around its media
       rect. It needs repainting only when that rect, the area it sits in, the
       viewport or the display colour differ from these; the band is painted whole by
       every composite. */
    bool            _bg_valid;                          /* true when the fields below describe a painted area */
    int             _bg_w, _bg_h;                       /* [valid_if(_bg_valid)] media area size */
    RECT            _bg_band;                           /* [valid_if(_bg_valid)] the control bar's box */
    int             _bg_vx, _bg_vy;                     /* [valid_if(_bg_valid)] viewport origin it was painted at */
    int             _bg_x0, _bg_y0, _bg_x1, _bg_y1;     /* [valid_if(_bg_valid)] media rect left unpainted */
    unsigned char   _bg_rgb[3];                         /* [valid_if(_bg_valid)] display colour used */

    /* The composited scene, reusable when a view only slides the media rect by whole
       device pixels: the composite buffer is a world DIB, the client area a viewport,
       so only the newly exposed strips are painted. Reusable while the pixels,
       displayed size, kernel, window, media background and bar colour stay the same. */
    bool                _scene_valid;     /* every field below describes a real composite */
    const unsigned char* _scene_px;       /* [valid_if(_scene_valid)] the media's own
                                           pixel buffer the scene was painted from */
    long long           _scene_gen;       /* [valid_if(_scene_valid)] content generation of those pixels */
    int                 _scene_dw, _scene_dh;      /* [valid_if(_scene_valid)] displayed media size */
    ScaleKernel         _scene_kernel;    /* [valid_if(_scene_valid)] kernel the scene was scaled with */
    int                 _scene_w, _scene_h;                   /* [valid_if(_scene_valid)] window geometry */
    RECT                _scene_band;                          /* [valid_if(_scene_valid)] the control bar's box */
    int                 _scene_mx, _scene_my, _scene_mw, _scene_mh;  /* [valid_if(_scene_valid)] media rect */
    int                 _scene_bg_mode, _scene_tile;         /* [valid_if(_scene_valid)] media background */
    unsigned char       _scene_bg[3];                       /* [valid_if(_scene_valid)] media background colour used */
    long long           _scene_anchor_x, _scene_anchor_y;    /* [valid_if(_scene_valid)] world origin of the scene */
};

static Media* media_new(Window* owner_window)
{
    Media* m = (Media*)heap_alloc(sizeof(Media));
    if (!m) return NULL;

    memset(m, 0, sizeof(*m));
    InitializeSRWLock(&m->_anim_lock);
    m->_owner_window = owner_window;
    image_init(&m->_pixels, window_app(owner_window));
    image_init(&m->_vec_raster, window_app(owner_window));
    transform_init(&m->_view, window_config(m->_owner_window));
    media_overlay_init(&m->_overlay);
    media_refine_init(&m->_refine);
    return m;
}

/* The place a text item's document was last read, and the same place put back
   into the pane. Nothing is written or read for a file the store cannot name. */
static void note_text_position(Media* m)
{
    TextView* tv = &m->_textview;
    PosStore* store = window_posstore(m->_owner_window);
    if (!store || !m->_path || !textview_has_document(tv)) return;

    TextPos pos;
    textview_view_position(tv, &pos.caret_line, &pos.caret_column, &pos.first_visible_line);
    posstore_save_text(store, m->_path, &pos);
}

static void restore_text_position(Media* m)
{
    TextView* tv = &m->_textview;
    PosStore* store = window_posstore(m->_owner_window);
    if (!store || !m->_path || !textview_has_document(tv)) return;

    TextPos pos;
    if (posstore_load_text(store, m->_path, &pos))
        textview_set_view_position(tv, pos.caret_line, pos.caret_column,
                                   pos.first_visible_line);
}

/* Remember where this item's playback or reading stopped: the offset a video or
   animation sits at, the caret and top line of a text document. */
void media_remember_position(Media* m)
{
    app_assert(m != NULL);

    PosStore* store = window_posstore(m->_owner_window);
    if (!store || !m->_path) return;

    Video* video = media_video(m);
    if (video) {
        posstore_save_play(store, m->_path, video_position_ms(video),
                           video_duration_ms(video));
        return;
    }

    Anim* anim = media_anim(m);
    if (anim) {
        FramePos held;
        held.frame_index = anim_current_frame(anim);
        held.frame_count = anim_frame_count(anim);
        posstore_save_frame(store, m->_path, &held);
        return;
    }

    if (m->_kind == KIND_TEXT) note_text_position(m);
}

/* Retire everything the item currently holds, leaving the object usable. Private
   to media.c: the self-test suite reaches it through test_media_clear. */
static void media_clear(Media* m)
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
    if (m->_kind == KIND_TEXT) {
        note_text_position(m);
        textview_fini(&m->_textview);
    }
    free(m->_text.data);
    m->_text.data = NULL;
    m->_text.len  = 0;

    /* The frames of a video belong to the playback object its loader thread runs:
       the item only holds a view of one of them. A decoded still's buffer is the
       item's own. */
    m->_video_frame = NULL;
    if (m->_sws) {
        LibFFmpeg* ff = ffmpeg_require();
        if (ff) ff->sws_freeContext(m->_sws);
        m->_sws = NULL;
    }
    image_clear(&m->_pixels);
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
    m->_preview_w = m->_preview_h = 0;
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
    if (hwnd) gle_warnif(!PostMessageW(hwnd, WM_CHANGE_WATCH, (WPARAM)action, (LPARAM)heap_strdup(path)));
}

Media* media_create(Window* owner_window, const char* path, bool displayed)
{
    app_assert(owner_window != NULL);
    app_assert(path != NULL);
    app_assert(path[0] != '\0');

    Media* m = media_new(owner_window);
    if (!m) { util_set_error("out of memory"); return NULL; }

    /* The file is registered with its directory's watch before the decode starts,
       so a change while the loader thread is reading it is noticed. */
    if (window_config(m->_owner_window)->watch_changes)
        m->_watch = watch_manager_add(window_change_manager(owner_window), path,
                                      media_watch_notice, m);

    /* The loader thread sniffs the file and decides how it is served: a video is
       decoded and played by that thread, anything else by a format handler. An
       item that starts out in the preload cache is never painted, so its pane and
       pump stay unmade. */
    if (!loader_thread_init(&m->_loader, m, owner_window, path, displayed)) {
        media_destroy(m);
        return NULL;
    }

    return m;
}

void media_destroy(Media* media)
{
    app_assert(media != NULL);

    /* The item releases its view of the frames before the thread that owns them
       stops: for a video the pixels belong to the playback object the loader
       destroys. */
    media_clear(media);

    loader_thread_fini(&media->_loader);    /* the decode stops before the item goes */
    if (media->_watch) {                    /* its file stops being watched */
        watch_manager_remove(window_change_manager(media->_owner_window), media->_watch);
        media->_watch = NULL;
    }
    media_refine_fini(&media->_refine);   /* the cached cells go with the item */
    media_overlay_fini(&media->_overlay); /* the buttons go with the item */

    free(media);
}

/* ---------------------------------------------------------------- observables
   Each takes the item it is asked about. */

const char*  media_current_path(Media* m) { app_assert(m != NULL); return m->_path; }
MediaKind    media_kind(Media* m)         { app_assert(m != NULL); return m->_kind; }
const char*  media_error_text(Media* m)   { app_assert(m != NULL); return error_get(m->_error); }
bool media_has_pixels(Media* m)   /* something is on screen: pixels or a video frame */
{
    app_assert(m != NULL);
    return image_is_valid(&m->_pixels) || m->_video_frame != NULL;
}

/* A file whose decode failed shows its error text, not media: there is nothing
   to pan or zoom in that state. */
bool media_can_display(Media* m) { app_assert(m != NULL); return m->_path && error_get(m->_error)[0] == 0; }

/* Something this item painted is on screen: a picture, a video frame, a vector
   raster, a text pane, or the error text that replaced them. An item whose
   decode is still in flight - a video container opened but whose first frame has
   not been taken - holds nothing, so its pane stays with the media before it. */
bool media_item_present(Media* m)
{
    app_assert(m != NULL);
    if (error_get(m->_error)[0]) return true;
    if (media_has_pixels(m))     return true;
    if (m->_vec_ctx)             return true;
    return m->_kind == KIND_TEXT && textview_has_document(&m->_textview);
}

/* A handler walks frames only if it can; the frame count of a file the loader
   cannot seek is discovered while it is read, so it starts at 0. A video has
   successive frames as long as its decoder came up. */
bool media_is_animated(Media* m)
{
    app_assert(m != NULL);
    Video* video = media_video(m);
    return media_anim(m) != NULL || (video != NULL && video_ready(video));
}
bool media_is_vector(Media* m)   { app_assert(m != NULL); return m->_vec_ctx != NULL; }

/* The size the media's own picture has: the decoded frame, the natural extent of a
   vector drawing, or the resolution a preview stands for. 0/0 while nothing has
   been decoded. */
void media_natural_size(Media* m, int* w, int* h)
{
    app_assert(m != NULL);

    int vw = 0, vh = 0;
    if (m->_video_frame)  { vw = m->_video_frame->width;  vh = m->_video_frame->height; }
    else if (m->_vec_ctx) { vw = m->_vec_w;               vh = m->_vec_h; }
    else if (m->_preview && m->_preview_w > 0 && m->_preview_h > 0)
                          { vw = m->_preview_w;           vh = m->_preview_h; }
    else                  { vw = m->_pixels.w;           vh = m->_pixels.h; }

    if (w) *w = vw;
    if (h) *h = vh;
}

/* Does this item's stage carry a sequence? The frame count says so, or the
   handler can walk frames while the count is still unknown (a sequential read).
   Used before playback exists, unlike media_is_animated. */
static bool media_frames_advance(const Media* m)
{
    app_assert(m != NULL);
    return m->_frames > 1 || (m->_frames == 0 && loader_is_animated(m->_handler));
}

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
LoaderThread*   media_loader(Media* m)    { app_assert(m != NULL); return &m->_loader; }
TextView*       media_textview(Media* m)  { app_assert(m != NULL); return m->_kind == KIND_TEXT ? &m->_textview : NULL; }
MediaRefine*    media_refine(Media* m)    { app_assert(m != NULL); return &m->_refine; }

/* The playback object of the item: only the UI thread writes `_anim`, so
   `media_anim` - the UI thread's handle - reads it plainly and hands out no
   reference. A caller on another thread takes one through `media_anim_ref`, and
   every write of the pointer goes under `_anim_lock`. */
Anim* media_anim(Media* m) { app_assert(m != NULL); return m->_anim; }

Anim* media_anim_ref(Media* m)   // [lock]
{
    app_assert(m != NULL);
    AcquireSRWLockExclusive(&m->_anim_lock);
    Anim* anim = m->_anim ? anim_retain(m->_anim) : NULL;
    ReleaseSRWLockExclusive(&m->_anim_lock);
    return anim;
}

/* The playback object of a video file, NULL for every other kind; the loader
   thread owns it. */
Video* media_video(Media* m)   { app_assert(m != NULL); return loader_video(&m->_loader); }

void media_scene_reset(Media* m) { app_assert(m != NULL); m->_scene_valid = false; }

void media_background_reset(Media* m) { app_assert(m != NULL); m->_bg_valid = false; }

/* The frame on screen is new: everything keyed on those pixels is stale. The
   composite that follows uses the fresh pixels. */
void media_frame_changed(Media* m)
{
    app_assert(m != NULL);
    ++m->_content_gen;
}

/* ---------------------------------------------------------- stage harvest */

/* Does the stage bring a picture, a pane or a message of its own? One that
   carries nothing but geometry - the container a video opened before its first
   frame was taken - brings none. */
static bool stage_has_content(const MediaStage* s)
{
    app_assert(s != NULL);
    return image_is_valid(&s->pixels) || s->ctx != NULL ||
           s->text.data != NULL      || s->error != NULL;
}

/* The stage's path, error text and pixel buffer become the item's: the buffers
   move, they are not copied. */
static void media_apply_stage(Media* m, MediaStage* s)
{
    app_assert(m != NULL);
    app_assert(s != NULL);
    /* A preview promoted to the full media keeps its view and playback state;
       the item's first stage starts at the configured default zoom. */
    bool first_stage = m->_path == NULL;
    Anim* previous = media_anim(m);
    bool was_playing = (previous && anim_active(previous)) ? anim_playing(previous)
                                                          : window_config(m->_owner_window)->autoplay;

    /* A geometry-only stage leaves whatever is on screen untouched: only its
       numbers are recorded. */
    bool has_content = stage_has_content(s);
    if (has_content) media_clear(m);

    m->_path    = s->path;  s->path = NULL;
    m->_error   = s->error; s->error = NULL;

    /* A stage with no picture of its own - the container a video opened - keeps
       the item's pixels: the preview the pane is showing survives it. */
    if (image_is_valid(&s->pixels)) {
        m->_pixels  = s->pixels;
        image_init(&s->pixels, window_app(m->_owner_window));
    }

    m->_format   = s->format;
    m->_kind     = s->kind;
    m->_handler  = s->loader;
    if (m->_kind == KIND_TEXT && s->text.data) {
        if (!loader_displayed(&m->_loader)) {
            /* The item is only in the preload cache: its document is held here
               until the pane is made, when the item is first painted. */
            m->_text = s->text;
            s->text.data = NULL;
            s->text.len  = 0;
        } else {
            TextView* tv = &m->_textview;
            if (!textview_init(tv, m->_owner_window) ||
            !textview_set_text(tv, &s->text)) {
                m->_error = heap_format("could not display \"%s\": %s",
                                        path_basename(m->_path), util_last_error());
            }
            m->_text_pending = true;
            free(s->text.data);
            s->text.data = NULL;
            s->text.len  = 0;
        }
    }

    m->_frames  = s->info.frames;
    m->_loops   = s->info.loops;
    if (has_content) m->_preview = s->is_thumbnail;

    /* A preview stage carries the media's geometry without its pixels. */
    m->_preview_w = s->info.width  > 0 ? s->info.width  : m->_pixels.w;
    m->_preview_h = s->info.height > 0 ? s->info.height : m->_pixels.h;

    if (s->ctx && m->_handler && m->_handler->raster) {
        m->_vec_ctx = s->ctx;  s->ctx = NULL;
        m->_vec_w   = s->info.width;
        m->_vec_h   = s->info.height;
    }

    if (first_stage) {
        /* A rebuilt object keeps the view of the one it replaces; an item that
           has never been on screen starts at the configured default zoom for the
           class the stage identified. */
        if (m->_inherited) m->_inherited = false;
        else               transform_reset(&m->_view,
                                          config_default_zoom(window_config(m->_owner_window), m->_kind, media_frames_advance(m)));
        ui_bar_restart_play_state(window_bar(m->_owner_window));
    }

    /* The object is published before the pump it wakes can reach it. */
    AcquireSRWLockExclusive(&m->_anim_lock);
    m->_anim = anim_create(m, s, &m->_pixels, m->_owner_window, was_playing);
    ReleaseSRWLockExclusive(&m->_anim_lock);
}

/* A text item decoded in the preload cache keeps its document here instead of a
   pane; the pane is made when the item is put on screen. */
static void open_deferred_document(Media* m)
{
    app_assert(m != NULL);
    if (m->_kind != KIND_TEXT || !m->_text.data) return;

    TextView* tv = &m->_textview;
    if (!textview_init(tv, m->_owner_window) || !textview_set_text(tv, &m->_text)) {
        m->_error = heap_format("could not display \"%s\": %s",
                                path_basename(m->_path), util_last_error());
    }
    free(m->_text.data);
    m->_text.data = NULL;
    m->_text.len  = 0;
    m->_text_pending = true;
}

/* Say whether this item is the one on screen. A preload-cache item is taken off
   the screen before it decodes; the cursor landing on it puts it back: the
   document it held in place of a pane gets one, and the records of the scene it
   last painted are dropped - the composite buffer holds another unit's pixels. */
void media_set_displayed(Media* m, bool displayed)
{
    app_assert(m != NULL);
    loader_set_displayed(&m->_loader, displayed);
    if (!displayed) {
        /* The pane belongs to the screen the item left; its document stays in the
           object until the cursor comes back. So do its error-view controls: they
           belong to the media area this item no longer paints. */
        if (m->_kind == KIND_TEXT) textview_unplace(&m->_textview);
        media_overlay_hide_error_buttons(&m->_overlay);
        return;
    }

    open_deferred_document(m);

    /* An item taken out of a slot comes back with the view it built while it sat
       there: the cursor landing on it starts it at the configured default zoom. */
    transform_reset(&m->_view, config_default_zoom(window_config(m->_owner_window), m->_kind, media_frames_advance(m)));

    media_scene_reset(m);
    media_background_reset(m);
}

/* Apply a stage the loader thread published. */
bool media_poll(Media* m)
{
    app_assert(m != NULL);

    MediaStage stage;
    while (loader_take_stage(&m->_loader, &stage)) {
        media_apply_stage(m, &stage);
        loader_clear_stage(&stage);
        return true;
    }
    return false;
}

/* Take the frame the item's playback produced since the last pass: for a video,
   from the playback object the loader thread runs. */
bool media_harvest_frame(Media* m)
{
    app_assert(m != NULL);

    Video* video = loader_video(&m->_loader);
    if (video) {
        if (!video_harvest(video)) return false;
        m->_video_frame = video_frame(video);
        /* The frame is the media: a poster from the shell cache goes with it. */
        image_clear(&m->_pixels);
        m->_preview = false;
        media_frame_changed(m);
        return true;
    }

    Anim* anim = media_anim(m);
    return anim != NULL && anim_harvest(anim);
}

/* true while this item's frames advance with time: a running animation or video. */
bool media_playing(Media* m)
{
    app_assert(m != NULL);

    Video* video = media_video(m);
    if (video) return video_playing(video);

    Anim* anim = media_anim(m);
    return anim != NULL && anim_playing(anim);
}

/* How long the frame on screen is held, in ms. */
int media_frame_delay_ms(Media* m)
{
    app_assert(m != NULL);

    Video* video = media_video(m);
    if (video) return video_frame_delay_ms(video);

    Anim* anim = media_anim(m);
    return anim ? anim_frame_delay_ms(anim) : 0;
}

/* Feed `delta_ms` of elapsed time to the playback: the position moves and the
   decode of the frame that time asks for is started. */
void media_tick(Media* m, int delta_ms)
{
    app_assert(m != NULL);

    Video* video = media_video(m);
    if (video) { video_tick(video, delta_ms); return; }

    Anim* anim = media_anim(m);
    if (anim) anim_tick(anim, delta_ms);
}

/* ---------------------------------------------------------------- composite */

/* The overlay belongs to a decode whose media has not reached the screen: the
   loader is past the 10 ms mark and the item paints either nothing of its own or
   only a preview standing in for the media still being decoded. */
bool media_overlay_wanted(Media* m)
{
    app_assert(m != NULL);
    if (!loader_overlay_armed(&m->_loader)) return false;
    return !media_item_present(m) || m->_preview;
}

/* Everything but the media rect's position is unchanged between the composited
   scene and this view. An alpha-carrying item over a checkerboard is the
   exception: the tiles are anchored to the client origin, so a slid viewport
   would move them with the media. */
static bool scene_matches(const Media* m, const MediaRect* view, const Image* im,
                          const MediaBg* bg, ScaleKernel kernel,
                          bool refine, bool loading,
                          int client_w, int client_h, const RECT* band,
                          const PaneRect* pane)
{
    app_assert(m != NULL);
    if (!m->_scene_valid || refine || loading) return false;
    if (m->_scene_px != im->bgra || m->_scene_gen != m->_content_gen) return false;
    if (m->_scene_dw != view->dw || m->_scene_dh != view->dh) return false;
    if (m->_scene_kernel != kernel) return false;
    if (m->_scene_w != client_w || m->_scene_h != client_h) return false;
    if (m->_scene_band.left  != band->left  || m->_scene_band.right  != band->right ||
        m->_scene_band.top   != band->top   || m->_scene_band.bottom != band->bottom)
        return false;
    if (m->_scene_mx != pane->x || m->_scene_my != pane->y ||
        m->_scene_mw != pane->w || m->_scene_mh != pane->h) return false;
    if (m->_scene_bg_mode != bg->mode || m->_scene_tile != bg->tile) return false;
    if (memcmp(m->_scene_bg, bg->rgb, 3) != 0)
        return false;
    if (image_has_alpha(im) && bg->mode != MEDIA_BG_SOLID) return false;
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

/* The top-left pixel of a client-space rect inside the viewport buffer. */
static unsigned char* rect_bits(unsigned char* vb, int stride, const RECT* r)
{
    return vb + (size_t)r->top * (size_t)stride * 4 + (size_t)r->left * 4;
}

static int rect_w(const RECT* r) { return r->right - r->left; }
static int rect_h(const RECT* r) { return r->bottom - r->top; }

/* The backdrop of the media area - the control-bar band and the display background
   around the media rect - as this item last painted it. A composite that paints the
   area records what it painted; one that paints nothing hands the area to the render
   fallback, so the record goes. */
static void record_media_background(Media* m, int vx, int vy, const BarAreas* areas,
                                    int rect_x0, int rect_y0, int rect_x1, int rect_y1,
                                    const Config* c)
{
    m->_bg_valid  = true;
    m->_bg_vx = vx; m->_bg_vy = vy;
    m->_bg_w  = rect_w(&areas->media); m->_bg_h = rect_h(&areas->media);
    m->_bg_band = areas->band;
    m->_bg_x0 = rect_x0; m->_bg_y0 = rect_y0; m->_bg_x1 = rect_x1; m->_bg_y1 = rect_y1;
    memcpy(m->_bg_rgb, c->display_bg, 3);
}

/* Does the record describe the area this composite is about to paint? */
static bool media_background_matches(const Media* m, int vx, int vy, const BarAreas* areas,
                                     int rect_x0, int rect_y0, int rect_x1, int rect_y1,
                                     const Config* c)
{
    return m->_bg_valid &&
           m->_bg_vx     == vx    && m->_bg_vy     == vy    &&
           m->_bg_w      == rect_w(&areas->media) && m->_bg_h == rect_h(&areas->media) &&
           m->_bg_band.left  == areas->band.left  &&
           m->_bg_band.right == areas->band.right &&
           m->_bg_band.top   == areas->band.top   &&
           m->_bg_band.bottom == areas->band.bottom &&
           m->_bg_x0     == rect_x0 && m->_bg_y0   == rect_y0 &&
           m->_bg_x1     == rect_x1 && m->_bg_y1   == rect_y1 &&
           m->_bg_rgb[0] == c->display_bg[0] &&
           m->_bg_rgb[1] == c->display_bg[1] &&
           m->_bg_rgb[2] == c->display_bg[2];
}

/* The band every composite, the display background only when the rect, the area, the
   viewport or the display colour changed since this item last painted it: a new frame
   of a playing item writes inside the media rect and nothing else. */
static void paint_media_backdrop(Media* m, unsigned char* vb, int stride,
                                 int vx, int vy, const BarAreas* areas,
                                 int rect_x0, int rect_y0, int rect_x1, int rect_y1,
                                 const Config* c)
{
    paint_band(rect_bits(vb, stride, &areas->band), stride,
               rect_w(&areas->band), rect_h(&areas->band), c);

    if (media_background_matches(m, vx, vy, areas,
                                 rect_x0, rect_y0, rect_x1, rect_y1, c)) return;

    paint_area_background(rect_bits(vb, stride, &areas->media), stride,
                         rect_w(&areas->media), rect_h(&areas->media),
                         rect_x0 - areas->media.left, rect_y0 - areas->media.top,
                         rect_x1 - areas->media.left, rect_y1 - areas->media.top, c);
    record_media_background(m, vx, vy, areas,
                           rect_x0, rect_y0, rect_x1, rect_y1, c);
}

/* A vector paints from a raster of the whole media area: the buffer is
   window-sized and allocated once, the zoom decides only what the rasterizer
   puts into it. Pixels outside the media rect stay the display background. */
static bool composite_vector(Media* m, HDC dc, unsigned char* dst, int world_w, int world_h,
                             int* view_x, int* view_y, int client_w, int client_h,
                             const BarAreas* areas, const Config* c, bool loading,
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
    int x0 = ox > areas->media.left ? ox : areas->media.left;
    int y0 = oy > areas->media.top ? oy : areas->media.top;
    int rx1 = view.x1 + pane->x, ry1 = view.y1 + pane->y;
    int x1 = rx1 < areas->media.right ? rx1 : areas->media.right;
    int y1 = ry1 < areas->media.bottom ? ry1 : areas->media.bottom;

    paint_media_backdrop(m, vb, world_w, vx, vy, areas, x0, y0, x1, y1, c);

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

/* The Scintilla pane of a text item: hidden when it holds no document. The saved
   reading place is put back only once the pane has its on-screen size: a pane that
   is not laid out yet clamps the top line to its own height. */
void media_place_pane(Media* m, const PaneRect* pane)
{
    app_assert(m != NULL);
    if (m->_kind != KIND_TEXT) return;
    TextView* tv = &m->_textview;
    if (!textview_has_document(tv)) { textview_hide(tv); return; }
    textview_layout(tv, pane->x, pane->y, pane->w, pane->h);
    if (m->_text_pending) { m->_text_pending = false; restore_text_position(m); }
}

/* The "Loading..." text of a decode not yet on screen, centred in the pane it will
   fill. Not drawn while the decode is under the 10 ms mark, nor while the item's own
   media - as opposed to a preview of it - is on screen. */
void media_draw_loading(Media* m, HDC dc, const PaneRect* pane, int view_x, int view_y)
{
    app_assert(m != NULL);
    app_assert(pane != NULL);
    if (!dc || pane->w <= 0 || pane->h <= 0) return;
    if (!media_overlay_wanted(m)) return;
    media_overlay_draw_loading(m->_owner_window, dc, pane->w, pane->h,
                                 view_x + pane->x, view_y + pane->y);
}

/* The FFmpeg scaler flag matching the kernel this item's config picked. */
static int sws_flags_for(ScaleKernel kernel, int sw, int sh, int dw, int dh)
{
    if (kernel == KERNEL_NEAREST) return SWS_POINT;
    return (dw > sw || dh > sh) ? SWS_BILINEAR : SWS_AREA;
}

/* The planes of `fr` moved to source pixel (x0, y0). A subsampled chroma plane is
   half the width and half the height of the luma plane, so both its column and row
   offsets are shifted. */
static void frame_planes(const LibFFmpeg* ff, const AVFrame* fr, int x0, int y0,
                         uint8_t* src[4], int stride[4])
{
    const AVPixFmtDescriptor* desc = ff->av_pix_fmt_desc_get((enum AVPixelFormat)fr->format);
    int chroma_w = desc ? desc->log2_chroma_w : 0;
    int chroma_h = desc ? desc->log2_chroma_h : 0;

    for (int p = 0; p < 4; ++p) {
        if (!fr->data[p]) { src[p] = NULL; stride[p] = 0; continue; }
        int step = desc ? desc->comp[p].step : 1;
        int col  = p == 0 ? x0 : (x0 >> chroma_w);
        int row  = p == 0 ? y0 : (y0 >> chroma_h);
        src[p]    = fr->data[p] + (size_t)row * (size_t)fr->linesize[p] + (size_t)col * (size_t)step;
        stride[p] = fr->linesize[p];
    }
}

/* A video frame straight into the scene buffer: the part of the frame behind the
   clipped media rect is scaled to that rect in one pass and written as BGRA. */
static void composite_ffmpeg_frame(Media* m, const AVFrame* fr, unsigned char* vb, int world_w,
                                   const MediaRect* view, int x0, int y0, int x1, int y1,
                                   ScaleKernel kernel)
{
    LibFFmpeg* ff = ffmpeg_require();
    if (!ff) return;

    int sw = fr->width, sh = fr->height;
    if (sw <= 0 || sh <= 0 || view->dw <= 0 || view->dh <= 0) return;

    /* Source rows and columns belonging to the visible part of the media rect. */
    int sx0 = (int)((long long)(x0 - view->x0) * sw / view->dw);
    int sx1 = (int)(((long long)(x1 - view->x0) * sw + view->dw - 1) / view->dw);
    int sy0 = (int)((long long)(y0 - view->y0) * sh / view->dh);
    int sy1 = (int)(((long long)(y1 - view->y0) * sh + view->dh - 1) / view->dh);
    if (sx1 > sw) sx1 = sw;
    if (sy1 > sh) sy1 = sh;

    int cw = sx1 - sx0, ch = sy1 - sy0, dw = x1 - x0, dh = y1 - y0;
    if (cw <= 0 || ch <= 0) return;

    int flags = sws_flags_for(kernel, cw, ch, dw, dh);
    if (!m->_sws || m->_sws_src_w != cw || m->_sws_src_h != ch ||
        m->_sws_dst_w != dw || m->_sws_dst_h != dh ||
        m->_sws_fmt != (enum AVPixelFormat)fr->format || m->_sws_flags != flags) {
        if (m->_sws) ff->sws_freeContext(m->_sws);
        m->_sws = ff->sws_getContext(cw, ch, (enum AVPixelFormat)fr->format,
                                     dw, dh, AV_PIX_FMT_RGB32, flags, NULL, NULL, NULL);
        m->_sws_src_w = cw;  m->_sws_src_h = ch;
        m->_sws_dst_w = dw;  m->_sws_dst_h = dh;
        m->_sws_fmt   = (enum AVPixelFormat)fr->format;
        m->_sws_flags = flags;
        if (!m->_sws) { util_set_error("could not set up the frame converter"); return; }
    }

    uint8_t* src[4]; int src_stride[4];
    frame_planes(ff, fr, sx0, sy0, src, src_stride);

    uint8_t* out[1] = { vb + (size_t)y0 * (size_t)world_w * 4 + (size_t)x0 * 4 };
    int out_stride[1] = { world_w * 4 };

    ff->sws_scale(m->_sws, src, src_stride, 0, ch, out, out_stride);
}

bool media_composite(Media* m, HDC dc, unsigned char* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h,
                     const BarAreas* areas, const PaneRect* pane)
{
    app_assert(m != NULL);

    /* A text item decoded while it sat in the preload cache gets its Scintilla
       pane the first time it is painted. */
    open_deferred_document(m);

    /* The refinement belongs to the view being composited. A client with no media area
       paints nothing and must not leave the previous view's rows queued: they index
       a buffer that no longer has them. */
    media_refine_clear(&m->_refine);

    if (!dc || !dst || client_w <= 0 || client_h <= 0 ||
        world_w < client_w || world_h < client_h) return false;
    app_assert(areas != NULL);
    app_assert(pane != NULL);
    const Config* c = window_config(m->_owner_window);
    bool loading = media_overlay_wanted(m);

    if (m->_vec_ctx) {
        media_scene_reset(m);
        return composite_vector(m, dc, dst, world_w, world_h, view_x, view_y,
                                client_w, client_h, areas, c, loading, pane);
    }

    /* A text media is the pane: the composite fills the area it sits on and the
       pane's own pixels come from Scintilla. */
    if (media_kind(m) == KIND_TEXT && textview_has_document(&m->_textview)) {
        int vx = (world_w - client_w) / 2;
        int vy = (world_h - client_h) / 2;
        *view_x = vx; *view_y = vy;
        unsigned char* vb = dst + (size_t)vy * (size_t)world_w * 4 + (size_t)vx * 4;

        paint_media_backdrop(m, vb, world_w, vx, vy, areas, 0, 0, 0, 0, c);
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

        paint_media_backdrop(m, vb, world_w, vx, vy, areas, 0, 0, 0, 0, c);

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
        /* The render fallback paints this area itself: the background record no
           longer describes it. */
        m->_bg_valid = false;
        return false;
    }
    const Image* im = &m->_pixels;
    const AVFrame* fr = m->_video_frame;
    MediaRect view;
    int sw = fr ? fr->width : im->w;
    int sh = fr ? fr->height : im->h;

    /* A preview stands for the media it previews: the zoom is computed against
       the media's resolution and its pixels are sampled up into the rect that
       size and the zoom describe. Everything else - each entry of a
       multi-resolution icon included - is zoomed at the size of its own pixels. */
    int mw = (m->_preview && m->_preview_w > 0) ? m->_preview_w : sw;
    int mh = (m->_preview && m->_preview_h > 0) ? m->_preview_h : sh;

    transform_note_media(&m->_view, mw, mh, DISPLAY_LIMIT);
    transform_note_area(&m->_view, pane->w, pane->h);
    transform_rect(&m->_view, &view);

    /* view is pane-local: from here on it is in client coordinates. */
    int dw = view.dw, dh = view.dh;
    view.x0 += pane->x; view.y0 += pane->y;
    view.x1  = view.x0 + dw;
    view.y1  = view.y0 + dh;

    int x0 = view.x0 > areas->media.left ? view.x0 : areas->media.left;
    int y0 = view.y0 > areas->media.top ? view.y0 : areas->media.top;
    int x1 = view.x1 < areas->media.right ? view.x1 : areas->media.right;
    int y1 = view.y1 < areas->media.bottom ? view.y1 : areas->media.bottom;

    MediaBg bg;
    pane_background(c, m->_owner_window, &bg);

    ScaleSource source = SCALE_IMAGE;
    if (media_kind(m) == KIND_VIDEO)      source = SCALE_VIDEO;
    else if (media_is_animated(m))        source = SCALE_ANIMATION;

    ScaleKernel kernel = scale_method_for(c, source, sw, sh, view.dw, view.dh);

    int vx = *view_x, vy = *view_y;

    if (fr) {
        /* A video frame is scaled by FFmpeg into the scene buffer directly, so no
           scene of its own is cached: the visible rect is painted whole. */
        vx = (world_w - client_w) / 2;
        vy = (world_h - client_h) / 2;
        *view_x = vx; *view_y = vy;
        media_scene_reset(m);

        unsigned char* vb = dst + (size_t)vy * (size_t)world_w * 4 + (size_t)vx * 4;
        /* The frame writes inside the media rect and nowhere else: the band and the
           display background around it keep what this view last painted. */
        paint_media_backdrop(m, vb, world_w, vx, vy, areas, x0, y0, x1, y1, c);
        if (x1 > x0 && y1 > y0)
            composite_ffmpeg_frame(m, fr, vb, world_w, &view, x0, y0, x1, y1, kernel);
    } else {
        /* Averaging source pixels is the only step slow enough to be worth painting
           the nearest sample now and the exact average afterwards. The cell grid is
           never bigger than the media it came from. */
        bool refine = kernel == KERNEL_LINEAR && (view.dw < sw || view.dh < sh) &&
                      (long long)view.dw * (long long)view.dh <=
                      (long long)sw * (long long)sh;

        /* The viewport slides inside the world buffer while the media rect keeps its
           world position, so a pure shift of the view needs no recompositing over the
           part of the scene already drawn. */
        int shx = 0, shy = 0;
        bool slid = false;
        if (scene_matches(m, &view, im, &bg, kernel, refine, loading, client_w, client_h,
                          &areas->band, pane)) {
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
        m->_scene_kernel    = refine ? KERNEL_NEAREST : kernel;
        m->_scene_w         = client_w;
        m->_scene_h         = client_h;
        m->_scene_band      = areas->band;
        m->_scene_mx        = pane->x;
        m->_scene_my        = pane->y;
        m->_scene_mw        = pane->w;
        m->_scene_mh        = pane->h;
        m->_scene_bg_mode   = bg.mode;
        m->_scene_tile      = bg.tile;
        memcpy(m->_scene_bg, bg.rgb, 3);
        m->_scene_anchor_x = (long long)view.x0 + vx;
        m->_scene_anchor_y = (long long)view.y0 + vy;

        unsigned char* vb = dst + (size_t)vy * (size_t)world_w * 4 + (size_t)vx * 4;

        if (slid) {
            /* paint_exposed walks the media area, in area-local coordinates: the
               media rect keeps its world position, the area slides with the
               viewport. The band is not part of the area, so it is painted whole. */
            int ax = areas->media.left, ay = areas->media.top;
            view.x0 -= ax; view.y0 -= ay;

            paint_exposed(rect_bits(vb, world_w, &areas->media), world_w,
                          rect_w(&areas->media), rect_h(&areas->media), shx, shy,
                          c, im, &view, kernel, &bg,
                          x0 - ax, y0 - ay, x1 - ax, y1 - ay);
            paint_band(rect_bits(vb, world_w, &areas->band), world_w,
                       rect_w(&areas->band), rect_h(&areas->band), c);
            record_media_background(m, vx, vy, areas, x0, y0, x1, y1, c);
        } else {
            paint_media_backdrop(m, vb, world_w, vx, vy, areas, x0, y0, x1, y1, c);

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
    Media* m = media_create(owner_window, path, true);
    if (!m) return NULL;

    test_media_wait_loaded(m, 4000);
    while (media_poll(m)) {}
    return m;
}

const Image* test_media_image(Media* m)   { app_assert(m != NULL); return &m->_pixels; }

const Image* test_media_vector_raster(Media* m)
{
    app_assert(m != NULL);
    return media_is_vector(m) ? &m->_vec_raster : NULL;
}
MediaFormat  test_media_format(Media* m)  { app_assert(m != NULL); return m->_format; }

/* UTF-8 bytes of a text item's document: the pane's own when it has one, the
   document an item decoded in the preload cache is holding for it. */
size_t test_media_text_length(Media* m)
{
    app_assert(m != NULL);
    return m->_text.len;
}

int  test_media_frame_count(Media* m) { app_assert(m != NULL); return m->_frames; }
int  test_media_loops(Media* m)       { app_assert(m != NULL); return m->_loops; }

void test_media_image_size(Media* m, int* w, int* h)
{
    app_assert(m != NULL);
    int vw, vh;
    if (m->_video_frame)      vw = m->_video_frame->width,  vh = m->_video_frame->height;
    else if (media_is_vector(m)) { vw = m->_vec_w; vh = m->_vec_h; }
    else                      { vw = m->_pixels.w; vh = m->_pixels.h; }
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
    return test_loader_wait_terminal(&m->_loader, timeout_ms);
}

bool test_media_loading(Media* m)
{
    app_assert(m != NULL);
    return !loader_idle(&m->_loader);
}

bool test_media_displayed_is_preview(Media* m) { app_assert(m != NULL); return m->_preview; }
#endif // !WITHOUT_TESTS
