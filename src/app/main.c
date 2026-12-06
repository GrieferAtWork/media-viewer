#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _DEBUG
#define _CRTDBG_MAP_ALLOC 1
#include <crtdbg.h>
#endif

#include "window.h"
#include "render.h"
#include "input.h"
#include "stubs.h"
#include "util.h"

#include "tests/test_core.h"
#include "tests/test_phase0.h"
#include "tests/fixtures.h"

static void print_usage(void)
{
    printf("usage: image-viewer.exe [file] [-selftest] [--list] [--only <ID>] [--phase N]\n");
    printf("  -selftest        run the built-in test harness instead of the GUI\n");
    printf("  --list           print the registered tests and exit\n");
    printf("  --only <ID>      run a single test (e.g. --only T0.3)\n");
    printf("  --phase N        run only tests of phase N (e.g. --phase 0)\n");
}

static int exception_filter(DWORD code)
{
    const char* name = "unhandled exception";
    switch (code) {
        case 0xC0000005: name = "access violation"; break;
        case 0xC0000006: name = "array bounds exceeded"; break;
        case 0xC0000008: name = "divide by zero"; break;
        case 0xC0000009: name = "integer overflow"; break;
        case 0xC00000FD: name = "stack overflow"; break;
        case 0xC0000409: name = "stack buffer overrun / guard failure"; break;
    }
    printf("self-test aborted: exception 0x%08lx (%s)\n",
           (unsigned long)code, name);
    fflush(stdout);
    return EXCEPTION_EXECUTE_HANDLER;
}

/* Everything the self-test does, wrapped so a crash is reported with an
   exception code instead of silently killing the process, and so the window
   is always destroyed before we return. */
static int run_selftest(int list, int phase, const char* only)
{
    int rc = 3;

    debug_runtime_setup();

    __try {
        stubs_set_selftest(1);
        register_phase0_tests();

        if (list) {
            test_list();
            fflush(stdout);
            return 0;
        }

        window_create();
        fixtures_prepare();
        rc = test_run_all(phase, only);

        /* Validate the heap *inside* the guard: CRT cleanup after main()
           returns would otherwise turn corruption into an unhandled
           STATUS_HEAP_CORRUPTION that the harness cannot report. */
        if (!debug_heap_check()) {
            fprintf(stderr, "[heap] corruption detected at the end of the self-test\n");
            fflush(stderr);
            rc = 4;
        }
        debug_leak_report();
    }
    __except (exception_filter(GetExceptionCode())) {
        rc = 3;
    }

    window_close();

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

    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (strcmp(a, "-selftest") == 0 || strcmp(a, "--selftest") == 0) {
            selftest = 1;
        } else if (strcmp(a, "-list") == 0 || strcmp(a, "--list") == 0) {
            list = 1;
        } else if ((strcmp(a, "-only") == 0 || strcmp(a, "--only") == 0) && i + 1 < argc) {
            only = argv[++i];
        } else if ((strcmp(a, "-phase") == 0 || strcmp(a, "--phase") == 0) && i + 1 < argc) {
            phase = atoi(argv[++i]);
        } else if (a[0] == '-') {
            printf("unknown option: %s\n", a);
            print_usage();
            return 2;
        } else {
            initial_file = a;
        }
    }

    if (selftest) {
        return run_selftest(list, phase, only);
    }

    window_create();
    if (initial_file) render_set_status_text(initial_file);
    ui_invalidate();

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
