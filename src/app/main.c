#include "definc.h"
//

#include <windows.h>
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
#include "config.h"
#include "stubs.h"
#include "util.h"
#include "cli.h"

#ifndef WITHOUT_TESTS

static int run_selftest(bool list, int phase, char* only, bool verbose);
#include "tests/test_core.h"
#include "tests/fixtures.h"
#endif // !WITHOUT_TESTS

/* Exit codes: 0 = passed, 1 = assertion failure, 2 = bad usage/no test
   matched, 3 = unhandled exception, 4 = heap corruption,
   5 = memory leaks (debug build only). See doc/leak-detection.md. */

/* Release everything we own before the process exits. */
static void shutdown_all(void)
{
    icons_shutdown();
    loader_pool_clear();        /* the loader threads parked in the worker pool */
    config_shutdown();
#ifndef WITHOUT_TESTS
    stubs_shutdown();
    test_shutdown();
    perf_trace_close();       /* flush and release the perf log */
#endif // !WITHOUT_TESTS
    util_thread_shutdown();   /* this thread's last-error slot */
}

int main(void)
{
    /* First thing this process does: the window in front is probably the
       Explorer view that launched it. */
    HWND startup_foreground = GetForegroundWindow();

    /* The perf clock is anchored before anything else runs, so a trace reports
       the time since this process really started. */
#ifndef WITHOUT_TESTS
    perf_trace_start();
#endif // !WITHOUT_TESTS

    /* The binary is a GUI-subsystem process, so no command window is ever
       created. Its standard handles come from whoever started it; when nothing
       was inherited but the spawning process has a console (the self-test run
       from a command prompt), attach it so the report is visible. */
    util_attach_console();

    /* The wide command line: the CRT's argv is ANSI, so a file name with
       non-ASCII characters would arrive as '?'. */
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

    if (opt.selftest) {
        bool  list    = opt.list;
        int   phase   = opt.phase;
        bool  verbose = opt.verbose;
        char* only    = opt.only;    /* run_selftest releases it */
        opt.only      = NULL;
        cli_fini(&opt);            /* nothing is left before the leak check */
        return run_selftest(list, phase, only, verbose);
    }
#endif // !WITHOUT_TESTS

    config_reset();
    config_load();                 /* media-viewer.ini next to the exe, if present */

    /* The title bar names the file the viewer opened with; with no file it
       shows the message the empty media area carries. */
    Window* win = window_create(opt.initial_file ? path_basename(opt.initial_file)
                                                 : NO_MEDIA_MESSAGE);
    if (!win) {
        show_messagebox("Media viewer could not open its window.\n\n%s",
                        util_last_error());
        cli_fini(&opt);
        return 1;
    }

    if (opt.initial_file) {
        const char* file = opt.initial_file;

        /* A seed file gives the order verbatim: the Explorer enumeration is
           skipped, so a restarted app walks exactly the order it had before. */
        bool seeded = opt.vo_seed_file &&
                      vo_seed_from_file(window_view_order(win), opt.vo_seed_file, file, opt.vo_seed_delete);

        if (!seeded) {
            const char* alone[1] = { file };
            vo_seed(window_view_order(win), alone, 1, file);
        }

        render_set_status_text(window_render(win), file);
        render_show(window_render(win), file);                  /* decoded on the item's loader thread */

        /* Without a seed the order Explorer displays fills in on its own
           thread while the first media is already on screen. */
        if (!seeded) vo_start(window_view_order(win), file, startup_foreground, NULL, 0);
    }

    ui_invalidate(window_render(win));

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        /* A downsample interrupted by that input carries on from where it
           stopped: the exact picture arrives as soon as the queue is empty. */
        render_refine(window_render(win));
    }

    /* Written only when something actually changed. */
    config_save();
    window_destroy(win);   /* bar, pipeline, order and pad go with it */
    shutdown_all();
    cli_fini(&opt);
    return 0;
}

/* --------------------------------------------------------- the self-test run */
#ifndef WITHOUT_TESTS
static int run_selftest(bool list, int phase, char* only, bool verbose)
{
    int rc = 3;

    test_debug_runtime_setup();

    TRACE_THREAD_CRASHES_BEGIN();
    stubs_set_selftest(true);
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    config_reset();
    char* selftest_config = heap_join_path(selftest_dir(), "config.ini");
    config_set_path(selftest_config);
    free(selftest_config);

    if (list) {
        test_list();
        free(only);
        shutdown_all();
        return 0;
    }

    fixtures_prepare();
    rc = test_run_all(phase, only, verbose);
    free(only);
    shutdown_all();

    /* The heap check runs inside the exception guard: corruption surfaces
       as STATUS_HEAP_CORRUPTION. */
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
#endif // !WITHOUT_TESTS
