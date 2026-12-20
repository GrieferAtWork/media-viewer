#include "definc.h"

#include "loaderthread.h"
#include "window.h"
#include "loaderthread_priv.h"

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
   The pool never holds a worker in use; a parked worker with no claim within
   loader-thread-worker-timeout-ms leaves it and ends. */
static LoaderWorker* g_pool[LOADER_WORKER_POOL];  /* [0..LOADER_WORKER_POOL] [lock(g_pool_lock)] parked workers */
static int           g_pool_count = 0;            /* [lock(g_pool_lock)] how many are parked */
static LoaderWorker* g_workers  = NULL;           /* [0..1] [lock(g_pool_lock)] every worker thread that
                                                   exists, chained through _next */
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
long long loader_now_ms(LoaderThread* loader)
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
void loader_nudge_locked(LoaderThread* loader, int reason)
{
    /* A retired loader has no window to talk to: its item is gone. */
    if (loader->_stop_requested) return;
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
    loader_layers_free(s->layers, s->layer_count);

    /* The emptied image is carried over the memset: it stays empty and keeps
      the app its pixels belonged to. */
    Image pixels = s->pixels;
    memset(s, 0, sizeof(*s));
    s->pixels = pixels;
}

/* Queues a stage. Caller holds loader->_lock. */
void publish_stage_locked(LoaderThread* loader, MediaStage* s)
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

void publish_stage(LoaderThread* loader, MediaStage* s)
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

/* The list of live workers: parked ones and the ones still running a loader.
   Caller holds g_pool_lock. */
static void worker_link_locked(LoaderWorker* w)
{
    w->_next   = g_workers;
    g_workers  = w;
}

static void worker_unlink_locked(LoaderWorker* w)
{
    LoaderWorker** slot = &g_workers;
    while (*slot && *slot != w) slot = &(*slot)->_next;
    if (*slot) *slot = w->_next;
    w->_next = NULL;
}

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

    AcquireSRWLockExclusive(&g_pool_lock);
    worker_unlink_locked(w);
    ReleaseSRWLockExclusive(&g_pool_lock);

    free(w);
}

/* A parked worker belongs to no loader: it keeps only the idle timeout it was
   given when it came back to the pool. A retired loader has no window left to read
   the config from, so the timeout it last used stands. */
static void worker_detach(LoaderWorker* w, LoaderThread* loader)
{
    if (loader && !loader->_stop_requested) w->_idle_ms = worker_idle_ms(window_config(loader->_owner_window));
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
        AcquireSRWLockExclusive(&g_pool_lock);
        worker_unlink_locked(w);
        ReleaseSRWLockExclusive(&g_pool_lock);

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

    /* Registered before the thread exists: the pool owner joins every live
       worker, and a thread that ends on its own unregisters itself. */
    AcquireSRWLockExclusive(&g_pool_lock);
    worker_link_locked(w);
    ReleaseSRWLockExclusive(&g_pool_lock);

    w->_thread = CreateThread(NULL, 0, worker_loop, w, 0, NULL);
    if (!w->_thread) {
        char* why = win_error_text(GetLastError());
        util_set_error("worker_take: the worker thread could not be created (error %s)", why);
        free(why);
        gle_warnif(!CloseHandle(w->_claim));

        AcquireSRWLockExclusive(&g_pool_lock);
        worker_unlink_locked(w);
        ReleaseSRWLockExclusive(&g_pool_lock);

        free(w);
        return NULL;
    }

    gle_warnif(!SetEvent(w->_claim));

    return w;
}

/* End every worker thread: the parked ones and the ones still running a loader.
   A worker running a retired loader releases the item its loader took over and
   then sees the quit flag and ends. One worker is taken out of the list per pass,
   under the lock, so a worker retiring on its own never races the drain. */
void loader_pool_clear(void)   // [lock]
{
    for (;;) {
        AcquireSRWLockExclusive(&g_pool_lock);
        LoaderWorker* w = g_workers;
        if (w) {
            g_workers  = w->_next;
            w->_next   = NULL;
        }
        g_pool_count = 0;
        ReleaseSRWLockExclusive(&g_pool_lock);
        if (!w) break;

        w->_quit = true;
        gle_warnif(!SetEvent(w->_claim));
        gle_warnif(WaitForSingleObject(w->_thread, INFINITE) == WAIT_FAILED);
        gle_warnif(!CloseHandle(w->_thread));
        gle_warnif(!CloseHandle(w->_claim));
        free(w);
    }
}


