#ifndef APP_TESTS_TEST_CORE_H
#define APP_TESTS_TEST_CORE_H

#include <windows.h>
#include <stdbool.h>
#include "../application.h" /* Application: the app the suite runs on */
#include "../test_context.h" /* TestContext: every runtime state of the suite */
#include "test_utils.h"      /* the assertions, the budget clock, the scene helpers */

/* --------------------------------------------------------------------------
   test_core.c - the self-test harness: which tests exist and how they are run.

   Each phase file exports a static table of (id, name, function) tests; the
   harness runs the tables in phase order. A crash is caught by the guard around
   the thread that runs the test (main.c for the main thread, `test_pool_worker()`
   for a pool worker), which prints the exception and exits. test_run_all()
   returns 0 when everything passed, 1 when something failed and 2 when the
   phase/id filter matched no test at all.
   -------------------------------------------------------------------------- */

typedef enum TestKind {
    TEST_KIND_UNIT        = 0, /* void fn(void); */
    TEST_KIND_INTEGRATION = 1, /* void fn(Window *win); */
} TestKind;

typedef struct Test {
    const char* id;
    const char* name;
    void (*fn)(void); // Actual typing depends on kind
    TestKind kind;
    bool solo;        // runs only while no other test is running (see SOLO_* macros)
    bool real_windows;// needs system windows: the mock table is off for this test (see REAL_* macros)
} Test;

#define UNIT_TEST(id, name, fn)        { id, name, &fn, TEST_KIND_UNIT, false, false }
#define INTEGRATION_TEST(id, name, fn) { id, name, (void (*)(void))&fn, TEST_KIND_INTEGRATION, false, false }

/* SOLO_*: the test counts a process-wide resource, so it is handed out only when
   no other test is running, and nothing else starts while it runs. Every SOLO_*
   registration needs a rationale in the `Solo tests` table of doc/selftest.md; a
   test that only reads per-test state (the thread-local test_app() counters, its
   own window, its own private files) is registered normally. */
#define SOLO_UNIT_TEST(id, name, fn)        { id, name, &fn, TEST_KIND_UNIT, true, false }
#define SOLO_INTEGRATION_TEST(id, name, fn) { id, name, (void (*)(void))&fn, TEST_KIND_INTEGRATION, true, false }

/* REAL_*: the test needs behaviour the mock window table does not imitate, so
   its window calls go to system windows. doc/win-wrappers.md. */
#define REAL_UNIT_TEST(id, name, fn)        { id, name, &fn, TEST_KIND_UNIT, false, true }
#define REAL_INTEGRATION_TEST(id, name, fn) { id, name, (void (*)(void))&fn, TEST_KIND_INTEGRATION, false, true }
#define REAL_SOLO_INTEGRATION_TEST(id, name, fn) { id, name, (void (*)(void))&fn, TEST_KIND_INTEGRATION, true, true }

#define TEST_TABLE_END                 { NULL, NULL, NULL, TEST_KIND_UNIT, false, false }

/* One phase file's table: `tests` ends with a TEST_TABLE_END entry. */
typedef struct TestTable {
    int         phase;
    const Test* tests;
} TestTable;

/* Every registered table, in run order. */
const TestTable* test_registry_tables(int* count);

/* Runs every registered test. `phases` (NULL = all of them) restricts the run
   to the listed phase numbers, `only_ids` (NULL = all of them) to the listed
   test ids; both filters are OR-ed. `verbose` prints a `PASS ...` line for each
   test that runs; without it only failures are printed. The header line and the
   closing summary are printed either way.
   `times` runs the whole filtered set that many times (>= 1); the first run with
   a failure stops the loop, so the counters in the summary cover the runs that
   actually took place. `threads` (>= 1) is the number of worker threads the tests are
    handed out to. */
int test_run_all(const int* phases, int phase_count,
                 const char** only_ids, int only_count, int times, int threads,
                 bool real_windows);
void test_list(void);

#endif
