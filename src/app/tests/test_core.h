#ifndef APP_TESTS_TEST_CORE_H
#define APP_TESTS_TEST_CORE_H

#include <windows.h>
#include "../application.h" /* Application: the app the suite runs on */
#include "../test_context.h" /* TestContext: every runtime state of the suite */
#include <stdbool.h>
#include "../render.h"
#include "../input.h"
#include "../transform.h"
#include "../media.h"     /* Media: test_reset_view_zoom */
#include "../posstore.h"  /* PosStore: the position helpers below */
#include "test_frame.h"   /* Frame, test_frame_capture/free/px */
#include "../image.h"     /* Image: the pixel assertions read a decoded picture */
#include "fixtures.h"     /* require_fixture_*: the media files a test needs */

/* --------------------------------------------------------------------------
   test_core.c - the self-test harness.

   Each phase file exports a static table of (id, name, function) tests; the
   harness runs the tables in phase order. `expect()` records a failure for the
   test that is currently running; every test has a 1 second budget. A test that
   runs past the budget is re-run (state reset again), up to two extra times; it
   counts as a failure only when every attempt is over budget. Time inside a
   `test_budget_pause()`/`test_budget_resume()` pair - fixture generation, which is
   what `DEFINE_REQUIRE_FIXTURE` wraps - is not part of that budget.
   A crash is caught by the guard around the thread that runs the test (main.c for
   the main thread, `test_pool_worker()` for a pool worker), which prints the
   exception and exits. test_run_all() returns 0 when
   everything passed, 1 when something failed and 2 when the phase/id filter
   matched no test at all.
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


/* The control band and the display area of a window's client area, exactly as the
   composite computes them. */
void test_client_areas(Window* win, BarAreas* areas);

/* The first row the control band covers, or -1 when there is no band. */
int test_band_top(Window* win);

/* The first column the control band covers, or -1 when there is no band. */
int test_band_left(Window* win);

/* The number of rows the control band covers: 0 when there is no band. */
int test_band_height(Window* win);

/* The number of columns the control band covers: 0 when there is no band. */
int test_band_width(Window* win);

/* Lays out the band and its controls for the window's current client area. */
void test_composite_band(Window* win);

/* `test_attempt()` pins `control-bar-visibility` to `never`: a test that needs
   the band switches it back on with this. */
void test_bar_on(Window* win);


#define TEST_BUDGET_MS 1000
#define TEST_BUDGET_ATTEMPTS 3   /* one run plus at most two re-runs */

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

/* Assertion. The message arguments are evaluated only when the predicate fails,
   so they may safely inspect state the predicate itself establishes. The id of
   the running test is supplied by the harness. */
void _test_start_failure(const char* pred, const char* file, int line);
void _test_commit_failure(const char* fmt, ...);
#define expect(pred, ...) (void)((pred) || (_test_start_failure(#pred, __FILE__, __LINE__), \
                                            _test_commit_failure(__VA_ARGS__), 0))

/* Pixel assertions. Every test that inspects pixels - including tolerance-based
    ones - goes through these, so a failure always writes
    build\selftest\fail-<id>.png: the picture with the compared region outlined in
    red and the offending pixel filled yellow. A test that fails more than once
    gets fail-<id>-2.png, fail-<id>-3.png, ...
    `expect_region_close` and `expect_region_like` allow each channel to differ by
    up to `tolerance`; `expect_region_is` is the exact case. The message is a
    format: its arguments are evaluated only when the assertion fails. */
void expect_region_is(const Frame* f, int x0, int y0, int x1, int y1,
                      pixel_bgra want, const char* format, ...);
void expect_region_close(const Frame* f, int x0, int y0, int x1, int y1,
                         pixel_bgra want, int tolerance, const char* format, ...);
void expect_region_like(const Frame* a, int x0, int y0, int x1, int y1,
                        const Frame* b, int bx0, int by0,
                        int tolerance, const char* format, ...);
