#ifndef APP_CLI_H
#define APP_CLI_H

#include "definc.h"

#include <stdbool.h>

/* --------------------------------------------------------------------------
 * cli.c - the command line, split from the wide command line so non-ASCII file
 * names survive. Every string in CliOptions is heap-allocated and freed by
 * cli_fini. Flags: doc/selftest.md.
 * -------------------------------------------------------------------------- */

typedef struct CliOptions {
    char* initial_file;            /* [0..1] [owned] the file to open */
    char* restore_session_file;    /* [0..1] [owned] --restore-session= operand */
#ifndef WITHOUT_TESTS
    char* vo_seed_file;            /* [0..1] [owned] --vo-seed= operand */
    bool  selftest;                /* run the harness instead of the GUI */
    bool  list;             /* print the registered tests and exit */
    int*  phases;           /* [owned] [0..phase_count] --phase values */
    int   phase_count;      /* 0 = every phase */
    char** only_ids;        /* [1..1] [owned] [0..only_count] [owned] --only values */
    int   only_count;       /* 0 = every id */
    bool  verbose;          /* print PASS lines; implied by --only/--phase */
    bool  fast_fail;        /* --fast-fail: the first failing assertion ends the run */
    int   times;            /* --times=<N>: run the suite N times, 1 by default */
    int   threads;          /* --threads=<N>: tests handed out to N worker threads;
                             * half the logical processor count (2 with --real-windows) when absent */
    bool  perf_log;         /* perf_trace() lines go to a log file next to the exe */
    bool  real_windows;     /* --real-windows: the suite uses system windows instead of the
                             * mock table the harness builds by default */
    char* settings_shot;    /* [0..1] [owned] --settings-shot=<tab>: save PNGs of the
                             * settings window and exit */
    char* test_decode_file; /* [0..1] [owned] --test-decode <file>: decode that file
                             * through its handler and exit */
#endif // !WITHOUT_TESTS
} CliOptions;

/* false when an argument is malformed; the reason is printed unless `quiet`
 * is set (the self-test parses command lines without wanting the report). */
bool cli_init(int argc, char** argv, CliOptions* out, bool quiet);
void cli_fini(CliOptions* o);
void cli_print_usage(void);

#endif
