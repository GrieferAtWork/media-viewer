#ifndef APP_LOADERTHREAD_H
#define APP_LOADERTHREAD_H

#include "definc.h"

#include <windows.h>

#include "image.h"
#include "gpu.h"
#include "config.h"      /* Config: the settings a decode reads */
#include "loader.h"
#include "mediatype.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

#ifndef APP_VIDEO_FWD
#define APP_VIDEO_FWD
typedef struct Video Video;     /* opaque: the object video.c defines */
#endif /* APP_VIDEO_FWD */

/* --------------------------------------------------------------------------
 * loaderthread.c - one media item's decode and its playback pump. A LoaderThread
 * belongs to one media item and decodes exactly one file - the path it was
 * prepared with - so there is no request queue. Its worker comes from a static
 * pool, is claimed at init and handed back at fini. The worker sniffs the file,
 * publishes a stage (preview, finished media, or the failure reason) and nudges
 * the UI thread to harvest it, then stays alive as the playback pump: the frames
 * of an animation, the decoding of a video. Every wait blocks on an event the
 * worker sets: no polling, no sleeping. Details: doc/loaderthread.md.
 * -------------------------------------------------------------------------- */

/* Idle worker threads the pool keeps ready. */
#define LOADER_WORKER_POOL 3

/* Stages travel through a small FIFO: an embedded preview and the media that
 * follows it are the two stages of one decode, and the UI thread must see
 * both - never the second one stepping over the first. */
#define LOADER_STAGE_QUEUE 4

#define LOADER_NUDGE_STAGE   0  /* a stage is waiting to be harvested */
#define LOADER_NUDGE_OVERLAY 1  /* the overlay appeared or went away */
#define LOADER_NUDGE_FRAME   2  /* a frame landed with nothing pacing it */
#define LOADER_NUDGE_PRELOAD 3  /* a cached decode ended or a worker was handed back */

typedef enum LoaderStatus {
    LOADER_PENDING = 0,
    LOADER_RUNNING = 1,
    LOADER_LOADED  = 2,
    LOADER_FAILED  = 3
} LoaderStatus;

/* A worker thread of the pool. Its members are private to loaderthread.c. */
typedef struct LoaderWorker LoaderWorker;

/* What the loader thread hands to the UI thread. The stage owns its path, its
 * error string, its document and its pixel buffer until somebody takes them
 * over. An animated item leaves its context open: playback reads the remaining
 * frames from it. */
typedef struct MediaStage {
    bool          is_thumbnail; /* true: a preview (embedded or from the shell
                                 * thumbnail cache), not the media */
    char*         path;         /* [0..1] [owned] the file this stage came from */
    char*         error;        /* [0..1] [owned] NULL when the stage carries pixels */
    TextDoc       text;         /* a text media: UTF-8, LF line endings;
                                 * data NULL for every other kind */
    Image         pixels;       /* [owned] empty for an error stage, and empty
                                 * once `gpu_picture` holds them */
    GpuRenderer*  gpu;          /* [0..1] [valid_if(gpu_picture != NULL)] the renderer `gpu_picture`
                                 * lives on; the loader that queued it holds the reference */
    GpuPicture*   gpu_picture;  /* [0..1] [owned] the device picture `pixels` was uploaded to */
    MediaFormat   format;
    MediaKind     kind;
    LoaderInfo    info;         /* geometry the handler reported at open */
    int           first_delay;  /* how long frame 0 is held, in ms */
    LayerState*   layers;       /* [0..1] [owned] [0..layer_count] the layers of the
                                 * media, as the handler composed them */
    int           layer_count;
    const Loader* loader;       /* [0..1] the handler; NULL when no format matches */
    LoaderCtx*    ctx;          /* [0..1] [owned] open for animated media, closed
                                 * by loader_clear_stage */
    bool          keep_frames;  /* playback caches every frame it reads */
} MediaStage;

/* One media item's loader. The members belong to loaderthread.c; those marked
 * [lock(_lock)] move only while _lock is held. */
