#include "definc.h"

#include "loaderthread.h"
#include "window.h"

#include <string.h>

#include "config.h"
#include "util.h"
#include "mediatype.h"
#include "anim.h"
#include "media.h"
#include "video.h"
#include "thumbcache.h"
#ifndef WITHOUT_TESTS
#include "test_context.h"
#endif // !WITHOUT_TESTS

/* ---------------------------------------------------------------- the pool
   A worker is a thread plus the events driving it. It sits in the pool until a
   LoaderThread claims it; the pool never holds a worker in use, and a parked
   worker with no claim within loader-thread-worker-timeout-ms leaves the pool and
   ends. */
struct LoaderWorker {
    HANDLE            _thread;   /* [1..1] [owned] the OS thread */
    HANDLE            _claim;    /* [1..1] [owned] auto-reset: a loader is attached */
    LoaderThread*     _loader;   /* [0..1] the loader this thread runs; NULL while the
                                  worker sits in the pool, holding no loader */
    DWORD             _idle_ms;  /* how long a parked worker waits for the next claim */
    bool              _quit;     /* the joining thread wants this one to end, not to park */
    bool              _sta;      /* this thread has a COM (STA) context for the shell
                                    thumbnail cache; ended when the thread ends */
};

static LoaderWorker* g_pool[LOADER_WORKER_POOL];  /* [0..LOADER_WORKER_POOL] [lock(g_pool_lock)] parked workers */
static int           g_pool_count = 0;            /* [lock(g_pool_lock)] how many are parked */
static SRWLOCK       g_pool_lock  = SRWLOCK_INIT;

static void loader_thread_body(LoaderThread* loader, LoaderWorker* worker);

/* A monotonic tick reading: the overlay timer and the waits use it, never a
   wall-clock date. */
static LARGE_INTEGER now_ticks(void)
{
    LARGE_INTEGER t;
    gle_warnif(!QueryPerformanceCounter(&t));
    return t;
}

/* Milliseconds on that counter: every timeout and every elapsed-time comparison
   divides by the frequency, so a wait can never outlive the number passed to it. */
static long long loader_now_ms(LoaderThread* loader)
{
    LARGE_INTEGER t = now_ticks();
    long long freq  = loader->_qpc_frequency.QuadPart;
    if (freq <= 0) return 0;   /* no QPC: every wait ends at once */

    /* Divide before multiplying: every product stays small. */
    return (t.QuadPart / freq) * 1000 + (t.QuadPart % freq) * 1000 / freq;
}

/* The loader thread never draws: it queues a stage and nudges the UI thread,
   which harvests it inside its own message handler. A loader whose item is not
   the one on screen says nothing: only a cached decode ending is reported, and
   that carries LOADER_NUDGE_PRELOAD. Caller holds loader->_lock. */
static void loader_nudge_locked(LoaderThread* loader, int reason)
{
    if (reason != LOADER_NUDGE_PRELOAD && !loader->_displayed) return;

    HWND hwnd = window_handle(loader->_owner_window);
    if (hwnd) gle_warnif(!PostMessageW(hwnd, WM_APP, (UINT_PTR)reason, 0));
}

void loader_nudge(LoaderThread* loader, int reason)              // [lock]
{
    app_assert(loader != NULL);

    AcquireSRWLockExclusive(&loader->_lock);
    loader_nudge_locked(loader, reason);
    ReleaseSRWLockExclusive(&loader->_lock);
}

void loader_clear_stage(MediaStage* s)
{
    app_assert(s != NULL);

    if (s->ctx) {
        if (s->loader) s->loader->close(s->ctx);
        s->ctx = NULL;
    }

    image_clear(&s->pixels);
    free(s->path);
    free(s->error);
    free(s->text.data);

    /* The emptied image is carried over the memset: it stays empty and keeps
      the app its pixels belonged to. */
    Image pixels = s->pixels;
    memset(s, 0, sizeof(*s));
    s->pixels = pixels;
}

