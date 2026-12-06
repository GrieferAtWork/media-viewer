#include "definc.h"
//

#include "loaderthread.h"

#include <string.h>

#include "config.h"
#include "util.h"
#include "mediatype.h"
#include "window.h"
#include "anim.h"
#include "media.h"

/* The record behind a posted request. It is private to this component: callers
   only ever pass the handle back to the functions loaderthread.h declares. */
struct LoaderThreadRequest {
    int                         request_id;      /* a tag, unique within one loader        */
    int                         references;      /* the loader's plus every caller's       */
    char*                       path;            /* the file to decode                     */
    RequestStatus               status;
    bool                        preview_published;  /* an embedded preview was handed over    */
    bool                        overlay_armed;      /* the decode passed the 10 ms mark       */
    bool                        first_frame_ready;  /* frame 0 of the media is decodable      */
    HANDLE                      first_frame_event;  /* manual reset: set when frame 0 is ready */
    long long                   posted_ms;          /* when the UI thread posted it           */
    struct LoaderThreadRequest* next;               /* link in the pending queue              */
};

/* A monotonic tick reading: the overlay timer and the waits use it, never a
   wall-clock date. */
static LARGE_INTEGER now_ticks(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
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
   which harvests it inside its own message handler. */
static void nudge_ui(int reason)
{
    HWND hwnd = window_handle();
    if (hwnd) PostMessageW(hwnd, WM_APP, (UINT_PTR)reason, 0);
}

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
    image_init(&s->pixels);
    s->path      = NULL;
    s->error     = NULL;
    s->text.data = NULL;
    s->text.len  = 0;
    s->ctx       = NULL;
}

static void publish_stage(LoaderThread* loader, MediaStage* s)
{
    AcquireSRWLockExclusive(&loader->_lock);
    publish_stage_locked(loader, s);
    ReleaseSRWLockExclusive(&loader->_lock);

    /* The nudge goes out before the event: a UI thread woken by the event must
       already have the message in its queue, otherwise a wait-then-pump test
       could miss the repaint the state change caused. */
    nudge_ui(LOADER_NUDGE_STAGE);
    SetEvent(loader->_state_event);
}

bool loader_take_stage(LoaderThread* loader, MediaStage* out)   // [lock]
{
    if (!out) return false;

    AcquireSRWLockExclusive(&loader->_lock);
    if (!loader->_stage_count) {
        ReleaseSRWLockExclusive(&loader->_lock);
        memset(out, 0, sizeof(*out));
        image_init(&out->pixels);
        return false;
    }

    int slot = loader->_stage_head;
    *out = loader->_stage_queue[slot];
    image_init(&loader->_stage_queue[slot].pixels);
    loader->_stage_queue[slot].path      = NULL;
    loader->_stage_queue[slot].error     = NULL;
    loader->_stage_queue[slot].text.data = NULL;
    loader->_stage_queue[slot].text.len  = 0;
    loader->_stage_queue[slot].ctx       = NULL;
    loader->_stage_head  = (loader->_stage_head + 1) % LOADER_STAGE_QUEUE;
    loader->_stage_count--;
    ReleaseSRWLockExclusive(&loader->_lock);
    return true;
}

int test_loader_pending_stages(LoaderThread* loader)            // [lock]
{
    AcquireSRWLockExclusive(&loader->_lock);
    int n = loader->_stage_count;
    ReleaseSRWLockExclusive(&loader->_lock);
    return n;
}

/* A stage of a request the UI thread abandoned never reaches the screen: the
   item already on screen stays the current one. Caller holds loader->_lock. */
