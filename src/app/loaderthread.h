#ifndef APP_LOADERTHREAD_H
#define APP_LOADERTHREAD_H

#include "definc.h"
//

#include <windows.h>

#include "image.h"
#include "loader.h"
#include "mediatype.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   loaderthread.c - one media item's decode and its playback pump.

   A LoaderThread belongs to one media item (media.c) and decodes exactly one
   file: the path it was prepared with. It owns the worker thread running that
   decode and the pump, the stages it has published, and the state of the single
   decode - there is no request queue, because there is only ever one request.

   The worker thread comes from a static pool of LOADER_WORKER_POOL threads. A
   LoaderThread claims one when it comes up - taken from the pool, or created
   when the pool is empty - and keeps it for its whole lifetime. When the
   LoaderThread is finalised the worker is handed back to the pool; if the pool
   is already full it is told to exit, joined, and its handle closed. The pool
   holds only workers that are not in use. A parked worker waits for the next
   claim for loader-thread-worker-timeout-ms, then leaves the pool and ends; a
   claim that arrives while it is leaving is still served. loader_pool_clear()
   empties the pool at process exit and between self-tests.

   The worker decodes the file, publishes a stage - an embedded preview, the
   finished media, or the reason it failed - and nudges the UI thread to harvest
   it. Afterwards it stays alive as long as the LoaderThread does: it is the
   thread that pumps the frames of an animation.

   | decode state      | meaning                                        |
   |-------------------|------------------------------------------------|
   | LOADER_PENDING    | the worker has not started the decode          |
   | LOADER_RUNNING    | the decode is in flight                        |
   | LOADER_LOADED     | the media's pixels have been handed over       |
   | LOADER_FAILED     | an error text was handed over                  |

   Every wait blocks on an event the worker sets at each state change: no
   polling, no sleeping; a timeout is a safety net only. Every entry point
   asserts the loader thread it is handed.
   -------------------------------------------------------------------------- */

#define LOADER_OVERLAY_MS 10   /* a decode still in flight past this arms the overlay */

/* Idle worker threads the pool keeps ready. */
#define LOADER_WORKER_POOL 3

/* Stages travel through a small FIFO: an embedded preview and the media that
   follows it are the two stages of one decode, and the UI thread must see
   both - never the second one stepping over the first. */
#define LOADER_STAGE_QUEUE 4

#define LOADER_NUDGE_STAGE   0  /* a stage is waiting to be harvested  */
#define LOADER_NUDGE_OVERLAY 1  /* the overlay appeared or went away   */
#define LOADER_NUDGE_FRAME   2  /* playback produced a frame           */

typedef enum LoaderStatus {
    LOADER_PENDING = 0,
    LOADER_RUNNING = 1,
    LOADER_LOADED  = 2,
    LOADER_FAILED  = 3
} LoaderStatus;

/* A worker thread of the pool. Its members are private to loaderthread.c. */
typedef struct LoaderWorker LoaderWorker;

/* What the loader thread hands to the UI thread. The stage owns its path, its
   error string, its document and its pixel buffer until somebody takes them
   over. An animated item leaves its context open: playback reads the remaining
   frames from it. */