typedef struct LoaderThread {
    SRWLOCK          _lock;                            /* guards the state, the flags and the stages */
    struct Media*    _media;                           /* [0..1] [lock(_lock)] the item this thread decodes;
                                                        * NULL once its body was handed to `_media_owned` */
    Application*     _app;                             /* [1..1] [const] the app whose settings and
                                                        * pixel buffers this loader works with */
    Window*          _owner_window;                    /* [0..1] [lock(_lock)] the window the nudges go
                                                        * to; NULL once the item was retired */
    char*            _path;                            /* [1..1] [const] [owned] the one file this loader decodes */
    GpuRenderer*     _device_ref;                      /* [0..1] the pane device this loader's bodies draw
                                                        * through; the loader holds a reference to it for as long
                                                        * as it lives */
    Video*           _video;                           /* [0..1] [owned] [lock(_lock)] the playback object of a
                                                        * video item: made by the worker, released at fini */
    struct LoaderWorker* _worker;                      /* [0..1] [valid_if(_thread_is_up)] the
                                                        * worker running this loader: handed back to
                                                        * the pool at fini, not owned here */
    HANDLE           _queue_event;                     /* [0..1] [owned] a
                                                        * wake-up for the pump or the stop */
    HANDLE           _state_event;                     /* [0..1] [owned] set
                                                        * at every state change */
    HANDLE           _finished_event;                  /* [0..1] [owned] manual reset: a worker body of this
                                                        * ended; the worker may still be parked */
    HANDLE           _first_frame_event;               /* [0..1] [owned] manual reset: frame 0 of the
                                                        * media is decodable */
    LoaderStatus     _status;                          /* [lock(_lock)] the state of the decode */
    long long        _started_ms;                      /* [lock(_lock)] when the decode began */
    bool             _preview_published;               /* [lock(_lock)] an embedded preview was
                                                        * handed over */
    bool             _overlay_armed;                   /* [lock(_lock)] the decode ran past
                                                        * `loading-overlay-ms` */
    bool             _first_frame_ready;               /* [lock(_lock)] frame 0 is in a stage */
    bool             _layered_still;                   /* [lock(_lock)] the decode left a layered
                                                        * picture whose recompose runs on its own
                                                        * thread: this loader has no pump to run */
    const Loader*    _layer_handler;                   /* [0..1] [const] [lock(_lock)] the handler of
                                                        * `_layer_ctx`; NULL while no context is kept */
    LoaderCtx*       _layer_ctx;                       /* [0..1] [owned] [lock(_lock)]
                                                        * [valid_if(_layered_still)] the decode context of a
                                                        * layered picture, kept open so a visibility flip
                                                        * recomposes it without reading the file again */
    LoaderInfo       _layer_info;                      /* [lock(_lock)] the geometry the handler read at open */
    MediaFormat      _layer_format;                    /* [lock(_lock)] the format the sniff found */
    MediaKind        _layer_kind;                      /* [lock(_lock)] the kind that format holds */
    LayerState*      _wanted_layers;                   /* [0.._wanted_layer_count] [owned] [lock(_lock)]
                                                        * the visibility the queued recompose composes with */
    int              _wanted_layer_count;              /* [lock(_lock)] entries of `_wanted_layers` */
    int              _recompose_asked;                 /* [lock(_lock)] recomposes asked for */
    int              _recompose_done;                  /* [lock(_lock)] recomposes run */
    DWORD            _recompose_thread;                /* [lock(_lock)] the worker a recompose last ran on */
    bool             _thread_is_up;                    /* [lock(_lock)] the worker is running */
    int              _bodies;                          /* [lock(_lock)] worker bodies of this
                                                        * loader in flight: one per claim. Each
                                                        * claim runs a body that ends by setting
                                                        * `_finished_event` when it ends */
    bool             _displayed;                       /* [lock(_lock)] this item is on screen:
                                                        * every pipeline side starts true, a cached
                                                        * preload item is taken out of it */
    bool             _stop_requested;                  /* [lock(_lock)] the loader is being
                                                        * shut down */
    struct Media*    _media_owned;                     /* [0..1] [owned] [lock(_lock)] the item the UI
                                                        * thread retired while a body of this loader was
                                                        * still running: the last body to end closes this
                                                        * loader and frees the item with it */
    bool             _abandoned;                       /* [lock(_lock)] the decode is no
                                                        * longer wanted by the UI */
#ifndef WITHOUT_TESTS
    bool             _held;                            /* [lock(_lock)] the decode waits at a
                                                        * unit boundary until released */
    int              _hold_passes;                     /* [lock(_lock)] units of work a held
                                                        * decode is still allowed to pass */
    HANDLE           _hold_gate;                       /* [0..1] [owned] auto reset: set to
                                                        * wake a held decode */
    HANDLE           _hold_sitting;                    /* [0..1] [owned] auto reset: set while
                                                        * the held decode waits at a boundary */
#endif // !WITHOUT_TESTS
    MediaStage       _stage_queue[LOADER_STAGE_QUEUE]; /* [owned] [lock(_lock)] ring of stages
                                                        * awaiting the UI thread */
    int              _stage_head;                      /* [lock(_lock)] ring slot of the oldest
                                                        * stage: 0..LOADER_STAGE_QUEUE-1 */
    int              _stage_count;                     /* [lock(_lock)] stages waiting in the
                                                        * ring: at most LOADER_STAGE_QUEUE */
    LARGE_INTEGER    _qpc_frequency;                   /* [const] the tick size of this clock */
} LoaderThread;

