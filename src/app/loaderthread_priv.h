#ifndef APP_LOADERTHREAD_PRIV_H
#define APP_LOADERTHREAD_PRIV_H

#include "loaderthread.h"

#include <windows.h>

/* --------------------------------------------------------------------------
 * Shared internals of the loader module.

 * loaderthread.c     - the worker pool, the stage ring, the loader's entry
 *                      points and its waits.
 * loader_decode.c    - the decode itself: the sniffed file, the preview stages,
 *                      the format-handler decode, the video worker body.
 * -------------------------------------------------------------------------- */

/* A worker thread of the pool and the events driving it. It sits in the pool
 * until a LoaderThread claims it; the pool never holds a worker in use, and a
 * parked worker with no claim within loader-thread-worker-timeout-ms leaves the
 * pool and ends. A claimed worker stands on the live list of the app that
 * claimed it. */
typedef struct LoaderWorker {
    HANDLE            _thread;   /* [1..1] [owned] the OS thread */
    HANDLE            _claim;    /* [1..1] [owned] auto-reset: a loader is attached */
    HANDLE            _retired;  /* [1..1] [owned] auto-reset: a loader body of this
                                  * worker ended and it went back to the pool */
    LoaderThread*     _loader;   /* [0..1] the loader this thread runs; NULL while the
                                  * worker sits in the pool, holding no loader */
    struct LoaderWorker* _next;   /* [0..1] [lock(_app->_worker_lock)] the next live worker of
                                   * the app that claimed this one */
    struct Application* _app;    /* [0..1] the app whose live list this worker is on */
    DWORD             _idle_ms;  /* how long a parked worker waits for the next claim */
    bool              _quit;     /* the joining thread wants this one to end, not to park */
    bool              _sta;      /* this thread has a COM (STA) context for the shell
                                  * thumbnail cache; ended when the thread ends */
} LoaderWorker;

/* The decoder's cancellation check. Its cookie is the loader: the flags it
 * consults belong to the single decode that loader is running. */
typedef struct DecodeCookie {
    LoaderThread*   loader;  /* [1..1] [const] the loader running this decode */
    LoaderWorker*   worker;  /* [0..1] [const] the thread the decode runs on: its
                              * COM context is the one the shell thumbnail cache uses */
} DecodeCookie;

/* Milliseconds on the loader's monotonic clock. */
long long loader_now_ms(LoaderThread* loader);

/* Queue a stage and post its nudge, taking the lock. */
void publish_stage(LoaderThread* loader, MediaStage* s);

/* Reference the pane device this loader draws into, if it has one. Taken outside
 * loader->_lock: the UI thread reads loader state while holding the device lock. */
void loader_take_device(LoaderThread* loader);

/* Queue a stage and post its nudge. Caller holds loader->_lock. */
void publish_stage_locked(LoaderThread* loader, MediaStage* s);

/* Post a nudge to the UI thread. Caller holds loader->_lock. */
void loader_nudge_locked(LoaderThread* loader, int reason);

/* The cancellation check passed to a decode: true when it is no longer wanted. */
bool decode_cancel(void* cookie);

/* Decode one file on the calling thread: 1 pixels, 0 error, -1 cancelled. */
int decode_media(Config* cfg, Application* app, const char* path, MediaProbe* probe,
                 MediaStage* out, CancelCheckFn cancel, void* cancel_cookie,
                 bool publish_preview);

/* Take ownership of the open context of a layered picture: the loader keeps it,
 * its handler and the geometry that handler read, so a visibility flip recomposes
 * the picture without reading the file again. Caller does not hold loader->_lock. */
void loader_hold_layers(LoaderThread* loader, const Loader* handler, LoaderCtx* ctx,
                        const LoaderInfo* info, MediaFormat format, MediaKind kind);

/* Run the FFmpeg video decode on this loader's worker until the loader stops. */
void video_loader_body(LoaderThread* loader, MediaProbe* probe,
                       LoaderWorker* worker, DecodeCookie* cookie);

#endif /* APP_LOADERTHREAD_PRIV_H */
