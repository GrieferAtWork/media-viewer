#include "definc.h"

#include "cli.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * Value lists for --only and --phase: values separated by ',' or blanks.
 * -------------------------------------------------------------------------- */

/* Append every ',' or blank separated value in `text` to `out`, growing the
 * array. false when a value is not a non-negative number. */
#ifndef WITHOUT_TESTS
static bool add_ints(int** out, int* count, const char* text)
{
    char* copy = heap_strdup(text);
    if (!copy) return false;

    bool ok = true;
    for (char* tok = strtok(copy, ", \t"); tok; tok = strtok(NULL, ", \t")) {
        char* end = NULL;
        long val = strtol(tok, &end, 10);
        if (!end || *end != '\0' || val < 0) { ok = false; break; }

        int* grown = realloc(*out, sizeof(int) * (size_t)(*count + 1));
        if (!grown) { ok = false; break; }
        *out = grown;
        (*out)[(size_t)(*count)++] = (int)val;
    }
    free(copy);
    return ok;
}
#endif // !WITHOUT_TESTS

/* The same for text values (test ids). */
#ifndef WITHOUT_TESTS
static bool add_strings(char*** out, int* count, const char* text)
{
    char* copy = heap_strdup(text);
    if (!copy) return false;

    bool ok = true;
    for (char* tok = strtok(copy, ", \t"); tok; tok = strtok(NULL, ", \t")) {
        char** grown = realloc(*out, sizeof(char*) * (size_t)(*count + 1));
        if (!grown) { ok = false; break; }
        *out = grown;
        (*out)[(size_t)(*count)++] = heap_strdup(tok);
    }
    free(copy);
    return ok;
}
#endif // !WITHOUT_TESTS

void cli_print_usage(void)
{
    printf("usage: media-viewer.exe [file] [--selftest] [--list] [--only <ID>] [--phase <N>] [--verbose] [--fast-fail] [--perf-log]\n");
#ifndef WITHOUT_TESTS
    printf("  --selftest                 run the built-in test harness instead of the GUI\n");
    printf("  --list                     print the registered tests and exit\n");
    printf("  --only <ID>                run only the named tests; several ids separated by ',' or blanks\n");
    printf("                             (`--only T0.3,T1.1`, `--only \"T0.3 T1.1\"`, `--only T0.3 T1.1`);\n");
    printf("                             an id may be a wildcard: '*' any run of characters, '?' one\n");
    printf("                             (`--only T1.*` = every id starting with T1.)\n");
    printf("                             a repeated flag adds to the values already given;\n");
    printf("                             implies --selftest and --verbose\n");
    printf("  --phase <N>                run only tests of the named phases (`--phase 1 2`, `--phase=1,2`);\n");
    printf("                             implies --selftest and --verbose\n");
    printf("  --verbose                  print a PASS line for every test that runs; without it only failures are printed\n");
    printf("  --fast-fail                stop the run at the first failing test instead of running the rest\n");
    printf("  --times <N>                queue every filtered test N times in the pool (`--times 3`, `--times=3`)\n");
    printf("  --threads <N>              run tests on N worker threads (`--threads 4`, `--threads=4`);\n");
    printf("                             half the logical processor count by default, 2 with --real-windows\n");
    printf("  --perf-log                 write perf_trace() lines to media-viewer-perf.log next to the exe\n");
    printf("  --real-windows             run the suite against system windows instead of the mock window\n");
    printf("                             table every test uses by default\n");
    printf("  --settings-shot=<tab>      open the settings window, select <tab> (or `all-tabs` for every tab),\n");
    printf("                             save build\\selftest\\settings-<tab>.png and exit\n");
    printf("  --test-decode <file>       decode <file> through its handler without opening a window,\n");
    printf("                             printing every step of the decode, and exit\n");
    printf("  --vo-seed=<file>           build the view-order from <file> (one absolute path per line)\n");
#endif // !WITHOUT_TESTS
    printf("  --restore-session=<file>   restore the session written to <file> when the OS ended the\n");
    printf("                             previous run: its window, its media and its view-order\n");
}