/* Queues a stage. Caller holds loader->_lock. */
static void publish_stage_locked(LoaderThread* loader, MediaStage* s)
{
    /* If the UI thread has not harvested fast enough the oldest stage is the one
       that gets dropped: the newest stage is always what the user asked for. */
    if (loader->_stage_count == LOADER_STAGE_QUEUE) {
        loader_clear_stage(&loader->_stage_queue[loader->_stage_head]);
        loader->_stage_head = (loader->_stage_head + 1) % LOADER_STAGE_QUEUE;
        loader->_stage_count--;
    }

    int slot = (loader->_stage_head + loader->_stage_count) % LOADER_STAGE_QUEUE;
    loader->_stage_queue[slot] = *s;
    loader->_stage_count++;

    /* Ownership of the pixels, path, error, text and context moves into the
       queue, so the caller's stage is empty and can be cleared safely. */
    image_init(&s->pixels, window_app(loader->_owner_window));
    s->path      = NULL;
    s->error     = NULL;
    s->text.data = NULL;
    s->text.len  = 0;
    s->ctx       = NULL;
}

static void publish_stage(LoaderThread* loader, MediaStage* s)
{
    /* The nudge goes out while the stage is still under the lock: a waiter that
       can see the queued stage has therefore also had the message posted. */
    AcquireSRWLockExclusive(&loader->_lock);
    publish_stage_locked(loader, s);
    loader_nudge_locked(loader, LOADER_NUDGE_STAGE);
    ReleaseSRWLockExclusive(&loader->_lock);

    gle_warnif(!SetEvent(loader->_state_event));
}

bool loader_take_stage(LoaderThread* loader, MediaStage* out)   // [lock]
{
    app_assert(loader != NULL);
    app_assert(out != NULL);

    AcquireSRWLockExclusive(&loader->_lock);
    if (loader->_stage_count == 0) {
        ReleaseSRWLockExclusive(&loader->_lock);
        memset(out, 0, sizeof(*out));
        image_init(&out->pixels, window_app(loader->_owner_window));
        return false;
    }

    *out = loader->_stage_queue[loader->_stage_head];
    memset(&loader->_stage_queue[loader->_stage_head], 0, sizeof(MediaStage));
    image_init(&loader->_stage_queue[loader->_stage_head].pixels, window_app(loader->_owner_window));
    loader->_stage_head = (loader->_stage_head + 1) % LOADER_STAGE_QUEUE;
    loader->_stage_count--;
    ReleaseSRWLockExclusive(&loader->_lock);
    return true;
}

/* ----------------------------------------------------------- the worker pool */

/* Take a parked worker out of the pool and attach a loader to it. The claim
   happens under the pool lock: a worker that is not in the pool is claimed. */
static void worker_claim_locked(LoaderWorker* w, LoaderThread* loader)
{
    w->_loader = loader;
    gle_warnif(!SetEvent(w->_claim));
}

/* How long a parked worker waits for the next claim. */
static DWORD worker_idle_ms(Config* cfg)
{
    long long ms;
    config_rlock(cfg);
    ms = cfg->loader_worker_timeout_ms;
    config_runlock(cfg);
    return (DWORD)ms;
}

/* A parked worker the pool no longer needs: it is woken, joined and freed.
   Caller does not hold g_pool_lock and the worker is attached to no loader. */
static void worker_join_and_free(LoaderWorker* w)
{
    w->_quit = true;
    gle_warnif(!SetEvent(w->_claim));
    gle_warnif(WaitForSingleObject(w->_thread, INFINITE) == WAIT_FAILED);
    gle_warnif(!CloseHandle(w->_thread));
    gle_warnif(!CloseHandle(w->_claim));
    free(w);
}

/* A parked worker belongs to no loader: it keeps only the idle timeout it was
   given when it came back to the pool. */
static void worker_detach(LoaderWorker* w, LoaderThread* loader)
{
    w->_idle_ms = worker_idle_ms(window_config(loader->_owner_window));
    w->_loader  = NULL;
}

static void worker_park_or_exit(LoaderWorker* w)
{
    LoaderThread* loader = w->_loader;
    bool parked;

    /* Detached before the pool is touched: a pool member is claimable the
       moment it is in it. */
    worker_detach(w, loader);

    AcquireSRWLockExclusive(&g_pool_lock);
    if (g_pool_count < LOADER_WORKER_POOL) {
        g_pool[g_pool_count++] = w;
        parked = true;
    } else {
        parked = false;
    }
    ReleaseSRWLockExclusive(&g_pool_lock);

    if (parked) return;   /* the thread waits on _claim for the next loader */

    worker_join_and_free(w);
}

/* An idle parked worker takes itself out of the pool. false: the pool is being
   cleared (its owner joins it) or a loader claimed it while it was timing out. */
