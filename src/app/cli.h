#ifndef APP_CLI_H
#define APP_CLI_H

#include "definc.h"

#include <stdbool.h>

/* --------------------------------------------------------------------------
   cli.c - the command line, split from the wide command line so non-ASCII file
   names survive. Every string in CliOptions is heap-allocated and freed by
   cli_fini. Flags: doc/selftest.md.
   -------------------------------------------------------------------------- */

typedef struct CliOptions {
    char* initial_file;     /* [0..1] [owned] the file to open                          */
    char* vo_seed_file;     /* [0..1] [owned] --vo-seed= / --vo-seed-and-delete= operand */
    bool  vo_seed_delete;   /* the seed file is deleted after being read                */
#ifndef WITHOUT_TESTS
    bool  selftest;         /* run the harness instead of the GUI                       */
    bool  list;             /* print the registered tests and exit                      */
    int*  phases;           /* [owned] [0..phase_count] --phase values           */
    int   phase_count;      /* 0 = every phase                                          */
    char** only_ids;        /* [1..1] [owned] [0..only_count] [owned] --only values    */
    int   only_count;       /* 0 = every id                                             */
    bool  verbose;          /* print PASS lines; implied by --only/--phase              */
    int   times;            /* --times=<N>: run the suite N times, 1 by default         */
    int   threads;          /* --threads=<N>: tests handed out to N worker threads      */
    bool  perf_log;         /* perf_trace() lines go to a log file next to the exe      */
    char* settings_shot;    /* [0..1] [owned] --settings-shot=<tab>: save PNGs of the   */
                            /* settings window and exit                                   */
#endif // !WITHOUT_TESTS
} CliOptions;

/* false when an argument is malformed; the reason is printed unless `quiet`
   is set (the self-test parses command lines without wanting the report). */
bool cli_init(int argc, char** argv, CliOptions* out, bool quiet);
void cli_fini(CliOptions* o);
void cli_print_usage(void);

#endif
