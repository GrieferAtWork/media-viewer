#include "definc.h"
//

#include "loaderthread.h"

#include <string.h>

#include "config.h"
#include "util.h"
#include "mediatype.h"
#include "window.h"
#include "anim.h"

/* --------------------------------------------------------------------------
   Posting and consuming requests.

   The UI thread posts a request and returns. The loader thread pops one request
   from the pending queue, decodes it, publishes a stage and nudges the UI thread
   with a message. Nothing is polled and nothing is slept on.

   The pending queue holds only what the UI thread still wants: posting a
   foreground request supersedes everything queued before it, and a decode in
   flight stops at its next unit of work because its request is no longer the
   active one.

   A record is reference counted: one reference for the loader (the queue while
   pending, the decode while running) and one for the caller of loader_request.
   A record lives as long as somebody can still ask about it.

   | request state      | meaning                                          |
   |--------------------|--------------------------------------------------|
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
    RequestStatus   status;
    bool            preview;   /* true: an embedded preview stage was handed over   */
    bool            overlay;   /* true: this decode passed the LOADER_OVERLAY_MS mark */
    bool            first_frame;  /* true: frame 0 of the media is decodable   */
    HANDLE          first_event;  /* manual-reset: set when frame 0 is ready   */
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

static int              g_next_id       = 0;   /* tags requests in posting order */

static int              g_active_id   = 0;   /* hot copies for the fast path   */
static int              g_companion_id = 0;  /* the .txt beside the media       */
static int              g_running_id  = -1;
static int              g_overlay     = 0;   /* that decode passed 10 ms       */
static volatile bool    g_stop        = false;
static bool             g_started     = false;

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

    /* Divide before multiplying: every product stays small. */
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

    if (s->ctx) {
        if (s->loader) s->loader->close(s->ctx);
        s->ctx = NULL;
    }

    image_free(&s->pixels);
    free(s->path);
    free(s->error);
    free(s->text.data);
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

/* Playback needs the loader thread: a tick, a seek or a close wakes it. */
void loader_wake(void)
{
    if (g_started && g_queue_event) SetEvent(g_queue_event);
}

void loader_nudge_frames(void) { nudge_ui(LOADER_NUDGE_FRAME); }

/* Queues a stage. Caller holds g_lock. */
static void publish_stage_locked(MediaStage* s)
{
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

    /* Ownership of the pixels, path, error, text and context moves into the
       queue, so the caller's stage is empty and can be cleared safely. */
    image_init(&s->pixels);
    s->path = NULL;
    s->error = NULL;
    s->text.data = NULL;
    s->text.len  = 0;
    s->ctx  = NULL;
}

/* The loader thread never draws: it queues a stage and nudges the UI thread,
   which harvests it inside its own message handler. */
static void publish_stage(MediaStage* s)
{
    EnterCriticalSection(&g_lock);
    publish_stage_locked(s);
    LeaveCriticalSection(&g_lock);

    /* The nudge goes out before the event: a UI thread woken by the event must
       already have the message in its queue, otherwise a wait-then-pump test
       could miss the repaint the state change caused. */
    nudge_ui(LOADER_NUDGE_STAGE);
    SetEvent(g_state_event);
}

bool loader_take_stage(MediaStage* out)
{
    if (!out || !g_started) return false;

    EnterCriticalSection(&g_lock);
    if (!g_stage_count) {
        LeaveCriticalSection(&g_lock);
        memset(out, 0, sizeof(*out));
        image_init(&out->pixels);
        return false;
    }

    int slot = g_stage_head;
    *out = g_stages[slot];
    image_init(&g_stages[slot].pixels);
    g_stages[slot].path = NULL;
    g_stages[slot].error = NULL;
    g_stages[slot].text.data = NULL;
    g_stages[slot].text.len  = 0;
    g_stages[slot].ctx  = NULL;
    g_stage_head = (g_stage_head + 1) % LOADER_STAGE_QUEUE;
    g_stage_count--;
    LeaveCriticalSection(&g_lock);
    return true;
}

int test_loader_pending_stages(void)
{
    if (!g_started) return 0;
    EnterCriticalSection(&g_lock);
    int n = g_stage_count;
    LeaveCriticalSection(&g_lock);
    return n;
}

/* A stage of a request the UI thread abandoned never reaches the screen: the
   item already on screen stays the current one. Caller holds g_lock. */