static bool worker_retire(LoaderWorker* w)
{
    int at = -1;

    AcquireSRWLockExclusive(&g_pool_lock);
    if (!w->_quit) {
        for (int i = 0; i < g_pool_count; ++i) if (g_pool[i] == w) { at = i; break; }
        if (at >= 0) g_pool[at] = g_pool[--g_pool_count];
    }
    ReleaseSRWLockExclusive(&g_pool_lock);
    return at >= 0;
}

/* A worker whose loader's decode ended and which has nothing left to pump offers
   itself to the pool. A full pool makes room for it: the idle worker it was
   holding leaves, so an ended decode never keeps a worker claimed. Caller does
   not hold g_pool_lock. */
static void worker_self_park(LoaderWorker* w)
{
    LoaderThread* loader  = w->_loader;
    LoaderWorker* dropped = NULL;

    /* Detached before the pool is touched: a pool member is claimable the
       moment it is in it. */
    worker_detach(w, loader);

    AcquireSRWLockExclusive(&g_pool_lock);
    if (g_pool_count >= LOADER_WORKER_POOL) dropped = g_pool[--g_pool_count];
    g_pool[g_pool_count++] = w;
    ReleaseSRWLockExclusive(&g_pool_lock);

    if (dropped) worker_join_and_free(dropped);
}

/* A worker thread: wait to be claimed, run that loader, then park or exit. A
   parked worker that gets no claim within the idle timeout ends on its own. */
static DWORD WINAPI worker_loop(LPVOID arg)
{
    TRACE_THREAD_CRASHES_BEGIN();
    LoaderWorker* w = (LoaderWorker*)arg;

    for (;;) {
        if (WaitForSingleObject(w->_claim, w->_idle_ms) == WAIT_OBJECT_0) {
            if (w->_quit) break;              /* the pool owner joins and frees it */
            loader_thread_body(w->_loader, w);
        } else if (worker_retire(w)) {
            break;                            /* it left the pool: nobody joins it */
        }
    }

    thumbcache_thread_release(&w->_sta);   /* the COM context this thread opened */
    util_thread_shutdown();   /* this thread's last-error slot */

    /* A retired worker closes its own handles and frees itself; a quit one is
       joined and freed by the pool owner. */
    if (!w->_quit) {
        gle_warnif(!CloseHandle(w->_claim));
        gle_warnif(!CloseHandle(w->_thread));
        free(w);
    }
    TRACE_THREAD_CRASHES_END("media loader thread");
    return 0;
}

/* Take a worker for this loader: a parked one if the pool has one, otherwise a
   freshly created thread. NULL when a thread could not be created. */
static LoaderWorker* worker_take(LoaderThread* loader)
{
    app_assert(loader != NULL);

    LoaderWorker* w = NULL;

    AcquireSRWLockExclusive(&g_pool_lock);
    if (g_pool_count > 0) {
        w = g_pool[--g_pool_count];
        worker_claim_locked(w, loader);
    }
    ReleaseSRWLockExclusive(&g_pool_lock);

    if (w) return w;

    w = (LoaderWorker*)heap_alloc_zero(sizeof(LoaderWorker));
    if (!w) { util_set_error("worker_take: out of memory"); return NULL; }

    w->_claim = CreateEvent(NULL, FALSE, FALSE, NULL);
    if (!w->_claim) {
        char* why = win_error_text(GetLastError());
        util_set_error("worker_take: the claim event could not be created (error %s)", why);
        free(why);
        free(w);
        return NULL;
    }

    w->_loader   = loader;
    w->_idle_ms  = worker_idle_ms(window_config(loader->_owner_window));
    w->_thread   = CreateThread(NULL, 0, worker_loop, w, 0, NULL);
    if (!w->_thread) {
        char* why = win_error_text(GetLastError());
        util_set_error("worker_take: the worker thread could not be created (error %s)", why);
        free(why);
        gle_warnif(!CloseHandle(w->_claim));
        free(w);
        return NULL;
    }

    gle_warnif(!SetEvent(w->_claim));
    return w;
}

/* Empty the pool: every parked worker exits and its handle goes with it. */
void loader_pool_clear(void)   // [lock]
{
    LoaderWorker* idle[LOADER_WORKER_POOL];
    int n;

    AcquireSRWLockExclusive(&g_pool_lock);
    n = g_pool_count;
    memcpy(idle, g_pool, (size_t)n * sizeof(LoaderWorker*));
    g_pool_count = 0;
    ReleaseSRWLockExclusive(&g_pool_lock);

    for (int i = 0; i < n; ++i) {
        LoaderWorker* w = idle[i];
        w->_quit = true;
        gle_warnif(!SetEvent(w->_claim));
        gle_warnif(WaitForSingleObject(w->_thread, INFINITE) == WAIT_FAILED);
        gle_warnif(!CloseHandle(w->_thread));
        gle_warnif(!CloseHandle(w->_claim));
        free(w);
    }
}