static void discard_stages_of_locked(LoaderThread* loader, int request_id)
{
    MediaStage keep[LOADER_STAGE_QUEUE];
    int n = 0;
    for (int i = 0; i < loader->_stage_count; ++i) {
        MediaStage* s = &loader->_stage_queue[(loader->_stage_head + i) % LOADER_STAGE_QUEUE];
        if (s->request_id == request_id) loader_clear_stage(s);
        else                             keep[n++] = *s;
    }

    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i) {
        image_init(&loader->_stage_queue[i].pixels);
        loader->_stage_queue[i].path      = NULL;
        loader->_stage_queue[i].error     = NULL;
        loader->_stage_queue[i].text.data = NULL;
        loader->_stage_queue[i].text.len  = 0;
    }
    for (int i = 0; i < n; ++i) loader->_stage_queue[i] = keep[i];

    loader->_stage_head  = 0;
    loader->_stage_count = n;
}

/* ------------------------------------------------------------ request records */

/* A record is freed when its last reference goes. The loader holds one while
   the request is queued or running; every caller of loader_request holds one
   until it calls loader_request_close. Caller holds loader->_lock. */
static void request_release(LoaderThreadRequest* r)
{
    if (--r->references == 0) {
        if (r->first_frame_event) CloseHandle(r->first_frame_event);
        free(r->path);
        free(r);
    }
}

/* Creates a record and gives it the loader's reference. Caller holds _lock. */
static LoaderThreadRequest* record_new(LoaderThread* loader, const char* path)
{
    LoaderThreadRequest* r =
        (LoaderThreadRequest*)heap_alloc_zero(sizeof(LoaderThreadRequest));
    if (!r) return NULL;

    r->path = heap_strdup(path);
    if (!r->path) { free(r); return NULL; }

    r->request_id        = ++loader->_next_request_id;  /* a tag, never looked up again */
    r->references        = 1;                           /* the queue holds it           */
    r->status            = REQUEST_PENDING;
    r->posted_ms         = loader_now_ms(loader);
    r->first_frame_event = CreateEvent(NULL, TRUE, FALSE, NULL);   /* frame 0 is ready */
    return r;
}

/* Caller holds loader->_lock. */
static void push_record(LoaderThread* loader, LoaderThreadRequest* r)
{
    r->next = NULL;
    if (loader->_pending_tail) loader->_pending_tail->next = r;
    else                       loader->_pending_head = r;
    loader->_pending_tail = r;
}

/* Caller holds loader->_lock. The description of a unit is decoded before its
   media, so it goes in front of whatever is already queued. */
static void push_record_front(LoaderThread* loader, LoaderThreadRequest* r)
{
    r->next = loader->_pending_head;
    loader->_pending_head = r;
    if (!loader->_pending_tail) loader->_pending_tail = r;
}

/* Drops every queued request except the unit's description: a posted foreground
   request supersedes them all, but the description belongs to the unit that
   request is part of. Caller holds loader->_lock. */
static void drop_queued_locked(LoaderThread* loader)
{
    int keep = loader->_companion_request_id;

    LoaderThreadRequest* q = loader->_pending_head;
    loader->_pending_head = loader->_pending_tail = NULL;
    while (q) {
        LoaderThreadRequest* next = q->next;
        q->next = NULL;
        if (q->request_id == keep) {
            push_record(loader, q);           /* the description stays in front */
        } else {
            q->status = REQUEST_CANCELLED;
            request_release(q);               /* the queue's reference is gone */
        }
        q = next;
    }
}

/* Pops the next request the UI thread still wants. Caller holds loader->_lock. */
static LoaderThreadRequest* pop_record(LoaderThread* loader)
{
    LoaderThreadRequest* r = loader->_pending_head;
    if (r) {
        loader->_pending_head = r->next;
        if (!loader->_pending_head) loader->_pending_tail = NULL;
        r->next = NULL;
    }
    return r;
}

/* Caller holds loader->_lock. */
static bool request_is_active_locked(LoaderThread* loader, int request_id)
{
    return loader->_active_request_id == request_id
        || loader->_companion_request_id == request_id;
}

/* -------------------------------------------------------------- posting a request */

