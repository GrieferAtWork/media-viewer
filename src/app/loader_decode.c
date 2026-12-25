#include "definc.h"

#include "loaderthread_priv.h"
#include "window.h"

#include <string.h>
#include <stdlib.h>

#include "config.h"
#include "application.h"
#include "util.h"
#include "mediatype.h"
#include "loader.h"
#include "media.h"
#include "image.h"
#include "video.h"
#include "thumbcache.h"
#include "posstore.h"

/* --------------------------------------------------------------------------
   The decode: the file the worker sniffs, the preview stages it hands over, the
   format-handler decode, and the worker body that decodes a video container.
   -------------------------------------------------------------------------- */

/* ----------------------------------------------------------- decode state */

/* How long a decode must be in flight before it arms the "Loading..." overlay. */
static int overlay_delay_ms(LoaderThread* loader)
{
    Config* cfg = app_config(loader->_app);
    int ms;
    config_rlock(cfg);
    ms = cfg->loading_overlay_ms;
    config_runlock(cfg);
    return ms;
}

/* One unit of work of the decode: true when it is no longer wanted. Passing this
   check is also how the "Loading..." overlay mark is noticed: the timer is read
   inside the decode, never by a poll or a sleeping thread. */
static void arm_overlay_if_due(LoaderThread* loader, bool armed, long long started)
{
    if (armed) return;
    if (loader_now_ms(loader) - started < overlay_delay_ms(loader)) return;

    AcquireSRWLockExclusive(&loader->_lock);
    /* Only an item on screen can arm the overlay: a cached decode shows
       nothing, so it never has one. */
    if (loader->_displayed && !loader->_overlay_armed) {
        loader->_overlay_armed = true;
        loader_nudge_locked(loader, LOADER_NUDGE_OVERLAY);
        ReleaseSRWLockExclusive(&loader->_lock);
        gle_warnif(!SetEvent(loader->_state_event));
    } else {
        ReleaseSRWLockExclusive(&loader->_lock);
    }
}

bool loader_decode_cancel(LoaderThread* loader)                                 // [lock]
{
    app_assert(loader != NULL);

    for (;;) {
        AcquireSRWLockExclusive(&loader->_lock);
        bool stop  = loader->_stop_requested || loader->_abandoned;
        bool armed = loader->_overlay_armed;
        long long started = loader->_started_ms;
#ifndef WITHOUT_TESTS
        HANDLE gate = loader->_hold_gate;
        bool held = loader->_held;
        if (held && loader->_hold_passes > 0) {
            loader->_hold_passes--;
            ReleaseSRWLockExclusive(&loader->_lock);
            return false;
        }
#endif // !WITHOUT_TESTS
        ReleaseSRWLockExclusive(&loader->_lock);

        if (stop) return true;

        arm_overlay_if_due(loader, armed, started);

#ifndef WITHOUT_TESTS
        /* A held decode sits at this boundary. A step lets one unit of work
           through; a release or an abandon opens the gate for good. The overlay
           mark is reached while the decode sits. */
        if (held && gate) {
            long long elapsed = loader_now_ms(loader) - started;
            long long delay   = overlay_delay_ms(loader);
            DWORD wait = (delay > elapsed) ? (DWORD)(delay - elapsed) : INFINITE;
            gle_warnif(!SetEvent(loader->_hold_sitting));
            DWORD r = WaitForSingleObject(gate, wait);
            gle_warnif(r == WAIT_FAILED);
            continue;
        }
#endif // !WITHOUT_TESTS
        return false;
    }
}

/* The decode's cancellation check: it runs on the loader thread while that decode
   is in flight. */
bool decode_cancel(void* cookie)
{
    DecodeCookie* c = (DecodeCookie*)cookie;
    return loader_decode_cancel(c->loader);
}