void expect_region_like_rgb(const Frame* a, int x0, int y0, int x1, int y1,
                            const Frame* b, int bx0, int by0,
                            int tolerance, const char* format, ...);
void expect_region_rgb_is(const Frame* a, int x0, int y0, int x1, int y1,
                          pixel_bgra want, int tolerance, const char* format, ...);
void expect_region_differs(const Frame* a, int x0, int y0, int x1, int y1,
                           const Frame* b, int bx0, int by0, const char* format, ...);
void expect_region_ink(const Frame* a, int x0, int y0, int x1, int y1,
                       pixel_bgra base, int min, const char* format, ...);
void expect_region_has_ink(const Frame* a, int x0, int y0, int x1, int y1,
                           int min, const char* format, ...);
void expect_region_colour_count(const Frame* a, int x0, int y0, int x1, int y1,
                                pixel_bgra want, int tolerance,
                                int min, int max, const char* format, ...);
void expect_region_is_one_of(const Frame* a, int x0, int y0, int x1, int y1,
                             pixel_bgra first, pixel_bgra second,
                             const char* format, ...);
void expect_region_transparent(const Frame* a, int x0, int y0, int x1, int y1,
                               const char* format, ...);

/* The same assertions on a decoded picture instead of a captured frame. */
void expect_image_is(const Image* im, int x0, int y0, int x1, int y1,
                     pixel_bgra want, const char* format, ...);
void expect_image_close(const Image* im, int x0, int y0, int x1, int y1,
                        pixel_bgra want, int tolerance, const char* format, ...);
void expect_image_rgb_is(const Image* im, int x0, int y0, int x1, int y1,
                         pixel_bgra want, int tolerance, const char* format, ...);

/* The whole decoded picture against an expected row-major pixel array. */
void expect_image_like(const Image* im, const pixel_bgra* want, int tolerance,
                       const char* format, ...);
void expect_images_like(const Image* a, const Image* b, int tolerance,
                        const char* format, ...);
void expect_pixels_like(const pixel_bgra* got, const pixel_bgra* want, int w, int h,
                        int tolerance, const char* format, ...);
void expect_image_transparent(const Image* im, int x0, int y0, int x1, int y1,
                              const char* format, ...);
void expect_region_opaque(const Frame* a, int x0, int y0, int x1, int y1,
                          const char* format, ...);
void expect_image_opaque(const Image* im, int x0, int y0, int x1, int y1,
                         const char* format, ...);

/* A Frame over pixels the caller owns, so a capture that is not a Frame object
   (a device read-back, an expected picture) can be reviewed as one. */
static inline Frame test_frame_view(const pixel_bgra* px, int w, int h)
{
    Frame f;
    f.w    = w;
    f.h    = h;
    f.bgra = (pixel_bgra*)px;
    return f;
}

/* Write the review PNG for a pixel check that fails for a reason the region
   assertions above cannot express (a count, a colour that must not appear).
   `bad_x`/`bad_y` is the offending pixel; pass -1 when there is none. */
void test_failure_image(const Frame* f, int x0, int y0, int x1, int y1,
                        int bad_x, int bad_y);
/* Write a coverage mask (one byte per cell: 0 empty, 255 covered) as a grey
   picture. `second` may be NULL; when present it is drawn to the right of the
   first, split by a black column. */
void test_failure_mask(const unsigned char* first, int w, int h,
                       const unsigned char* second, int w2, int h2);

/* Negative probe: assertions made inside a probe are expected to fail; the
   harness must catch them without failing the enclosing test. */
void test_probe_begin(void);
int  test_probe_end(void);              /* failures caught inside the probe */

long long   test_elapsed_ms(void);      /* ms spent so far in that test */
bool        test_budget_tripped(void);  /* current test over TEST_BUDGET_MS? */
/* Freeze/unfreeze the running test's budget clock: wall-clock time between pause
   and resume is not charged to it. Nested pauses are allowed; outside a running
   test both calls do nothing. */