/* ----------------------------------------------------------- decode state */

/* How long a decode must be in flight before it arms the "Loading..." overlay. */
static int overlay_delay_ms(LoaderThread* loader)
{
    Config* cfg = window_config(loader->_owner_window);
    int ms;
    config_rlock(cfg);
    ms = cfg->loading_overlay_ms;
    config_runlock(cfg);
    return ms;
}

/* The decoder's cancellation check. Its cookie is the loader: the flags it
   consults belong to the single decode that loader is running. */
typedef struct DecodeCookie {
    LoaderThread*   loader;  /* [1..1] [const] the loader running this decode */
    LoaderWorker*   worker;  /* [0..1] [const] the thread the decode runs on: its
                             COM context is the one the shell thumbnail cache uses */
} DecodeCookie;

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
static bool decode_cancel(void* cookie)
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
    image_init(&thumb, window_app(loader->_owner_window));
    if (!thumbcache_lookup(window_app(loader->_owner_window), loader->_path,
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
    image_init(&s.pixels, c->loader ? window_app(c->loader->_owner_window) : NULL);
    s.is_thumbnail = true;
    s.path         = heap_strdup(c->path);
    s.pixels       = *thumb;      /* the sink owns the buffer from here on */
    image_init(thumb, c->loader ? window_app(c->loader->_owner_window) : NULL);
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
static int decode_media(Config* cfg, Application* app, const char* path, MediaProbe* probe, MediaStage* out,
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
                    frame.index    = 0;
                    frame.delay_ms = 0;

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

                            if (animated) {
                                out->ctx         = ctx;
                                out->keep_frames = !streamed;
                            }
                        }
                    } else {
                        /* A raster-per-paint handler delivers no frame: the geometry
                           read in open is the whole media, and each paint rasterizes
                           from the context, which stays open. */
                        out->ctx = ctx;
                        if (dc) mark_first_frame_ready(dc->loader);
                    }
                }

                /* An opened context is closed unless a streamed animation takes it
                   over: an abandoned decode still owns its buffers. */
                if (!out->ctx) out->loader->close(ctx);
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
static void video_loader_body(LoaderThread* loader, MediaProbe* probe,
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
    image_init(&stage.pixels, window_app(loader->_owner_window));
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

/* ------------------------------------------------------------ the pump */

/* Does this loader still have a pump to run? The decoder of a video lives in its
   loader thread, and the frames of an animation are read there while the item is
   on screen. An item kept only in the preload cache has neither. Caller does not
   hold loader->_lock. */
static bool pump_needed(LoaderThread* loader)
{
    AcquireSRWLockExclusive(&loader->_lock);
    bool needed = loader->_video != NULL || loader->_displayed;
    ReleaseSRWLockExclusive(&loader->_lock);
    return needed;
}

static void loader_pump_loop(LoaderThread* loader)
{
    while (!loader->_stop_requested && pump_needed(loader)) {
        gle_warnif(WaitForSingleObject(loader->_queue_event, INFINITE) == WAIT_FAILED);
        if (loader->_stop_requested) break;
        if (!pump_needed(loader)) break;

        Anim* anim = media_anim_ref(loader->_media);
        if (anim) {
            anim_pump(anim);
            anim_release(anim);
        }
    }
}

/* A cached item has no pump to run: its worker goes back to the pool before the
   decode is declared finished, so the pool sees the worker released at the same
   moment the loader does. The body of the worker keeps touching the loader after
   that; `loader_thread_fini` waits for `_finished_event` before letting the
   loader go. */
static void release_worker_if_cached(LoaderThread* loader)
{
    AcquireSRWLockExclusive(&loader->_lock);
    bool cached = !loader->_displayed && loader->_video == NULL && !loader->_stop_requested;
    LoaderWorker* w = cached ? loader->_worker : NULL;
    ReleaseSRWLockExclusive(&loader->_lock);

    if (w) {
        worker_self_park(w);
        AcquireSRWLockExclusive(&loader->_lock);
        loader->_worker       = NULL;
        loader->_thread_is_up = false;
        ReleaseSRWLockExclusive(&loader->_lock);
    }
}

static void loader_body_impl(LoaderThread* loader, LoaderWorker* worker);

/* How many worker bodies of this loader are in flight: one per claim. */
static int loader_body_count(LoaderThread* loader)                                // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    int n = loader->_bodies;
    ReleaseSRWLockExclusive(&loader->_lock);
    return n;
}

