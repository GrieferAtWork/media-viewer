#include "definc.h"
//

#include "loaderthread.h"

#include <stdio.h>
#include <string.h>

#include "config.h"
#include "util.h"
#include "mediatype.h"
#include "window.h"

/* --------------------------------------------------------------------------
   One decode at a time, on its own thread.

   The queue is a list of requests in the order they were issued. The newest
   foreground request is the "active" one: a request that is not the active one
   is abandoned at its next unit of work, which is exactly the cancel predicate
   every decoder already consults. A request never started is simply marked
   cancelled, so nothing half-decoded can ever reach the screen.

   The loader thread never draws: it decodes and publishes a stage into one
   pending slot, then posts a message so the UI thread takes it. The UI thread
   takes that slot under the lock, never while the loader is doing I/O.
   -------------------------------------------------------------------------- */

typedef struct Request {
    int           id;
    char*         path;
    int           status;        /* RequestStatus                                       */
    int           queued;        /* 1: the loader thread still has to look at it        */
    int           preview;       /* 1: an embedded preview stage was handed over        */
    int           overlay;       /* 1: this decode passed the 10 ms mark                */
    long long       issued_ms;   /* when the UI thread put it in the queue              */
} Request;

static CRITICAL_SECTION g_lock;
static HANDLE           g_queue_event;   /* set when a request enters the queue */
static HANDLE           g_state_event;   /* set on every loader state change    */
static HANDLE           g_thread;
static DWORD            g_thread_id;     /* the loader thread's own id           */

static Request*         g_requests;
static int              g_request_count;
static int              g_request_cap;

static int              g_active_id   = 0;   /* newest foreground request        */
static int              g_running_id  = -1;  /* the decode in flight, -1 if none */
static int              g_overlay     = 0;   /* that decode passed 10 ms         */
static int              g_stop        = 0;
static int              g_started     = 0;

static LARGE_INTEGER    g_qpc_freq;

/* A monotonic tick reading: the overlay timer and the waits use it, never a
   wall-clock date. */
static LARGE_INTEGER now_ticks(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t;
}

/* Milliseconds on that counter. Every timeout and every elapsed-time comparison
   is done in milliseconds, so the frequency is always the divisor - a wait can
   never outlive the number the caller passed. */
static long long now_ms(void)
{
    LARGE_INTEGER t = now_ticks();
    if (g_qpc_freq.QuadPart <= 0) return 0;   /* no QPC: every wait ends at once */
    return t.QuadPart * 1000 / g_qpc_freq.QuadPart;
}

/* Stages travel through a small FIFO: an embedded preview and the media that
   follows it are two stages of the same request, and the UI thread must see both
   - never the second one stepping over the first. */
#define LOADER_STAGE_QUEUE 4

static MediaStage       g_stages[LOADER_STAGE_QUEUE];  /* awaiting the UI thread */
static int              g_stage_head  = 0;
static int              g_stage_count = 0;

/* ------------------------------------------------------------- the stage queue */

void loader_clear_stage(MediaStage* s)
{
    if (!s) return;
    image_free(&s->pixels);
    free(s->path);
    free(s->error);
    memset(s, 0, sizeof(*s));
    image_init(&s->pixels);
}

static void publish_stage(MediaStage* s)
{
    EnterCriticalSection(&g_lock);

    /* If the UI thread has not harvested fast enough the oldest stage is the one
       that gets dropped: the newest stage is always what the user asked for. */
    if (g_stage_count == LOADER_STAGE_QUEUE) {
        loader_clear_stage(&g_stages[g_stage_head]);
        g_stage_head = (g_stage_head + 1) % LOADER_STAGE_QUEUE;
        g_stage_count--;
    }

    int slot = (g_stage_head + g_stage_count) % LOADER_STAGE_QUEUE;
    g_stages[slot] = *s;
    g_stage_count++;

    /* Ownership of the pixels, path and error moves into the queue, so the
       caller's stage is empty and can be cleared safely. */
    image_init(&s->pixels);
    s->path  = NULL;
    s->error = NULL;
    LeaveCriticalSection(&g_lock);

    SetEvent(g_state_event);

    /* The UI thread owns the window, so the loader thread only nudges it: the
       stage is taken inside the message handler, never drawn from here. */
    HWND hwnd = window_handle();
    if (hwnd) PostMessageW(hwnd, WM_APP, 0, 0);
}