LoaderThreadRequest* loader_request(LoaderThread* loader, const char* path)   // [lock]
{
    if (!path || !path[0]) {
        util_set_error("no media file was given");
        return NULL;
    }

    AcquireSRWLockExclusive(&loader->_lock);

    LoaderThreadRequest* r = record_new(loader, path);
    if (r) {
        /* Everything queued before this request is superseded the moment it is
           posted, and the decode in flight is told to stop at its next unit of
           work. The unit's description keeps its place in front of it. */
        drop_queued_locked(loader);

        push_record(loader, r);
        loader->_active_request_id = r->request_id;
        r->references++;                    /* the caller holds one reference */
    }

    ReleaseSRWLockExclusive(&loader->_lock);

    if (r) {
        SetEvent(loader->_queue_event);
        SetEvent(loader->_state_event);
        return r;
    }

    util_set_error("could not queue the request for \"%s\"", path_basename(path));
    return NULL;
}

/* The other file of a split-screen unit. It is queued in front of the media:
   the description is on screen while a large media is still decoding. */
LoaderThreadRequest* loader_request_companion(LoaderThread* loader, const char* path)   // [lock]
{
    if (!path || !path[0]) {
        util_set_error("no media file was given");
        return NULL;
    }

    AcquireSRWLockExclusive(&loader->_lock);

    LoaderThreadRequest* r = record_new(loader, path);
    if (r) {
        push_record_front(loader, r);
        loader->_companion_request_id = r->request_id;
        r->references++;
    }

    ReleaseSRWLockExclusive(&loader->_lock);

    if (r) {
        SetEvent(loader->_queue_event);
        SetEvent(loader->_state_event);
        return r;
    }

    util_set_error("could not queue the request for \"%s\"", path_basename(path));
    return NULL;
}

/* Takes an extra reference to a request, for a caller that wants to keep asking
   about one the UI thread already owns. Returns the same handle. */
LoaderThreadRequest* test_loader_request_retain(LoaderThread* loader,
                                                LoaderThreadRequest* r)           // [lock]
{
    if (!r) return NULL;
    AcquireSRWLockExclusive(&loader->_lock);
    r->references++;                            /* this caller holds a reference too */
    ReleaseSRWLockExclusive(&loader->_lock);
    return r;
}

/* Releases the caller's reference to a request. The record is freed once the
   loader has also finished with it. */
void loader_request_close(LoaderThread* loader, LoaderThreadRequest* r)         // [lock]
{
    if (!r) return;

    AcquireSRWLockExclusive(&loader->_lock);
    request_release(r);
    ReleaseSRWLockExclusive(&loader->_lock);
}

/* The item being posted has no description of its own: the id stops pointing at
   one, and a queued description goes with the next foreground request. */
void loader_clear_companion(LoaderThread* loader)                                // [lock]
{
    AcquireSRWLockExclusive(&loader->_lock);
    loader->_companion_request_id = 0;
    ReleaseSRWLockExclusive(&loader->_lock);
}

/* Abandon every queued request. A synchronous load takes over the screen, so no
   request left in the queue may later publish a stage over it. */
void loader_cancel_pending(LoaderThread* loader)                                 // [lock]
{
    AcquireSRWLockExclusive(&loader->_lock);

    /* No description belongs to this load: dropping it is part of it. */
    loader->_companion_request_id = -1;
    drop_queued_locked(loader);

    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i)
        loader_clear_stage(&loader->_stage_queue[i]);
    loader->_stage_head  = 0;
    loader->_stage_count = 0;

    loader->_active_request_id = -1;            /* the running decode stops at its next check */
    ReleaseSRWLockExclusive(&loader->_lock);

    nudge_ui(LOADER_NUDGE_OVERLAY);
    if (loader->_state_event) SetEvent(loader->_state_event);
}

/* ------------------------------------------------------------------- querying */

bool loader_request_is_active(LoaderThread* loader, int request_id)              // [lock]
{
    AcquireSRWLockExclusive(&loader->_lock);
    bool active = request_is_active_locked(loader, request_id);
    ReleaseSRWLockExclusive(&loader->_lock);
    return active;
}

