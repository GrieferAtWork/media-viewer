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
 * test_context.c - the runtime state the self-test suite carries: one context
 * per test worker thread (thread-local), each with its own Application and its
 * own harness counters. `test_context()` is the only way in and asserts that a
 * context is active on the calling thread; stubs.c and test_core.c write the
 * fields directly. The side effects the stubs record live on the Application
 * (application.h).
 * -------------------------------------------------------------------------- */

#ifndef WITHOUT_TESTS
typedef struct TestContext {
    Application _app;         /* [1..1] the app this thread's test runs on */
    Buf         _out;         /* [owned] pending stdout output, written by flush */

    /* Harness state (test_core.c). */
    int         failure_count;
    int         probe_depth;
    int         probe_failures;
    const char* current_id;   /* [0..1] id of the running test, NULL outside one */
    LARGE_INTEGER qpc_freq;   /* QPC ticks per second */
    LARGE_INTEGER test_start; /* clock at the current attempt */
    int         pause_depth;  /* >0 while the budget clock is frozen */
    LARGE_INTEGER pause_start; /* [valid_if(pause_depth > 0)] clock at the outer freeze */
    long long   paused_ms;    /* ms frozen so far in this attempt */
    const char* failure_pred; /* [0..1] the expect() whose message is being built */
    const char* failure_file; /* [0..1] */
    int         failure_line;
    DWORD       failure_thread; /* thread that raised that failure */
    int         failure_images; /* review PNGs written so far in this attempt */
} TestContext;

extern bool _g_test_verbose_logging;
extern bool _g_test_fast_fail;
#define test_verbose_logging()   (!!_g_test_verbose_logging)
#define test_fast_fail_enabled() (!!_g_test_fast_fail)

void test_subsystem_init(bool verbose, bool fast_fail);
void test_subsystem_fini(void);


const char* selftest_dir(void);
const char* selftest_media_dir(void);


void test_track_increment_run(void);
void test_track_increment_rerun(void);
void test_track_increment_pass(void);
void test_track_increment_failures(int amount);
void test_track_increment_timefailures(void);
int test_track_get_run(void);
int test_track_get_rerun(void);
int test_track_get_pass(void);
int test_track_get_failures(void);
int test_track_get_timefailures(void);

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
 * intermingled messages during crashes in parallel threads.
 * DON'T call to print something; just call `test_context_printf()` directly! */
void _test_subsystem_output_lock(void);
void _test_subsystem_output_unlock(void);

/* The Application of the calling thread's test. */
#define test_context_app(ctx) (&(ctx)->_app)
#define test_app() test_context_app(test_context())
#endif // !WITHOUT_TESTS

#endif
