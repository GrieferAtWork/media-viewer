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
   Posting and consuming requests.

   The UI thread *posts* a request and returns. The loader thread *consumes*
   it: pop one request from the pending queue, decode it, publish a stage and
   nudge the UI thread with a message. Nothing is polled and nothing is slept
   on.

   The pending queue is a linked list of the requests the UI thread still
   wants. Posting a foreground request supersedes everything queued before it
   at that moment: those records leave the queue and are marked cancelled, so
   the queue never holds work the user has abandoned and the loader thread
   never scans a history to find out what is wanted.

   A record is reference counted. Two references exist when a request is
   posted: one for the loader (the queue while it is pending, the decode in
   flight while it is running) and one for the caller of loader_request. The
   loader's reference travels with the record when it is popped, and is
   released as soon as the request reaches a terminal state. The caller's is
   released by loader_request_close. A record therefore lives exactly as long
   as somebody can still ask about it, and nothing accumulates.

   A decode in flight is stopped cooperatively. Its record carries a `wanted`
   flag, and that flag is the cancel predicate every decoder already consults
   at each unit of work.

   | request state      | meaning                                          |
   |--------------------|-------------------------------------------------|
   | REQUEST_PENDING    | queued, the loader thread has not started it     |
   | REQUEST_RUNNING    | the decode is in flight on the loader thread     |
   | REQUEST_LOADED     | the media's pixels reached the UI thread         |
   | REQUEST_FAILED     | an error text was handed over                    |
   | REQUEST_CANCELLED  | superseded or abandoned - nothing reached it     |
   -------------------------------------------------------------------------- */

typedef struct Request {
    int             id;        /* a tag, unique within one run of the loader  */
    int             refs;      /* references held: loader + callers           */
    char*           path;
    int             status;    /* RequestStatus                                */
    int             wanted;    /* 1 while the UI thread still wants this request */
    int             preview;   /* 1: an embedded preview stage was handed over   */
    int             overlay;   /* 1: this decode passed the LOADER_OVERLAY_MS mark */
    long long       issued_ms; /* when the UI thread posted it                    */
    struct Request* next;      /* link in the pending queue                      */
} Request;

static CRITICAL_SECTION g_lock;
static HANDLE           g_queue_event;   /* set when a request is posted     */
static HANDLE           g_state_event;   /* set on every loader state change */
static HANDLE           g_thread;
static DWORD            g_thread_id;     /* the loader thread's own id       */

static Request*         g_head;          /* pending queue, in posting order  */
static Request*         g_tail;
static Request*         g_running;       /* the decode in flight, NULL if none */

static int              g_request_count  = 0;   /* requests ever posted       */
static int              g_live_records   = 0;   /* records currently allocated*/

static int              g_active_id   = 0;   /* hot copies for the fast path   */
static int              g_running_id  = -1;
static int              g_overlay     = 0;   /* that decode passed 10 ms       */
static volatile int     g_stop        = 0;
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
    long long freq  = g_qpc_freq.QuadPart;
    if (freq <= 0) return 0;   /* no QPC: every wait ends at once */

    /* Divide before multiplying. The counter is a tick count since boot, so
       `ticks * 1000` overflows a signed 64-bit value after roughly a month of
       uptime; the remainder term keeps every product small. */
    return (t.QuadPart / freq) * 1000 + (t.QuadPart % freq) * 1000 / freq;
}

/* Stages travel through a small FIFO: an embedded preview and the media that
   follows it are two stages of the same request, and the UI thread must see
   both - never the second one stepping over the first. */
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

/* The loader thread never draws: it queues a stage and nudges the UI thread,
   which harvests it inside its own message handler. */