static void mark_first_frame_ready(LoaderThread* loader)
{
    AcquireSRWLockExclusive(&loader->_lock);
    if (loader->_first_frame_ready) { ReleaseSRWLockExclusive(&loader->_lock); return; }
    loader->_first_frame_ready = true;
    ReleaseSRWLockExclusive(&loader->_lock);

    if (loader->_first_frame_event) gle_warnif(!SetEvent(loader->_first_frame_event));
    gle_warnif(!SetEvent(loader->_state_event));
}

/* ---------------------------------------------------------------- cached preview
   Whatever the shell thumbnail cache holds for the file - never a freshly
   extracted one - is published as a preview stage, exactly like an embedded
   thumbnail. `natural` is the media's geometry when it is already known: the
   picture stands for the media it previews and is sampled up to that size.
   Without it the preview is displayed at its own size until the stage carrying
   the real geometry lands. Nothing happens when the cache has nothing. */
static void publish_cached_preview(LoaderThread* loader, LoaderWorker* worker,
                                   MediaFormat format, MediaKind kind,
                                   const LoaderInfo* natural)
{
    app_assert(loader != NULL);
    app_assert(worker != NULL);

    Image thumb;
    image_init(&thumb, loader->_app);
    if (!thumbcache_lookup(loader->_app, loader->_path,
                           &worker->_sta, &thumb)) return;

    LoaderInfo info;
    memset(&info, 0, sizeof(info));
    info.width  = (natural && natural->width  > 0) ? natural->width  : thumb.w;
    info.height = (natural && natural->height > 0) ? natural->height : thumb.h;
    /* The picture is one frame, the media it stands for is not: the handler's
       counts travel with the stage. */
    info.frames = natural ? natural->frames : 1;
    info.loops  = natural ? natural->loops  : 1;

    MediaStage s;
    memset(&s, 0, sizeof(s));
    s.is_thumbnail = true;
    s.path         = heap_strdup(loader->_path);
    s.pixels       = thumb;      /* the stage owns the buffer from here on */
    s.format       = format;
    s.kind         = kind;
    s.info         = info;

    loader_take_device(loader);
    AcquireSRWLockExclusive(&loader->_lock);
    publish_stage_locked(loader, &s);
    loader->_preview_published = true;
    loader_nudge_locked(loader, LOADER_NUDGE_STAGE);
    ReleaseSRWLockExclusive(&loader->_lock);
    gle_warnif(!SetEvent(loader->_state_event));
}

/* A handler that hands its embedded preview to the loader as soon as it has
   one. The preview becomes a stage; the full media follows it. */
typedef struct SinkCookie {
    LoaderThread*     loader;    /* [0..1] the loader a stage is handed to */
    const char*       path;      /* [1..1] [const] the file being decoded */
    MediaFormat       format;
    MediaKind         kind;
    const Loader*     handler;   /* [1..1] [const] the handler that opened it */
    const LoaderInfo* info;      /* [1..1] [const] what that handler reported */
    bool              publish;   /* false: a synchronous caller keeps no stages */
} SinkCookie;

static void preview_sink(void* cookie, Image* thumb)
{
    SinkCookie* c = (SinkCookie*)cookie;
    app_assert(c != NULL);

    if (!image_is_valid(thumb)) {
        if (thumb) image_fini(thumb);
        return;
    }

    if (!c->publish) { image_fini(thumb); return; }

    MediaStage s;
    memset(&s, 0, sizeof(s));
    image_init(&s.pixels, c->loader->_app);
    s.is_thumbnail = true;
    s.path         = heap_strdup(c->path);
    s.pixels       = *thumb;      /* the sink owns the buffer from here on */
    image_init(thumb, c->loader->_app);
    s.format       = c->format;
    s.kind         = c->kind;
    s.loader       = c->handler;
    if (c->info)   s.info = *c->info;

    /* The stage is in the queue before the preview is marked delivered: a waiter
       that sees the preview therefore also finds the pixels. */
    publish_stage(c->loader, &s);

    AcquireSRWLockExclusive(&c->loader->_lock);
    c->loader->_preview_published = true;
    ReleaseSRWLockExclusive(&c->loader->_lock);
    gle_warnif(!SetEvent(c->loader->_state_event));
}

