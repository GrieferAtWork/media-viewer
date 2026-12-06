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
#include "ui_bar.h"
#include "ui_menu.h"
#include "icons.h"
#include "input.h"
#include "config.h"
#include "clock.h"
#include "stubs.h"
#include "util.h"

#include "tests/test_core.h"
#include "tests/test_phase0.h"
#include "tests/test_phase1.h"
#include "tests/test_phase2.h"
#include "tests/test_phase3.h"
#include "tests/test_phase4.h"
#include "tests/test_phase4_5.h"
#include "tests/test_phase5.h"
#include "tests/test_phase6.h"
#include "tests/test_phase7.h"
#include "tests/fixtures.h"

/* Exit codes: 0 = passed, 1 = assertion failure, 2 = bad usage/no test
   matched, 3 = unhandled exception, 4 = heap corruption,
   5 = memory leaks (debug build only). See doc/leak-detection.md. */

static void print_usage(void)
{
    printf("usage: image-viewer.exe [file] [--selftest] [--list] [--only <ID>] [--phase N] [--perf-log]\n");
    printf("  --selftest       run the built-in test harness instead of the GUI\n");
    printf("  --list           print the registered tests and exit\n");
    printf("  --only <ID>      run a single test (e.g. --only T0.3)\n");
    printf("  --phase N        run only tests of phase N (e.g. --phase 0)\n");
    printf("  --perf-log       write perf_trace() lines to image-viewer-perf.log next to the exe\n");
}

/* Windows exception codes worth naming, so a crash is legible in the report. */
static const char* exception_name(DWORD code)
{
    switch (code) {
        case 0xC0000005: return "access violation";
        case 0xC0000006: return "array bounds exceeded";
        case 0xC0000007: return "unhandled floating-point exception";
        case 0xC0000008: return "divide by zero";
        case 0xC0000009: return "integer overflow";
        case 0xC00000FD: return "stack overflow";
        case 0xC0000409: return "stack buffer overrun / guard failure";
        default:         return "unhandled exception";
    }
}

static int exception_filter(DWORD code)
{
    printf("self-test aborted: exception 0x%08lx (%s)\n",
           (unsigned long)code, exception_name(code));
    fflush(stdout);
    return EXCEPTION_EXECUTE_HANDLER;
}

/* Release everything we own before the process exits. */
static void shutdown_all(void)
{
    loader_thread_shutdown();   /* stop the decode before the item is freed */
    vo_shutdown();
    media_shutdown();
    window_close();
    ui_bar_shutdown();
    ui_menu_shutdown();
    icons_shutdown();
    render_shutdown();
    input_shutdown();
    clock_shutdown();
    stubs_shutdown();
    config_shutdown();
    test_shutdown();
    util_thread_shutdown();   /* this thread's last-error slot */
    perf_trace_close();       /* flush and release the perf log */
}

static int run_selftest(int list, int phase, const char* only)
{
    int rc = 3;

    debug_runtime_setup();

    __try {
        stubs_set_selftest(1);
        config_reset();
        char* selftest_config = heap_join_path(selftest_dir(), "config.ini");
        config_set_path(selftest_config);
        free(selftest_config);
        register_phase0_tests();
        register_phase1_tests();
        register_phase2_tests();
        register_phase3_tests();
        register_phase4_tests();
        register_phase4_5_tests();
        register_phase5_tests();
        register_phase6_tests();
    register_phase7_tests();

        if (list) {
            test_list();
            shutdown_all();
            return 0;
        }

        if (!window_create()) {
            printf("could not create the window: %s\n", util_last_error());
            fflush(stdout);
            shutdown_all();
            return 1;
        }

        fixtures_prepare();
        rc = test_run_all(phase, only);

        shutdown_all();

        /* Validate the heap *inside* the guard: CRT cleanup after main()
           returns would otherwise turn corruption into an unhandled
           STATUS_HEAP_CORRUPTION the harness cannot report. */
        if (!debug_heap_check()) {
            fprintf(stderr, "[heap] corruption detected at the end of the self-test\n");
            fflush(stderr);
            rc = 4;
        }
        if (!debug_dump_leaks()) {
            fprintf(stderr, "[heap] memory leaks detected at the end of the self-test\n");
            fflush(stderr);
            rc = 5;
        }
    }
    __except (exception_filter(GetExceptionCode())) {
        rc = 3;
    }

    fflush(stdout);
    return rc;
}

int main(int argc, char** argv)
{
    int selftest = 0;
    int list = 0;
    int phase = -1;
    const char* only = NULL;
    const char* initial_file = NULL;

    /* The perf clock is anchored before anything else runs, so a trace reports
       the time since this process really started. */
    perf_trace_start();

    /* The binary is a GUI-subsystem process, so no command window is ever
       created. Its standard handles come from whoever started it; when nothing
       was inherited but the spawning process has a console (the self-test run
       from a command prompt), attach it so the report is visible. */
    util_attach_console();

    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];

        if (strcmp(a, "-selftest") == 0 || strcmp(a, "--selftest") == 0) {
            selftest = 1;
        } else if (strcmp(a, "-list") == 0 || strcmp(a, "--list") == 0) {
            list = 1;
        } else if (strcmp(a, "-only") == 0 || strcmp(a, "--only") == 0) {
            if (i + 1 >= argc) { printf("--only needs a test id\n"); return 2; }
            only = argv[++i];
        } else if (strcmp(a, "-phase") == 0 || strcmp(a, "--phase") == 0) {
            if (i + 1 >= argc) { printf("--phase needs a number\n"); return 2; }
            char* end = NULL;
            long p = strtol(argv[++i], &end, 10);
            if (!end || *end != '\0' || p < 0) {
                printf("invalid phase: %s\n", argv[i]);
                return 2;
            }
            phase = (int)p;
        } else if (strcmp(a, "-perf-log") == 0 || strcmp(a, "--perf-log") == 0) {
            perf_trace_enabled = 1;
        } else if (a[0] == '-') {
            printf("unknown option: %s\n", a);
            print_usage();
            return 2;
        } else {
            initial_file = a;
        }
    }

    if (selftest) return run_selftest(list, phase, only);

    config_reset();
    config_load();                 /* image-viewer.ini next to the exe, if present */
    if (!window_create()) {
        show_messagebox("Image viewer could not open its window.\n\n%s",
                        util_last_error());
        return 1;
    }

    if (!loader_thread_start()) {
        show_messagebox("Image viewer cannot load media: the media loader thread "
                        "could not be started.\n\n%s", util_last_error());
        shutdown_all();
        return 1;
    }

    if (initial_file) {
        const char* alone[1] = { initial_file };
        vo_seed(alone, 1, initial_file);
        render_set_status_text(initial_file);
        media_show(initial_file);        /* decoded on the loader thread       */
    }

    ui_invalidate();

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        /* A downsample interrupted by that input carries on from where it
           stopped: the exact picture arrives as soon as the queue is empty. */
        render_refine();
    }

    /* Written only when something actually changed. */
    config_save();
    shutdown_all();
    return 0;
}