static void discard_stages_of_locked(int id)
{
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
        g_stages[i].text.data = NULL;
        g_stages[i].text.len  = 0;
    }
    for (int i = 0; i < n; ++i) g_stages[i] = keep[i];

    g_stage_head  = 0;
    g_stage_count = n;
}

/* ------------------------------------------------------------ request records */

/* A record is freed when its last reference goes. The loader holds one while
   the request is queued or running; every caller of loader_request holds one
   until it calls loader_request_close. Caller holds g_lock. */
static void request_release(Request* r)
{
    if (InterlockedDecrement(&r->refs) == 0) {
        if (r->first_event) CloseHandle(r->first_event);
        free(r->path);
        free(r);
    }
}

/* Creates a record and gives it the loader's reference. */
static Request* record_new(const char* path)
{
    Request* r = (Request*)heap_alloc_zero(sizeof(Request));
    if (!r) return NULL;

    r->path = heap_strdup(path);
    if (!r->path) { free(r); return NULL; }

    r->id        = ++g_next_id;      /* a tag, never looked up again */
    r->refs      = 1;                /* the queue holds it           */
    r->status    = REQUEST_PENDING;
    r->issued_ms = now_ms();
    r->first_event = CreateEvent(NULL, TRUE, FALSE, NULL);  /* frame 0 is ready */
    return r;
}

/* Caller holds g_lock. */
static void push_record(Request* r)
{
    r->next = NULL;
    if (g_tail) g_tail->next = r;
    else        g_head = r;
    g_tail = r;
}

/* Caller holds g_lock. The description of a unit is decoded before its media,
   so it goes in front of whatever is already queued. */
static void push_record_front(Request* r)
{
    r->next = g_head;
    g_head = r;
    if (!g_tail) g_tail = r;
}

/* Drops every queued request except the unit's description: a posted foreground
   request supersedes them all, but the description belongs to the unit that
   request is part of. Caller holds g_lock. */
static void drop_queued_locked(void)
{
    int keep = InterlockedCompareExchange(&g_companion_id, 0, 0);

    Request* q = g_head;
    g_head = g_tail = NULL;
    while (q) {
        Request* next = q->next;
        q->next  = NULL;
        if (q->id == keep) {
            push_record(q);           /* the description stays in front */
        } else {
            q->status = REQUEST_CANCELLED;
            request_release(q);       /* the queue's reference is gone */
        }
        q = next;
    }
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
           work. The unit's description keeps its place in front of it. */
        drop_queued_locked();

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

    util_set_error("could not queue the request for \"%s\"", path_basename(path));
    return NULL;
}

/* The other file of a split-screen unit. It is queued in front of the media:
   the description is on screen while a large media is still decoding. */
Request* loader_request_companion(const char* path)
{
    if (!path || !path[0]) {
        util_set_error("no media file was given");
        return NULL;
    }
    if (!loader_thread_start()) return NULL;

    EnterCriticalSection(&g_lock);

    Request* r = record_new(path);
    if (r) {
        push_record_front(r);
        InterlockedExchange(&g_companion_id, r->id);
        InterlockedIncrement(&r->refs);
    }

    LeaveCriticalSection(&g_lock);

    if (r) {
        SetEvent(g_queue_event);
        SetEvent(g_state_event);
        return r;
    }

    util_set_error("could not queue the request for \"%s\"", path_basename(path));
    return NULL;
}

/* Takes an extra reference to a request, for a caller that wants to keep asking
   about one the UI thread already owns. Returns the same handle. */
Request* test_loader_request_retain(Request* r)
{
    if (r) InterlockedIncrement(&r->refs);   /* the caller already holds a reference */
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

/* The item being posted has no description of its own: the id stops pointing at
   one, and a queued description goes with the next foreground request. */
void loader_clear_companion(void)
{
    if (!g_started) return;

    EnterCriticalSection(&g_lock);
    InterlockedExchange(&g_companion_id, 0);
    LeaveCriticalSection(&g_lock);
}

/* Abandon every queued request. A synchronous load takes over the screen, so no
   request left in the queue may later publish a stage over it. */
void loader_cancel_pending(void)
{
    if (!g_started) return;

    EnterCriticalSection(&g_lock);

    /* No description belongs to this load: dropping it is part of it. */
    InterlockedExchange(&g_companion_id, -1);
    drop_queued_locked();

    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i) loader_clear_stage(&g_stages[i]);
    g_stage_head  = 0;
    g_stage_count = 0;

    InterlockedExchange(&g_active_id, -1);     /* the running decode stops at its next check */
    LeaveCriticalSection(&g_lock);

    nudge_ui(LOADER_NUDGE_OVERLAY);
    SetEvent(g_state_event);
}

