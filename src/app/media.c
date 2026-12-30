#include "definc.h"
#include "application_windows.h"

#include "media.h"

#include <string.h>

#include "window.h"
#include "render.h"
#include "ui_bar.h"
#include "input.h"
#include "config.h"
#include "util.h"
#include "image.h"
#include "gpu.h"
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

#include "media_priv.h"


static Media* media_new(Window* owner_window)
{
    Media* m = (Media*)malloc(sizeof(Media));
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
 * into the pane. Nothing is written or read for a file the store cannot name. */
static void note_text_position(Media* m)
{
    TextView* tv = &m->_textview;
    PosStore* store = window_posstore(m->_owner_window);
    if (!store || !m->_path || !textview_has_document(tv)) return;

    posstore_save_text(store, m->_path, textview_top_line(tv));
}

void restore_text_position(Media* m)
{
    TextView* tv = &m->_textview;
    PosStore* store = window_posstore(m->_owner_window);
    if (!store || !m->_path || !textview_has_document(tv)) return;

    int top_line = 0;
    if (posstore_load_text(store, m->_path, &top_line))
        textview_set_top_line(tv, top_line);
}

/* Remember where this item's playback or reading stopped: the offset a video or
 * animation sits at, the top line of a text document. */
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

/* The layer visibility this item leaves behind: stored when it differs from the
 * file's own, forgotten when it came back to it. An item whose layers were never
 * touched writes nothing. */
void media_remember_layers(Media* m)
{
    app_assert(m != NULL);
    if (!m->_layers_dirty) return;

    PosStore* store = m->_owner_window ? window_posstore(m->_owner_window) : NULL;
    if (!store || !m->_path) return;

    if (media_layers_differ_from_file(m))
        posstore_save_layers(store, m->_path, m->_layers, m->_layer_count);
    else
        posstore_delete_layers(store, m->_path);
}

/* Retire everything the item currently holds, leaving the object usable. Private
 * to media.c: the self-test suite reaches it through test_media_clear. */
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
         * once the decode thread has let go of it too. */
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
     * the item only holds a view of one of them. A decoded still's buffer is the
     * item's own. */
    m->_video_frame = NULL;
    if (m->_sws) {
        LibFFmpeg* ff = ffmpeg_require();
        if (ff) ff->sws_freeContext(m->_sws);
        m->_sws = NULL;
        DBG_memset(&m->_sws_src_w, sizeof m->_sws_src_w);
        DBG_memset(&m->_sws_src_h, sizeof m->_sws_src_h);
        DBG_memset(&m->_sws_dst_w, sizeof m->_sws_dst_w);
        DBG_memset(&m->_sws_dst_h, sizeof m->_sws_dst_h);
        DBG_memset(&m->_sws_fmt,   sizeof m->_sws_fmt);
        DBG_memset(&m->_sws_flags, sizeof m->_sws_flags);
    }
    image_clear(&m->_pixels);
    media_drop_picture(m);
    image_clear(&m->_vec_raster);
    if (m->_vec_ctx) {
        if (m->_handler) m->_handler->close(m->_vec_ctx);
        m->_vec_ctx = NULL;
        DBG_memset(&m->_vec_w, sizeof m->_vec_w);
        DBG_memset(&m->_vec_h, sizeof m->_vec_h);
    }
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

/* The layers of the item's picture. They belong to the item, not to the pixels:
 * a preview stage carries none, so the visibility the user chose survives it. */
static void media_set_layers(Media* m, LayerState* layers, int count)
{
    app_assert(m != NULL);
    loader_layers_free(m->_layers, m->_layer_count);
    m->_layers      = layers;
    m->_layer_count = layers ? count : 0;
}

/* The watch callback of an item's file, running on the watch thread of that
 * file's directory: the notification becomes a message to the window the item
 * is shown in. */
static void media_watch_notice(void* cookie, WatchAction action, const char* path)
{
    Media* m = (Media*)cookie;
    HWND hwnd = window_handle(m->_owner_window);
    if (hwnd) gle_warnif(!app_PostMessageW(window_app(m->_owner_window), hwnd, WM_CHANGE_WATCH, (WPARAM)action, (LPARAM)heap_strdup(path)));
}

Media* media_create(Window* owner_window, const char* path, bool displayed,
                    const Media* inherit_from)
{
    app_assert(owner_window != NULL);
    app_assert(path != NULL);
    app_assert(path[0] != '\0');

    Media* m = media_new(owner_window);
    if (!m) { util_set_error("out of memory"); return NULL; }

    /* The view and the layer visibility of the object this one replaces are set
     * before its decode starts, so the first picture it reads is composed the way
     * the screen already shows it. */
    if (inherit_from) media_inherit_view(m, inherit_from);

    /* The file is registered with its directory's watch before the decode starts,
     * so a change while the loader thread is reading it is noticed. */
    if (window_config(m->_owner_window)->watch_changes)
        m->_watch = watch_manager_add(window_change_manager(owner_window), path,
                                      media_watch_notice, m);

    /* The loader thread sniffs the file and decides how it is served: a video is
     * decoded and played by that thread, anything else by a format handler. An
     * item that starts out in the preload cache is never painted, so its pane and
     * pump stay unmade. */
    if (!loader_thread_init(&m->_loader, m, owner_window, path, displayed)) {
        media_destroy(m);
        return NULL;
    }

    return m;
}

void media_destroy(Media* media)
{
    app_assert(media != NULL);

    /* Where playback or reading stopped is recorded here, while the window and its
     * store are still there: the playback objects may be closed by the loader thread
     * long after this one is gone. */
    media_remember_position(media);
    media_remember_layers(media);

    /* The playback of a video keeps running with the app alone from here on. */
    Video* video = media_video(media);
    if (video) video_detach_window(video);

    /* The item releases its view of the frames before the thread that owns them
     * stops: for a video the pixels belong to the playback object the loader
     * destroys. */
    media_clear(media);

    if (media->_watch) {                    /* its file stops being watched */
        watch_manager_remove(window_change_manager(media->_owner_window), media->_watch);
        media->_watch = NULL;
    }
    media_refine_fini(&media->_refine);   /* the cached cells go with the item */
    media_overlay_fini(&media->_overlay); /* the buttons go with the item */

    /* A NULL owner window says the same thing as the emptied parts around it:
     * everything but `_loader` is gone and the item belongs to its loader thread. */
    media->_owner_window = NULL;

    /* A worker still running its decode reads the item's layer list: the layers
     * and the storage go with it, and it releases them when its last body ends.
     * The calling thread never waits for a decode. */
    if (loader_take_media(&media->_loader, media)) return;

    media_set_layers(media, NULL, 0);     /* the layer list goes with the item */
    loader_thread_fini(&media->_loader);
    free(media);
}

/* The storage of an item the calling thread has already emptied, released by the
 * loader thread that was still running its decode. Its layer list is the last
 * thing a decode of this item can still read. */
void media_release(Media* media)
{
    app_assert(media != NULL);
    loader_layers_free(media->_layers, media->_layer_count);
    media->_layers      = NULL;
    media->_layer_count = 0;
    free(media);
}

/* ---------------------------------------------------------------- observables
 * Each takes the item it is asked about. */

const char*  media_current_path(Media* m) { app_assert(m != NULL); return m->_path; }
MediaKind    media_kind(Media* m)         { app_assert(m != NULL); return m->_kind; }
const char*  media_error_text(Media* m)   { app_assert(m != NULL); return error_get(m->_error); }
bool media_has_pixels(Media* m)   /* something is on screen: pixels, a device
                                   * picture or a video frame */
{
    app_assert(m != NULL);
    return image_is_valid(&m->_pixels) || m->_picture != NULL || m->_video_frame != NULL;
}

/* The item takes over `picture`; the caller must set its own pointer to NULL. */
void media_show_picture(Media* m, GpuRenderer* gpu, GpuPicture* picture)
{
    app_assert(m != NULL);
    media_take_picture(m, gpu, picture);
}

/* The picture the item shows, borrowed: the item owns it. */
const GpuPicture* media_picture(Media* m)
{
    app_assert(m != NULL);
    return m->_picture;
}

/* A file whose decode failed shows its error text, not media: there is nothing
 * to pan or zoom in that state. */
bool media_can_display(Media* m) { app_assert(m != NULL); return m->_path && error_get(m->_error)[0] == 0; }

/* Something this item painted is on screen: a picture, a video frame, a vector
 * raster, a text pane, or the error text that replaced them. An item whose
 * decode is still in flight - a video container opened but whose first frame has
 * not been taken - holds nothing, so its pane stays with the media before it. */
bool media_item_present(Media* m)
{
    app_assert(m != NULL);
    if (error_get(m->_error)[0]) return true;
    if (media_has_pixels(m))     return true;
    if (m->_vec_ctx)             return true;
    return m->_kind == KIND_TEXT && textview_has_document(&m->_textview);
}

/* A handler walks frames only if it can; the frame count of a file the loader
 * cannot seek is discovered while it is read, so it starts at 0. A video has
 * successive frames as long as its decoder came up. */
bool media_is_animated(Media* m)
{
    app_assert(m != NULL);
    Video* video = media_video(m);
    return media_anim(m) != NULL || (video != NULL && video_ready(video));
}
bool media_is_vector(Media* m)   { app_assert(m != NULL); return m->_vec_ctx != NULL; }

/* The size the media's own picture has: the decoded frame, the natural extent of a
 * vector drawing, or the resolution a preview stands for. 0/0 while nothing has
 * been decoded. */
void media_natural_size(Media* m, int* w, int* h)
{
    app_assert(m != NULL);

    int vw = 0, vh = 0;
    if (m->_video_frame)  { vw = m->_video_frame->width;  vh = m->_video_frame->height; }
    else if (m->_vec_ctx) { vw = m->_vec_w;               vh = m->_vec_h; }
    else if (m->_preview && m->_preview_w > 0 && m->_preview_h > 0)
                          { vw = m->_preview_w;           vh = m->_preview_h; }
    else if (m->_picture) { vw = gpu_picture_width(m->_picture); vh = gpu_picture_height(m->_picture); }
    else                  { vw = m->_pixels.w;           vh = m->_pixels.h; }

    if (w) *w = vw;
    if (h) *h = vh;
}

/* Does this item's stage carry a sequence? The frame count says so, or the
 * handler can walk frames while the count is still unknown (a sequential read).
 * Used before playback exists, unlike media_is_animated. */
static bool media_frames_advance(const Media* m)
{
    app_assert(m != NULL);
    return m->_frames > 1 || (m->_frames == 0 && loader_is_animated(m->_handler));
}

Transform*      media_view(Media* m)      { app_assert(m != NULL); return &m->_view; }

/* The zoom, the pan and the zoom rule of the object this one replaces: a file
 * read again displays exactly as it did. */
void media_inherit_view(Media* m, const Media* replaced)
{
    app_assert(m != NULL);
    if (!replaced) return;
    transform_copy(&m->_view, &replaced->_view);
    m->_inherited = true;

    /* A list the item already holds came from its own decode: its pixels are
     * composed with it, so a visibility taken over afterwards would not match. */
    if (!m->_layers && replaced->_layers) {
        LayerState* copy = (LayerState*)calloc((size_t)replaced->_layer_count, sizeof(LayerState));
        if (copy) {
            for (int i = 0; i < replaced->_layer_count; ++i)
                copy[i].visible = replaced->_layers[i].visible;
            m->_layers      = copy;
            m->_layer_count = replaced->_layer_count;
        }
    }
}

int media_layer_count(Media* m)
{
    app_assert(m != NULL);
    return m->_layer_count;
}

const char* media_layer_name(Media* m, int index)
{
    app_assert(m != NULL);
    if (index < 0 || index >= m->_layer_count) return NULL;
    return m->_layers[index].name;
}

bool media_layer_visible(Media* m, int index)
{
    app_assert(m != NULL);
    if (index < 0 || index >= m->_layer_count) return false;
    return m->_layers[index].visible;
}

/* Flip one layer. false when the index names no layer of this item. */
bool media_toggle_layer(Media* m, int index)
{
    app_assert(m != NULL);
    if (index < 0 || index >= m->_layer_count) return false;
    m->_layers[index].visible = !m->_layers[index].visible;
    m->_layers_dirty = true;
    return true;
}

const LayerState* media_layer_request(Media* m, int* out_count)
{
    app_assert(m != NULL);
    app_assert(out_count != NULL);
    *out_count = m->_layer_count;
    return m->_layers;
}

/* The item takes over a layer array a decode of it reported. */
void media_take_layers(Media* m, LayerState* layers, int count)
{
    app_assert(m != NULL);
    media_set_layers(m, layers, count);
}

/* Every layer back to the visibility the file gives. True when at least one of
 * them was painted differently: only then is there something to recompose. */
bool media_layers_put_back(Media* m)
{
    app_assert(m != NULL);

    bool changed = false;
    for (int i = 0; i < m->_layer_count; ++i) {
        if (m->_layers[i].visible == m->_layers[i].file_visible) continue;
        m->_layers[i].visible = m->_layers[i].file_visible;
        changed = true;
    }
    if (changed) m->_layers_dirty = true;
    return changed;
}

/* true when layer `index` of this item is composited differently than the file
 * describes it. */
bool media_layer_differs(Media* m, int index)
{
    app_assert(m != NULL);
    if (index < 0 || index >= m->_layer_count) return false;
    return m->_layers[index].visible != m->_layers[index].file_visible;
}

/* true when any layer of this item is composited differently than the file
 * describes it. */
bool media_layers_differ_from_file(Media* m)
{
    app_assert(m != NULL);
    for (int i = 0; i < m->_layer_count; ++i)
        if (m->_layers[i].visible != m->_layers[i].file_visible) return true;
    return false;
}

/* The visibility an item coming back on screen composes with: the state stored
 * for the file when there is one, the visibility it already carries when there is
 * none. With remembering switched off, every layer comes back to the visibility
 * the file itself gives. True when a layer changed, so a recompose is due. */
bool media_layers_restore(Media* m)
{
    app_assert(m != NULL);
    if (m->_layer_count <= 0) return false;

    Config* cfg = m->_owner_window ? window_config(m->_owner_window) : NULL;
    if (!cfg || !posstore_wants_layer_states(cfg)) return media_layers_put_back(m);

    PosStore* store = window_posstore(m->_owner_window);
    LayerVis saved = { NULL, 0 };
    if (!store || !m->_path || !posstore_load_layers(store, m->_path, &saved))
        return false;

    bool changed = false;
    for (int i = 0; i < m->_layer_count; ++i) {
        bool want = (i < saved.count) ? saved.visible[i] : m->_layers[i].file_visible;
        if (m->_layers[i].visible == want) continue;
        m->_layers[i].visible = want;
        changed = true;
    }
    free(saved.visible);

    if (changed) m->_layers_dirty = true;
    return changed;
}

/* Recompose this item's picture with `want` (NULL: what the file gives): the
 * context its decoder left open is driven again on its loader thread. An
 * animated item takes the visibility into its playback, which reads the frames
 * again with it. */
bool media_recompose(Media* m, const LayerState* want, int count)
{
    app_assert(m != NULL);

    Anim* anim = media_anim(m);
    if (anim) {
        anim_set_layers(anim, want, count);
        return true;
    }
    return loader_recompose(&m->_loader, want, count);
}
MediaOverlay*   media_overlay(Media* m)   { app_assert(m != NULL); return &m->_overlay; }
LoaderThread*   media_loader(Media* m)    { app_assert(m != NULL); return &m->_loader; }
TextView*       media_textview(Media* m)  { app_assert(m != NULL); return m->_kind == KIND_TEXT ? &m->_textview : NULL; }
MediaRefine*    media_refine(Media* m)    { app_assert(m != NULL); return &m->_refine; }

/* The playback object of the item: only the UI thread writes `_anim`, so
 * `media_anim` - the UI thread's handle - reads it plainly and hands out no
 * reference. A caller on another thread takes one through `media_anim_ref`, and
 * every write of the pointer goes under `_anim_lock`. */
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
 * thread owns it. */
Video* media_video(Media* m)   { app_assert(m != NULL); return loader_video(&m->_loader); }

void media_scene_reset(Media* m)
{
    app_assert(m != NULL);
    m->_scene_valid = false;
    DBG_memset(&m->_scene_px,        sizeof m->_scene_px);
    DBG_memset(&m->_scene_gen,       sizeof m->_scene_gen);
    DBG_memset(&m->_scene_dw,        sizeof m->_scene_dw);
    DBG_memset(&m->_scene_dh,        sizeof m->_scene_dh);
    DBG_memset(&m->_scene_kernel,    sizeof m->_scene_kernel);
    DBG_memset(&m->_scene_w,         sizeof m->_scene_w);
    DBG_memset(&m->_scene_h,         sizeof m->_scene_h);
    DBG_memset(&m->_scene_band,      sizeof m->_scene_band);
    DBG_memset(&m->_scene_mx,        sizeof m->_scene_mx);
    DBG_memset(&m->_scene_my,        sizeof m->_scene_my);
    DBG_memset(&m->_scene_mw,        sizeof m->_scene_mw);
    DBG_memset(&m->_scene_mh,        sizeof m->_scene_mh);
    DBG_memset(&m->_scene_bg_mode,   sizeof m->_scene_bg_mode);
    DBG_memset(&m->_scene_tile,      sizeof m->_scene_tile);
    DBG_memset(&m->_scene_bg,        sizeof m->_scene_bg);
    DBG_memset(&m->_scene_anchor_x,  sizeof m->_scene_anchor_x);
    DBG_memset(&m->_scene_anchor_y,  sizeof m->_scene_anchor_y);
}

void media_background_reset(Media* m)
{
    app_assert(m != NULL);
    m->_bg_valid = false;
    DBG_memset(&m->_bg_w,     sizeof m->_bg_w);
    DBG_memset(&m->_bg_h,     sizeof m->_bg_h);
    DBG_memset(&m->_bg_band,  sizeof m->_bg_band);
    DBG_memset(&m->_bg_vx,    sizeof m->_bg_vx);
    DBG_memset(&m->_bg_vy,    sizeof m->_bg_vy);
    DBG_memset(&m->_bg_x0,    sizeof m->_bg_x0);
    DBG_memset(&m->_bg_y0,    sizeof m->_bg_y0);
    DBG_memset(&m->_bg_x1,    sizeof m->_bg_x1);
    DBG_memset(&m->_bg_y1,    sizeof m->_bg_y1);
    DBG_memset(&m->_bg_rgb,   sizeof m->_bg_rgb);
}

/* The frame on screen is new: everything keyed on those pixels is stale. The
 * composite that follows uses the fresh pixels. */
void media_frame_changed(Media* m)
{
    app_assert(m != NULL);
    ++m->_content_gen;
}

/* ---------------------------------------------------------- stage harvest */

/* Does the stage bring a picture, a pane or a message of its own? One that
 * carries nothing but geometry - the container a video opened before its first
 * frame was taken - brings none. */
static bool stage_has_content(const MediaStage* s)
{
    app_assert(s != NULL);
    return image_is_valid(&s->pixels) || s->gpu_picture != NULL || s->ctx != NULL ||
           s->text.data != NULL      || s->error != NULL;
}

/* The stage's path, error text and pixel buffer become the item's: the buffers
 * move, they are not copied. */
static void media_apply_stage(Media* m, MediaStage* s)
{
    app_assert(m != NULL);
    app_assert(s != NULL);
    /* A preview promoted to the full media keeps its view and playback state;
     * the item's first stage starts at the configured default zoom. */
    bool first_stage = m->_path == NULL;
    Anim* previous = media_anim(m);
    bool was_playing = (previous && anim_active(previous)) ? anim_playing(previous)
                                                          : window_config(m->_owner_window)->autoplay;

    /* A geometry-only stage leaves whatever is on screen untouched: only its
     * numbers are recorded. */
    bool has_content = stage_has_content(s);
    if (has_content) media_clear(m);

    m->_path    = s->path;  s->path = NULL;
    m->_error   = s->error; s->error = NULL;

    /* A stage with no picture of its own - the container a video opened - keeps
     * the item's pixels: the preview the pane is showing survives it. */
    if (image_is_valid(&s->pixels)) {
        m->_pixels  = s->pixels;
        image_init(&s->pixels, window_app(m->_owner_window));
    }
    if (s->gpu_picture) {
        /* The decode thread put the picture on the device; the item takes over
         * the picture it owns. */
        media_take_picture(m, s->gpu, s->gpu_picture);
        s->gpu_picture = NULL;
        s->gpu         = NULL;
    }

    m->_format   = s->format;
    m->_kind     = s->kind;
    m->_handler  = s->loader;
    if (m->_kind == KIND_TEXT && s->text.data) {
        if (!loader_displayed(&m->_loader)) {
            /* The item is only in the preload cache: its document is held here
             * until the pane is made, when the item is first painted. */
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

    /* The layers the decode composed come with the stage; a preview carries none. */
    if (s->layers) {
        media_set_layers(m, s->layers, s->layer_count);
        s->layers      = NULL;
        s->layer_count = 0;
    }

    /* A preview stage carries the media's geometry without its pixels. */
    int pw = 0, ph = 0;
    if (m->_picture) { pw = gpu_picture_width(m->_picture); ph = gpu_picture_height(m->_picture); }
    m->_preview_w = s->info.width  > 0 ? s->info.width  : pw;
    m->_preview_h = s->info.height > 0 ? s->info.height : ph;

    if (s->ctx && m->_handler && m->_handler->raster) {
        m->_vec_ctx = s->ctx;  s->ctx = NULL;
        m->_vec_w   = s->info.width;
        m->_vec_h   = s->info.height;
    }

    if (first_stage) {
        /* A rebuilt object keeps the view of the one it replaces; an item that
         * has never been on screen starts at the configured default zoom for the
         * class the stage identified. */
        if (m->_inherited) m->_inherited = false;
        else {
            ZoomMode mode = config_default_zoom(window_config(m->_owner_window),
                                                m->_kind, media_frames_advance(m));
            transform_reset(&m->_view, mode);
        }
        ui_bar_restart_play_state(window_bar(m->_owner_window));
    }

    /* The object is published before the pump it wakes can reach it. */
    AcquireSRWLockExclusive(&m->_anim_lock);
    m->_anim = anim_create(m, s, &m->_pixels, m->_owner_window, was_playing);
    ReleaseSRWLockExclusive(&m->_anim_lock);
}

/* A text item decoded in the preload cache keeps its document here instead of a
 * pane; the pane is made when the item is put on screen. */
void open_deferred_document(Media* m)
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
 * the screen before it decodes; the cursor landing on it puts it back: the
 * document it held in place of a pane gets one, and the records of the scene it
 * last painted are dropped - the composite buffer holds another unit's pixels. */
void media_set_displayed(Media* m, bool displayed)
{
    app_assert(m != NULL);
    loader_set_displayed(&m->_loader, displayed);
    if (!displayed) {
        /* The pane belongs to the screen the item left; its document stays in the
         * object until the cursor comes back. So do its error-view controls: they
         * belong to the display area this item no longer paints. */
        if (m->_kind == KIND_TEXT) textview_unplace(&m->_textview);
        media_overlay_hide_error_buttons(&m->_overlay);
        return;
    }

    open_deferred_document(m);

    /* An item taken out of a slot comes back with the view it built while it sat
     * there: the cursor landing on it starts it at the configured default zoom. */
    transform_reset(&m->_view, config_default_zoom(window_config(m->_owner_window), m->_kind, media_frames_advance(m)));

    media_scene_reset(m);
    media_background_reset(m);
}

bool media_is_displayed(Media* m)
{
    app_assert(m != NULL);
    return loader_displayed(&m->_loader);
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
 * from the playback object the loader thread runs. */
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

/* The display time inside the file of the frame this item's playback has queued
 * for the screen, -1 when nothing is queued. */
int media_next_frame_ms(Media* m)
{
    app_assert(m != NULL);

    Video* video = media_video(m);
    if (video) return video_next_frame_ms(video);

    return -1;   /* an animation steps by whole milliseconds: its own dwell decides */
}

/* Feed `delta_ms` of elapsed time to the playback: the position moves and the
 * decode of the frame that time asks for is started. */
void media_tick(Media* m, int delta_ms)
{
    app_assert(m != NULL);

    Video* video = media_video(m);
    if (video) { video_tick(video, delta_ms); return; }

    Anim* anim = media_anim(m);
    if (anim) anim_tick(anim, delta_ms);
}


/* Move the item's run: `position` is the unit its seek bar counts in - a video's
 * milliseconds, an animation's frame index. false when the item has no run. */
bool media_seek(Media* m, int position)
{
    app_assert(m != NULL);

    Video* video = media_video(m);
    if (video) video_seek(video, position);
    else {
        Anim* anim = media_anim(m);
        if (!anim) return false;
        anim_seek(anim, position);
    }

#ifndef WITHOUT_TESTS
    m->_seek_count++;
#endif
    return true;
}

/* The same jump, measured in milliseconds of the run. */
bool media_seek_ms(Media* m, int ms)
{
    app_assert(m != NULL);

    Video* video = media_video(m);
    if (video) video_seek(video, ms);
    else {
        Anim* anim = media_anim(m);
        if (!anim) return false;
        anim_seek_ms(anim, ms);
    }

#ifndef WITHOUT_TESTS
    m->_seek_count++;
#endif
    return true;
}

/* Where the item's run sits, in milliseconds; -1 when it has none. */
int media_position_ms(Media* m)
{
    app_assert(m != NULL);

    Video* video = media_video(m);
    if (video) return video_position_ms(video);

    Anim* anim = media_anim(m);
    return anim ? anim_frame_offset_ms(anim) : -1;
}


#ifndef WITHOUT_TESTS
/* Drop the current item: pixels, error text, pane, playback. A harness call on a
 * pipeline that holds no item does nothing. */
void test_media_clear(Media* media) { if (media) media_clear(media); }

/* How many seeks this item's run has taken. */
int test_media_seek_count(Media* m) { app_assert(m != NULL); return m->_seek_count; }

/* The item, with its decode waited for and its stages applied. */
Media* test_media_create(Window* owner_window, const char* path)
{
    Media* m = media_create(owner_window, path, true, NULL);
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
 * document an item decoded in the preload cache is holding for it. */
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
 * state event; timeout_ms bounds the wait. */
bool test_media_wait_loaded(Media* m, int timeout_ms)
{
    app_assert(m != NULL);
    return test_loader_wait_terminal(&m->_loader, timeout_ms);
}

bool test_media_loading(Media* m)
{
    app_assert(m != NULL);
    return !test_loader_idle(&m->_loader);
}

bool test_media_displayed_is_preview(Media* m) { app_assert(m != NULL); return m->_preview; }
#endif // !WITHOUT_TESTS
