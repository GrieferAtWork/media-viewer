#include "definc.h"
#include "application_windows.h"

#include "application.h"
#include "mock_windows.h"

#include <stdlib.h>

#include "config.h"
#include "util.h"
#include "stubs.h"
#include "loaderthread.h"
#include "loaderthread_priv.h"
#include "dialog/ui_settings.h"
#include "dialog/ui_about.h"

/* --------------------------------------------------------------------------
 * application.c - the app-level object. Its storage belongs to the caller;
 * app_init() fills it and app_fini() empties it. Everything that reads settings
 * is created from it, and the dialogs the app opens are opened and closed
 * through it. doc/config.md.
 * -------------------------------------------------------------------------- */

void app_init(Application* app)
{
    app_assert(app != NULL);

    memset(app, 0, sizeof(Application));
    InitializeSRWLock(&app->_worker_lock);
    config_init(&app->_config);
}

/* Every item of this app is destroyed before the app closes, so a worker still
 * attached to a loader ends its body and hands itself back to the pool. Nothing
 * is joined here: the pool holds the retired workers, and only `loader_pool_clear()`
 * joins them. */
static void app_retire_workers(Application* app)
{
    for (;;) {
        AcquireSRWLockExclusive(&app->_worker_lock);
        LoaderWorker* w = app->_workers;
        ReleaseSRWLockExclusive(&app->_worker_lock);
        if (!w) return;

        /* A worker taken off its loader by the body that ended has no pump to
         * wake: its thread parks it, which is what this wait is for. */
        if (w->_loader) loader_wake(w->_loader);
        gle_warnif(WaitForSingleObject(w->_retired, INFINITE) == WAIT_FAILED);
    }
}

void app_fini(Application* app)
{
    app_assert(app != NULL);
    app_retire_workers(app);
    config_fini(&app->_config);

#ifndef WITHOUT_TESTS
    mock_release(app);
    free(app->last_open);
    free(app->last_explorer);
    free(app->last_clipboard);
    free(app->last_restart);
    for (size_t i = 0; i < app->trash_count; ++i)
        free(app->trash_paths[i]);
    free(app->trash_paths);
    free(app->last_confirm);
    buf_free(&app->audio_pcm);
    free(app->session_file);
#endif // !WITHOUT_TESTS
}

#ifndef WITHOUT_TESTS
void test_app_set_session_file(Application* app, const char* path)
{
    app_assert(app != NULL);
    free(app->session_file);
    app->session_file = path ? heap_strdup(path) : NULL;
}

const char* test_app_session_file(Application* app)
{
    app_assert(app != NULL);
    return app->session_file;
}

void test_app_set_refresh_rate(Application* app, unsigned int hz)
{
    app_assert(app != NULL);
    app->refresh_rate_hz = hz;
}

void test_app_set_tick_count(Application* app, unsigned long long tick)
{
    app_assert(app != NULL);
    app->tick_count = tick;
}

unsigned long long test_app_advance_tick(Application* app, unsigned long long ms)
{
    app_assert(app != NULL);
    app->tick_count += ms;
    return app->tick_count;
}
#endif // !WITHOUT_TESTS

/* A handle this app kept: valid as long as its window is. A dialog closed by
 * its title bar or by the system leaves nothing behind that could clear it, so
 * the handle is forgotten the moment it stops being a window. */
static HWND app_live_window(Application* app, HWND hwnd)
{
    return (hwnd && app_IsWindow(app, hwnd)) ? hwnd : NULL;
}

HWND app_settings_window(Application* app)
{
    app_assert(app != NULL);
    app->_settings = app_live_window(app, app->_settings);
    return app->_settings;
}

HWND app_about_window(Application* app)
{
    app_assert(app != NULL);
    app->_about = app_live_window(app, app->_about);
    return app->_about;
}

SettingsWindow* app_settings_open(Application* app, HWND parent)
{
    app_assert(app != NULL);

    SettingsWindow* open = settings_window_current(app);
    if (open) return open;

    HWND h = settings_window_create(app, parent);
    if (!h) return NULL;

    app->_settings = h;
    if (!stubs_active()) app_ShowWindow(app, h, SW_SHOW);
    return settings_window_current(app);
}

void app_settings_close(Application* app)
{
    app_assert(app != NULL);

    SettingsWindow* open = settings_window_current(app);
    if (!open) return;

    settings_window_close(open);
    app->_settings = NULL;
}

AboutWindow* app_about_open(Application* app, Window* owner)
{
    app_assert(app != NULL);

    AboutWindow* open = about_window_current(app);
    if (open) return open;

    HWND h = about_window_create(app, owner);
    if (!h) return NULL;

    app->_about = h;
    if (!stubs_active()) app_ShowWindow(app, h, SW_SHOW);
    return about_window_current(app);
}

void app_about_close(Application* app)
{
    app_assert(app != NULL);

    AboutWindow* open = about_window_current(app);
    if (!open) return;

    about_window_close(open);
    app->_about = NULL;
}
