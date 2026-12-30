#include "definc.h"

#include <windows.h>
#include <ole2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "window.h"
#include "render.h"
#include "media.h"
#include "loaderthread.h"
#include "vieworder.h"
#include "icons.h"
#include "input.h"
#include "application.h"
#include "config.h"
#include "stubs.h"
#include "util.h"
#include "cli.h"
#include "session.h"
#include "decodetest.h"
#include "dialog/ui_settings.h"

#ifndef WITHOUT_TESTS
static int run_selftest(CliOptions* opt);
static int run_settings_shot(const char* tab);
#include "tests/test_core.h"
#include "tests/fixtures.h"
#endif // !WITHOUT_TESTS

/* Release everything we own before the process exits. */
static bool g_ole_ready = false;

static void shutdown_globals(void)
{
    icons_shutdown();
    loader_pool_clear();    /* the loader threads parked in the worker pool */
#ifndef WITHOUT_TESTS
    perf_trace_close();     /* flush and release the perf log */
#endif // !WITHOUT_TESTS
    util_thread_shutdown(); /* this thread's last-error slot */
    if (g_ole_ready) OleUninitialize();
}

int main(void)
{
    /* First thing this process does: the window in front is probably the
     * Explorer view that launched it. */
    HWND startup_foreground = GetForegroundWindow();
    gle_warnif(!startup_foreground);

    /* Before any window or icon exists: the system picks icon sizes and window
     * metrics from the process's DPI awareness. */
    gle_warnif(!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2));

    /* The perf clock is anchored before anything else runs, so a trace reports
     * the time since this process really started. */
#ifndef WITHOUT_TESTS
    perf_trace_start();
#endif // !WITHOUT_TESTS

    /* Attach the spawning console if none was inherited: the report needs it. */
    util_attach_console();

    /* Registering a window as a drop target needs OLE's COM initialisation:
     * with plain CoInitializeEx, RegisterDragDrop fails. */
    g_ole_ready = SUCCEEDED(OleInitialize(NULL));
    gle_warnif(!g_ole_ready);

    /* The wide command line: the CRT's argv is ANSI, so a file name with
     * non-ASCII characters would arrive as '?'. */
    int    argc  = 0;
    char** argv  = command_line_split(GetCommandLineW(), &argc);
    if (!argv) { printf("could not read the command line\n"); return 2; }

    CliOptions opt;
    if (!cli_init(argc, argv, &opt, false)) {
        command_line_split_free(argv, argc);
        cli_fini(&opt);
        return 2;
    }
    command_line_split_free(argv, argc);

#ifndef WITHOUT_TESTS
    if (opt.perf_log) perf_trace_enabled = true;
    if (opt.selftest) return run_selftest(&opt);

    if (opt.settings_shot) {
        char* tab = opt.settings_shot;
        opt.settings_shot = NULL;
        cli_fini(&opt);
        int result = run_settings_shot(tab);
        shutdown_globals();
        return result;
    }

    if (opt.test_decode_file) {
        char* file = opt.test_decode_file;
        opt.test_decode_file = NULL;
        cli_fini(&opt);
        int result = test_decode_test_run(file);
        shutdown_globals();
        return result;
    }
#endif // !WITHOUT_TESTS

    Application app;
    app_init(&app);
    config_load(app_config(&app));

    /* MSDN: the initial registration for restart must occur before the
     * application meets an unhandled exception or becomes unresponsive. The
     * session file is not written yet: its name carries this process's id, so
     * no two runs of the app share one. */
    if (app_config(&app)->reopen_after_restart) {
        char* session = heap_session_filename();
        if (session) {
            char* cli = heap_format("--restore-session=\"%s\"", session);
            if (cli) register_restart(&app, cli);
            free(cli);
            free(session);
        }
    }

    /* A reboot-relaunch comes back with the session the previous process wrote:
     * its window geometry, its view-order and the media it showed. */
    SessionSnapshot snap;
    const bool restored = session_read(opt.restore_session_file, &snap, true);

    if (restored) {
        config_note_window_placement(app_config(&app), snap.x, snap.y, snap.maximized);
        if (snap.client_w > 0 && snap.client_h > 0)
            config_note_window_size(app_config(&app), snap.client_w, snap.client_h);
    }

    /* The title bar names the file the viewer opened with as `window-title` says;
     * with no file it shows the message the empty display area carries. */
    char* title = config_window_title(app_config(&app),
                                      restored ? snap.shown : opt.initial_file);
    Window* win = window_create(&app, title);
    free(title);
    if (!win) {
        show_messagebox("Media viewer could not open its window.\n\n%s",
                        util_last_error());
        cli_fini(&opt);
        session_fini(&snap);
        app_fini(&app);
        return 1;
    }

    if (restored) {
        /* The order the session carried is the order this run walks: no
         * Explorer enumeration takes place. */
        session_restore(win, &snap);
    } else if (opt.initial_file) {
        const char* file = opt.initial_file;

        /* A seed file gives the order verbatim: the Explorer enumeration is
         * skipped. It is a self-test facility. */
        bool seeded = false;
#ifndef WITHOUT_TESTS
        seeded = opt.vo_seed_file &&
                 test_vo_seed_from_file(window_view_order(win), opt.vo_seed_file, file);
#endif // !WITHOUT_TESTS

        if (!seeded) {
            const char* alone[1] = { file };
            vo_seed(window_view_order(win), alone, 1, file);
        }

        render_show(window_render(win), file);                  /* decoded on the item's loader thread */

        /* Without a seed the order Explorer displays fills in on its own
         * thread while the first media is already on screen. */
        if (!seeded) vo_start(window_view_order(win), file, startup_foreground, NULL, 0);
    }

    ui_invalidate(window_render(win));

    /* The UI thread's loop: message pump plus the frame timing of whatever is
     * playing. */
    window_loop(win);

    /* Written only when something actually changed. */
    config_save(app_config(&app));
    window_destroy(win);   /* bar, pipeline, order and pad go with it */
    session_fini(&snap);
    app_fini(&app);
    shutdown_globals();
    cli_fini(&opt);
    return 0;
}

