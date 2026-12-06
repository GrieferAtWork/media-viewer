#ifndef APP_TESTS_TEST_CORE_H
#define APP_TESTS_TEST_CORE_H

#include <windows.h>
#include "../render.h"

/* --------------------------------------------------------------------------
   test_core.c - the self-test harness.

   Tests are registered as (id, name, function) triples. `expect()` prints
   PASS/FAIL and the reason, each test has a 1 second budget, and the run
   ends with a summary report. Exit code 0 = everything passed.
   -------------------------------------------------------------------------- */

typedef void (*TestFn)(void);

#define TEST_BUDGET_MS 1000

void test_register(const char* id, const char* name, TestFn fn);

/* Runs every registered test. phase < 0 runs all phases; `only_id` restricts
   the run to one test id. Returns 0 when everything passed. */
int test_run_all(int phase, const char* only_id);
void test_list(void);

/* Structured exception reporting: every test runs inside a SEH guard so a
   crash is reported as a FAIL with the exception code instead of killing the
   whole process. */
const char* test_last_exception_code(void);

/* Assertion. Records PASS/FAIL for the currently running test. */
void expect(int cond, const char* test_id, const char* fmt, ...);

/* Region golden check; dumps build\selftest\fail-T<id>.png on failure. */
void expect_region_is(const Frame* f, int x0, int y0, int x1, int y1,
                      int r, int g, int b, int a,
                      const char* test_id, const char* what);

/* Negative probe: assertions made inside a probe are expected to fail;
   the harness must detect them without failing the actual test. */
void test_probe_begin(void);
int  test_probe_end(void);   /* number of failures caught inside the probe */

long long test_elapsed_ms(void);  /* time spent in the test currently running */
int       test_budget_tripped(void);
int       test_budget_would_trip(long long ms);
const char* selftest_dir(void);
const char* selftest_media_dir(void);
int test_failure_count(void);

#endif