int loader_take_stage(MediaStage* out)
{
    if (!out || !g_started) return 0;

    EnterCriticalSection(&g_lock);
    if (!g_stage_count) {
        LeaveCriticalSection(&g_lock);
        memset(out, 0, sizeof(*out));
        image_init(&out->pixels);
        return 0;
    }

    int slot = g_stage_head;
    *out = g_stages[slot];
    image_init(&g_stages[slot].pixels);
    g_stages[slot].path  = NULL;
    g_stages[slot].error = NULL;
    g_stage_head = (g_stage_head + 1) % LOADER_STAGE_QUEUE;
    g_stage_count--;
    LeaveCriticalSection(&g_lock);
    return 1;
}

int loader_pending_stages(void)
{
    if (!g_started) return 0;
    EnterCriticalSection(&g_lock);
    int n = g_stage_count;
    LeaveCriticalSection(&g_lock);
    return n;
}

/* A stage of a request that navigation abandoned never reaches the screen: the
   item already on screen stays the current one. */
static void discard_stages_of(int id)
{
    EnterCriticalSection(&g_lock);

    MediaStage keep[LOADER_STAGE_QUEUE];
    int n = 0;
    for (int i = 0; i < g_stage_count; ++i) {
        MediaStage* s = &g_stages[(g_stage_head + i) % LOADER_STAGE_QUEUE];
        if (s->request_id == id) loader_clear_stage(s);
        else                     keep[n++] = *s;
    }

    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i) {
        image_init(&g_stages[i].pixels);
        g_stages[i].path  = NULL;
        g_stages[i].error = NULL;
    }
    for (int i = 0; i < n; ++i) g_stages[i] = keep[i];

    g_stage_head  = 0;
    g_stage_count = n;
    LeaveCriticalSection(&g_lock);
}

/* ------------------------------------------------------------- request records */

static int append_request(const char* path)
{
    if (g_request_count == g_request_cap) {
        int cap = g_request_cap ? g_request_cap * 2 : 32;
        Request* grown = (Request*)heap_alloc_zero((size_t)cap * sizeof(Request));
        if (!grown) return -1;
        if (g_requests) memcpy(grown, g_requests, (size_t)g_request_count * sizeof(Request));
        free(g_requests);
        g_requests = grown;
        g_request_cap = cap;
    }

    Request* r = &g_requests[g_request_count++];
    r->id     = g_request_count;              /* 1-based: ids are never 0        */
    r->path   = heap_strdup(path);
    r->status = REQUEST_PENDING;
    r->queued = 1;
    r->preview = 0;
    r->overlay = 0;
    r->issued_ms = now_ms();
    return r->id;
}

int loader_request(const char* path)
{
    if (!path || !path[0]) return -1;

    loader_thread_start();
    if (!g_started) return -1;

    EnterCriticalSection(&g_lock);
    int id = append_request(path);
    if (id > 0) InterlockedExchange(&g_active_id, id);   /* this one is the active request */
    LeaveCriticalSection(&g_lock);

    if (id > 0) SetEvent(g_queue_event);
    return id;
}

/* Abandon every queued request. A synchronous load takes over the screen, so no
   request left in the queue may later publish a stage over it. */
void loader_cancel_pending(void)
{
    if (!g_started) return;
    EnterCriticalSection(&g_lock);
    for (int i = 0; i < g_request_count; ++i) {
        Request* r = &g_requests[i];
        if (!r->queued) continue;
        r->queued = 0;
        r->status = REQUEST_CANCELLED;
    }
    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i) loader_clear_stage(&g_stages[i]);
    g_stage_head  = 0;
    g_stage_count = 0;
    InterlockedExchange(&g_active_id, -1);   /* the running decode stops at its next check */
    LeaveCriticalSection(&g_lock);
    SetEvent(g_state_event);
}