static void nudge_ui(int reason)
{
    HWND hwnd = window_handle();
    if (hwnd) PostMessageW(hwnd, WM_APP, (UINT_PTR)reason, 0);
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

    /* The nudge goes out before the event: a UI thread woken by the event must
       already have the message in its queue, otherwise a wait-then-pump test
       could miss the repaint the state change caused. */
    nudge_ui(LOADER_NUDGE_STAGE);
    SetEvent(g_state_event);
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

/* A stage of a request the UI thread abandoned never reaches the screen: the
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

/* ------------------------------------------------------------ request records */

/* A record is freed when its last reference goes. The loader holds one while
   the request is queued or running; every caller of loader_request holds one
   until it calls loader_request_close. Caller holds g_lock. */
static void request_release(Request* r)
{
    if (!r) return;

    int id  = r->id;
    int left = InterlockedDecrement(&r->refs);

    if (left == 0) {
        free(r->path);
        free(r);
        InterlockedDecrement(&g_live_records);
    } else if (left < 0) {
        /* Released more times than retained: a bug in the caller. Keeping the
           record makes the mistake visible instead of corrupting the heap. */
        fprintf(stderr, "loader: request %d released %d times too often\n", id, -left);
    }
}

/* Creates a record and gives it the loader's reference. */
static Request* record_new(const char* path)
{
    Request* r = (Request*)heap_alloc_zero(sizeof(Request));
    if (!r) return NULL;

    r->path = heap_strdup(path);
    if (!r->path) { free(r); return NULL; }

    r->id        = ++g_request_count;   /* a tag, never looked up again */
    r->refs      = 1;                   /* the queue holds it           */
    r->status    = REQUEST_PENDING;
    r->wanted    = 1;
    r->issued_ms = now_ms();
    InterlockedIncrement(&g_live_records);
    return r;
}

/* Drops every queued request: a posted foreground request supersedes them all,
   and a dropped request never reaches the screen. Caller holds g_lock. */
static void drop_queued_locked(void)
{
    Request* q = g_head;
    g_head = g_tail = NULL;
    while (q) {
        Request* next = q->next;
        q->next  = NULL;
        InterlockedExchange(&q->wanted, 0);
        q->status = REQUEST_CANCELLED;
        request_release(q);           /* the queue's reference is gone */
        q = next;
    }
}

/* Caller holds g_lock. */
static void push_record(Request* r)
{
    r->next = NULL;
    if (g_tail) g_tail->next = r;
    else        g_head = r;
    g_tail = r;
}

/* Pops the next request the UI thread still wants. Caller holds g_lock. */
static Request* pop_record(void)
{
    Request* r = g_head;
    if (r) {
        g_head = r->next;
        if (!g_head) g_tail = NULL;
        r->next = NULL;
    }
    return r;
}

/* -------------------------------------------------------------- posting a request */

Request* loader_request(const char* path)
{
    if (!path || !path[0]) {
        util_set_error("no media file was given");
        return NULL;
    }

    /* A failure to start the loader thread already named itself in this
       thread's last-error slot; the caller reports it. */
    if (!loader_thread_start()) return NULL;

    EnterCriticalSection(&g_lock);

    Request* r = record_new(path);
    if (r) {
        /* Everything queued before this request is superseded the moment it is
           posted, and the decode in flight is told to stop at its next unit of
           work. The queue then holds exactly one foreground request. */
        drop_queued_locked();
        if (g_running) InterlockedExchange(&g_running->wanted, 0);

        push_record(r);
        InterlockedExchange(&g_active_id, r->id);
        InterlockedIncrement(&r->refs);   /* the caller holds one reference */
    }

    LeaveCriticalSection(&g_lock);

    if (r) {
        SetEvent(g_queue_event);
        SetEvent(g_state_event);
        return r;
    }

    util_set_error("could not queue the request for \"%s\"", path);
    return NULL;
}

/* Takes an extra reference to a request, for a caller that wants to keep asking
   about one the UI thread already owns. Returns the same handle. */
Request* loader_request_retain(Request* r)
{
    if (!r) return NULL;

    /* Without a loader thread nobody else can touch the record, so the lock is
       not in play - and may not even exist yet. */
    if (!g_started) { InterlockedIncrement(&r->refs); return r; }

    EnterCriticalSection(&g_lock);
    InterlockedIncrement(&r->refs);
    LeaveCriticalSection(&g_lock);
    return r;
}

/* Releases the caller's reference to a request. The record is freed once the
   loader has also finished with it. */
void loader_request_close(Request* r)
{
    if (!r) return;
    if (!g_started) { request_release(r); return; }

    EnterCriticalSection(&g_lock);
    request_release(r);
    LeaveCriticalSection(&g_lock);
}

/* Abandon every queued request. A synchronous load takes over the screen, so no
   request left in the queue may later publish a stage over it. */
void loader_cancel_pending(void)
{
    if (!g_started) return;

    EnterCriticalSection(&g_lock);
    drop_queued_locked();
    if (g_running) InterlockedExchange(&g_running->wanted, 0);

    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i) loader_clear_stage(&g_stages[i]);
    g_stage_head  = 0;
    g_stage_count = 0;

    InterlockedExchange(&g_active_id, -1);   /* the running decode stops at its next check */
    LeaveCriticalSection(&g_lock);

    nudge_ui(LOADER_NUDGE_OVERLAY);
    SetEvent(g_state_event);
}