/* Every claim of a worker runs a body on it; the count of bodies in flight is
   what `loader_thread_fini` waits for. */
static void loader_thread_body(LoaderThread* loader, LoaderWorker* worker)
{
    loader_body_impl(loader, worker);

    AcquireSRWLockExclusive(&loader->_lock);
    if (loader->_bodies > 0) loader->_bodies--;
    ReleaseSRWLockExclusive(&loader->_lock);
    gle_warnif(!SetEvent(loader->_finished_event));
}

static void loader_body_impl(LoaderThread* loader, LoaderWorker* worker)
{
    app_assert(loader != NULL);
    app_assert(worker != NULL);
    DecodeCookie cookie;
    cookie.loader = loader;
    cookie.worker = worker;

    /* A claimed worker decodes the file once. A loader whose decode ended and
       whose item came back on screen is claimed again, for the pump alone. */
    AcquireSRWLockExclusive(&loader->_lock);
    bool fresh = loader->_status == LOADER_PENDING;
    ReleaseSRWLockExclusive(&loader->_lock);

    if (fresh) {
        AcquireSRWLockExclusive(&loader->_lock);
        loader->_status     = LOADER_RUNNING;
        loader->_started_ms = loader_now_ms(loader);
        ReleaseSRWLockExclusive(&loader->_lock);
        gle_warnif(!SetEvent(loader->_state_event));

        /* The sniff decides who serves the file: a video is decoded here, everything
           else by a format handler. */
        MediaProbe probe;
        memset(&probe, 0, sizeof(probe));
        if (mediatype_probe_file(window_config(loader->_owner_window), loader->_path, &probe)) {
            if (probe.kind == KIND_VIDEO) {
                video_loader_body(loader, &probe, worker, &cookie);
                return;
            }
        }

        MediaStage stage;
        int st = decode_media(window_config(loader->_owner_window), window_app(loader->_owner_window), loader->_path,
                              &probe, &stage, decode_cancel, &cookie, true);

        /* Hand the worker back before the decode is declared finished: whoever
           sees the loader at rest sees the worker free too. */
        release_worker_if_cached(loader);

        AcquireSRWLockExclusive(&loader->_lock);
        if (st < 0) {
            loader_clear_stage(&stage);
            loader->_status = LOADER_FAILED;
        } else if (loader->_stop_requested) {
            /* The UI thread abandoned this decode before it finished: the work is
            undone and nothing is handed over. */
            loader_clear_stage(&stage);
        } else {
            loader->_status = (st == 1) ? LOADER_LOADED : LOADER_FAILED;
            publish_stage_locked(loader, &stage);
            /* Posted before the status can be seen: whoever waits for the loader to
               come to rest also gets the message that carries the stage. */
            loader_nudge_locked(loader, (st == 1) ? LOADER_NUDGE_STAGE : LOADER_NUDGE_OVERLAY);
        }
        loader->_overlay_armed = false;
        ReleaseSRWLockExclusive(&loader->_lock);

        gle_warnif(!SetEvent(loader->_state_event));
    }

    loader_pump_loop(loader);

    /* Nothing is left to pump: the worker this body ran on is offered back to the
       pool, so the loader holds no thread once its item comes back on screen. */
    release_worker_if_cached(loader);

    /* A decode that ended in the cache tells the UI thread to start the next slot. */
    if (!loader->_stop_requested) loader_nudge(loader, LOADER_NUDGE_PRELOAD);

    gle_warnif(!SetEvent(loader->_finished_event));
}

/* ----------------------------------------------------------- entry points */