/* ------------------------------------------------------------------- querying */

static bool test_request_flag(const Request* r, bool overlay_flag)
{
    if (!r || !g_started) return false;
    EnterCriticalSection(&g_lock);
    bool v = overlay_flag ? r->overlay : r->preview;
    LeaveCriticalSection(&g_lock);
    return v;
}

/* The loader thread owns these fields; it changes them with g_lock held, so a
   reader holding the same lock cannot see a half-written record. */
static void mark_preview_delivered(Request* r)
{
    if (!r) return;
    EnterCriticalSection(&g_lock);
    r->preview = true;
    LeaveCriticalSection(&g_lock);
    SetEvent(g_state_event);
}

/* Once per request: the decode crossed the overlay threshold. The UI thread is
   nudged to composite the overlay. */
static void mark_overlay_armed(Request* r)
{
    if (!r) return;
    InterlockedExchange(&g_overlay, 1);

    EnterCriticalSection(&g_lock);
    r->overlay = true;
    LeaveCriticalSection(&g_lock);

    nudge_ui(LOADER_NUDGE_OVERLAY);
    SetEvent(g_state_event);
}

/* The first frame of the media is decodable: its pixels are in a stage, and the
    waiters on the request's own event are released. */
static void mark_first_frame_ready(Request* r)
{
    if (!r) return;

    EnterCriticalSection(&g_lock);
    r->first_frame = true;
    LeaveCriticalSection(&g_lock);

    if (r->first_event) SetEvent(r->first_event);
    SetEvent(g_state_event);
}

bool test_loader_request_preview(const Request* r) { return test_request_flag(r, false); }
bool test_loader_request_overlay(const Request* r) { return test_request_flag(r, true); }

RequestStatus test_loader_status(const Request* r)
{
    if (!r || !g_started) return REQUEST_PENDING;
    EnterCriticalSection(&g_lock);
    RequestStatus st = r->status;
    LeaveCriticalSection(&g_lock);
    return st;
}

int loader_request_id(const Request* r) { return r ? r->id : 0; }

bool test_loader_is_running(void)       { return InterlockedCompareExchange(&g_running_id, 0, 0) != -1; }
int loader_running_request_id(void) { return InterlockedCompareExchange(&g_running_id, 0, 0); }

bool loader_request_is_active(int id)
{
    if (InterlockedCompareExchange(&g_active_id, 0, 0) == id) return true;
    return InterlockedCompareExchange(&g_companion_id, 0, 0) == id;
}

bool loader_overlay_armed(void)
{
    /* The overlay belongs to the decode in flight: it is off whenever nothing is
       running, so a finished or abandoned request cannot leave it on. */
    if (InterlockedCompareExchange(&g_running_id, 0, 0) == -1) return false;
    return InterlockedCompareExchange(&g_overlay, 0, 0) != 0;
}

bool loader_idle(void)
{
    if (!g_started) return true;
    if (InterlockedCompareExchange(&g_running_id, 0, 0) != -1) return false;

    /* The queue holds only requests the UI thread still wants, so being idle is a
       pointer test - no history is scanned. */
    EnterCriticalSection(&g_lock);
    bool queued = g_head != NULL;
    LeaveCriticalSection(&g_lock);
    return !queued;
}

/* -------------------------------------------------------------------- the wait */

static bool pred_idle(const Request* r)      { (void)r; return loader_idle(); }
static bool test_pred_running(const Request* r)  { (void)r; return test_loader_is_running(); }
static bool test_pred_loaded(const Request* r)   { return test_loader_status(r) == REQUEST_LOADED; }
static bool test_pred_terminal(const Request* r)
{
    RequestStatus st = test_loader_status(r);
    return st != REQUEST_PENDING && st != REQUEST_RUNNING;
}
static bool test_pred_thumbnail(const Request* r) { return test_request_flag(r, false); }
static bool test_pred_overlay(const Request* r)   { return test_request_flag(r, true); }
static bool test_pred_first_frame(const Request* r)
{
    if (!r || !g_started) return false;
    EnterCriticalSection(&g_lock);
    bool v = r->first_frame;
    LeaveCriticalSection(&g_lock);
    return v;
}