/* Prepare the loader the caller owns and start its worker on `path` for `media`.
 * The worker sniffs the file itself: a video is decoded by this thread, anything
 * else goes through a format handler. false when the events or the thread can't
 * be created (reason in the calling thread's last-error slot). fini stops the
 * worker, releases everything the object holds and hands the worker back to the
 * pool; it never frees the object. */
bool loader_thread_init(LoaderThread* loader, struct Media* media,
                        Window* owner_window, const char* path, bool displayed);
void loader_thread_fini(LoaderThread* loader);

/* Stop this loader's item without waiting for its worker. true when a worker body
 * is still running: the loader takes ownership of `media` and releases it when its
 * last body ends. false when no body is in flight, leaving the object to the caller. */
bool loader_take_media(LoaderThread* loader, struct Media* media);   // [lock]

/* Empty the worker pool (every parked worker exits, is joined and freed). */
void loader_pool_clear(void);

/* Wake the worker so it runs its playback pump. Nothing else decodes a frame. */
void loader_wake(LoaderThread* loader);                         // [lock]

/* Post a nudge to the UI thread so it looks at the pipeline: `reason` is one of
 * the LOADER_NUDGE_* values. Nothing is drawn from the loader thread itself. A
 * reason other than LOADER_NUDGE_PRELOAD reaches the window only while this
 * loader's item is the one on screen. */
void loader_nudge(LoaderThread* loader, int reason);            // [lock]

/* Say whether this loader's item is the one the pipeline shows. A loader created
 * for a preload slot is taken out of the screen before it decodes; an item the
 * cursor lands on is put back on it. Putting one on it wakes the pump, so a video
 * that only opened its decoder starts filling its lookahead then. */
void loader_set_displayed(LoaderThread* loader, bool displayed); // [lock]
bool loader_displayed(LoaderThread* loader);                     // [lock]

/* true while this loader's worker thread is claimed by it: a cached decode that
 * ended and has nothing to pump hands the worker back to the pool. */
bool loader_holds_worker(LoaderThread* loader);                  // [lock]

/* true while this loader has a pump to run: a video decoder, a recompose of a
 * layered picture waiting, or playback of the item on screen. A claimed worker
 * stays claimed as long as this holds. */
bool loader_pump_needed(LoaderThread* loader);                   // [lock]

/* Recompose the layered picture this loader decoded with the visibility `want`
 * names (NULL: the visibility the file itself gives). The context the decode left
 * open is driven again, so the file is not read. A worker is claimed when none is
 * up and handed back once the recompose is done. false when this loader has no
 * kept context: nothing runs then. */
