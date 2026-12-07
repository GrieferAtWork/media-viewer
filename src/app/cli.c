#include "definc.h"

#include "cli.h"
#include "util.h"
#include "ffmpeg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void cli_print_usage(void)
{
    printf("usage: media-viewer.exe [file] [--selftest] [--list] [--only <ID>] [--phase N] [--verbose] [--perf-log]\n");
#ifndef WITHOUT_TESTS
    printf("  --selftest                 run the built-in test harness instead of the GUI\n");
    printf("  --list                     print the registered tests and exit\n");
    printf("  --only <ID>                run a single test (e.g. --only T0.3); implies --verbose\n");
    printf("  --phase N                  run only tests of phase N (e.g. --phase 0); implies --verbose\n");
    printf("  --verbose                  print a PASS line for every test that runs; without it only failures are printed\n");
    printf("  --perf-log                 write perf_trace() lines to media-viewer-perf.log next to the exe\n");
    printf("  --settings-shot=<tab>      open the settings window, select <tab> (or `all-tabs` for every tab),\n");
    printf("                             save build\\selftest\\settings-<tab>.png and exit\n");
#endif // !WITHOUT_TESTS
    printf("  --vo-seed=<file>           build the view-order from <file> (one absolute path per line)\n");
    printf("  --vo-seed-and-delete=<file> the same, and delete <file> after it has been read\n");
    printf("  --preload-ffmpeg-dlls      load the FFmpeg DLLs and exit: warms the OS link cache\n");
}

/* quiet: no message is printed, for callers (the self-test) that check the
   result without wanting the usage text in their report. */
bool cli_init(int argc, char** argv, CliOptions* out, bool quiet)
{
    app_assert(out != NULL);
    memset(out, 0, sizeof(*out));
#ifndef WITHOUT_TESTS
    out->phase = -1;
#endif // !WITHOUT_TESTS

    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (!a) continue;

#ifndef WITHOUT_TESTS
        if (strcmp(a, "--selftest") == 0) {
            out->selftest = true;
        } else if (strcmp(a, "--list") == 0) {
            out->list = true;
        } else if (strcmp(a, "--verbose") == 0) {
            out->verbose = true;
        } else if (strcmp(a, "--only") == 0) {
            if (i + 1 >= argc) {
                if (!quiet) printf("--only needs a test id\n");
                return false;
            }
            free(out->only);                       /* a repeated --only replaces the first */
            out->only    = heap_strdup(argv[++i]);
            out->verbose = true;
        } else if (strcmp(a, "--phase") == 0) {
            if (i + 1 >= argc) {
                if (!quiet) printf("--phase needs a number\n");
                return false;
            }
            char* end = NULL;
            long p = strtol(argv[++i], &end, 10);
            if (!end || *end != '\0' || p < 0) {
                if (!quiet) printf("invalid phase: %s\n", argv[i]);
                return false;
            }
            out->phase   = (int)p;
            out->verbose = true;
        } else if (strcmp(a, "--perf-log") == 0) {
            out->perf_log = true;
        } else if (strncmp(a, "--settings-shot=", 16) == 0) {
            if (a[16] == '\0') {
                if (!quiet) printf("--settings-shot needs a tab name\n");
                return false;
            }
            free(out->settings_shot);
            out->settings_shot = heap_strdup(a + 16);
        } else
#endif // !WITHOUT_TESTS
        if (strncmp(a, "--vo-seed-and-delete=", 21) == 0) {
            if (a[21] == '\0') {
                if (!quiet) printf("--vo-seed-and-delete needs a file name\n");
                return false;
            }
            free(out->vo_seed_file);
            out->vo_seed_file    = heap_strdup(a + 21);
            out->vo_seed_delete  = true;
        } else if (strncmp(a, "--vo-seed=", 10) == 0) {
            if (a[10] == '\0') {
                if (!quiet) printf("--vo-seed needs a file name\n");
                return false;
            }
            free(out->vo_seed_file);
            out->vo_seed_file    = heap_strdup(a + 10);
            out->vo_seed_delete  = false;
        } else if (strcmp(a, "--preload-ffmpeg-dlls") == 0) {
            ffmpeg_require();
            exit(0); // Don't care about leaks here - windows'll clean everything up
        } else if (a[0] == '-') {
            if (!quiet) {
                printf("unknown option: %s\n", a);
                cli_print_usage();
            }
            return false;
        } else {
            free(out->initial_file);               /* the last file named wins */
            out->initial_file = heap_strdup(a);
        }
    }
    return true;
}

void cli_fini(CliOptions* o)
{
    app_assert(o != NULL);
    free(o->initial_file);
    free(o->vo_seed_file);
#ifndef WITHOUT_TESTS
    free(o->only);
    free(o->settings_shot);
#endif // !WITHOUT_TESTS
    DBG_memset(o, sizeof(CliOptions));
}
