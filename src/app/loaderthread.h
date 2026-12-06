#ifndef APP_LOADERTHREAD_H
#define APP_LOADERTHREAD_H

#include "definc.h"
//

#include <windows.h>

#include "image.h"
#include "loader.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   loaderthread.c - posting requests and consuming them.

   The UI thread posts a request and returns; one loader thread drains the
   pending queue and hands back a *stage* - an embedded preview, the finished
   media, or the reason it failed. The UI thread harvests the stage in its
   message handler and applies it on its next composite pass.

   The pending queue contains only requests the UI thread still wants: posting a
   foreground request supersedes everything queued before it, and a decode in
   flight is stopped cooperatively - its cancel predicate checks whether its
   request is still the active one. A split-screen unit posts one companion
   request for its .txt beside the foreground request; both are active until a
   new foreground request replaces them.

   A posted request is a reference-counted record. The loader holds one
   reference - the queue while the request is pending, the decode while it is in
   flight - and the caller of loader_request holds another, released with
   loader_request_close.

   | request state      | meaning                                          |
   |--------------------|--------------------------------------------------|
   | REQUEST_PENDING    | queued, the loader thread has not started it     |
   | REQUEST_RUNNING    | the decode is in flight on the loader thread     |
   | REQUEST_LOADED     | the media's pixels have been handed over         |
   | REQUEST_FAILED     | the decode handed over an error text             |
   | REQUEST_CANCELLED  | a newer request superseded it; nothing was handed|

   Every wait blocks on an event the loader thread sets at each state change.
   There is no polling and no sleeping; the timeout is a safety net only.
   -------------------------------------------------------------------------- */

#define LOADER_OVERLAY_MS 10   /* a decode still in flight past this arms the overlay */

/* Why the loader thread nudged the window: the wParam of the WM_APP message. */
#define LOADER_NUDGE_STAGE   0  /* a stage is waiting to be harvested  */
#define LOADER_NUDGE_OVERLAY 1  /* the overlay appeared or went away   */
#define LOADER_NUDGE_FRAME   2  /* playback produced a frame           */

typedef enum RequestStatus {
    REQUEST_PENDING   = 0,
    REQUEST_RUNNING   = 1,
    REQUEST_LOADED    = 2,
    REQUEST_FAILED    = 3,
    REQUEST_CANCELLED = 4
} RequestStatus;

/* A posted request. The record itself is private to loaderthread.c: callers
   only ever pass the handle back to the functions below. */
typedef struct Request Request;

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

/* true when the loader thread is up, false when it could not be started; a
   failure leaves the reason in the calling thread's last-error slot. Idempotent. */
bool loader_thread_start(void);
void loader_thread_shutdown(void);   /* stops the thread and frees the queue    */
DWORD test_loader_thread_id(void);        /* its thread id, 0 before it is started   */

/* Wake the loader thread so it runs its playback pump. Nothing else on the UI
   thread decodes a frame. */
void loader_wake(void);
void loader_nudge_frames(void);    /* the window has a frame to harvest        */

/* Queue a foreground load. Returns the request handle, or NULL for an empty
   path. The caller owns one reference to the record and must release it with
   loader_request_close. */
Request* loader_request(const char* path);
void     loader_request_close(Request* r);

/* Queue the description side of a split-screen unit. It goes in front of the
   foreground request and is decoded first; a later foreground request leaves it
   in the queue. NULL for an empty path. */
Request* loader_request_companion(const char* path);

/* No description belongs to the item being loaded: forget the current one. */
void loader_clear_companion(void);

/* Adds a reference to a request so the caller can keep querying it after the
   UI thread has moved on. The added reference must be released with
   loader_request_close. */
Request* test_loader_request_retain(Request* r);

/* Abandon everything queued: a synchronous decode on the calling thread takes
   over the screen, and no queued request may publish a stage afterwards. */
void loader_cancel_pending(void);

int  loader_request_id(const Request* r); /* the request's own tag               */
RequestStatus test_loader_status(const Request* r); /* RequestStatus, PENDING for NULL     */
bool test_loader_is_running(void);             /* a decode is in flight               */
int  loader_running_request_id(void);     /* its tag, -1 when nothing is running */
bool loader_request_is_active(int id);    /* true when `id` is the request the UI wants */
bool loader_overlay_armed(void);          /* the in-flight decode passed 10 ms   */
bool loader_idle(void);                   /* nothing queued and nothing running  */
int  test_loader_pending_stages(void);         /* stages published but not yet harvested */

/* Per-request history, independent of what the loader is doing right now:
   did this request ever hand over a preview, or ever pass the 10 ms mark? */
bool test_loader_request_preview(const Request* r);
bool test_loader_request_overlay(const Request* r);

/* Frame 0 of the media is decoded: its pixels exist, the rest of the file need
   not have been read. */
bool test_loader_request_first_frame(const Request* r);

/* Explicit waits on loader state. false means "not reached within timeout_ms".
   The waits that name a request look at that request's own history: a preview
   wait succeeds when the request handed one over, an overlay wait when its
   decode passed the 10 ms mark, a first-frame wait when frame 0 is ready. */
bool loader_wait_idle(int timeout_ms);
bool test_loader_wait_running(int timeout_ms);
bool test_loader_wait_terminal(const Request* r, int timeout_ms);
bool test_loader_wait_loaded(const Request* r, int timeout_ms);
bool test_loader_wait_thumbnail(const Request* r, int timeout_ms);
bool test_loader_wait_overlay(const Request* r, int timeout_ms);
bool test_loader_wait_first_frame(const Request* r, int timeout_ms);

/* Harvest: true when a stage was waiting, and *out takes ownership of it. */
bool loader_take_stage(MediaStage* out);
void loader_clear_stage(MediaStage* s);

/* Decode on the calling thread: no queue, no cancellation, no preview stage.
   Returns true when the stage carries pixels. */
bool loader_decode_now(const char* path, MediaStage* out);

#endif