static Request* request_by_id(int id)
{
    if (!g_started || id <= 0 || id > g_request_count) return NULL;
    return &g_requests[id - 1];
}

static void set_request_status(int id, int status)
{
    EnterCriticalSection(&g_lock);
    Request* r = request_by_id(id);
    if (r) r->status = status;
    LeaveCriticalSection(&g_lock);
    SetEvent(g_state_event);
}

static int request_flag(int id, int which)
{
    EnterCriticalSection(&g_lock);
    Request* r = request_by_id(id);
    int v = 0;
    if (r) v = which ? r->overlay : r->preview;
    LeaveCriticalSection(&g_lock);
    return v;
}

static void mark_preview_delivered(int id)
{
    EnterCriticalSection(&g_lock);
    Request* r = request_by_id(id);
    if (r) r->preview = 1;
    LeaveCriticalSection(&g_lock);
    SetEvent(g_state_event);
}

/* Once per request: the decode crossed the overlay threshold. The hot flag is
   set with Interlocked so the cancel predicate never needs the lock. */
static void mark_overlay_armed(int id)
{
    InterlockedExchange(&g_overlay, 1);
    EnterCriticalSection(&g_lock);
    Request* r = request_by_id(id);
    if (r) r->overlay = 1;
    LeaveCriticalSection(&g_lock);
    SetEvent(g_state_event);
}

int loader_request_preview(int id) { return request_flag(id, 0); }
int loader_request_overlay(int id) { return request_flag(id, 1); }

int loader_status(int id)
{
    if (!g_started) return REQUEST_PENDING;
    EnterCriticalSection(&g_lock);
    Request* r = request_by_id(id);
    int st = r ? r->status : REQUEST_PENDING;
    LeaveCriticalSection(&g_lock);
    return st;
}

const char* loader_status_name(int id)
{
    switch (loader_status(id)) {
        case REQUEST_RUNNING:   return "running";
        case REQUEST_LOADED:    return "loaded";
        case REQUEST_FAILED:    return "failed";
        case REQUEST_CANCELLED: return "cancelled";
        default:                return "pending";
    }
}

int loader_request_count(void)
{
    EnterCriticalSection(&g_lock);
    int n = g_request_count;
    LeaveCriticalSection(&g_lock);
    return n;
}

int loader_last_request(void)
{
    EnterCriticalSection(&g_lock);
    int id = g_request_count ? g_request_count : 0;
    LeaveCriticalSection(&g_lock);
    return id;
}

int loader_is_running(void)       { return InterlockedCompareExchange(&g_running_id, 0, 0) != -1; }
int loader_running_request(void)  { return InterlockedCompareExchange(&g_running_id, 0, 0); }

int loader_request_is_active(int id)
{
    return InterlockedCompareExchange(&g_active_id, 0, 0) == id;
}

int loader_overlay_armed(void)
{
    /* The overlay belongs to the decode in flight: it is off whenever nothing is
       running, so a finished or abandoned request cannot leave it on. */
    if (InterlockedCompareExchange(&g_running_id, 0, 0) == -1) return 0;
    return InterlockedCompareExchange(&g_overlay, 0, 0) != 0;
}

int loader_idle(void)
{
    if (!g_started) return 1;
    if (InterlockedCompareExchange(&g_running_id, 0, 0) != -1) return 0;
    EnterCriticalSection(&g_lock);
    int queued = 0;
    for (int i = 0; i < g_request_count; ++i)
        if (g_requests[i].queued) { queued = 1; break; }
    LeaveCriticalSection(&g_lock);
    return queued ? 0 : 1;
}

/* ------------------------------------------------------------------ the wait */