/* Caller holds loader->_lock. */
static bool request_flag_locked(LoaderThread* loader, const LoaderThreadRequest* r,
                                bool overlay_flag)
{
    if (!r) return false;
    return overlay_flag ? r->overlay_armed : r->preview_published;
}

static bool test_request_flag(LoaderThread* loader, const LoaderThreadRequest* r,
                              bool overlay_flag)
{
    AcquireSRWLockExclusive(&loader->_lock);
    bool v = request_flag_locked(loader, r, overlay_flag);
    ReleaseSRWLockExclusive(&loader->_lock);
    return v;
}

/* The loader thread owns these fields: it changes them with _lock held, so a
   reader holding the same lock cannot see a half-written record. */
static void mark_preview_delivered(LoaderThread* loader, LoaderThreadRequest* r)
{
    if (!r) return;
    AcquireSRWLockExclusive(&loader->_lock);
    r->preview_published = true;
    ReleaseSRWLockExclusive(&loader->_lock);
    SetEvent(loader->_state_event);
}

/* Once per request: the decode crossed the overlay threshold. The UI thread is
   nudged to composite the overlay. */
static void mark_overlay_armed(LoaderThread* loader, LoaderThreadRequest* r)
{
    if (!r) return;

    AcquireSRWLockExclusive(&loader->_lock);
    loader->_overlay_armed = true;
    r->overlay_armed       = true;
    ReleaseSRWLockExclusive(&loader->_lock);

    nudge_ui(LOADER_NUDGE_OVERLAY);
    SetEvent(loader->_state_event);
}

/* The first frame of the media is decodable: its pixels are in a stage, and the
   waiters on the request's own event are released. */
static void mark_first_frame_ready(LoaderThread* loader, LoaderThreadRequest* r)
{
    if (!r) return;

    AcquireSRWLockExclusive(&loader->_lock);
    r->first_frame_ready = true;
    ReleaseSRWLockExclusive(&loader->_lock);

    if (r->first_frame_event) SetEvent(r->first_frame_event);
    SetEvent(loader->_state_event);
}

bool test_loader_request_preview(LoaderThread* loader, const LoaderThreadRequest* r)   // [lock]
{ return test_request_flag(loader, r, false); }

bool test_loader_request_overlay(LoaderThread* loader, const LoaderThreadRequest* r)   // [lock]
{ return test_request_flag(loader, r, true); }

RequestStatus test_loader_status(LoaderThread* loader, const LoaderThreadRequest* r)   // [lock]
{
    if (!r) return REQUEST_PENDING;
    AcquireSRWLockExclusive(&loader->_lock);
    RequestStatus st = r->status;
    ReleaseSRWLockExclusive(&loader->_lock);
    return st;
}

int loader_request_id(const LoaderThreadRequest* r) { return r ? r->request_id : 0; }

bool test_loader_is_running(LoaderThread* loader)                                    // [lock]
{
    AcquireSRWLockExclusive(&loader->_lock);
    bool running = loader->_running_request_id != -1;
    ReleaseSRWLockExclusive(&loader->_lock);
    return running;
}

int loader_running_request_id(LoaderThread* loader)                                  // [lock]
{
    AcquireSRWLockExclusive(&loader->_lock);
    int id = loader->_running_request_id;
    ReleaseSRWLockExclusive(&loader->_lock);
    return id;
}

bool loader_overlay_armed(LoaderThread* loader)                                      // [lock]
{
    /* The overlay belongs to the decode in flight: it is off whenever nothing is
       running, so a finished or abandoned request cannot leave it on. */
    AcquireSRWLockExclusive(&loader->_lock);
    bool armed = loader->_running_request_id != -1 && loader->_overlay_armed;
    ReleaseSRWLockExclusive(&loader->_lock);
    return armed;
}