/* Decode one file on the calling thread: route, open, load, take frame 0. The
   probe is the item's own sniff of the file and its open handle: the file is not
   opened again here. The stage owns whatever the decode produced; a bad file's
   stage carries the handler's description. Return: 1 pixels, 0 error, -1 cancelled. */
int decode_media(Config* cfg, Application* app, const char* path, MediaProbe* probe, MediaStage* out,
                 CancelCheckFn cancel, void* cancel_cookie, bool publish_preview)
{
    app_assert(path != NULL);
    app_assert(probe != NULL);
    app_assert(app != NULL);

    memset(out, 0, sizeof(*out));
    image_init(&out->pixels, app);

    if (!path || !path[0]) {
        out->error = heap_strdup("no media file was given");
        return 0;
    }
    out->path = heap_strdup(path);

    /* The sniff failed: the file could not be read, and its probe says why. */
    if (!probe->stream) {
        out->error = heap_strdup(mediatype_error_text(probe));
        return 0;
    }

    out->format = probe->format;
    out->kind   = probe->kind;
    out->loader = loader_find_format(probe->format);

    int result = 0;

    /* A text media is read through the same stream every decoder uses. */
    if (loader_is_text(out->loader)) {
        ByteSource src;
        if (!source_open(probe, &src)) {
            out->error = heap_format("could not read \"%s\": %s",
                                     path_basename(path), util_last_error());
        } else {
            LoadStatus st = out->loader->text(&src, &out->text, cancel, cancel_cookie);
            source_close(&src);

            if (st == LOAD_CANCELLED)      result = -1;
            else if (st != LOAD_OK)        out->error = heap_format("failed to read \"%s\": %s",
                                                    path_basename(path), util_last_error());
            else                           result = 1;
        }
    } else if (!out->loader) {
        out->error = heap_format("no media handler covers %s (\"%s\")",
                                 mediatype_format_name(probe->format), path_basename(path));
    } else if (!loader_decoder_ready(out->loader)) {
        out->error = heap_format("%s has no decoder yet (handler %s)",
                                 mediatype_format_name(probe->format), out->loader->name);
    } else {
        LoaderOptions opts;
        opts.stream_frames = true;
        opts.app           = app;
        config_rlock(cfg);
        opts.stream_frames = cfg->stream_animations;
        config_runlock(cfg);

        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        memset(&info, 0, sizeof(info));

        /* The probe's handle is the decoder's: the file is opened exactly once
           and the decoder releases it. */
        LoadStatus st = LOAD_ERROR;
        ByteSource src;
        if (!source_open(probe, &src)) {
            out->error = heap_format("could not read \"%s\": %s",
                                     path_basename(path), util_last_error());
        } else {
            st = out->loader->open(&src, &opts, cancel, cancel_cookie, &ctx, &info);
            if (st == LOAD_OK) {
                out->info = info;
                const DecodeCookie* dc = (const DecodeCookie*)cancel_cookie;
                bool ctx_kept = false;   /* the loader holds the context, not the stage */

                /* The shell's cached picture lands before the media's own pixels,
                   carrying the geometry the handler read from the header. */
                if (publish_preview && dc)
                    publish_cached_preview(dc->loader, dc->worker, out->format,
                                          out->kind, &info);

                SinkCookie sink;
                sink.loader  = dc ? dc->loader : NULL;
                sink.path    = path;
                sink.format  = out->format;
                sink.kind    = out->kind;
                sink.handler = out->loader;
                sink.info    = &info;
                sink.publish = publish_preview;

                if (out->loader->load)
                    st = out->loader->load(ctx, preview_sink, &sink, cancel, cancel_cookie);

                if (st == LOAD_OK) {
                    FrameInfo frame;
                    memset(&frame, 0, sizeof frame);

                    /* A layered format composes its picture with the visibility the
                       item carries. The request is a copy the decode owns; the
                       decoder hands back its own array, which the stage takes over.
                       A handler that advertises no layers is handed no request at
                       all, so nothing is read from the position store for it. */
                    LayerState* request = NULL;
                    int request_count = 0;
                    if (dc && dc->loader && loader_has_layers(out->loader)) {
                        LoaderThread* l = dc->loader;
                        Media* media;
                        Window* window;
                        AcquireSRWLockExclusive(&l->_lock);
                        media  = l->_media;
                        window = l->_owner_window;
                        ReleaseSRWLockExclusive(&l->_lock);

                        const LayerState* want = media ? media_layer_request(media, &request_count) : NULL;
                        if (!want || request_count <= 0) {
                            /* The item carries no visibility of its own yet: the one
                               this file was last left with composes its first picture. */
                            LayerVis saved = { NULL, 0 };
                            PosStore* store = window ? window_posstore(window) : NULL;
                            if (store && posstore_load_layers(store, path, &saved) && saved.count > 0) {
                                request = (LayerState*)heap_alloc_zero((size_t)saved.count *
                                                                       sizeof(LayerState));
                                if (request) {
                                    for (int i = 0; i < saved.count; ++i)
                                        request[i].visible = saved.visible[i];
                                    request_count = saved.count;
                                }
                            }
                            free(saved.visible);
                        } else {
                            request = (LayerState*)heap_alloc_zero((size_t)request_count *
                                                                   sizeof(LayerState));
                            if (request) {
                                for (int i = 0; i < request_count; ++i)
                                    request[i].visible = want[i].visible;
                            } else {
                                request_count = 0;
                            }
                        }
                    }
                    frame.layers      = request;
                    frame.layer_count = request_count;
                    frame.index       = 0;
                    frame.delay_ms    = 0;

                    /* A streamed animation keeps the context open: playback pulls
                       one frame at a time from it. A full load keeps it open too,
                       with playback filling a cache of every frame as it reads it. */
                    bool animated = loader_is_animated(out->loader) && info.frames != 1;
                    bool streamed = animated && opts.stream_frames && info.can_seek;

                    if (out->loader->first) {
                        st = out->loader->first(ctx, &out->pixels, streamed ? 0 : 1,
                                              &frame, cancel, cancel_cookie);
                        out->first_delay = frame.delay_ms;

                        if (st == LOAD_OK) {
                            /* Frame 0 is in hand: the waiters on the first-frame
                               event are released before the remaining frames are read. */
                            if (dc) mark_first_frame_ready(dc->loader);

                            if (frame.layers && frame.layers != request) {
                                out->layers      = frame.layers;
                                out->layer_count = frame.layer_count;
                            }

                            if (animated) {
                                out->ctx         = ctx;
                                out->keep_frames = !streamed;
                            } else if (frame.layer_count > 0 && dc && dc->loader) {
                                /* A layered picture keeps its context in the loader:
                                   a visibility flip recomposes it there. */
                                loader_hold_layers(dc->loader, out->loader, ctx, &info,
                                                   out->format, out->kind);
                                ctx_kept = true;
                            }
                        }
                    } else {
                        /* A raster-per-paint handler delivers no frame: the geometry
                           read in open is the whole media, and each paint rasterizes
                           from the context, which stays open. */
                        out->ctx = ctx;
                        if (dc) mark_first_frame_ready(dc->loader);
                    }

                    loader_layers_free(request, request_count);
                }

                /* An opened context is closed unless playback or a layered still
                   takes it over: an abandoned decode still owns its buffers. */
                if (!out->ctx && !ctx_kept) out->loader->close(ctx);
            }
        }

        if (st == LOAD_OK)              result = 1;
        else if (st == LOAD_CANCELLED)  result = -1;
        else {
            const char* msg = util_last_error();
            out->error = heap_format("failed to read \"%s\": %s", path_basename(path),
                                     msg && msg[0] ? msg : "the decoder produced no pixels");
        }
    }

    /* The decode is finished with the file: its handle and its sniff are released. */
    mediatype_probe_fini(probe);

    if (result == -1) {
        image_clear(&out->pixels);
        error_clear(&out->error);
    }
    return result;
}

