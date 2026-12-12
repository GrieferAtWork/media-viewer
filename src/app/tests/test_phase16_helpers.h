#ifndef APP_TESTS_TEST_PHASE16_HELPERS_H
#define APP_TESTS_TEST_PHASE16_HELPERS_H

#include "test_core.h"
#include "fixtures.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../split.h"
#include "../vieworder.h"
#include "../config.h"
#include "../textview.h"

/* --------------------------------------------------------------------------
   Shared phase-16 helpers: the render and the unit of a window, the three
   preload counts, a small still, and a seeded order with `start` on screen and
   its cache at rest.
   -------------------------------------------------------------------------- */

static Render*     rd(Window* win)   { return window_render(win); }
static MediaSplit* un(Window* win)   { return render_split(window_render(win)); }

static void counts(int prev, int next, int threads)
{
    Config* cfg = app_config(test_app());
    test_config_set_int(cfg, "preload-prev-count", prev);
    test_config_set_int(cfg, "preload-next-count", next);
    test_config_set_int(cfg, "preload-threads", threads);
}

/* A small still written for this test; the caller frees the path. */
static char* still(const char* name, unsigned int seed)
{
    char* priv = test_private_name(name);
    fixture_write_png(priv, 16, 16, seed);
    free(priv);
    return test_private_path(name);
}

/* Rewrite one of the test's own stills at a different size. */
static void rewrite_still(const char* name, int w, int h, unsigned int seed)
{
    char* priv = test_private_name(name);
    fixture_write_png(priv, w, h, seed);
    free(priv);
}

/* Seed the order and put `start` on screen; everything the pipeline holds has
   come to rest when this returns. */
static bool show_order(Window* win, const char** paths, int n, const char* start)
{
    window_set_size(win, 600, 400);
    vo_seed(window_view_order(win), paths, n, start);
    render_show(rd(win), start);
    if (!test_render_wait_idle(rd(win), 2000)) return false;
    return test_split_wait_cached(un(win), 2000);
}

/* A navigation's sides decode on their loader threads; their published stages
   reach the pipeline only when the UI thread harvests them. Every decode the
   pipeline holds is waited for on the loader's state event, and the harvest is
   then done on this thread: nothing is polled, nothing is delayed. */
static bool settle_unit(Window* win, int timeout_ms)
{
    if (!test_render_wait_idle(rd(win), timeout_ms)) return false;
    render_apply_stages(rd(win));
    return true;
}

#endif /* APP_TESTS_TEST_PHASE16_HELPERS_H */
