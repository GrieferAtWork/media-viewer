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
#include "icons.h"
#include "input.h"
#include "config.h"
#include "stubs.h"
#include "util.h"
#include "cli.h"

#include "tests/test_core.h"
#include "tests/fixtures.h"

/* Exit codes: 0 = passed, 1 = assertion failure, 2 = bad usage/no test
   matched, 3 = unhandled exception, 4 = heap corruption,
   5 = memory leaks (debug build only). See doc/leak-detection.md. */

/* Windows exception codes named in the crash report. */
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
    window_close();             /* the view-order walk stops with the window */
    media_shutdown();           /* the view order is destroyed there         */
    ui_bar_shutdown();
    icons_shutdown();
    render_shutdown();
    stubs_shutdown();
    config_shutdown();
    test_shutdown();
    util_thread_shutdown();   /* this thread's last-error slot */
    perf_trace_close();       /* flush and release the perf log */
}

static int run_selftest(bool list, int phase, char* only, bool verbose)
{
    int rc = 3;

    debug_runtime_setup();

    __try {
        stubs_set_selftest(true);
        setvbuf(stdout, NULL, _IONBF, 0);
        setvbuf(stderr, NULL, _IONBF, 0);
        config_reset();
        char* selftest_config = heap_join_path(selftest_dir(), "config.ini");
        config_set_path(selftest_config);
        free(selftest_config);
        media_init();             /* the view model the composites use */

        if (list) {
            test_list();
            free(only);
            shutdown_all();
            return 0;
        }

        if (!loader_thread_start()) {
            printf("could not start the loader thread: %s\n", util_last_error());
            fflush(stdout);
            free(only);
            shutdown_all();
            return 1;
        }

        if (!window_create(NULL)) {
            printf("could not create the window: %s\n", util_last_error());
            fflush(stdout);
            free(only);
            shutdown_all();
            return 1;
        }

        fixtures_prepare();
        rc = test_run_all(phase, only, verbose);
        free(only);

        shutdown_all();

        /* The heap check runs inside the exception guard: corruption surfaces
           as STATUS_HEAP_CORRUPTION. */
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

int main(void)
{
    /* First thing this process does: the window in front is probably the
       Explorer view that launched it. */
    HWND startup_foreground = GetForegroundWindow();

    /* The perf clock is anchored before anything else runs, so a trace reports
       the time since this process really started. */
    perf_trace_start();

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
    if (!cli_parse(argc, argv, &opt, false)) {
        command_line_split_free(argv, argc);
        cli_free(&opt);
        return 2;
    }
    command_line_split_free(argv, argc);

    if (opt.perf_log) perf_trace_enabled = true;

    if (opt.selftest) {
        bool  list    = opt.list;
        int   phase   = opt.phase;
        bool  verbose = opt.verbose;
        char* only    = opt.only;    /* run_selftest releases it */
        opt.only      = NULL;
        cli_free(&opt);            /* nothing is left before the leak check */
        return run_selftest(list, phase, only, verbose);
    }

    config_reset();
    config_load();                 /* image-viewer.ini next to the exe, if present */
    media_init();                  /* the view model the composites use            */
    /* The title bar names the file the viewer opened with; with no file it
       shows the message the empty media area carries. */
    if (!window_create(opt.initial_file ? path_basename(opt.initial_file)
                                        : NO_MEDIA_MESSAGE)) {
        show_messagebox("Image viewer could not open its window.\n\n%s",
                        util_last_error());
        cli_free(&opt);
        return 1;
    }

    if (!loader_thread_start()) {
        show_messagebox("Image viewer cannot load media: the media loader thread "
                        "could not be started.\n\n%s", util_last_error());
        shutdown_all();
        cli_free(&opt);
        return 1;
    }

    if (opt.initial_file) {
        const char* file = opt.initial_file;

        /* A seed file gives the order verbatim: the Explorer enumeration is
           skipped, so a restarted app walks exactly the order it had before. */
        bool seeded = opt.vo_seed_file &&
                      vo_seed_from_file(media_view_order(), opt.vo_seed_file, file, opt.vo_seed_delete);

        if (!seeded) {
            const char* alone[1] = { file };
            vo_seed(media_view_order(), alone, 1, file);
        }

        render_set_status_text(file);
        media_load_request(file);          /* decoded on the loader thread       */

        /* Without a seed the order Explorer displays fills in on its own
           thread while the first media is already on screen. */
        if (!seeded) vo_start(media_view_order(), file, startup_foreground, NULL, 0);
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
    cli_free(&opt);
    return 0;
}