/* ----------------------------------------------------------- the loader body */

/* ------------------------------------------------------------ video playback
   A video file has no format handler: FFmpeg reads the container and this worker
   is the decoder. It opens the file, fills the frame and PCM buffers to the
   configured lookahead, and then waits for the UI thread to wake it with a
   command or a frame tick. doc/video.md. */
void video_loader_body(LoaderThread* loader, MediaProbe* probe,
                              LoaderWorker* worker, DecodeCookie* cookie)
{
    MediaFormat format = probe->format;
    mediatype_probe_fini(probe);   /* FFmpeg reads the file by name: the handle is not needed */

    /* The shell picture is queued before FFmpeg touches the file: the container's
       geometry is not known yet, so the preview stands at its own size until the
       stage carrying the real one lands. */
    publish_cached_preview(loader, worker, format, KIND_VIDEO, NULL);

    Video* video = decode_cancel(cookie) ? NULL
                                         : video_create(loader->_owner_window, loader, loader->_path);

    AcquireSRWLockExclusive(&loader->_lock);
    loader->_video = video;
    ReleaseSRWLockExclusive(&loader->_lock);

    bool opened = video != NULL && !decode_cancel(cookie) && video_open(video);
    /* The lookahead is filled only for a video on screen: a cached one opens its
       decoder and stops there until the cursor lands on it. */
    if (opened && loader_displayed(loader)) video_work(video);

    MediaStage stage;
    memset(&stage, 0, sizeof(stage));
    image_init(&stage.pixels, loader->_app);
    stage.path   = heap_strdup(loader->_path);
    stage.format = format;
    stage.kind   = KIND_VIDEO;
    if (opened) {
        stage.info.width      = video_width(video);
        stage.info.height     = video_height(video);
        stage.first_delay     = video_frame_delay_ms(video);
    } else if (video) {
        /* The decoder refused the container and named the reason in its own error. */
        stage.error = heap_strdup(video_error(video));
    } else {
        /* video_create never built a playback object: the reason it refused the
           file is the last error recorded on this thread. */
        const char* why = util_last_error();
        stage.error = heap_format("unable to decode video \"%s\": %s",
                                  path_basename(loader->_path),
                                  why && why[0] ? why : "no FFmpeg decoder is available");
    }

    /* The stage carries geometry, not a picture: the pane stays empty until the
       first frame is taken, so the overlay stays armed for as long as the decode
       has been running. */
    loader_take_device(loader);
    AcquireSRWLockExclusive(&loader->_lock);
    if (loader->_abandoned) {
        loader_clear_stage(&stage);
        loader->_status = LOADER_FAILED;
    } else {
        loader->_status = opened ? LOADER_LOADED : LOADER_FAILED;
        publish_stage_locked(loader, &stage);
        loader_nudge_locked(loader, opened ? LOADER_NUDGE_STAGE : LOADER_NUDGE_OVERLAY);
    }
    ReleaseSRWLockExclusive(&loader->_lock);
    gle_warnif(!SetEvent(loader->_state_event));

    while (!loader->_stop_requested) {
        gle_warnif(WaitForSingleObject(loader->_queue_event, INFINITE) == WAIT_FAILED);   /* a command, or a frame tick */
        if (loader->_stop_requested) break;
        if (opened && loader_displayed(loader)) video_work(video);
    }
}