typedef struct MediaStage {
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

/* One media item's loader. The members belong to loaderthread.c; those marked
   [lock(_lock)] move only while _lock is held. */
typedef struct LoaderThread {
    SRWLOCK          _lock;                            /* guards the state, the flags and the stages */
    struct Media*    _media;                           /* [1..1] [const] the item this thread decodes */
    Window*          _owner_window;                /* [1..1] [const] the window the nudges go to  */
    char*            _path;                            /* [1..1] [const] [owned] the one file this loader decodes */
    struct LoaderWorker* _worker;                      /* [0..1] [valid_if(_thread_is_up)] the
                                                      worker running this loader: handed back to
                                                      the pool at fini, not owned here      */
    HANDLE           _queue_event;                     /* [0..1] [owned] [valid_if(_thread_is_up)] a
                                                      wake-up for the pump or the stop       */
    HANDLE           _state_event;                     /* [0..1] [owned] [valid_if(_thread_is_up)] set
                                                      at every state change                  */
    HANDLE           _finished_event;                  /* [0..1] [owned] manual reset: the loader's
                                                      work is done, the worker parked        */
    HANDLE           _first_frame_event;               /* [0..1] [owned] manual reset: frame 0 of the
                                                      media is decodable                     */
    LoaderStatus     _status;                          /* [lock(_lock)] the state of the decode */
    long long        _started_ms;                      /* [lock(_lock)] when the decode began */
    bool             _preview_published;               /* [lock(_lock)] an embedded preview was
                                                      handed over                            */
    bool             _overlay_armed;                   /* [lock(_lock)] the decode passed the
                                                      10 ms mark                             */
    bool             _first_frame_ready;               /* [lock(_lock)] frame 0 is in a stage */
    bool             _thread_is_up;                    /* [lock(_lock)] the worker is running  */
    bool             _stop_requested;                  /* [lock(_lock)] the loader is being
                                                      shut down                              */
    bool             _abandoned;                       /* [lock(_lock)] the decode is no
                                                      longer wanted by the UI               */
    MediaStage       _stage_queue[LOADER_STAGE_QUEUE]; /* [0..LOADER_STAGE_QUEUE] [owned] [lock(_lock)]
                                                      ring of stages awaiting the UI thread  */
    int              _stage_head;                      /* [lock(_lock)] [0..LOADER_STAGE_QUEUE-1] ring
                                                      slot holding the oldest stage         */
    int              _stage_count;                     /* [lock(_lock)] [0..LOADER_STAGE_QUEUE] stages
                                                      waiting in the ring                   */
    LARGE_INTEGER    _qpc_frequency;                   /* [1..1] [const] the tick size of this clock */
} LoaderThread;

/* Prepare the loader the caller owns: its lock, its events, its empty queues,
   and the worker thread that decodes `path` for `media` and nudges `window`
   when the UI thread has something to harvest. false when its events or its
   thread could not be created; the reason lands in the calling thread's
   last-error slot. loader_thread_fini stops the worker, releases what the
   object holds, hands the worker back to the pool and ends the instance - it
   never frees the object. */
bool loader_thread_init(LoaderThread* loader, struct Media* media,
                        Window* owner_window, const char* path);
void loader_thread_fini(LoaderThread* loader);

/* Empty the worker pool: every parked worker is told to exit, joined, and its
   handle closed. Called when the process shuts down. */
void loader_pool_clear(void);

/* Wake the worker so it runs its playback pump. Nothing else decodes a frame. */
void loader_wake(LoaderThread* loader);                         // [lock]
void loader_nudge_frames(LoaderThread* loader);                 /* posts the frame nudge     */

/* The item this loader decodes is no longer the one on screen: its decode stops
   at the next unit of work and publishes nothing. The worker stays up for
   playback. */
void loader_abandon(LoaderThread* loader);                      // [lock]

LoaderStatus loader_status(LoaderThread* loader);               // [lock]
bool loader_running(LoaderThread* loader);                      // [lock] the decode is in flight
bool loader_idle(LoaderThread* loader);                         // [lock] the decode is terminal
bool loader_overlay_armed(LoaderThread* loader);                // [lock]

/* Explicit waits on the loader's state. false means "not reached within
   timeout_ms". */
bool loader_wait_idle(LoaderThread* loader, int timeout_ms);               // [lock]

/* Harvest: true when a stage was waiting, and *out takes ownership of it. */
bool loader_take_stage(LoaderThread* loader, MediaStage* out);  // [lock]
void loader_clear_stage(MediaStage* s);


#ifndef WITHOUT_TESTS
DWORD test_loader_thread_id(LoaderThread* loader);              // [lock]  its worker thread id, 0 while down
int  test_loader_pool_count(void);                              // [lock]  how many workers are parked
bool test_loader_wait_pool_empty(int timeout_ms);               // [lock]  false: one is still parked

int  test_loader_pending_stages(LoaderThread* loader);          // [lock]
bool test_loader_preview(LoaderThread* loader);                 // [lock] a preview was handed over
bool test_loader_first_frame(LoaderThread* loader);             // [lock] frame 0 is decodable

bool test_loader_wait_running(LoaderThread* loader, int timeout_ms);       // [lock]
bool test_loader_wait_loaded(LoaderThread* loader, int timeout_ms);        // [lock]
bool test_loader_wait_terminal(LoaderThread* loader, int timeout_ms);      // [lock]
bool test_loader_wait_thumbnail(LoaderThread* loader, int timeout_ms);     // [lock]
bool test_loader_wait_overlay(LoaderThread* loader, int timeout_ms);       // [lock]
bool test_loader_wait_first_frame(LoaderThread* loader, int timeout_ms);   // [lock]

/* Decode on the calling thread: no worker thread, no cancellation. Returns
   true when the stage carries pixels. */
bool test_loader_decode_now(const char* path, MediaStage* out);
#endif // !WITHOUT_TESTS
#endif