bool loader_thread_init(LoaderThread* loader, struct Media* media,
                        Window* owner_window, const char* path, bool displayed)
{
    app_assert(loader != NULL);
    app_assert(media != NULL);
    app_assert(owner_window != NULL);
    app_assert(path != NULL);
    app_assert(path[0] != '\0');

    memset(loader, 0, sizeof(LoaderThread));
    InitializeSRWLock(&loader->_lock);
    loader->_media = media;
    loader->_owner_window = owner_window;
    loader->_path   = heap_strdup(path);
    if (!loader->_path) { util_set_error("loader_thread_init: out of memory"); return false; }

    gle_warnif(!QueryPerformanceFrequency(&loader->_qpc_frequency));
    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i) image_init(&loader->_stage_queue[i].pixels, window_app(loader->_owner_window));

    loader->_queue_event        = CreateEvent(NULL, FALSE, FALSE, NULL);   /* a wake-up for the pump */
    loader->_state_event        = CreateEvent(NULL, FALSE, FALSE, NULL);   /* a state changed */
    loader->_finished_event     = CreateEvent(NULL, TRUE,  FALSE, NULL);   /* the loader is done */
    loader->_first_frame_event  = CreateEvent(NULL, TRUE,  FALSE, NULL);   /* frame 0 is decodable */

    if (!loader->_queue_event || !loader->_state_event ||
        !loader->_finished_event || !loader->_first_frame_event) {
        char* why = win_error_text(GetLastError());
        util_set_error("loader_thread_init: the loader events could not be created (error %s)",
                       why);
        free(why);
        return false;          /* the owner's loader_thread_fini closes what exists */
    }

    AcquireSRWLockExclusive(&loader->_lock);
    loader->_bodies = 1;              /* the worker claimed below runs one body */
    ReleaseSRWLockExclusive(&loader->_lock);

    loader->_worker = worker_take(loader);
    if (!loader->_worker) {
        AcquireSRWLockExclusive(&loader->_lock);
        loader->_bodies = 0;
        ReleaseSRWLockExclusive(&loader->_lock);
        return false;
    }

    AcquireSRWLockExclusive(&loader->_lock);
    loader->_thread_is_up = true;
    loader->_displayed    = displayed;
#ifndef WITHOUT_TESTS
    if (window_app(owner_window)->decode_hold) {
        loader->_held         = true;
        loader->_hold_gate    = CreateEvent(NULL, FALSE, FALSE, NULL);
        loader->_hold_sitting = CreateEvent(NULL, FALSE, FALSE, NULL);
    }
#endif // !WITHOUT_TESTS
    ReleaseSRWLockExclusive(&loader->_lock);
    return true;
}

void loader_thread_fini(LoaderThread* loader)
{
    app_assert(loader != NULL);

    AcquireSRWLockExclusive(&loader->_lock);
    loader->_stop_requested = true;
#ifndef WITHOUT_TESTS
    /* A held decode only leaves its boundary through the gate: opening it here
       lets the worker see the stop. */
    if (loader->_hold_gate) gle_warnif(!SetEvent(loader->_hold_gate));
#endif // !WITHOUT_TESTS
    ReleaseSRWLockExclusive(&loader->_lock);

    /* A body outlives the worker that handed itself back to the pool: it is still
       pumping. Every body claimed by this loader is counted; the wake is repeated
       until each of them has seen the stop and ended. */
    while (loader_body_count(loader) > 0) {
        gle_warnif(!SetEvent(loader->_queue_event));                        /* the pump sees the stop */
        gle_warnif(WaitForSingleObject(loader->_finished_event, 100) == WAIT_FAILED);
    }

    AcquireSRWLockExclusive(&loader->_lock);
    LoaderWorker* w = loader->_worker;          /* a body may have parked it meanwhile */
    loader->_worker = NULL;
    ReleaseSRWLockExclusive(&loader->_lock);
    if (w) worker_park_or_exit(w);

    AcquireSRWLockExclusive(&loader->_lock);
    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i)
        loader_clear_stage(&loader->_stage_queue[i]);
    Video* video       = loader->_video;
    loader->_video     = NULL;
    loader->_stage_head    = 0;
    loader->_stage_count   = 0;
    loader->_thread_is_up  = false;
    ReleaseSRWLockExclusive(&loader->_lock);

    if (video) video_destroy(video);   /* the decoder's buffers go with the thread */

    if (loader->_queue_event)       gle_warnif(!CloseHandle(loader->_queue_event));
    if (loader->_state_event)       gle_warnif(!CloseHandle(loader->_state_event));
    if (loader->_finished_event)    gle_warnif(!CloseHandle(loader->_finished_event));
    if (loader->_first_frame_event) gle_warnif(!CloseHandle(loader->_first_frame_event));