void        test_budget_pause(void);
void        test_budget_resume(void);
bool        test_budget_would_trip(long long ms);
bool        test_budget_is_last_attempt(int attempt); /* attempt == TEST_BUDGET_ATTEMPTS? */
int         test_failure_count(void);

/* ---------------------------------------------------------------- scene helpers
   Shared by the UI tests: a scene is always set up the same way.

   test_open_scene(): size the window, clear the status text, repaint, capture.
   test_scene(): a fixture loaded through media_load, then test_open_scene.
   test_scene_logical(): the same with a logical window size, so band and
   control geometry can be asserted in logical pixels at any DPI.

   test_press(): execute a command `times` times.
   test_reset_view_zoom(item): put the item's view back at the default zoom of
   its media class.
   test_display_rect(): the transform's media rectangle.
   test_control_shown(): is a control's WS_VISIBLE bit set? In self-test mode
   the top-level window is never shown, so IsWindowVisible() is meaningless.
   test_ink_extent(): how many pixels in rows y0..y1-1 differ from the display
   background, and which columns do they span? -1 on bad coordinates.
*/
Frame*    test_open_scene(Window* win, int w, int h);
Frame*    test_scene(Window* win, const char* fixture, int w, int h);
Frame*    test_scene_logical(Window* win, const char* fixture, int logical_w, int logical_h);
void      test_reset_view_zoom(Media* item);   /* view back to the configured
                                                  default zoom for its media class */
void      test_press(Window* win, Command cmd, int times);
MediaRect test_display_rect(Window* win);
bool      test_control_shown(HWND h);
char*     test_window_title(Window* win);   /* title-bar text as UTF-8; caller frees it */
int       test_ink_extent(const Frame* f, int y0, int y1, int* left, int* right);

/* ---------------------------------------------------------------- position store
   Both remember-* switches are off for every test, so the position database is
   touched by nothing unless a test asks for it. Every integration window starts
   with its store pointed at `positions.db` in its own private directory: no test
   reads another's remembered position, and the database beside the exe is never
   used.

   test_posstore_on(): switch remembering on for the running test.
   test_posstore_path(): `positions.db` in the running test's private directory.
   Heap string; the caller frees it.
*/
void      test_posstore_on(void);
char*     test_posstore_path(void);

/* ---------------------------------------------------------------- private files
   A file a test writes, rewrites or deletes lives in its own directory:
   `build\selftest\media\private-<test id>-<thread id>`. Prepared fixtures are
   read-only and stay where they are; anything a test touches is a private copy,
   so no test can disturb a file another one is watching.

   test_private_dir():   that directory, created on demand. Heap string.
   test_private_name():  "<private dir>/<name>" - a name a fixture writer takes.
   test_private_path():  the full path of a file in that directory.
   test_private_copy():  copy a prepared fixture into that directory.
   test_write_png/bmp/ppm/pgm/tga/raw/txt: fixture writers aimed at the
                          running test's own file.
    The first three return heap strings; the caller frees them.
*/
char*     test_private_dir(void);
char*     test_private_name(const char* name);
char*     test_private_path(const char* name);
bool      test_private_copy(const char* fixture_name);
void      test_private_clean(void);   /* drop private-* dirs left by an earlier run */

bool      test_write_png (const char* name, int w, int h, unsigned int seed);
bool      test_write_bmp (const char* name, int w, int h, unsigned int seed);
bool      test_write_ppm (const char* name, int w, int h, unsigned int seed);
bool      test_write_pgm (const char* name, int w, int h, unsigned int seed);
bool      test_write_tga (const char* name, int w, int h, unsigned int seed);
bool      test_write_raw (const char* name, const void* data, size_t len);
bool      test_write_txt (const char* name, const char* utf8_text);

/* test_config_here(): aim the running test's config file at `<name>` in its own
   private directory, so saves and reloads never touch the .ini beside the exe.
   A test that ends the session (WM_QUERYENDSESSION) or calls config_save() needs
   it. */
void      test_config_here(const char* name);

#endif