static int pred_idle(int id)      { (void)id; return loader_idle(); }
static int pred_running(int id)   { (void)id; return loader_is_running(); }
static int pred_loaded(int id)    { return loader_status(id) == REQUEST_LOADED; }
static int pred_terminal(int id)
{
    int st = loader_status(id);
    return st != REQUEST_PENDING && st != REQUEST_RUNNING;
}
static int pred_thumbnail(int id) { return request_flag(id, 0); }
static int pred_overlay(int id)   { return request_flag(id, 1); }

/* Blocks on the loader's state event until the predicate holds. No polling: the
   loader thread sets the event at every state change it makes. */
static int wait_for(int (*pred)(int), int id, int timeout_ms)
{
    /* Checked before the "not started yet" guard: with no request in the queue
       the loader is idle, and that is a predicate the caller may legitimately
       be waiting for. */
    if (pred(id)) return 1;
    if (!g_started) return 0;
    if (timeout_ms < 0) {
        WaitForSingleObject(g_state_event, INFINITE);
        return pred(id);
    }
    if (timeout_ms == 0) return 0;

    long long deadline = now_ms() + (long long)timeout_ms;

    for (;;) {
        long long rem = deadline - now_ms();
        if (rem <= 0) return 0;
        DWORD wait = (rem > 0x7fffffffL) ? 0x7fffffffL : (DWORD)rem;
        if (WaitForSingleObject(g_state_event, wait) == WAIT_TIMEOUT) return 0;
        if (pred(id)) return 1;
    }
}

int loader_wait_idle(int timeout_ms)      { return wait_for(pred_idle, 0, timeout_ms); }
int loader_wait_running(int timeout_ms)   { return wait_for(pred_running, 0, timeout_ms); }
int loader_wait_terminal(int id, int ms)  { return wait_for(pred_terminal, id, ms); }
int loader_wait_loaded(int id, int ms)    { return wait_for(pred_loaded, id, ms); }
int loader_wait_thumbnail(int id, int ms) { return wait_for(pred_thumbnail, id, ms); }
int loader_wait_overlay(int id, int ms)   { return wait_for(pred_overlay, id, ms); }

/* ----------------------------------------------------------- the cancel check */

typedef struct DecodeCookie {
    int           id;
    long long     start_ms;      /* when the request entered the queue                  */
} DecodeCookie;

/* Consulted at every unit of work of a decode, so the elapsed time is read as
   the decode progresses - the "Loading..." timer is passive, there is no clock
   polling and no separate timer thread. */
static int decode_cancel(void* cookie)
{
    DecodeCookie* c = (DecodeCookie*)cookie;

    if (InterlockedCompareExchange(&g_active_id, 0, 0) != c->id) return 1;

    if (!InterlockedCompareExchange(&g_overlay, 0, 0)) {
        if (now_ms() - c->start_ms >= LOADER_OVERLAY_MS) mark_overlay_armed(c->id);
    }
    return 0;
}

typedef struct SinkCookie {
    int           request_id;
    const char*   path;
    MediaFormat   format;
    MediaKind     kind;
    const Loader* loader;
    const LoaderInfo* info;
    int           publish;   /* 0: a synchronous caller keeps no stages */
} SinkCookie;

static void preview_sink(void* cookie, Image* thumb)
{
    SinkCookie* c = (SinkCookie*)cookie;

    if (!c || !image_is_valid(thumb)) {
        if (thumb) image_free(thumb);
        return;
    }

    if (!c->publish) { image_free(thumb); return; }

    MediaStage s;
    memset(&s, 0, sizeof(s));
    image_init(&s.pixels);
    s.request_id   = c->request_id;
    s.is_thumbnail = 1;
    s.path         = heap_strdup(c->path);
    s.pixels       = *thumb;        /* the sink owns the buffer from here on */
    image_init(thumb);
    s.format       = c->format;
    s.kind         = c->kind;
    s.loader       = c->loader;
    if (c->info)   s.info = *c->info;

    /* The stage is in the queue before the request is marked as having a
       preview: a waiter that sees the preview therefore also finds the pixels. */
    publish_stage(&s);
    mark_preview_delivered(c->request_id);
}