/* ------------------------------------------------------------------- querying */

static int request_flag(const Request* r, int which)
{
    if (!r || !g_started) return 0;
    EnterCriticalSection(&g_lock);
    int v = which ? r->overlay : r->preview;
    LeaveCriticalSection(&g_lock);
    return v;
}

/* The loader thread owns these fields; it changes them with g_lock held, so a
   reader holding the same lock cannot see a half-written record. */
static void mark_preview_delivered(Request* r)
{
    if (!r) return;
    EnterCriticalSection(&g_lock);
    r->preview = 1;
    LeaveCriticalSection(&g_lock);
    SetEvent(g_state_event);
}

/* Once per request: the decode crossed the overlay threshold. The UI thread is
   nudged because nothing else would make it composite the overlay. */
static void mark_overlay_armed(Request* r)
{
    if (!r) return;
    InterlockedExchange(&g_overlay, 1);

    EnterCriticalSection(&g_lock);
    r->overlay = 1;
    LeaveCriticalSection(&g_lock);

    nudge_ui(LOADER_NUDGE_OVERLAY);
    SetEvent(g_state_event);
}

int loader_request_preview(const Request* r) { return request_flag(r, 0); }
int loader_request_overlay(const Request* r) { return request_flag(r, 1); }

int loader_status(const Request* r)
{
    if (!r || !g_started) return REQUEST_PENDING;
    EnterCriticalSection(&g_lock);
    int st = r->status;
    LeaveCriticalSection(&g_lock);
    return st;
}

const char* loader_status_name(const Request* r)
{
    switch (loader_status(r)) {
        case REQUEST_RUNNING:   return "running";
        case REQUEST_LOADED:    return "loaded";
        case REQUEST_FAILED:    return "failed";
        case REQUEST_CANCELLED: return "cancelled";
        default:                return "pending";
    }
}

int loader_request_id(const Request* r) { return r ? r->id : 0; }

int loader_request_count(void)
{
    if (!g_started) return 0;
    EnterCriticalSection(&g_lock);
    int n = g_request_count;
    LeaveCriticalSection(&g_lock);
    return n;
}

/* Records that are still allocated. A request outlives its own history only as
   long as somebody holds a handle to it. */
int loader_live_requests(void)
{
    return InterlockedCompareExchange(&g_live_records, 0, 0);
}

int loader_is_running(void)       { return InterlockedCompareExchange(&g_running_id, 0, 0) != -1; }
int loader_running_request_id(void) { return InterlockedCompareExchange(&g_running_id, 0, 0); }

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

    /* The queue holds only requests that are still wanted, so being idle is a
       pointer test - no history is scanned. */
    EnterCriticalSection(&g_lock);
    int queued = g_head != NULL;
    LeaveCriticalSection(&g_lock);
    return queued ? 0 : 1;
}

/* -------------------------------------------------------------------- the wait */

static int pred_idle(const Request* r)      { (void)r; return loader_idle(); }
static int pred_running(const Request* r)  { (void)r; return loader_is_running(); }
static int pred_loaded(const Request* r)   { return loader_status(r) == REQUEST_LOADED; }
static int pred_terminal(const Request* r)
{
    int st = loader_status(r);
    return st != REQUEST_PENDING && st != REQUEST_RUNNING;
}
static int pred_thumbnail(const Request* r) { return request_flag(r, 0); }
static int pred_overlay(const Request* r)   { return request_flag(r, 1); }

/* Blocks on the loader's state event until the predicate holds. No polling: the
   loader thread sets the event at every state change it makes. */