bool loader_idle(LoaderThread* loader)                                               // [lock]
{
    AcquireSRWLockExclusive(&loader->_lock);
    /* The queue holds only requests the UI thread still wants, so being idle is a
       pointer test - no history is scanned. */
    bool idle = loader->_running_request_id == -1 && loader->_pending_head == NULL;
    ReleaseSRWLockExclusive(&loader->_lock);
    return idle;
}

/* -------------------------------------------------------------------- the wait */

typedef bool (*LoaderPredicate)(LoaderThread*, const LoaderThreadRequest*);

static bool pred_idle(LoaderThread* loader, const LoaderThreadRequest* r)
{ (void)r; return loader_idle(loader); }

static bool pred_running(LoaderThread* loader, const LoaderThreadRequest* r)
{ (void)r; return test_loader_is_running(loader); }

static bool pred_loaded(LoaderThread* loader, const LoaderThreadRequest* r)
{ return test_loader_status(loader, r) == REQUEST_LOADED; }

static bool pred_terminal(LoaderThread* loader, const LoaderThreadRequest* r)
{
    RequestStatus st = test_loader_status(loader, r);
    return st != REQUEST_PENDING && st != REQUEST_RUNNING;
}

static bool pred_thumbnail(LoaderThread* loader, const LoaderThreadRequest* r)
{ return test_request_flag(loader, r, false); }

static bool pred_overlay(LoaderThread* loader, const LoaderThreadRequest* r)
{ return test_request_flag(loader, r, true); }

static bool pred_first_frame(LoaderThread* loader, const LoaderThreadRequest* r)
{
    AcquireSRWLockExclusive(&loader->_lock);
    bool v = r && r->first_frame_ready;
    ReleaseSRWLockExclusive(&loader->_lock);
    return v;
}

/* Blocks on `event` until the predicate holds. No polling: the loader thread sets
   the event at every state change it makes. */
static bool wait_on(LoaderThread* loader, HANDLE event, LoaderPredicate pred,
                    const LoaderThreadRequest* r, int timeout_ms)
{
    /* Checked before the "not started yet" guard: with nothing queued the loader
       is idle, and that is a predicate the caller may legitimately be waiting
       for. */
    if (pred(loader, r)) return true;
    if (!event) return false;
    if (timeout_ms < 0) {
        WaitForSingleObject(event, INFINITE);
        return pred(loader, r);
    }
    if (timeout_ms == 0) return false;

    long long deadline = loader_now_ms(loader) + (long long)timeout_ms;

    for (;;) {
        long long rem = deadline - loader_now_ms(loader);
        if (rem <= 0) return false;
        DWORD wait = (rem > 0x7fffffffL) ? 0x7fffffffL : (DWORD)rem;
        if (WaitForSingleObject(event, wait) == WAIT_TIMEOUT) return false;
        if (pred(loader, r)) return true;
    }
}

bool loader_wait_idle(LoaderThread* loader, int timeout_ms)                         // [lock]
{ return wait_on(loader, loader->_state_event, pred_idle, NULL, timeout_ms); }

bool test_loader_wait_running(LoaderThread* loader, int timeout_ms)                 // [lock]
{ return wait_on(loader, loader->_state_event, pred_running, NULL, timeout_ms); }

bool test_loader_wait_terminal(LoaderThread* loader, const LoaderThreadRequest* r,
                               int timeout_ms)                                       // [lock]
{ return wait_on(loader, loader->_state_event, pred_terminal, r, timeout_ms); }

bool test_loader_wait_loaded(LoaderThread* loader, const LoaderThreadRequest* r,
                             int timeout_ms)                                         // [lock]
{ return wait_on(loader, loader->_state_event, pred_loaded, r, timeout_ms); }

bool test_loader_wait_thumbnail(LoaderThread* loader, const LoaderThreadRequest* r,
                                int timeout_ms)                                      // [lock]
{ return wait_on(loader, loader->_state_event, pred_thumbnail, r, timeout_ms); }

