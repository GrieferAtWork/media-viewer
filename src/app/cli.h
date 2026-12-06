#ifndef APP_CLI_H
#define APP_CLI_H

#include "definc.h"
//

#include <stdbool.h>

/* --------------------------------------------------------------------------
   cli.c - the command line.

   Arguments come from the wide command line (command_line_split), so a file
   name with non-ASCII characters survives; the CRT's argv is ANSI. Every
   string in CliOptions is heap-allocated and released by cli_free.

   --vo-seed=<file>            take the media view-order from <file> instead of
                               enumerating Explorer: one absolute path per line,
                               used verbatim.
   --vo-seed-and-delete=<file> the same, and the file is removed once it has
                               been read in full.
    --verbose                   the self-test report prints a PASS line per test.
                               `--only` and `--phase` set it on their own.
   -------------------------------------------------------------------------- */

typedef struct CliOptions {
    char* initial_file;     /* [0..1] [owned] the file to open                          */
    char* vo_seed_file;     /* [0..1] [owned] --vo-seed= / --vo-seed-and-delete= operand */
    bool  vo_seed_delete;   /* the seed file is deleted after being read                */
#ifndef WITHOUT_TESTS
    bool  selftest;         /* run the harness instead of the GUI                       */
    bool  list;             /* print the registered tests and exit                      */
    int   phase;            /* -1 = every phase                                         */
    char* only;             /* [0..1] [owned] --only <ID>                               */
    bool  verbose;          /* print PASS lines; implied by --only/--phase              */
    bool  perf_log;         /* perf_trace() lines go to a log file next to the exe      */
#endif // !WITHOUT_TESTS
} CliOptions;

/* false when an argument is malformed; the reason is printed unless `quiet`
   is set (the self-test parses command lines without wanting the report). */
bool cli_parse(int argc, char** argv, CliOptions* out, bool quiet);
void cli_free(CliOptions* o);
void cli_print_usage(void);

#endif