/* 1: pixels in *out. 0: an error text in *out. -1: cancelled, nothing produced. */
static int decode_media(const char* path, MediaStage* out,
                        CancelCheckFn cancel, void* cancel_cookie, int publish_preview)
{
    memset(out, 0, sizeof(*out));
    image_init(&out->pixels);

    if (!path || !path[0]) {
        out->error = heap_strdup("no media file was given");
        return 0;
    }
    out->path = heap_strdup(path);

    MediaProbe probe;
    memset(&probe, 0, sizeof(probe));
    if (!mediatype_probe_file(path, &probe)) {
        out->error = heap_strdup(mediatype_error_text(&probe));
        mediatype_probe_free(&probe);
        return 0;
    }

    out->format = probe.format;
    out->kind   = probe.kind;
    out->loader = loader_for_probe(&probe);

    int result = 0;

    if (!out->loader) {
        out->error = heap_format("no media handler covers %s (\"%s\")",
                                 mediatype_format_name(probe.format), path);
    } else if (!loader_decoder_ready(out->loader)) {
        out->error = heap_format("%s has no decoder yet (handler %s)",
                                 mediatype_format_name(probe.format), out->loader->name);
    } else {
        LoaderOptions opts;
        opts.stream_frames = 1;
        config_lock();
        opts.stream_frames = config()->stream_animations ? 1 : 0;
        config_unlock();

        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        memset(&info, 0, sizeof(info));

        LoadStatus st = out->loader->open(path, &probe, &opts, cancel, cancel_cookie,
                                         &ctx, &info);
        if (st == LOAD_OK) {
            SinkCookie sink;
            sink.request_id = cancel_cookie ? ((const DecodeCookie*)cancel_cookie)->id : 0;
            sink.path       = path;
            sink.format     = out->format;
            sink.kind       = out->kind;
            sink.loader     = out->loader;
            sink.info       = &info;
            sink.publish    = publish_preview;

            if (out->loader->load)
                st = out->loader->load(ctx, preview_sink, &sink, cancel, cancel_cookie);

            if (st == LOAD_OK) {
                FrameInfo frame;
                frame.index    = 0;
                frame.delay_ms = 0;
                st = out->loader->first(ctx, &out->pixels, 1, &frame, cancel, cancel_cookie);
            }

            /* Every opened context is closed, whatever the outcome was: an
               abandoned decode still owns its buffers. */
            out->loader->close(ctx);
        }

        out->info = info;

        if (st == LOAD_OK)         result = 1;
        else if (st == LOAD_CANCELLED) result = -1;
        else {
            const char* msg = util_last_error();
            out->error = heap_strdup(msg && msg[0] ? msg : "the decoder produced no pixels");
        }
    }

    mediatype_probe_free(&probe);

    if (result == -1) {
        image_free(&out->pixels);
        error_clear(&out->error);
    }
    return result;
}

int loader_decode_now(const char* path, MediaStage* out)
{
    if (!out) return 0;
    return decode_media(path, out, NULL, NULL, 0) == 1;
}

/* ------------------------------------------------------------ the loader thread */