/* ------------------------------------------------------------ the pump */

/* Does this loader still have a pump to run? The decoder of a video lives in its
   loader thread, and the frames of an animation are read there while the item is
   on screen. An item kept only in the preload cache has neither, and neither has
   a layered still: its recompose is a request, not a loop. A request waiting for
   a recompose needs a thread of its own. Caller does not hold loader->_lock. */
static bool pump_needed(LoaderThread* loader)
{
    AcquireSRWLockExclusive(&loader->_lock);
    bool needed = loader->_video != NULL ||
                  loader->_recompose_asked > loader->_recompose_done ||
                  (loader->_displayed && !loader->_layered_still);
    ReleaseSRWLockExclusive(&loader->_lock);
    return needed;
}

/* Take the recompose the UI thread queued, if one is waiting. The caller owns the
   array this returns. Caller does not hold loader->_lock. */
static bool take_wanted_layers(LoaderThread* loader, LayerState** out, int* out_count)
{
    app_assert(loader != NULL);
    app_assert(out != NULL);
    app_assert(out_count != NULL);

    AcquireSRWLockExclusive(&loader->_lock);
    if (loader->_recompose_asked <= loader->_recompose_done) {
        ReleaseSRWLockExclusive(&loader->_lock);
        return false;
    }
    *out          = loader->_wanted_layers;
    *out_count    = loader->_wanted_layer_count;
    loader->_wanted_layers      = NULL;
    loader->_wanted_layer_count = 0;
    ReleaseSRWLockExclusive(&loader->_lock);
    return true;
}

/* Compose the layered picture of an open context once more, with the visibility
   the UI thread asked for: only the handler's frame entry point runs, the file is
   not read again. `want` is the caller's request array; it is released here. */
static void recompose_picture(LoaderThread* loader, LayerState* want, int want_count)
{
    app_assert(loader != NULL);

    AcquireSRWLockExclusive(&loader->_lock);
    const Loader* handler = loader->_layer_handler;
    LoaderCtx* ctx        = loader->_layer_ctx;
    ReleaseSRWLockExclusive(&loader->_lock);

    if (!handler || !ctx || !handler->first) {
        loader_layers_free(want, want_count);
        return;
    }

    DecodeCookie cookie;
    cookie.loader = loader;
    cookie.worker = NULL;

    Image pixels;
    image_init(&pixels, window_app(loader->_owner_window));

    FrameInfo frame;
    memset(&frame, 0, sizeof frame);
    frame.layers      = want;
    frame.layer_count = want_count;

    LoadStatus st = handler->first(ctx, &pixels, true, &frame, decode_cancel, &cookie);

    AcquireSRWLockExclusive(&loader->_lock);
    loader->_recompose_done   = loader->_recompose_asked;
    loader->_recompose_thread = GetCurrentThreadId();
    if (st == LOAD_OK) {
        MediaStage stage;
        memset(&stage, 0, sizeof stage);
        stage.path        = heap_strdup(loader->_path);
        stage.pixels      = pixels;
        stage.format      = loader->_layer_format;
        stage.kind        = loader->_layer_kind;
        stage.info        = loader->_layer_info;
        stage.first_delay = frame.delay_ms;
        stage.loader      = handler;
        if (frame.layers && frame.layers != want) {
            stage.layers      = frame.layers;
            stage.layer_count = frame.layer_count;
        }
        loader->_overlay_armed = false;
        publish_stage_locked(loader, &stage);
        loader_nudge_locked(loader, LOADER_NUDGE_STAGE);
    } else {
        image_fini(&pixels);
    }
    ReleaseSRWLockExclusive(&loader->_lock);

    gle_warnif(!SetEvent(loader->_state_event));
    loader_layers_free(want, want_count);
}