static int wait_for(int (*pred)(const Request*), const Request* r, int timeout_ms)
{
    /* Checked before the "not started yet" guard: with nothing queued the loader
       is idle, and that is a predicate the caller may legitimately be waiting
       for. */
    if (pred(r)) return 1;
    if (!g_started) return 0;
    if (timeout_ms < 0) {
        WaitForSingleObject(g_state_event, INFINITE);
        return pred(r);
    }
    if (timeout_ms == 0) return 0;

    long long deadline = now_ms() + (long long)timeout_ms;

    for (;;) {
        long long rem = deadline - now_ms();
        if (rem <= 0) return 0;
        DWORD wait = (rem > 0x7fffffffL) ? 0x7fffffffL : (DWORD)rem;
        if (WaitForSingleObject(g_state_event, wait) == WAIT_TIMEOUT) return 0;
        if (pred(r)) return 1;
    }
}

int loader_wait_idle(int timeout_ms)             { return wait_for(pred_idle, NULL, timeout_ms); }
int loader_wait_running(int timeout_ms)          { return wait_for(pred_running, NULL, timeout_ms); }
int loader_wait_terminal(const Request* r, int ms) { return wait_for(pred_terminal, r, ms); }
int loader_wait_loaded(const Request* r, int ms)   { return wait_for(pred_loaded, r, ms); }
int loader_wait_thumbnail(const Request* r, int ms) { return wait_for(pred_thumbnail, r, ms); }
int loader_wait_overlay(const Request* r, int ms)   { return wait_for(pred_overlay, r, ms); }

/* ----------------------------------------------------------- the cancel check */

typedef struct DecodeCookie {
    Request*   r;           /* the record of the decode in flight        */
    long long  start_ms;    /* when the request was posted               */
} DecodeCookie;

/* Consulted at every unit of work of a decode, so the elapsed time is read as
   the decode progresses - the "Loading..." timer is passive, there is no clock
   polling and no separate timer thread. */
static int decode_cancel(void* cookie)
{
    DecodeCookie* c = (DecodeCookie*)cookie;

    if (!InterlockedCompareExchange(&c->r->wanted, 0, 0)) return 1;

    if (!InterlockedCompareExchange(&g_overlay, 0, 0)) {
        if (now_ms() - c->start_ms >= LOADER_OVERLAY_MS) mark_overlay_armed(c->r);
    }
    return 0;
}