/* --------------------------------------------------------- the self-test run */
#ifndef WITHOUT_TESTS
static int run_selftest(CliOptions* opt)
{
    int rc = 3;
    TRACE_THREAD_CRASHES_BEGIN();
    test_subsystem_init(opt->verbose, opt->fast_fail);
    test_debug_runtime_setup();
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    if (opt->list) {
        test_list();
        cli_fini(opt);
        test_subsystem_fini();
        shutdown_globals();
        return 0;
    }

    rc = test_run_all(opt->phases, opt->phase_count,
                      opt->only_ids, opt->only_count, opt->times, opt->threads,
                      opt->real_windows);
    cli_fini(opt);
    test_subsystem_fini();
    shutdown_globals();

    /* The heap check runs inside the exception guard: corruption surfaces
     * as STATUS_HEAP_CORRUPTION. */
    if (!test_debug_heap_check()) {
        fprintf(stderr, "[heap] corruption detected at the end of the self-test\n");
        fflush(stderr);
        rc = 4;
    }
    if (!test_debug_dump_leaks()) {
        fprintf(stderr, "[heap] memory leaks detected at the end of the self-test\n");
        fflush(stderr);
        rc = 5;
    }
    TRACE_THREAD_CRASHES_END(NULL); /* NULL is a special case for the main thread. */

    fflush(stdout);
    return rc;
}

/* ---------------------------------------------------------------- settings shots */

/* One PNG per requested tab of the settings window: `--settings-shot=colors`
 * writes build\selftest\settings-colors.png, `--settings-shot=all` one for every
 * tab. The window is painted by PrintWindow, so its child controls are part of
 * the capture. */
static int run_settings_shot(const char* tab)
{
    test_context_init("settings-shot");
    Application *app = test_app();
    config_load(app_config(app));
    SettingsWindow* s = app_settings_open(app, NULL);
    if (!s) {
        printf("could not open the settings window: %s\n", util_last_error());
        test_context_fini(test_context());
        return 1;
    }

    int first = 0, last = test_settings_tab_count(s) - 1;
    if (strcmp(tab, "all-tabs") != 0) {
        int idx = -1;
        for (int i = 0; i < test_settings_tab_count(s); ++i)
            if (_stricmp(test_settings_tab_id(s, i), tab) == 0) { idx = i; break; }
        if (idx < 0) {
            printf("no settings tab named '%s'\n", tab);
            settings_window_close(s);
            test_context_fini(test_context());
            return 2;
        }
        first = last = idx;
    }

    int rc = 0;
    for (int i = first; i <= last; ++i) {
        test_settings_select_tab(s, i);

        Frame* f = test_settings_capture(s);
        if (!f) {
            printf("capture failed: %s\n", util_last_error());
            rc = 1;
            break;
        }

        /* The capture is BGRA; PNG wants RGBA. */
        unsigned char* bits = (unsigned char*)f->bgra;
        for (size_t p = 0; p + 3 < (size_t)f->w * (size_t)f->h * 4; p += 4) {
            unsigned char swap = bits[p];
            bits[p] = bits[p + 2];
            bits[p + 2] = swap;
        }

        char* path = heap_join_path(selftest_dir(),
                                    heap_format("settings-%s.png", test_settings_tab_id(s, i)));
        bool written = path && test_write_png_rgba(path, f->w, f->h, bits);
        if (written) printf("%s  (%dx%d)\n", path, f->w, f->h);
        else { printf("could not write %s: %s\n", path ? path : "", util_last_error()); rc = 1; }
        free(path);
        test_frame_free(f);
    }

    settings_window_close(s);
    fflush(stdout);
    test_context_fini(test_context());
    return rc;
}
#endif // !WITHOUT_TESTS
