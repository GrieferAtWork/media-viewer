#ifndef APP_TEST_CONTEXT_H
#define APP_TEST_CONTEXT_H

#include "definc.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <windows.h>

#include "application.h"
#include "util.h"   /* Buf */

/* --------------------------------------------------------------------------
   test_context.c - the singleton holding every runtime state the self-test
   suite carries: the Application the tests run on, the side effects the stubs
   record and the harness's own counters. `test_context()` is the only way in;
   stubs.c and test_core.c write the fields directly.
   -------------------------------------------------------------------------- */

#ifndef WITHOUT_TESTS
typedef struct TestContext {
    Application _app;         /* [1..1] the app every test runs on */

    /* Recorded side effects (stubs.c): the real action is replaced by a note. */
    char*   last_open;        /* [0..1] [owned] last external-open request        */
    char*   last_explorer;    /* [0..1] [owned] last "show in Explorer" call      */
    char*   last_clipboard;   /* [0..1] [owned] last reference copied             */
    char*   last_restart;     /* [0..1] [owned] last restart request              */
    int     restart_count;
    long    audio_samples;    /* samples the null audio sink was handed           */
    int     audio_peak;       /* largest absolute value among them                */
    Buf     audio_pcm;        /* [owned] every sample the null sink was handed    */
    char**  trash_paths;      /* [1..1] [owned] [0..trash_count] [owned]
                               paths move_to_trash was asked for, in order        */
    size_t  trash_count;
    size_t  trash_space;      /* slots allocated for trash_paths                  */
    char*   last_confirm;     /* [0..1] [owned] "title: text" of the last popup   */
    int     confirm_count;
    bool    confirm_answer;   /* what the test answers the popup with             */
    bool    decode_hold;      /* decodes created while set start held at their first unit of work */

    /* Harness state (test_core.c). */
    int         failure_count;
    int         probe_depth;
    int         probe_failures;
    const char* current_id;   /* [1..1] id of the running test, "" outside one    */
    LARGE_INTEGER qpc_freq;   /* QPC ticks per second          */
    LARGE_INTEGER test_start; /* clock at the current attempt  */
    char*       selftest_dir; /* [1..1] [owned] build\selftest                    */
    char*       media_dir;    /* [1..1] [owned] build\selftest\media              */
    const char* failure_pred; /* [0..1] the expect() whose message is being built */
    const char* failure_file; /* [0..1] */
    int         failure_line;
    DWORD       failure_thread; /* thread that raised that failure                */

    bool        verbose;  /* Enable verbose logging */

    /* State for how many tests were ran. */
    int         ran;
    int         passed;
    int         re_ran;
} TestContext;

TestContext* test_context(void);
void test_context_reset(TestContext* ctx);
void test_context_init(bool verbose);
void test_context_fini(void);

void test_context_printf(const char* format, ...);
void test_context_vprintf(const char* format, va_list args);

/* The Application the suite runs on. */
#define test_app() (&test_context()->_app)
#endif // !WITHOUT_TESTS

#endif