bool test_loader_wait_overlay(LoaderThread* loader, const LoaderThreadRequest* r,
                              int timeout_ms)                                        // [lock]
{ return wait_on(loader, loader->_state_event, pred_overlay, r, timeout_ms); }

/* The wait uses the request's own event, set the moment the decoder hands over
   frame 0 - a streamed animation is playable while the rest is still read. */
bool test_loader_request_first_frame(LoaderThread* loader, const LoaderThreadRequest* r)   // [lock]
{ return pred_first_frame(loader, r); }

bool test_loader_wait_first_frame(LoaderThread* loader, const LoaderThreadRequest* r,
                                  int timeout_ms)                                    // [lock]
{
    HANDLE event = (r && r->first_frame_event) ? r->first_frame_event
                                               : loader->_state_event;
    return wait_on(loader, event, pred_first_frame, r, timeout_ms);
}

/* ----------------------------------------------------------- the cancel check */

typedef struct DecodeCookie {
    LoaderThread*          loader;         /* the loader running this decode       */
    LoaderThreadRequest*   request;        /* the record of the decode in flight   */
    long long              posted_ms;      /* when the request was posted          */
} DecodeCookie;

/* Consulted at every unit of work of a decode, so the elapsed time is read as
   the decode progresses - the "Loading..." timer is passive, there is no clock
   polling and no separate timer thread. */
static bool decode_cancel(void* cookie)
{
    DecodeCookie* c = (DecodeCookie*)cookie;

    if (!loader_request_is_active(c->loader, c->request->request_id)) return true;

    /* The "Loading..." overlay belongs to the media on screen, not to the
       companion file of a split-screen unit. */
    if (!loader_overlay_armed(c->loader) &&
        loader_request_is_active(c->loader, c->request->request_id) &&
        c->request->request_id == loader_running_request_id(c->loader) &&
        loader_now_ms(c->loader) - c->posted_ms >= LOADER_OVERLAY_MS) {
        mark_overlay_armed(c->loader, c->request);
    }
    return false;
}