/* Worker count when --threads is absent: half the logical processors, or 2
 * when the suite runs against real system windows. */
#ifndef WITHOUT_TESTS
static int default_worker_threads(bool real_windows)
{
    if (real_windows) return 2;

    SYSTEM_INFO si;
    GetSystemInfo(&si);               /* logical processors in the current group */
    int n = (int)si.dwNumberOfProcessors / 2;
    return n < 1 ? 1 : n;
}
#endif // !WITHOUT_TESTS

/* quiet: no message is printed, for callers (the self-test) that check the
 * result without wanting the usage text in their report. */
bool cli_init(int argc, char** argv, CliOptions* out, bool quiet)
{
    app_assert(out != NULL);
    memset(out, 0, sizeof(*out));
#ifndef WITHOUT_TESTS
    out->times   = 1;
    out->threads = 0;                 /* 0 = not given: filled in after the scan */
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
        } else if (strcmp(a, "--fast-fail") == 0) {
            out->fast_fail = true;
        } else if (strcmp(a, "--only") == 0 || strncmp(a, "--only=", 7) == 0) {
            /* `--only T0.3 T1.1` reads one id per argument until the next
             * option; `--only=...` keeps every id in the same argument. */
            bool in_one = (a[6] == '=');
            if (in_one && a[7] == '\0') {
                if (!quiet) printf("--only needs a test id\n");
                return false;
            }
            if (!in_one && (i + 1 >= argc || !argv[i + 1] || argv[i + 1][0] == '-')) {
                if (!quiet) printf("--only needs a test id\n");
                return false;
            }
            /* A repeated --only adds to the ids collected so far. */
            if (in_one) {
                add_strings(&out->only_ids, &out->only_count, a + 7);
                if (i + 1 < argc && argv[i + 1] && argv[i + 1][0] != '-') {
                    if (!quiet) printf("--only= takes every id in one argument\n");
                    return false;
                }
            } else {
                while (i + 1 < argc && argv[i + 1] && argv[i + 1][0] != '-')
                    add_strings(&out->only_ids, &out->only_count, argv[++i]);
            }

            if (out->only_count == 0) {
                if (!quiet) printf("--only needs a test id\n");
                return false;
            }
            out->selftest = true;
            out->verbose  = true;
        } else if (strcmp(a, "--phase") == 0 || strncmp(a, "--phase=", 8) == 0) {
            bool in_one = (a[7] == '=');
            if (in_one && a[8] == '\0') {
                if (!quiet) printf("--phase needs a number\n");
                return false;
            }
            if (!in_one && (i + 1 >= argc || !argv[i + 1] || argv[i + 1][0] == '-')) {
                if (!quiet) printf("--phase needs a number\n");
                return false;
            }
            /* A repeated --phase adds to the phases collected so far. */
            if (in_one) {
                if (!add_ints(&out->phases, &out->phase_count, a + 8)) {
                    if (!quiet) printf("invalid phase: %s\n", a + 8);
                    return false;
                }
                if (i + 1 < argc && argv[i + 1] && argv[i + 1][0] != '-') {
                    if (!quiet) printf("--phase= takes every number in one argument\n");
                    return false;
                }
            } else {
                while (i + 1 < argc && argv[i + 1] && argv[i + 1][0] != '-') {
                    if (!add_ints(&out->phases, &out->phase_count, argv[++i])) {
                        if (!quiet) printf("invalid phase: %s\n", argv[i]);
                        return false;
                    }
                }
            }

            out->selftest = true;
            out->verbose  = true;
        } else if (strcmp(a, "--times") == 0 || strncmp(a, "--times=", 8) == 0) {
            /* One positive number: how many copies of each matched test enter the pool. */
            bool in_one = (a[7] == '=');
            if (in_one && a[8] == '\0') {
                if (!quiet) printf("--times needs a number\n");
                return false;
            }
            if (!in_one && (i + 1 >= argc || !argv[i + 1] || argv[i + 1][0] == '-')) {
                if (!quiet) printf("--times needs a number\n");
                return false;
            }

            const char* value = in_one ? a + 8 : argv[++i];
            char* end = NULL;
            long n = strtol(value, &end, 10);
            if (!end || *end != '\0' || n < 1) {
                if (!quiet) printf("invalid --times: %s\n", value);
                return false;
            }
            out->times = (int)n;
        } else if (strcmp(a, "--threads") == 0 || strncmp(a, "--threads=", 10) == 0) {
            /* One positive number: the test pool's worker count. */
            bool in_one = (a[9] == '=');
            if (in_one && a[10] == '\0') {
                if (!quiet) printf("--threads needs a number\n");
                return false;
            }
            if (!in_one && (i + 1 >= argc || !argv[i + 1] || argv[i + 1][0] == '-')) {
                if (!quiet) printf("--threads needs a number\n");
                return false;
            }

            const char* value = in_one ? a + 10 : argv[++i];
            char* end = NULL;
            long n = strtol(value, &end, 10);
            if (!end || *end != '\0' || n < 1) {
                if (!quiet) printf("invalid --threads: %s\n", value);
                return false;
            }
            out->threads = (int)n;
        } else if (strcmp(a, "--perf-log") == 0) {
            out->perf_log = true;
        } else if (strcmp(a, "--real-windows") == 0) {
            out->real_windows = true;
        } else if (strncmp(a, "--settings-shot=", 16) == 0) {
            if (a[16] == '\0') {
                if (!quiet) printf("--settings-shot needs a tab name\n");
                return false;
            }
            free(out->settings_shot);
            out->settings_shot = heap_strdup(a + 16);
        } else if (strcmp(a, "--test-decode") == 0 || strncmp(a, "--test-decode=", 14) == 0) {
            /* One file name: in the same argument after '=', or in the next one. */
            bool in_one = (a[13] == '=');
            if (in_one && a[14] == '\0') {
                if (!quiet) printf("--test-decode needs a file name\n");
                return false;
            }
            if (!in_one && (i + 1 >= argc || !argv[i + 1] || argv[i + 1][0] == '-')) {
                if (!quiet) printf("--test-decode needs a file name\n");
                return false;
            }

            free(out->test_decode_file);
            out->test_decode_file = heap_strdup(in_one ? a + 14 : argv[++i]);
        } else if (strncmp(a, "--vo-seed=", 10) == 0) {
            if (a[10] == '\0') {
                if (!quiet) printf("--vo-seed needs a file name\n");
                return false;
            }
            free(out->vo_seed_file);
            out->vo_seed_file = heap_strdup(a + 10);
        } else
#endif // !WITHOUT_TESTS
        if (strncmp(a, "--restore-session=", 18) == 0) {
            if (a[18] == '\0') {
                if (!quiet) printf("--restore-session needs a file name\n");
                return false;
            }
            free(out->restore_session_file);
            out->restore_session_file = heap_strdup(a + 18);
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
#ifndef WITHOUT_TESTS
    if (out->threads == 0) out->threads = default_worker_threads(out->real_windows);
#endif // !WITHOUT_TESTS
    return true;
}

void cli_fini(CliOptions* o)
{
    app_assert(o != NULL);
    free(o->initial_file);
    free(o->restore_session_file);
#ifndef WITHOUT_TESTS
    free(o->vo_seed_file);
    for (int i = 0; i < o->only_count; ++i) free(o->only_ids[i]);
    free(o->only_ids);
    free(o->phases);
    free(o->settings_shot);
    free(o->test_decode_file);
#endif // !WITHOUT_TESTS
    DBG_memset(o, sizeof(CliOptions));
}
