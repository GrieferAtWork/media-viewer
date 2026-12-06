#ifndef APP_LOADERTHREAD_H
#define APP_LOADERTHREAD_H

#include "definc.h"
//

#include <windows.h>

#include "image.h"
#include "loader.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   loaderthread.c - a loader thread and the requests it drains.

   A LoaderThread owns one thread, the queue of requests it still has to
   decode and the stages it has published. loader_thread_init prepares an
   object the caller supplies; every call below works on that object, so any
   number of loaders can run side by side, each with its own thread.

   The UI thread posts a request and returns; the loader thread pops one
   request, decodes it, publishes a stage - an embedded preview, the finished
   media, or the reason it failed - and nudges the UI thread to harvest it.

   The pending queue holds only what the UI thread still wants: posting a
   foreground request supersedes everything queued before it, and a decode in
   flight stops at its next unit of work because its request is no longer the
   active one. A split-screen unit posts its .txt beside the media; both stay
   active until a new foreground request replaces them.

   A request record is reference counted: the loader holds one reference (the
   queue while it is pending, the decode while it runs) and loader_request's
   caller holds one until loader_request_close.

   | request state      | meaning                                          |
   |--------------------|--------------------------------------------------|
   | REQUEST_PENDING    | queued, the loader thread has not started it     |
   | REQUEST_RUNNING    | the decode is in flight on the loader thread     |
   | REQUEST_LOADED     | the media's pixels have been handed over         |
   | REQUEST_FAILED     | the decode handed over an error text             |
   | REQUEST_CANCELLED  | a newer request superseded it; nothing was handed|

   Every wait blocks on an event the loader thread sets at each state change:
   no polling, no sleeping; a timeout is a safety net only.
   -------------------------------------------------------------------------- */

#define LOADER_OVERLAY_MS 10   /* a decode still in flight past this arms the overlay */

/* Why the loader thread nudged the window: the wParam of the WM_APP message. */
#define LOADER_NUDGE_STAGE   0  /* a stage is waiting to be harvested  */
#define LOADER_NUDGE_OVERLAY 1  /* the overlay appeared or went away   */
#define LOADER_NUDGE_FRAME   2  /* playback produced a frame           */

/* Stages travel through a small FIFO: an embedded preview and the media that
   follows it are two stages of the same request, and the UI thread must see
   both - never the second one stepping over the first. */
#define LOADER_STAGE_QUEUE 4

typedef enum RequestStatus {
    REQUEST_PENDING   = 0,
    REQUEST_RUNNING   = 1,
    REQUEST_LOADED    = 2,
    REQUEST_FAILED    = 3,
    REQUEST_CANCELLED = 4
} RequestStatus;

/* A posted request. The record is private to loaderthread.c: callers only ever
   pass the handle back to the functions below. */
typedef struct LoaderThreadRequest LoaderThreadRequest;

/* What the loader thread hands to the UI thread. The stage owns its path, its
   error string, its document and its pixel buffer until somebody takes them
   over. An animated item leaves its context open: playback reads the remaining
   frames from it. */
typedef struct MediaStage {
    int           request_id;   /* the tag of the request this stage came from */
    bool          is_thumbnail; /* true: an embedded preview, not the media    */
    char*         path;         /* the file this stage came from             */
    char*         error;        /* NULL when the stage carries pixels        */
    TextDoc       text;         /* a text media: UTF-8, LF line endings;
                                   data NULL for every other kind            */
    Image         pixels;       /* empty for an error stage                  */
    MediaFormat   format;
    MediaKind     kind;
    LoaderInfo    info;         /* geometry the handler reported at open     */
    int           first_delay;  /* how long frame 0 is held, in ms           */
    const Loader* loader;       /* NULL when no handler covers the format    */
    LoaderCtx*    ctx;          /* open for animated media, NULL otherwise   */
    bool          keep_frames;  /* playback caches every frame it reads      */
} MediaStage;

/* One loader thread and everything it owns. The members belong to
   loaderthread.c; those marked [lock(_lock)] move only while _lock is held. */
typedef struct LoaderThread {
    SRWLOCK                _lock;                           /* guards the queue, the ids and the stages */
    HANDLE                 _thread;                         /* [0..1] its loader thread
                                                              [valid_if(_thread_is_up)]              */
    DWORD                  _thread_id;                      /* that thread's id, 0 while it is down */
    HANDLE                 _queue_event;                    /* [0..1] [valid_if(_thread_is_up)]
                                                              a request wants the thread           */
    HANDLE                 _state_event;                    /* [0..1] [valid_if(_thread_is_up)]
                                                              set at every state change            */
    LoaderThreadRequest*   _pending_head;                 /* [0..1] [lock(_lock)] the queue, in
                                                            posting order                          */
    LoaderThreadRequest*   _pending_tail;                 /* [0..1] [lock(_lock)]               */
    int                    _next_request_id;              /* [lock(_lock)] tags in posting order */
    int                    _active_request_id;            /* [lock(_lock)] what the UI asked for */
    int                    _companion_request_id;         /* [lock(_lock)] the .txt beside it    */
    int                    _running_request_id;           /* [lock(_lock)] the decode in flight,
                                                            -1 while the thread is idle          */
    bool                   _overlay_armed;                /* [lock(_lock)] that decode passed
                                                            the 10 ms mark                       */
    bool                   _thread_is_up;                 /* [lock(_lock)] the loader thread is
                                                            running                              */
    bool                   _stop_requested;               /* [lock(_lock)] the thread is being
                                                            shut down                            */
    MediaStage             _stage_queue[LOADER_STAGE_QUEUE]; /* [lock(_lock)] awaiting the
                                                            UI thread                            */
    int                    _stage_head;                   /* [lock(_lock)]                      */
    int                    _stage_count;                  /* [lock(_lock)]                      */
    LARGE_INTEGER          _qpc_frequency;                /* the tick size of this clock      */
} LoaderThread;

