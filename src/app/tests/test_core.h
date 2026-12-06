#ifndef APP_TESTS_TEST_CORE_H
#define APP_TESTS_TEST_CORE_H

#include <windows.h>
#include "../render.h"

/* --------------------------------------------------------------------------
   test_core.c - the self-test harness.

   Tests are registered as (id, name, function). `expect()` records a failure
   for the test that is currently running; every test is wrapped in a SEH
   guard and has a 1 second budget. test_run_all() returns 0 when everything
   passed, 1 when something failed and 2 when the phase/id filter matched no
   test at all.
   -------------------------------------------------------------------------- */

typedef void (*TestFn)(void);

#define TEST_BUDGET_MS 1000

void test_register(const char* id, const char* name, TestFn fn);
void test_shutdown(void);

/* Runs every registered test. phase < 0 runs all phases; `only_id` restricts
   the run to one test id. */
int test_run_all(int phase, const char* only_id);
void test_list(void);

/* Structured exception reporting: a crash is reported as a FAIL carrying the
   exception code instead of killing the process. */
const char* test_last_exception_code(void);
const char* test_exception_name(DWORD code);   /* shared by main.c's top guard */

/* Assertion. The id of the running test is supplied by the harness. */
void expect(int cond, const char* fmt, ...);

/* Region golden check: fails if the region is outside the frame or any pixel
   differs. Dumps build\selftest\fail-T<id>.png with the region marked red. */
void expect_region_is(const Frame* f, int x0, int y0, int x1, int y1,
                      int r, int g, int b, int a, const char* what);

/* Negative probe: assertions made inside a probe are expected to fail; the
   harness must catch them without failing the enclosing test. */
void test_probe_begin(void);
int  test_probe_end(void);   /* failures caught inside the probe */

const char* test_current_id(void);      /* id of the test being run */
long long   test_elapsed_ms(void);      /* ms spent so far in that test */
int         test_budget_tripped(void);  /* current test over TEST_BUDGET_MS? */
int         test_budget_would_trip(long long ms);
int         test_failure_count(void);

const char* selftest_dir(void);
const char* selftest_media_dir(void);

/* ---------------------------------------------------------------- scene helpers
   Shared by the UI tests: a scene is always set up the same way.

   test_open_scene(): size the window, clear the status text, repaint, capture.
   test_close_scene(): free the frame, reset the config, restore the default
   window size.
   test_control_shown(): is a control's WS_VISIBLE bit set? In self-test mode
   the top-level window is never shown, so IsWindowVisible() is meaningless.
   test_ink_extent(): how many pixels in rows y0..y1-1 differ from the display
   background, and which columns do they span? -1 on bad coordinates.
*/
Frame* test_open_scene(int w, int h);
void   test_close_scene(Frame* f);
int    test_control_shown(HWND h);
int    test_ink_extent(const Frame* f, int y0, int y1, int* left, int* right);

#endif