#ifndef WITHOUT_TESTS
    if (loader->_hold_gate)         gle_warnif(!CloseHandle(loader->_hold_gate));
    if (loader->_hold_sitting)      gle_warnif(!CloseHandle(loader->_hold_sitting));
#endif // !WITHOUT_TESTS

    free(loader->_path);
    DBG_memset(loader, sizeof(LoaderThread));
}

void loader_wake(LoaderThread* loader)                                         // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    bool up = loader->_thread_is_up;
    ReleaseSRWLockExclusive(&loader->_lock);
    if (up && loader->_queue_event) gle_warnif(!SetEvent(loader->_queue_event));
}

void loader_set_displayed(LoaderThread* loader, bool displayed)                // [lock]
{
    app_assert(loader != NULL);

    AcquireSRWLockExclusive(&loader->_lock);
    if (loader->_displayed == displayed) {
        ReleaseSRWLockExclusive(&loader->_lock);
        return;
    }
    loader->_displayed = displayed;

    /* A cached item that comes back on screen needs a worker again: the one that
       ended its decode went back to the pool. */
    LoaderWorker* w = NULL;
    if (displayed && !loader->_thread_is_up && !loader->_stop_requested) {
        w = worker_take(loader);
        if (w) {
            loader->_worker       = w;
            loader->_thread_is_up = true;
            loader->_bodies++;
        }
    }
    bool wake = loader->_thread_is_up;
    ReleaseSRWLockExclusive(&loader->_lock);

    /* The wake re-runs the pump decision: a cached item has no pump to run and
       hands its worker back. */
    if (wake && loader->_queue_event) gle_warnif(!SetEvent(loader->_queue_event));
}

bool loader_displayed(LoaderThread* loader)                                    // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    bool v = loader->_displayed;
    ReleaseSRWLockExclusive(&loader->_lock);
    return v;
}

bool loader_holds_worker(LoaderThread* loader)                                 // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    bool up = loader->_thread_is_up;
    ReleaseSRWLockExclusive(&loader->_lock);
    return up;
}

void loader_abandon(LoaderThread* loader)                                     // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    loader->_abandoned     = true;
    loader->_overlay_armed = false;
#ifndef WITHOUT_TESTS
    /* A decode held at a boundary wakes here and finds itself abandoned. */
    if (loader->_hold_gate) gle_warnif(!SetEvent(loader->_hold_gate));
#endif // !WITHOUT_TESTS
    ReleaseSRWLockExclusive(&loader->_lock);
    gle_warnif(!SetEvent(loader->_state_event));
}

LoaderStatus loader_status(LoaderThread* loader)                          // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    LoaderStatus st = loader->_status;
    ReleaseSRWLockExclusive(&loader->_lock);
    return st;
}

bool loader_running(LoaderThread* loader)                                      // [lock]
{
    return loader_status(loader) == LOADER_RUNNING;
}

bool loader_idle(LoaderThread* loader)                                         // [lock]
{
    LoaderStatus st = loader_status(loader);
    return st == LOADER_LOADED || st == LOADER_FAILED;
}

bool loader_overlay_armed(LoaderThread* loader)                                // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    bool armed = loader->_overlay_armed;
    ReleaseSRWLockExclusive(&loader->_lock);
    return armed;
}

Video* loader_video(LoaderThread* loader)                                      // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    Video* video = loader->_video;
    ReleaseSRWLockExclusive(&loader->_lock);
    return video;
}

static bool loader_flag(LoaderThread* loader, bool* field)
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    bool v = *field;
    ReleaseSRWLockExclusive(&loader->_lock);
    return v;
}

/* Block until the loader's state satisfies the predicate. Each SetEvent of
   _state_event wakes exactly one waiter, so the wait is repeated whenever a
   wake-up did not satisfy the predicate. */
typedef bool (*LoaderPredicate)(LoaderThread*);

static bool loader_wait(LoaderThread* loader, LoaderPredicate pred, int timeout_ms)
{
    app_assert(loader != NULL);

    LARGE_INTEGER start = now_ticks();
    long long freq = loader->_qpc_frequency.QuadPart;
    if (freq <= 0) return pred(loader);

    long long limit = (long long)timeout_ms * freq / 1000;
    while (!pred(loader)) {
        LARGE_INTEGER now = now_ticks();
        if (now.QuadPart - start.QuadPart >= limit) break;

        DWORD wait = (DWORD)(((limit - (now.QuadPart - start.QuadPart)) * 1000) / freq);
        if (wait == 0) wait = 1;
        gle_warnif(WaitForSingleObject(loader->_state_event, wait) == WAIT_FAILED);
    }

    return pred(loader);
}