typedef struct SinkCookie {
    LoaderThread*        loader;
    LoaderThreadRequest* request;         /* the record the preview belongs to, or NULL */
    int                  request_id;
    const char*          path;
    MediaFormat          format;
    MediaKind            kind;
    const Loader*        handler;
    const LoaderInfo*    info;
    bool                 publish;         /* false: a synchronous caller keeps no stages */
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
    s.pixels       = *thumb;              /* the sink owns the buffer from here on */
    image_init(thumb);
    s.format       = c->format;
    s.kind         = c->kind;
    s.loader       = c->handler;
    if (c->info)   s.info = *c->info;

    /* The stage is in the queue before the request is marked as having a
       preview: a waiter that sees the preview therefore also finds the pixels. */
    publish_stage(c->loader, &s);
    mark_preview_delivered(c->loader, c->request);
}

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

            if (st == LOAD_CANCELLED)      result = -1;
            else if (st != LOAD_OK)        out->error = heap_format("failed to read \"%s\": %s",
                                                    path_basename(path), util_last_error());
            else                           result = 1;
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
            out->error = heap_format("could not read \"%s\": %s",
                                     path_basename(path), util_last_error());
        } else {
            st = out->loader->open(&src, &opts, cancel, cancel_cookie, &ctx, &info);
            if (st == LOAD_OK) {
                out->info = info;
                const DecodeCookie* dc = (const DecodeCookie*)cancel_cookie;

                SinkCookie sink;
                sink.loader     = dc ? dc->loader : NULL;
                sink.request    = dc ? dc->request : NULL;
                sink.request_id = dc ? dc->request->request_id : 0;
                sink.path       = path;
                sink.format     = out->format;
                sink.kind       = out->kind;
                sink.handler    = out->loader;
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
                    bool animated = loader_is_animated(out->loader) && info.frames != 1;
                    bool streamed = animated && opts.stream_frames && info.can_seek;

                    if (out->loader->first) {
                        st = out->loader->first(ctx, &out->pixels, streamed ? 0 : 1,
                                              &frame, cancel, cancel_cookie);
                        out->first_delay = frame.delay_ms;

                        if (st == LOAD_OK) {
                            /* Frame 0 is in hand: the waiters on the request's
                               first-frame event are released before the remaining
                               frames are read. */
                            if (dc) mark_first_frame_ready(dc->loader, dc->request);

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
                        if (dc) mark_first_frame_ready(dc->loader, dc->request);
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
    LoaderThread* loader = (LoaderThread*)arg;

    for (;;) {
        WaitForSingleObject(loader->_queue_event, INFINITE);

        AcquireSRWLockExclusive(&loader->_lock);
        bool stop = loader->_stop_requested;
        ReleaseSRWLockExclusive(&loader->_lock);
        if (stop) break;

        for (;;) {
            LoaderThreadRequest* r;

            /* The queue is shared with the UI thread: popping and claiming are
               one locked step. */
            AcquireSRWLockExclusive(&loader->_lock);
            r = pop_record(loader);
            while (r && !request_is_active_locked(loader, r->request_id)) {
                r->status = REQUEST_CANCELLED;
                request_release(r);           /* the queue no longer holds it */
                SetEvent(loader->_state_event);
                r = pop_record(loader);
            }
            /* Claiming the request and marking the loader busy are one locked
               step: there is no moment where the queue is empty and the loader is
               idle while a decode is about to start. */
            if (r) {
                r->status                 = REQUEST_RUNNING;
                loader->_running_request_id = r->request_id;
                loader->_overlay_armed    = false;
            }
            ReleaseSRWLockExclusive(&loader->_lock);

            if (!r) break;

            SetEvent(loader->_state_event);

            /* The overlay timer counts from when the request was posted. */
            DecodeCookie cookie;
            cookie.loader    = loader;
            cookie.request   = r;
            cookie.posted_ms = r->posted_ms;

            MediaStage stage;
            int st  = decode_media(r->path, &stage, decode_cancel, &cookie, true);
            int rid = r->request_id;
            stage.request_id = rid;

            /* Publishing the stage, ending the "decode in flight" state and
               setting the request's terminal status are one locked step: a
               waiter never sees one without the others. A superseded decode is
               reported cancelled and publishes no stage. */
            AcquireSRWLockExclusive(&loader->_lock);

            bool active = request_is_active_locked(loader, rid);
            bool handed = st >= 0 && active;

            loader->_overlay_armed = false;

            if (handed) {
                publish_stage_locked(loader, &stage);
            } else {
                /* A preview handed over halfway is dropped too: a superseded
                   request changes nothing on screen. */
                discard_stages_of_locked(loader, rid);
                loader_clear_stage(&stage);
            }

            r->status = st == 1 ? (active ? REQUEST_LOADED : REQUEST_CANCELLED)
                                : st == 0 ? REQUEST_FAILED
                                          : REQUEST_CANCELLED;
            loader->_running_request_id = -1;
            request_release(r);       /* the decode is over: the loader's reference goes */
            ReleaseSRWLockExclusive(&loader->_lock);

            /* The nudge goes out before the event: a UI thread woken by the event
               already has the message that schedules its repaint. */
            nudge_ui(handed ? LOADER_NUDGE_STAGE : LOADER_NUDGE_OVERLAY);
            SetEvent(loader->_state_event);
        }

        /* No request is waiting: the playback pump produces the frame the clock
           asked for, one at a time. The reference the thread takes for the pass
           keeps the buffers a decode is writing into alive until it is over. */
        Anim* anim = media_getanimref();
        if (anim) {
            anim_pump(anim);
            anim_release(anim);
        }
    }

    util_thread_shutdown();   /* this thread's last-error slot goes with it */
    return 0;
}

void loader_wake(LoaderThread* loader)                                         // [lock]
{
    AcquireSRWLockExclusive(&loader->_lock);
    bool up = loader->_thread_is_up;
    ReleaseSRWLockExclusive(&loader->_lock);
    if (up) SetEvent(loader->_queue_event);   /* playback needs the loader thread */
}

void loader_nudge_frames(void) { nudge_ui(LOADER_NUDGE_FRAME); }

/* Prepare the loader the caller supplies and start its thread. */
bool loader_thread_init(LoaderThread* loader)
{
    if (!loader) return false;

    memset(loader, 0, sizeof(LoaderThread));
    loader->_running_request_id = -1;

    QueryPerformanceFrequency(&loader->_qpc_frequency);   /* the overlay timer's tick size */
    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i)
        image_init(&loader->_stage_queue[i].pixels);

    loader->_queue_event = CreateEvent(NULL, FALSE, FALSE, NULL);   /* a request is queued */
    loader->_state_event = CreateEvent(NULL, FALSE, FALSE, NULL);   /* a state changed     */
    if (!loader->_queue_event || !loader->_state_event) {
        util_set_error("the loader thread's events could not be created (error %lu)",
                       (unsigned long)GetLastError());
        if (loader->_queue_event) CloseHandle(loader->_queue_event);
        if (loader->_state_event) CloseHandle(loader->_state_event);
        loader->_queue_event = NULL;
        loader->_state_event = NULL;
        return false;
    }

    loader->_thread = CreateThread(NULL, 0, loader_thread, loader, 0, &loader->_thread_id);
    if (!loader->_thread) {
        util_set_error("the loader thread could not be created (error %lu)",
                       (unsigned long)GetLastError());
        CloseHandle(loader->_queue_event);
        CloseHandle(loader->_state_event);
        loader->_queue_event = NULL;
        loader->_state_event = NULL;
        return false;
    }

    AcquireSRWLockExclusive(&loader->_lock);
    loader->_thread_is_up = true;
    ReleaseSRWLockExclusive(&loader->_lock);
    return true;
}

DWORD test_loader_thread_id(LoaderThread* loader)                               // [lock]
{
    AcquireSRWLockExclusive(&loader->_lock);
    DWORD id = loader->_thread_id;
    ReleaseSRWLockExclusive(&loader->_lock);
    return id;
}

void loader_thread_fini(LoaderThread* loader)
{
    if (!loader || !loader->_queue_event) return;   /* never prepared, nothing to release */

    AcquireSRWLockExclusive(&loader->_lock);
    loader->_stop_requested = true;
    bool up = loader->_thread_is_up;
    ReleaseSRWLockExclusive(&loader->_lock);

    if (up) {
        /* Nothing in flight survives the shutdown: the queue is emptied and the
           active id goes away, so a running decode returns at its next unit of
           work. */
        loader_cancel_pending(loader);
        SetEvent(loader->_queue_event);   /* wake the thread so it sees the stop flag */

        if (loader->_thread) {
            /* Waiting forever is safe here: cancellation is cooperative and every
               decoder consults the flag at each block it reads, so the decode comes
               back in one unit of work. This runs only at process exit. */
            WaitForSingleObject(loader->_thread, INFINITE);
            CloseHandle(loader->_thread);
            loader->_thread = NULL;
        }
    }

    AcquireSRWLockExclusive(&loader->_lock);
    for (int i = 0; i < LOADER_STAGE_QUEUE; ++i)
        loader_clear_stage(&loader->_stage_queue[i]);
    loader->_stage_head    = 0;
    loader->_stage_count   = 0;
    loader->_pending_head  = NULL;
    loader->_pending_tail  = NULL;
    loader->_thread_is_up  = false;
    loader->_thread_id     = 0;
    ReleaseSRWLockExclusive(&loader->_lock);

    CloseHandle(loader->_queue_event);
    CloseHandle(loader->_state_event);
    loader->_queue_event = NULL;
    loader->_state_event = NULL;
}