typedef struct SinkCookie {
    Request*      request;      /* the record the preview belongs to, or NULL */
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
    mark_preview_delivered(c->request);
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
            const DecodeCookie* dc = (const DecodeCookie*)cancel_cookie;
            SinkCookie sink;
            sink.request    = dc ? dc->r : NULL;
            sink.request_id = dc ? dc->r->id : 0;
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

/* ----------------------------------------------------------- the loader thread */

static DWORD WINAPI loader_thread(LPVOID arg)
{
    (void)arg;
    g_thread_id = GetCurrentThreadId();   /* the decode never runs on the UI thread */

    for (;;) {
        WaitForSingleObject(g_queue_event, INFINITE);
        if (g_stop) break;

        for (;;) {
            Request* r;

            /* Popping and claiming are one locked step. Taken separately, a
               request posted in between would find no decode in flight and
               could not mark the one it supersedes as unwanted. */
            EnterCriticalSection(&g_lock);
            r = pop_record();
            while (r && !r->wanted) {
                r->status = REQUEST_CANCELLED;
                request_release(r);       /* the queue no longer holds it */
                SetEvent(g_state_event);
                r = pop_record();
            }
            if (r) {
                /* Popping transfers the queue's reference to this thread: the
                   record stays alive until the decode reaches a terminal state. */
                r->status  = REQUEST_RUNNING;
                g_running  = r;
            }
            LeaveCriticalSection(&g_lock);

            if (!r) break;

            InterlockedExchange(&g_running_id, r->id);
            InterlockedExchange(&g_overlay, 0);
            SetEvent(g_state_event);

            /* The overlay timer starts when the request was posted, not when the
               decode started: the cookie carries the posting timestamp. */
            DecodeCookie cookie;
            cookie.r        = r;
            cookie.start_ms = r->issued_ms;

            MediaStage stage;
            int st  = decode_media(r->path, &stage, decode_cancel, &cookie, 1);
            int rid = r->id;
            stage.request_id = rid;

            /* The `wanted` read, the terminal state and the release of this
               thread's reference are one locked step. `loader_request` clears
               `wanted` under the same lock, so a navigation that arrives exactly
               as a decode finishes cannot be missed: a request superseded at that
               moment is reported cancelled and publishes no stage. */
            int wanted;
            EnterCriticalSection(&g_lock);
            wanted     = r->wanted;
            r->status  = st == 1 ? (wanted ? REQUEST_LOADED : REQUEST_CANCELLED)
                                 : st == 0 ? REQUEST_FAILED
                                           : REQUEST_CANCELLED;
            g_running  = NULL;
            request_release(r);   /* the decode is over: the loader's reference goes */
            LeaveCriticalSection(&g_lock);

            InterlockedExchange(&g_running_id, -1);
            InterlockedExchange(&g_overlay, 0);

            if (st >= 0 && wanted) {
                publish_stage(&stage);
            } else {
                /* A decode abandoned halfway may already have handed over its
                   embedded preview. That stage is dropped: a superseded request
                   changes nothing on screen. */
                discard_stages_of(rid);
                loader_clear_stage(&stage);

                /* The overlay of an abandoned request went off: the UI thread
                   needs a repaint to drop it. */
                nudge_ui(LOADER_NUDGE_OVERLAY);
            }

            SetEvent(g_state_event);
        }
    }

    util_thread_shutdown();   /* this thread's last-error slot goes with it */
    return 0;
}

/* 1: the loader thread is up (or was up already). 0: it could not be started,
   and the reason is in the calling thread's last-error slot. */
int loader_thread_start(void)
{
    if (g_started) return 1;

    InitializeCriticalSection(&g_lock);
    g_queue_event = CreateEvent(NULL, FALSE, FALSE, NULL);
    g_state_event = CreateEvent(NULL, FALSE, FALSE, NULL);

    if (!g_queue_event || !g_state_event) {
        util_set_error("CreateEvent failed for the loader thread (error %lu)",
                       GetLastError());
        if (g_queue_event) CloseHandle(g_queue_event);
        if (g_state_event) CloseHandle(g_state_event);
        g_queue_event = g_state_event = NULL;
        DeleteCriticalSection(&g_lock);
        return 0;
    }

    QueryPerformanceFrequency(&g_qpc_freq);   /* the overlay timer's tick size */
    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i) image_init(&g_stages[i].pixels);

    g_active_id  = 0;
    g_running_id = -1;
    g_overlay    = 0;
    g_stop       = 0;

    /* The thread id comes from CreateThread itself: a caller that asks
       immediately after a request is posted must not see 0 because the thread
       has not reached its own body yet. */
    g_thread = CreateThread(NULL, 0, loader_thread, NULL, 0, &g_thread_id);
    if (!g_thread) {
        util_set_error("CreateThread failed for the loader thread (error %lu)",
                       GetLastError());
        g_thread_id = 0;
        CloseHandle(g_queue_event);
        CloseHandle(g_state_event);
        g_queue_event = g_state_event = NULL;
        DeleteCriticalSection(&g_lock);
        return 0;
    }

    g_started = 1;
    return 1;
}

int loader_thread_alive(void)
{
    return g_started && g_thread && WaitForSingleObject(g_thread, 0) == WAIT_TIMEOUT;
}

DWORD loader_thread_id(void) { return g_thread_id; }

void loader_thread_shutdown(void)
{
    if (!g_started) return;

    /* Nothing in flight survives the shutdown: the queue is emptied, the active
       id goes away and the running decode's `wanted` flag is cleared, so it
       returns at its next unit of work. */
    g_stop = 1;
    loader_cancel_pending();
    SetEvent(g_queue_event);   /* wake the thread so it can see the stop flag */

    if (g_thread) {
        /* Waiting forever is safe here: cancellation is cooperative and every
           decoder consults the flag at each block it reads, so the decode comes
           back in one unit of work. This runs only at process exit. */
        WaitForSingleObject(g_thread, INFINITE);
        CloseHandle(g_thread);
        g_thread = NULL;
    }

    EnterCriticalSection(&g_lock);
    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i) loader_clear_stage(&g_stages[i]);
    g_stage_head  = 0;
    g_stage_count = 0;
    g_head = g_tail = g_running = NULL;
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