bool loader_recompose(LoaderThread* loader, const LayerState* want, int count); // [lock]

/* The item this loader decodes is no longer the one on screen: its decode stops
 * at the next unit of work and publishes nothing. The worker stays up for
 * playback. */
void loader_abandon(LoaderThread* loader);                      // [lock]

#ifndef WITHOUT_TESTS
LoaderStatus test_loader_status(LoaderThread* loader);          // [lock] the decode's state
bool test_loader_running(LoaderThread* loader);                 // [lock] the decode is in flight
bool test_loader_idle(LoaderThread* loader);                    // [lock] the decode is terminal
#endif // !WITHOUT_TESTS

/* One unit of work of the decode: true when it is no longer wanted - the item was
 * abandoned or the loader is shutting down. Every pass of it that the decode is
 * still doing arms the "Loading..." overlay once `loading-overlay-ms` have elapsed. */
bool loader_decode_cancel(LoaderThread* loader);                // [lock]
bool loader_overlay_armed(LoaderThread* loader);                // [lock]

/* The playback object this loader runs for a video file, NULL for every other
 * kind. The loader owns it: the UI thread only reads and commands it. */
Video* loader_video(LoaderThread* loader);                      // [lock]

/* Explicit waits on the loader's state. false means "not reached within
 * timeout_ms". */
#ifndef WITHOUT_TESTS
bool test_loader_wait_idle(LoaderThread* loader, int timeout_ms);               // [lock]
#endif // !WITHOUT_TESTS

/* Harvest: true when a stage was waiting, and *out takes ownership of it. */
bool loader_take_stage(LoaderThread* loader, MediaStage* out);  // [lock]
void loader_clear_stage(MediaStage* s);


#ifndef WITHOUT_TESTS
/* Deterministic "decode in flight": decodes created while the hold is on stop at
 * their first unit of work and stay LOADER_RUNNING until the test releases them.
 * The overlay timer runs during the hold, so the "Loading..." text arms exactly
 * `loading-overlay-ms` after the decode started. */
void test_loader_hold_upcoming(bool hold);            /* decodes created from now on start held */
bool test_loader_step(LoaderThread* loader);          // [lock] one unit of work of a held decode
void test_loader_release(LoaderThread* loader);       // [lock] let a held decode run to its end
bool test_loader_held(LoaderThread* loader);          // [lock] the decode waits at a boundary
bool test_loader_wait_sitting(LoaderThread* loader, int timeout_ms); // [lock] the held decode reached a boundary

DWORD test_loader_thread_id(LoaderThread* loader);              // [lock]  its worker thread id, 0 while down

/* The decode context this loader kept open for a layered picture, NULL when none
 * is kept. */
LoaderCtx* test_loader_layer_ctx(LoaderThread* loader);         // [lock]
DWORD test_loader_recompose_thread(LoaderThread* loader);       // [lock] the worker a recompose last ran on
bool test_loader_wait_recomposed(LoaderThread* loader, int timeout_ms); // [lock] every asked recompose ran

int  test_loader_pending_stages(LoaderThread* loader);          // [lock]
bool test_loader_preview(LoaderThread* loader);                 // [lock] a preview was handed over
bool test_loader_first_frame(LoaderThread* loader);             // [lock] frame 0 is decodable

bool test_loader_wait_running(LoaderThread* loader, int timeout_ms);       // [lock]
bool test_loader_wait_terminal(LoaderThread* loader, int timeout_ms);      // [lock]
bool test_loader_wait_thumbnail(LoaderThread* loader, int timeout_ms);     // [lock]
bool test_loader_wait_overlay(LoaderThread* loader, int timeout_ms);       // [lock]
bool test_loader_wait_first_frame(LoaderThread* loader, int timeout_ms);   // [lock]

/* Decode on the calling thread: no worker thread, no cancellation. Returns
 * true when the stage carries pixels. */
bool test_loader_decode_now(Config* cfg, const char* path, MediaStage* out);
#endif // !WITHOUT_TESTS
#endif