/* Blocks on `event` until the predicate holds. No polling: the loader thread sets
   the event at every state change it makes. */
static bool wait_on(HANDLE event, bool (*pred)(const Request*), const Request* r, int timeout_ms)
{
    /* Checked before the "not started yet" guard: with nothing queued the loader
       is idle, and that is a predicate the caller may legitimately be waiting
       for. */
    if (pred(r)) return true;
    if (!g_started || !event) return false;
    if (timeout_ms < 0) {
        WaitForSingleObject(event, INFINITE);
        return pred(r);
    }
    if (timeout_ms == 0) return false;

    long long deadline = now_ms() + (long long)timeout_ms;

    for (;;) {
        long long rem = deadline - now_ms();
        if (rem <= 0) return false;
        DWORD wait = (rem > 0x7fffffffL) ? 0x7fffffffL : (DWORD)rem;
        if (WaitForSingleObject(event, wait) == WAIT_TIMEOUT) return false;
        if (pred(r)) return true;
    }
}

static bool wait_for(bool (*pred)(const Request*), const Request* r, int timeout_ms)
{
    return wait_on(g_state_event, pred, r, timeout_ms);
}

bool loader_wait_idle(int timeout_ms)             { return wait_for(pred_idle, NULL, timeout_ms); }
bool test_loader_wait_running(int timeout_ms)          { return wait_for(test_pred_running, NULL, timeout_ms); }
bool test_loader_wait_terminal(const Request* r, int ms) { return wait_for(test_pred_terminal, r, ms); }
bool test_loader_wait_loaded(const Request* r, int ms)   { return wait_for(test_pred_loaded, r, ms); }
bool test_loader_wait_thumbnail(const Request* r, int ms) { return wait_for(test_pred_thumbnail, r, ms); }
bool test_loader_wait_overlay(const Request* r, int ms)   { return wait_for(test_pred_overlay, r, ms); }

/* Frame 0 of the media is decodable. The wait uses the request's own event, which
   is set the moment the decoder hands over frame 0 - a streamed animation is
   already playable while the rest of the file is still being read. */
bool test_loader_request_first_frame(const Request* r) { return test_pred_first_frame(r); }
bool test_loader_wait_first_frame(const Request* r, int ms)
{
    HANDLE event = (r && r->first_event) ? r->first_event : g_state_event;
    return wait_on(event, test_pred_first_frame, r, ms);
}

/* ----------------------------------------------------------- the cancel check */

typedef struct DecodeCookie {
    Request*   r;           /* the record of the decode in flight        */
    long long  start_ms;    /* when the request was posted               */
} DecodeCookie;

/* Consulted at every unit of work of a decode, so the elapsed time is read as
   the decode progresses - the "Loading..." timer is passive, there is no clock
   polling and no separate timer thread. */
static bool decode_cancel(void* cookie)
{
    DecodeCookie* c = (DecodeCookie*)cookie;

    if (!loader_request_is_active(c->r->id)) return true;

    /* The "Loading..." overlay belongs to the media on screen, not to the
       companion file of a split-screen unit. */
    if (!InterlockedCompareExchange(&g_overlay, 0, 0) &&
        InterlockedCompareExchange(&g_active_id, 0, 0) == c->r->id) {
        if (now_ms() - c->start_ms >= LOADER_OVERLAY_MS) mark_overlay_armed(c->r);
    }
    return false;
}

