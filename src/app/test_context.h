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
    Buf     _out;             /* [owned] pending stdout output, written by flush  */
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
    const char* current_id;   /* [0..1] id of the running test, NULL outside one    */
    LARGE_INTEGER qpc_freq;   /* QPC ticks per second          */
    LARGE_INTEGER test_start; /* clock at the current attempt  */
    const char* failure_pred; /* [0..1] the expect() whose message is being built */
    const char* failure_file; /* [0..1] */
    int         failure_line;
    DWORD       failure_thread; /* thread that raised that failure                */
} TestContext;

extern bool _g_test_verbose_logging;
#define test_verbose_logging() (!!_g_test_verbose_logging)

void test_subsystem_init(bool verbose);
void test_subsystem_fini(void);


const char* selftest_dir(void);
const char* selftest_media_dir(void);


void test_track_increment_run(void);
void test_track_increment_rerun(void);
void test_track_increment_pass(void);
void test_track_increment_failures(int amount);
int test_track_get_run(void);
int test_track_get_rerun(void);
int test_track_get_pass(void);
int test_track_get_failures(void);

/* Test context for calling test worker. Triggers an assertion
 * failure if the caller doesn't have a test-context. */
TestContext* test_context_dbg(const char* file, int line, const char* func);
#define test_context() test_context_dbg(__FILE__, __LINE__, __func__)

/* Like `test_context()`, but returns `NULL` if there is no context */
TestContext* test_try_getcontext(void);

void test_context_reset(TestContext* ctx); /* Called before every attempt */
TestContext* test_context_init(const char* id); /* Called at start of each test */
void test_context_flush(TestContext* ctx); /* Flush pending stdout output */
void test_context_fini(TestContext* ctx);

void test_context_printf(const char* format, ...);
void test_context_vprintf(const char* format, va_list args);


/* Internal locks held during stdout flushing -- needed to prevent
   intermingled messages during crashes in parallel threads.
   DON'T call to print something; just call `test_context_printf()` directly! */
void _test_subsystem_output_lock(void);
void _test_subsystem_output_unlock(void);

/* The Application the suite runs on. */
#define test_context_app(ctx) (&(ctx)->_app)
#define test_app() test_context_app(test_context())
#endif // !WITHOUT_TESTS

#endif