/* Prepare a loader the caller owns: its lock, its events, its empty queues, and
   its thread. false when its events or its thread could not be created; the
   reason lands in the calling thread's last-error slot. loader_thread_fini
   stops the thread and releases what the object holds, never the object. */
bool loader_thread_init(LoaderThread* loader);
void loader_thread_fini(LoaderThread* loader);

DWORD test_loader_thread_id(LoaderThread* loader);             // [lock]  its thread id, 0 while down

/* Wake the loader thread so it runs its playback pump. Nothing else on the UI
   thread decodes a frame. */
void loader_wake(LoaderThread* loader);                         // [lock]
void loader_nudge_frames(void);                                 /* posts the frame nudge     */

/* Queue a foreground load. The caller holds one reference to the record and
   releases it with loader_request_close. */
LoaderThreadRequest* loader_request(LoaderThread* loader, const char* path);             // [lock]
LoaderThreadRequest* loader_request_companion(LoaderThread* loader, const char* path);   // [lock]
void                 loader_request_close(LoaderThread* loader, LoaderThreadRequest* r); // [lock]
LoaderThreadRequest* test_loader_request_retain(LoaderThread* loader, LoaderThreadRequest* r); // [lock]

/* No description belongs to the item being loaded: forget the current one. */
void loader_clear_companion(LoaderThread* loader);              // [lock]

/* Abandon everything queued: a synchronous decode on the calling thread takes
   over the screen, and no queued request may publish a stage afterwards. */
void loader_cancel_pending(LoaderThread* loader);               // [lock]

int  loader_request_id(const LoaderThreadRequest* r);           /* the record's own tag      */
RequestStatus test_loader_status(LoaderThread* loader, const LoaderThreadRequest* r);     // [lock]
bool test_loader_is_running(LoaderThread* loader);              // [lock]
int  loader_running_request_id(LoaderThread* loader);           // [lock]
bool loader_request_is_active(LoaderThread* loader, int request_id); // [lock]
bool loader_overlay_armed(LoaderThread* loader);                // [lock]
bool loader_idle(LoaderThread* loader);                         // [lock]
int  test_loader_pending_stages(LoaderThread* loader);          // [lock]

/* Per-request history, independent of what the loader is doing right now:
   did this request ever hand over a preview, or ever pass the 10 ms mark? */
bool test_loader_request_preview(LoaderThread* loader, const LoaderThreadRequest* r);     // [lock]
bool test_loader_request_overlay(LoaderThread* loader, const LoaderThreadRequest* r);     // [lock]

/* Frame 0 of the media is decoded: its pixels exist, the rest of the file need
   not have been read. */
bool test_loader_request_first_frame(LoaderThread* loader, const LoaderThreadRequest* r); // [lock]

/* Explicit waits on loader state. false means "not reached within timeout_ms".
   The waits that name a request look at that request's own history. */
bool loader_wait_idle(LoaderThread* loader, int timeout_ms);                               // [lock]
bool test_loader_wait_running(LoaderThread* loader, int timeout_ms);                       // [lock]
bool test_loader_wait_terminal(LoaderThread* loader, const LoaderThreadRequest* r, int timeout_ms);  // [lock]
bool test_loader_wait_loaded(LoaderThread* loader, const LoaderThreadRequest* r, int timeout_ms);     // [lock]
bool test_loader_wait_thumbnail(LoaderThread* loader, const LoaderThreadRequest* r, int timeout_ms);   // [lock]
bool test_loader_wait_overlay(LoaderThread* loader, const LoaderThreadRequest* r, int timeout_ms);     // [lock]
bool test_loader_wait_first_frame(LoaderThread* loader, const LoaderThreadRequest* r, int timeout_ms);  // [lock]

/* Harvest: true when a stage was waiting, and *out takes ownership of it. */
bool loader_take_stage(LoaderThread* loader, MediaStage* out);    // [lock]
void loader_clear_stage(MediaStage* s);

/* Decode on the calling thread: no queue, no cancellation, no preview stage.
   Returns true when the stage carries pixels. */
bool loader_decode_now(const char* path, MediaStage* out);

#endif