static void loader_pump_loop(LoaderThread* loader)
{
    while (!loader->_stop_requested && pump_needed(loader)) {
        LayerState* want  = NULL;
        int count = 0;
        if (take_wanted_layers(loader, &want, &count)) {
            recompose_picture(loader, want, count);
            continue;
        }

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

/* A loader with nothing left to run gives its worker back before it is seen at
   rest: the decode ended and the item is off screen, or its picture is a layered
   still whose recompose claims a worker only when a layer is flipped. The body of
   the worker keeps touching the loader after that; `loader_thread_fini` waits for
   `_finished_event` before letting the loader go. */
static void release_worker_if_no_pump(LoaderThread* loader)
{
    AcquireSRWLockExclusive(&loader->_lock);
    bool park = loader->_worker && !loader->_stop_requested && loader->_video == NULL &&
                (!loader->_displayed || loader->_layered_still);
    LoaderWorker* w = park ? loader->_worker : NULL;
    if (w) {
        loader->_worker       = NULL;
        loader->_thread_is_up = false;
    }
    ReleaseSRWLockExclusive(&loader->_lock);

    if (w) worker_self_park(w);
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
   what `loader_thread_fini` waits for. The last body of a loader whose item the UI
   thread retired closes the loader and releases that item with it. */
static void loader_thread_body(LoaderThread* loader, LoaderWorker* worker)
{
    loader_body_impl(loader, worker);

    AcquireSRWLockExclusive(&loader->_lock);
    if (loader->_bodies > 0) loader->_bodies--;
    /* Only the last body of the loader releases the item: one ending while
       another is still running leaves the ownership where it is. */
    Media* retired = (loader->_bodies == 0) ? loader->_media_owned : NULL;
    if (retired) loader->_media_owned = NULL;
    /* The worker this body runs on still belongs to the loader being closed: it
       is taken off it here, so the close never joins the thread it is called on. */
    LoaderWorker* self = (retired && loader->_worker == worker) ? worker : NULL;
    if (self) {
        loader->_worker       = NULL;
        loader->_thread_is_up = false;
    }
    ReleaseSRWLockExclusive(&loader->_lock);
    gle_warnif(!SetEvent(loader->_finished_event));

    if (self) worker_self_park(self);

    if (retired) {
        loader_thread_fini(loader);
        media_release(retired);
    }
}

static void loader_body_impl(LoaderThread* loader, LoaderWorker* worker)
{
    app_assert(loader != NULL);
    app_assert(worker != NULL);
    DecodeCookie cookie;
    cookie.loader = loader;
    cookie.worker = worker;

    /* A claimed worker decodes the file once. A loader whose decode ended and
       whose item came back on screen is claimed again, for the pump alone. A loader
       already stopped - its item retired before this body got to it - decodes
       nothing: its window is gone. */
    AcquireSRWLockExclusive(&loader->_lock);
    bool fresh = loader->_status == LOADER_PENDING && !loader->_stop_requested;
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
        release_worker_if_no_pump(loader);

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
    release_worker_if_no_pump(loader);
    gle_warnif(!SetEvent(loader->_state_event));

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

/* Retire the item this loader decodes from the calling thread: everything it holds
   that the UI thread owns is gone already, so only the stop needs to be signalled.
   A body still running keeps the object: it closes the loader and frees the item
   when it ends. false: nothing is in flight, the caller frees the item itself. */
bool loader_take_media(LoaderThread* loader, struct Media* media)   // [lock]
{
    app_assert(loader != NULL);
    app_assert(media != NULL);

    AcquireSRWLockExclusive(&loader->_lock);
    app_assert(loader->_media_owned == NULL);
    if (loader->_bodies == 0) {
        ReleaseSRWLockExclusive(&loader->_lock);
        return false;
    }
    loader->_stop_requested = true;
    loader->_media_owned    = media;
    ReleaseSRWLockExclusive(&loader->_lock);

    /* The pump wakes and finds the stop; the decode stops at its next unit of work. */
    if (loader->_queue_event) gle_warnif(!SetEvent(loader->_queue_event));
    gle_warnif(!SetEvent(loader->_state_event));
#ifndef WITHOUT_TESTS
    /* A decode held at a boundary only leaves it through the gate. */
    if (loader->_hold_gate) gle_warnif(!SetEvent(loader->_hold_gate));
#endif // !WITHOUT_TESTS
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
    LoaderCtx* ctx     = loader->_layer_ctx;
    const Loader* ctx_handler = loader->_layer_handler;
    loader->_layer_ctx       = NULL;
    loader->_layer_handler   = NULL;
    loader_layers_free(loader->_wanted_layers, loader->_wanted_layer_count);
    loader->_wanted_layers      = NULL;
    loader->_wanted_layer_count = 0;
    loader->_stage_head    = 0;
    loader->_stage_count   = 0;
    loader->_thread_is_up  = false;
    ReleaseSRWLockExclusive(&loader->_lock);

    if (video) video_destroy(video);   /* the decoder's buffers go with the thread */
    if (ctx && ctx_handler) ctx_handler->close(ctx);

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
       ended its decode went back to the pool. A layered still does not: it has no
       pump, and a recompose claims a worker when one is asked for. */
    LoaderWorker* w = NULL;
    if (displayed && !loader->_thread_is_up && !loader->_stop_requested &&
        !loader->_layered_still) {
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

/* Take the open context of a layered picture into the loader: everything a
   recompose needs is here, so a visibility flip never reads the file again. */
void loader_hold_layers(LoaderThread* loader, const Loader* handler, LoaderCtx* ctx,
                        const LoaderInfo* info, MediaFormat format, MediaKind kind)
{
    app_assert(loader != NULL);
    app_assert(handler != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);

    AcquireSRWLockExclusive(&loader->_lock);
    loader->_layer_handler      = handler;
    loader->_layer_ctx          = ctx;
    loader->_layer_info         = *info;
    loader->_layer_format       = format;
    loader->_layer_kind         = kind;
    loader->_layered_still = true;   /* no playback: only recomposes run here */
    ReleaseSRWLockExclusive(&loader->_lock);
}

/* Queue a recompose of the layered picture this loader decoded, then make a
   worker run it: the open context is driven again, the file is not read. A worker
   is claimed when none is up; the recompose hands it back when it is the only
   work left. false when no context is open, so nothing runs. */
bool loader_recompose(LoaderThread* loader, const LayerState* want, int count)  // [lock]
{
    app_assert(loader != NULL);
    app_assert(want != NULL || count <= 0);

    AcquireSRWLockExclusive(&loader->_lock);
    if (loader->_stop_requested || !loader->_layer_ctx ||
        !loader->_layer_handler || !loader->_layer_handler->first) {
        ReleaseSRWLockExclusive(&loader->_lock);
        return false;
    }

    /* The newest request wins: an older one queued but not yet run is replaced. */
    loader_layers_free(loader->_wanted_layers, loader->_wanted_layer_count);
    loader->_wanted_layers      = NULL;
    loader->_wanted_layer_count = 0;
    if (want && count > 0) {
        LayerState* copy = (LayerState*)heap_alloc_zero((size_t)count * sizeof(LayerState));
        if (copy) {
            for (int i = 0; i < count; ++i) copy[i].visible = want[i].visible;
            loader->_wanted_layers      = copy;
            loader->_wanted_layer_count = count;
        }
    }
    loader->_recompose_asked++;

    LoaderWorker* w = loader->_worker;
    if (!loader->_thread_is_up) {
        w = worker_take(loader);
        if (w) {
            loader->_worker       = w;
            loader->_thread_is_up = true;
            loader->_bodies++;
        }
    }
    bool up = loader->_thread_is_up;
    ReleaseSRWLockExclusive(&loader->_lock);

    if (up) {
        gle_warnif(!SetEvent(loader->_queue_event));
        return true;
    }

    /* No worker could be claimed: the recompose runs on the calling thread. */
    LayerState* run  = loader->_wanted_layers;
    int run_count    = loader->_wanted_layer_count;
    AcquireSRWLockExclusive(&loader->_lock);
    loader->_wanted_layers      = NULL;
    loader->_wanted_layer_count = 0;
    ReleaseSRWLockExclusive(&loader->_lock);
    recompose_picture(loader, run, run_count);
    return true;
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

/* The decode context this loader kept open for a layered picture, NULL when none
   is kept. */
LoaderCtx* test_loader_layer_ctx(LoaderThread* loader)                        // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    LoaderCtx* ctx = loader->_layer_ctx;
    ReleaseSRWLockExclusive(&loader->_lock);
    return ctx;
}

/* The worker thread the last recompose ran on, 0 when none ran. */
DWORD test_loader_recompose_thread(LoaderThread* loader)                      // [lock]
{
    app_assert(loader != NULL);
    AcquireSRWLockExclusive(&loader->_lock);
    DWORD id = loader->_recompose_thread;
    ReleaseSRWLockExclusive(&loader->_lock);
    return id;
}

static bool pred_recomposed_resting(LoaderThread* l)
{
    AcquireSRWLockExclusive(&l->_lock);
    bool at_rest = l->_recompose_asked > 0 && l->_recompose_done >= l->_recompose_asked &&
                   !l->_thread_is_up;
    ReleaseSRWLockExclusive(&l->_lock);
    return at_rest;
}

/* Block until every recompose asked for has run and its worker is back in the
    pool. */
bool test_loader_wait_recomposed(LoaderThread* loader, int timeout_ms)        // [lock]
{
    return loader_wait(loader, pred_recomposed_resting, timeout_ms);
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