static DWORD WINAPI loader_thread(LPVOID arg)
{
    (void)arg;
    g_thread_id = GetCurrentThreadId();   /* the decode never runs on the UI thread */

    for (;;) {
        WaitForSingleObject(g_queue_event, INFINITE);
        if (g_stop) break;

        for (;;) {
            int           id     = -1;
            char*         path   = NULL;
            long long     issued;

            EnterCriticalSection(&g_lock);
            for (int i = 0; i < g_request_count; ++i) {
                Request* r = &g_requests[i];
                if (!r->queued) continue;

                if (r->id == InterlockedCompareExchange(&g_active_id, 0, 0)) {
                    r->queued = 0;
                    r->status = REQUEST_RUNNING;
                    /* Running is recorded in the same step: between "queued" and
                       "running" there is no moment in which the loader looks idle
                       while a decode is about to start. */
                    InterlockedExchange(&g_running_id, r->id);
                    InterlockedExchange(&g_overlay, 0);
                    id        = r->id;
                    issued    = r->issued_ms;
                    path      = heap_strdup(r->path);
                    break;
                }

                /* Superseded before it ever started: it never produced a stage. */
                r->queued = 0;
                r->status = REQUEST_CANCELLED;
            }
            LeaveCriticalSection(&g_lock);

            if (id < 0) break;
            SetEvent(g_state_event);   /* the request is running: waiters wake up */

            if (!path) {
                set_request_status(id, REQUEST_FAILED);
                InterlockedExchange(&g_running_id, -1);
                continue;
            }

            /* The overlay timer starts when the request was issued, not when the
               decode started: the cookie carries the issue timestamp. */
            DecodeCookie cookie;
            cookie.id      = id;
            cookie.start_ms = issued;

            MediaStage stage;
            int st = decode_media(path, &stage, decode_cancel, &cookie, 1);
            free(path);

            /* The stage belongs to this request, whichever way the decode ended. */
            stage.request_id = id;

            /* A request that navigation superseded changes nothing on screen:
               its stage - or an embedded preview handed over halfway - is dropped,
               and it is reported as abandoned rather than loaded. */
            if (st >= 0 && loader_request_is_active(id)) {
                publish_stage(&stage);
            } else {
                discard_stages_of(id);
                loader_clear_stage(&stage);
            }

            set_request_status(id, st == 1 ? (loader_request_is_active(id) ? REQUEST_LOADED
                                                : REQUEST_CANCELLED)
                                : st == 0 ? REQUEST_FAILED
                                          : REQUEST_CANCELLED);

            InterlockedExchange(&g_running_id, -1);
            SetEvent(g_state_event);
        }
    }

    util_thread_shutdown();   /* this thread's last-error slot goes with it */
    return 0;
}

void loader_thread_start(void)
{
    if (g_started) return;

    InitializeCriticalSection(&g_lock);
    g_queue_event = CreateEvent(NULL, FALSE, FALSE, NULL);
    g_state_event = CreateEvent(NULL, FALSE, FALSE, NULL);
    QueryPerformanceFrequency(&g_qpc_freq);   /* the overlay timer's tick size */
    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i) image_init(&g_stages[i].pixels);

    g_thread = CreateThread(NULL, 0, loader_thread, NULL, 0, NULL);
    g_started = 1;
}

int loader_thread_alive(void)
{
    return g_started && g_thread && WaitForSingleObject(g_thread, 0) == WAIT_TIMEOUT;
}

DWORD loader_thread_id(void) { return g_thread_id; }

void loader_thread_shutdown(void)
{
    if (!g_started) return;

    /* Nothing in flight survives the shutdown: the active id goes away, so the
       running decode stops at its next unit of work. */
    g_stop = 1;
    InterlockedExchange(&g_active_id, -1);
    SetEvent(g_queue_event);

    if (g_thread) {
        WaitForSingleObject(g_thread, 2000);
        CloseHandle(g_thread);
        g_thread = NULL;
    }

    EnterCriticalSection(&g_lock);
    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i) loader_clear_stage(&g_stages[i]);
    g_stage_head  = 0;
    g_stage_count = 0;
    for (int i = 0; i < g_request_count; ++i) free(g_requests[i].path);
    free(g_requests);
    g_requests = NULL;
    g_request_count = g_request_cap = 0;
    LeaveCriticalSection(&g_lock);

    CloseHandle(g_queue_event);
    CloseHandle(g_state_event);
    g_queue_event = g_state_event = NULL;
    DeleteCriticalSection(&g_lock);

    g_active_id  = 0;
    g_running_id = -1;
    g_overlay    = 0;
    g_stop       = 0;
    g_started    = 0;
}