typedef struct SinkCookie {
    Request*      request;      /* the record the preview belongs to, or NULL */
    int           request_id;
    const char*   path;
    MediaFormat   format;
    MediaKind     kind;
    const Loader* loader;
    const LoaderInfo* info;
    bool          publish;   /* false: a synchronous caller keeps no stages */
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
    s.is_thumbnail = true;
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

/* Every frame of an animation is decoded on the loader thread by the playback
   pump (anim.c): the stage publishes frame 0 and hands the open context over. */

/* 1: pixels in *out. 0: an error text in *out. -1: cancelled, nothing produced. */
static int decode_media(const char* path, MediaStage* out,
                        CancelCheckFn cancel, void* cancel_cookie, bool publish_preview)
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
    out->loader = loader_find_format(probe.format);

    int result = 0;

    /* A text media is read through the same stream every decoder uses. */
    if (loader_is_text(out->loader)) {
        ByteSource src;
        if (!source_open(&probe, &src)) {
            out->error = heap_format("could not read \"%s\": %s",
                                     path_basename(path), util_last_error());
        } else {
            LoadStatus st = out->loader->text(&src, &out->text, cancel, cancel_cookie);
            source_close(&src);

            if (st == LOAD_CANCELLED) {
                result = -1;
            } else if (st != LOAD_OK) {
                out->error = heap_format("failed to read \"%s\": %s",
                                         path_basename(path), util_last_error());
            } else {
                result = 1;
            }
        }
    } else if (!out->loader) {
        out->error = heap_format("no media handler covers %s (\"%s\")",
                                 mediatype_format_name(probe.format), path_basename(path));
    } else if (!loader_decoder_ready(out->loader)) {
        out->error = heap_format("%s has no decoder yet (handler %s)",
                                 mediatype_format_name(probe.format), out->loader->name);
    } else {
        LoaderOptions opts;
        opts.stream_frames = true;
        config_lock();
        opts.stream_frames = config()->stream_animations;
        config_unlock();

        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        memset(&info, 0, sizeof(info));

        /* The probe's handle is the decoder's: the file is opened exactly once
           and the decoder releases it. */
        LoadStatus st = LOAD_ERROR;
        ByteSource src;
        if (!source_open(&probe, &src)) {
            out->error = heap_format("could not read \"%s\": %s", path_basename(path), util_last_error());
        } else {
            st = out->loader->open(&src, &opts, cancel, cancel_cookie,
                                   &ctx, &info);
            if (st == LOAD_OK) {
                out->info = info;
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

                    /* A streamed animation keeps the context open: playback pulls
                       one frame at a time from it. A full load keeps it open too,
                       with playback filling a cache of every frame as it reads it. */
                    /* A handler with a `next` entry is not necessarily animated:
                       a still PNG has one. Only media with more than one frame
                       keeps the context open. */
                    bool animated  = loader_is_animated(out->loader) && info.frames != 1;
                    bool streamed  = animated && opts.stream_frames && info.can_seek;

                    if (out->loader->first) {
                        st = out->loader->first(ctx, &out->pixels, streamed ? 0 : 1,
                                               &frame, cancel, cancel_cookie);
                        out->first_delay = frame.delay_ms;

                        if (st == LOAD_OK) {
                            /* Frame 0 is in hand: the waiters on the request's
                               first-frame event are released before the remaining
                               frames are read. */
                            const DecodeCookie* dc = (const DecodeCookie*)cancel_cookie;
                            mark_first_frame_ready(dc ? dc->r : NULL);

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
                        const DecodeCookie* dc = (const DecodeCookie*)cancel_cookie;
                        mark_first_frame_ready(dc ? dc->r : NULL);
                    }
                }

                /* An opened context is closed unless a streamed animation takes it
                   over: an abandoned decode still owns its buffers. */
                if (!out->ctx) out->loader->close(ctx);
            }
        }

        if (st == LOAD_OK)         result = 1;
        else if (st == LOAD_CANCELLED) result = -1;
        else {
            const char* msg = util_last_error();
            out->error = heap_format("failed to read \"%s\": %s", path_basename(path),
                                     msg && msg[0] ? msg : "the decoder produced no pixels");
        }
    }

    mediatype_probe_free(&probe);

    if (result == -1) {
        image_free(&out->pixels);
        error_clear(&out->error);
    }
    return result;
}