static bool pred_terminal(LoaderThread* l)  { return loader_idle(l); }

bool loader_wait_idle(LoaderThread* loader, int timeout_ms)                    // [lock]
{
    return loader_wait(loader, pred_terminal, timeout_ms);
}

#ifndef WITHOUT_TESTS
/* Decodes created from now on start held at their first unit of work. */
void test_loader_hold_upcoming(bool hold)          // [lock]
{
    test_app()->decode_hold = hold;
}

/* One unit of work of a held decode: it runs to the next boundary and sits there
   again. false when the decode came to rest instead of sitting. */
bool test_loader_step(LoaderThread* loader)          // [lock]
{
    app_assert(loader != NULL);

    AcquireSRWLockExclusive(&loader->_lock);
    loader->_hold_passes++;
    if (loader->_hold_gate) gle_warnif(!SetEvent(loader->_hold_gate));
    ReleaseSRWLockExclusive(&loader->_lock);

    return WaitForSingleObject(loader->_hold_sitting, 2000) == WAIT_OBJECT_0;
}

/* Let a held decode run to its end. */
void test_loader_release(LoaderThread* loader)     // [lock]
{
    app_assert(loader != NULL);

    AcquireSRWLockExclusive(&loader->_lock);
    loader->_held = false;
    if (loader->_hold_gate) gle_warnif(!SetEvent(loader->_hold_gate));
    ReleaseSRWLockExclusive(&loader->_lock);
    gle_warnif(!SetEvent(loader->_state_event));
}

bool test_loader_held(LoaderThread* loader)        // [lock]
{
    app_assert(loader != NULL);
    return loader_flag(loader, &loader->_held);
}

bool test_loader_decode_now(Config* cfg, const char* path, MediaStage* out)
{
    app_assert(out != NULL);

    MediaProbe probe;
    memset(&probe, 0, sizeof(probe));
    mediatype_probe_file(cfg, path, &probe);      /* decode_media frees the probe, whatever
                                                the sniff found */
    return decode_media(cfg, test_app(), path, &probe, out, NULL, NULL, false) == 1;
}

DWORD test_loader_thread_id(LoaderThread* loader)                             // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    LoaderWorker* worker = loader->_worker;
    DWORD id = worker ? GetThreadId(worker->_thread) : 0;
    ReleaseSRWLockExclusive(&loader->_lock);
    return id;
}

int test_loader_pending_stages(LoaderThread* loader)                           // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    int n = loader->_stage_count;
    ReleaseSRWLockExclusive(&loader->_lock);
    return n;
}

bool test_loader_preview(LoaderThread* loader)                                 // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    bool v = loader->_preview_published;
    ReleaseSRWLockExclusive(&loader->_lock);
    return v;
}

bool test_loader_first_frame(LoaderThread* loader)                             // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    bool v = loader->_first_frame_ready;
    ReleaseSRWLockExclusive(&loader->_lock);
    return v;
}

static bool test_pred_running(LoaderThread* l)   { return loader_status(l) == LOADER_RUNNING; }

static bool test_pred_thumbnail(LoaderThread* l) { return loader_flag(l, &l->_preview_published); }

static bool test_pred_overlay(LoaderThread* l)   { return loader_flag(l, &l->_overlay_armed); }

static bool test_pred_first_frame(LoaderThread* l) { return loader_flag(l, &l->_first_frame_ready); }

bool test_loader_wait_running(LoaderThread* loader, int timeout_ms)            // [lock]
{
    return loader_wait(loader, test_pred_running, timeout_ms);
}

bool test_loader_wait_terminal(LoaderThread* loader, int timeout_ms)           // [lock]
{
    return loader_wait(loader, pred_terminal, timeout_ms);
}

bool test_loader_wait_thumbnail(LoaderThread* loader, int timeout_ms)          // [lock]
{
    return loader_wait(loader, test_pred_thumbnail, timeout_ms);
}

bool test_loader_wait_overlay(LoaderThread* loader, int timeout_ms)            // [lock]
{
    return loader_wait(loader, test_pred_overlay, timeout_ms);
}

bool test_loader_wait_first_frame(LoaderThread* loader, int timeout_ms)        // [lock]
{
    return loader_wait(loader, test_pred_first_frame, timeout_ms);
}
#endif // !WITHOUT_TESTS
