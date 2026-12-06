#include "../definc.h"
//

#include "test_phase5_pool.h"
#include "test_core.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../loaderthread.h"
#include "../media.h"
#include "../vieworder.h"
#include "../window.h"
#include "../render.h"
#include "../config.h"
#include "../util.h"

/* Phase 5 - the worker pool: a worker is claimed by the loader that uses it and
   handed back when that loader is finished. Nothing here sleeps; the retirement
   is awaited on the pool's own "nothing parked" event. */

/* T5.17 idle_worker_exits: a parked worker waits for the next claim only as long
   as loader-thread-worker-timeout-ms allows, then leaves the pool and its thread
   ends. */
static void t5_17_idle_worker_leaves_the_pool_body(Window* win)
{
    char* path = fixture_path("seed64.png");
    const char* order[1] = { path };

    config_set_int("loader-thread-worker-timeout-ms", 1);

    vo_seed(window_view_order(win), order, 1, path);
    render_show(window_render(win), path);

    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no loader for seed64.png: %s", util_last_error());
    expect(test_loader_thread_id(loader) != 0, "the loader has no worker thread");
    expect(test_loader_wait_loaded(loader, 2000), "seed64.png never finished loading");
    expect(test_loader_pool_count() == 0, "the worker a loader is using sits in the pool");

    /* Releasing the item hands the worker back to the pool; the 1 ms idle timeout
       then takes it out again. */
    render_clear_display(window_render(win));
    expect(test_loader_wait_pool_empty(2000), "the parked worker never left the pool");
    expect(test_loader_pool_count() == 0, "%d worker(s) are still parked",
           test_loader_pool_count());

    /* The pool is not spent: a new load takes a worker, freshly created. */
    render_show(window_render(win), path);
    loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no loader for seed64.png after the pool emptied: %s",
           util_last_error());
    expect(test_loader_thread_id(loader) != 0, "the second loader has no worker thread");
    expect(test_loader_wait_loaded(loader, 2000), "seed64.png never loaded a second time");

    free(path);
}

static void t5_17_idle_worker_leaves_the_pool(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_17_idle_worker_leaves_the_pool_body(win);
    window_destroy(win);
}

/* T5.18 parked_worker_is_reused: within the idle timeout a released worker stays
   in the pool and the next load claims that same thread. */
static void t5_18_parked_worker_is_reused_body(Window* win)
{
    char* a = fixture_path("seed64.png");
    char* b = fixture_path("seed8.png");
    const char* order[2] = { a, b };

    vo_seed(window_view_order(win), order, 2, a);

    render_show(window_render(win), a);
    LoaderThread* first = media_loader(render_media(window_render(win)));
    expect(first != NULL, "no loader for seed64.png: %s", util_last_error());
    expect(test_loader_wait_loaded(first, 2000), "seed64.png never finished loading");
    DWORD first_id = test_loader_thread_id(first);
    expect(first_id != 0, "the first loader has no worker thread");

    render_clear_display(window_render(win));                  /* the worker is handed back to the pool */
    expect(test_loader_pool_count() == 1, "%d worker(s) are parked", test_loader_pool_count());

    render_show(window_render(win), b);
    LoaderThread* second = media_loader(render_media(window_render(win)));
    expect(second != NULL, "no loader for seed8.png: %s", util_last_error());
    expect(test_loader_wait_loaded(second, 2000), "seed8.png never finished loading");
    expect(test_loader_thread_id(second) == first_id,
           "the parked worker was not claimed: the second loader runs on thread %lu, "
           "the first ran on %lu",
           (unsigned long)test_loader_thread_id(second), (unsigned long)first_id);

    free(a);
    free(b);
}

static void t5_18_parked_worker_is_reused(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_18_parked_worker_is_reused_body(win);
    window_destroy(win);
}

const Test phase5_pool_tests[] = {
    { "T5.17", "idle_worker_leaves_the_pool", t5_17_idle_worker_leaves_the_pool },
    { "T5.18", "parked_worker_is_reused",     t5_18_parked_worker_is_reused },
    { NULL, NULL, NULL },   /* end of table */
};