bool loader_decode_now(const char* path, MediaStage* out)
{
    if (!out) return false;
    return decode_media(path, out, NULL, NULL, false) == 1;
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

            /* The queue is shared with the UI thread: popping and claiming are
               one locked step. */
            EnterCriticalSection(&g_lock);
            r = pop_record();
            while (r && !loader_request_is_active(r->id)) {
                r->status = REQUEST_CANCELLED;
                request_release(r);       /* the queue no longer holds it */
                SetEvent(g_state_event);
                r = pop_record();
            }
            /* Claiming the request and marking the loader busy are one locked
               step: between the two there is no moment where the queue is empty
               and the loader is idle while a decode is about to start. */
            if (r) {
                r->status = REQUEST_RUNNING;
                InterlockedExchange(&g_running_id, r->id);
            }
            LeaveCriticalSection(&g_lock);

            if (!r) break;

            InterlockedExchange(&g_overlay, 0);
            SetEvent(g_state_event);

            /* The overlay timer starts when the request was posted, not when the
               decode started: the cookie carries the posting timestamp. */
            DecodeCookie cookie;
            cookie.r        = r;
            cookie.start_ms = r->issued_ms;

            MediaStage stage;
            int st  = decode_media(r->path, &stage, decode_cancel, &cookie, true);
            int rid = r->id;
            stage.request_id = rid;

            /* The hand-over of the stage, the end of the "decode in flight"
               state and the request's terminal status are one locked step: a
               waiter that reads a finished request never finds the loader still
               busy, and a waiter that finds the loader idle never finds a stage
               unpublished behind it. A decode superseded while it was running is
               reported cancelled and publishes no stage. */
            EnterCriticalSection(&g_lock);

            bool active  = loader_request_is_active(rid);
            bool handed  = st >= 0 && active;

            InterlockedExchange(&g_overlay, 0);

            if (handed) {
                publish_stage_locked(&stage);
            } else {
                /* A decode abandoned halfway may already have handed over its
                   embedded preview. That stage is dropped: a superseded request
                   changes nothing on screen. */
                discard_stages_of_locked(rid);
                loader_clear_stage(&stage);
            }

            r->status  = st == 1 ? (active ? REQUEST_LOADED : REQUEST_CANCELLED)
                                 : st == 0 ? REQUEST_FAILED
                                           : REQUEST_CANCELLED;
            InterlockedExchange(&g_running_id, -1);
            request_release(r);   /* the decode is over: the loader's reference goes */
            LeaveCriticalSection(&g_lock);

            /* The nudge goes out before the event: a UI thread woken by the event
               already has the message that schedules its repaint. An abandoned
               request's "Loading..." overlay went off with it, so it needs a
               repaint too. */
            nudge_ui(handed ? LOADER_NUDGE_STAGE : LOADER_NUDGE_OVERLAY);
            SetEvent(g_state_event);
        }

        /* No request is waiting: the playback pump produces the frame the clock
           asked for, one at a time. */
        anim_pump();
    }

    util_thread_shutdown();   /* this thread's last-error slot goes with it */
    return 0;
}

/* true: the loader thread is up (or was up already). false: it could not be
   started, and the reason is in the calling thread's last-error slot. */
bool loader_thread_start(void)
{
    if (g_started) return true;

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
        return false;
    }

    QueryPerformanceFrequency(&g_qpc_freq);   /* the overlay timer's tick size */
    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i) image_init(&g_stages[i].pixels);

    g_active_id  = 0;
    g_companion_id = 0;
    g_running_id = -1;
    g_overlay    = 0;
    g_stop       = false;

    /* CreateThread supplies the thread id. */
    g_thread = CreateThread(NULL, 0, loader_thread, NULL, 0, &g_thread_id);
    if (!g_thread) {
        util_set_error("CreateThread failed for the loader thread (error %lu)",
                       GetLastError());
        g_thread_id = 0;
        CloseHandle(g_queue_event);
        CloseHandle(g_state_event);
        g_queue_event = g_state_event = NULL;
        DeleteCriticalSection(&g_lock);
        return false;
    }

    g_started = true;
    return true;
}

DWORD test_loader_thread_id(void) { return g_thread_id; }

void loader_thread_shutdown(void)
{
    if (!g_started) return;

    /* Nothing in flight survives the shutdown: the queue is emptied and the
       active id goes away, so a running decode returns at its next unit of work. */
    g_stop = true;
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

    /* Contexts playback handed over for the pump to release: the pump is gone,
       so they are released here. */
    anim_close_pending();

    EnterCriticalSection(&g_lock);
    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i) loader_clear_stage(&g_stages[i]);
    g_stage_head  = 0;
    g_stage_count = 0;
    g_head = g_tail = NULL;
    LeaveCriticalSection(&g_lock);

    CloseHandle(g_queue_event);
    CloseHandle(g_state_event);
    g_queue_event = g_state_event = NULL;
    DeleteCriticalSection(&g_lock);

    g_active_id  = 0;
    g_companion_id = 0;
    g_running_id = -1;
    g_overlay    = 0;
    g_stop       = false;
    g_started    = false;
}
