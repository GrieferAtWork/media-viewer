#include "../definc.h"
//

#include "test_core.h"
#include "../util.h"
#include "../window.h"
#include "../render.h"
#include "../config.h"
#include "../input.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
   Registration is a table of (id, name, function) that grows on demand.
   -------------------------------------------------------------------------- */

typedef struct Test {
    char*   id;
    char*   name;
    TestFn  fn;
    int     phase;
} Test;

static Test*  g_tests      = NULL;
static int    g_test_count = 0;
static int    g_test_cap   = 0;

static int          g_failure_count  = 0;
static int          g_probe_depth    = 0;
static int          g_probe_failures = 0;

static const char*   g_current_id    = "";
static LARGE_INTEGER g_qpc_freq;
static LARGE_INTEGER g_test_start;

static DWORD  g_last_exception  = 0;
static char*  g_exception_text  = NULL;

/* Windows exception codes worth naming, so a crash is legible in the report. */
static const char* exception_name(DWORD code)
{
    switch (code) {
        case 0xC0000005: return "access violation";
        case 0xC0000006: return "array bounds exceeded";
        case 0xC0000007: return "unhandled floating-point exception";
        case 0xC0000008: return "divide by zero";
        case 0xC0000009: return "integer overflow";
        case 0xC00000FD: return "stack overflow";
        case 0xC0000409: return "stack buffer overrun / guard failure";
        default:         return "unhandled exception";
    }
}

/* The top-level guard in main.c reports codes with the same names. */
const char* test_exception_name(DWORD code) { return exception_name(code); }

/* Runs fn inside a structured-exception guard. Returns 1 if it crashed. */
static int run_guarded(TestFn fn)
{
    g_last_exception = 0;
    __try {
        fn();
        return 0;
    }
    __except (g_last_exception = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
}

const char* test_last_exception_code(void)
{
    if (!g_last_exception) return "";
    free(g_exception_text);
    g_exception_text = heap_format("0x%08lx (%s)",
                                   (unsigned long)g_last_exception,
                                   exception_name(g_last_exception));
    return g_exception_text ? g_exception_text : "unknown exception";
}

static char* g_selftest_dir = NULL;
static char* g_media_dir    = NULL;

static int test_phase_of(const char* id)
{
    /* "T0.3" -> 0 ; "T12.1" -> 12 */
    if (!id || id[0] != 'T') return -1;
    int p = 0;
    int i = 1;
    while (id[i] >= '0' && id[i] <= '9') { p = p * 10 + (id[i] - '0'); ++i; }
    return p;
}

void test_register(const char* id, const char* name, TestFn fn)
{
    if (g_test_count == g_test_cap) {
        int new_cap = g_test_cap ? g_test_cap * 2 : 16;
        Test* grown = (Test*)realloc(g_tests, (size_t)new_cap * sizeof(Test));
        if (!grown) return;
        g_tests = grown;
        g_test_cap = new_cap;
    }
    g_tests[g_test_count].id    = heap_strdup(id);
    g_tests[g_test_count].name  = heap_strdup(name);
    g_tests[g_test_count].fn    = fn;
    g_tests[g_test_count].phase = test_phase_of(id);
    g_test_count++;
}

void test_shutdown(void)
{
    for (int i = 0; i < g_test_count; ++i) {
        free(g_tests[i].id);
        free(g_tests[i].name);
    }
    free(g_tests);
    g_tests      = NULL;
    g_test_count = 0;
    g_test_cap   = 0;

    free(g_exception_text);
    g_exception_text   = NULL;
    free(g_selftest_dir);
    free(g_media_dir);
    g_selftest_dir = NULL;
    g_media_dir    = NULL;
}

static void record_failure(const char* message)
{
    if (g_probe_depth > 0) {
        g_probe_failures++;          /* expected: a probe deliberately fails */
        return;
    }

    g_failure_count++;
    printf("  FAIL  %-8s %s\n", test_current_id(), message);
    fflush(stdout);
}

void expect(int cond, const char* fmt, ...)
{
    if (cond) return;

    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v(fmt, ap);
    va_end(ap);

    record_failure(msg ? msg : "(could not format the failure message)");
    free(msg);
}

static void mark_red(unsigned char* px, int w, int h, int x, int y)
{
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4;
    px[i] = 255; px[i + 1] = 0; px[i + 2] = 0; px[i + 3] = 255;
}

/* Write a PNG of the frame with the offending region outlined in red, so a
   failing assertion is debuggable without eyeballing the GUI. */
static void dump_failure_frame(const Frame* f, int x0, int y0, int x1, int y1)
{
    if (!f) return;

    unsigned char* copy = (unsigned char*)malloc((size_t)f->w * f->h * 4);
    if (!copy) return;
    memcpy(copy, f->rgba, (size_t)f->w * f->h * 4);

    for (int x = x0; x <= x1; ++x) {
        mark_red(copy, f->w, f->h, x, y0);
        mark_red(copy, f->w, f->h, x, y1);
    }
    for (int y = y0; y <= y1; ++y) {
        mark_red(copy, f->w, f->h, x0, y);
        mark_red(copy, f->w, f->h, x1, y);
    }

    char* name = heap_format("fail-%s.png", test_current_id());
    char* path = name ? heap_join_path(selftest_dir(), name) : NULL;
    if (path) write_png_rgba(path, f->w, f->h, copy);
    free(name);
    free(path);
    free(copy);
}

void expect_region_is(const Frame* f, int x0, int y0, int x1, int y1,
                      int r, int g, int b, int a, const char* what)
{
    if (!f) {
        record_failure("no frame to compare against");
        return;
    }

    if (x1 < x0 || y1 < y0 || x0 < 0 || y0 < 0 || x1 >= f->w || y1 >= f->h) {
        char* msg = heap_format("%s: region (%d,%d)-(%d,%d) is outside the "
                                "%dx%d captured frame", what, x0, y0, x1, y1,
                                f->w, f->h);
        record_failure(msg);
        free(msg);
        return;
    }

    int bad_x = -1, bad_y = -1, pr = 0, pg = 0, pb = 0, pa = 0;
    for (int y = y0; y <= y1 && bad_x < 0; ++y) {
        for (int x = x0; x <= x1; ++x) {
            if (!frame_px(f, x, y, &pr, &pg, &pb, &pa) ||
                pr != r || pg != g || pb != b || pa != a) {
                bad_x = x; bad_y = y;
                break;
            }
        }
    }

    if (bad_x < 0) return;

    char* msg = heap_format("%s: region (%d,%d)-(%d,%d) expected %d,%d,%d,%d "
                            "but got %d,%d,%d,%d at (%d,%d)",
                            what, x0, y0, x1, y1, r, g, b, a, pr, pg, pb, pa,
                            bad_x, bad_y);
    record_failure(msg);
    free(msg);

    dump_failure_frame(f, x0, y0, x1, y1);
}

void test_probe_begin(void) { g_probe_depth++; g_probe_failures = 0; }
int  test_probe_end(void)   { if (g_probe_depth > 0) g_probe_depth--; return g_probe_failures; }

const char* test_current_id(void) { return g_current_id; }

static long long live_elapsed_ms(void)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (now.QuadPart - g_test_start.QuadPart) * 1000 / g_qpc_freq.QuadPart;
}

long long test_elapsed_ms(void)     { return live_elapsed_ms(); }
int       test_budget_tripped(void) { return live_elapsed_ms() > TEST_BUDGET_MS; }

/* Pure predicate, so the budget rule itself is verifiable without burning
   wall-clock time. */
int test_budget_would_trip(long long ms) { return ms > TEST_BUDGET_MS; }

int test_failure_count(void) { return g_failure_count; }

static void init_paths(void)
{
    if (g_selftest_dir) return;

    /* Paths are initialised lazily so fixtures can be prepared before the
       first test runs; without this fixture_path() returns a bare relative
       name and the files land in whatever the current directory is. */
    char* module_dir = heap_module_dir();
    char* root       = heap_parent_dir(module_dir);   /* exe lives in <root>\out */
    const char* base = root ? root : module_dir;

    g_selftest_dir = heap_join_path(base, "build\\selftest");
    g_media_dir    = heap_join_path(g_selftest_dir, "media");

    wchar_t* w_dir   = wide_from_utf8(g_selftest_dir);
    wchar_t* w_media = wide_from_utf8(g_media_dir);
    CreateDirectoryW(w_dir, NULL);
    CreateDirectoryW(w_media, NULL);
    free(w_dir);
    free(w_media);

    /* `base` is an alias of root or module_dir: free the owners, not the alias. */
    free(root);
    free(module_dir);
}

const char* selftest_dir(void)       { init_paths(); return g_selftest_dir; }
const char* selftest_media_dir(void) { init_paths(); return g_media_dir; }

/* ---------------------------------------------------------------- scene helpers
   Shared by every UI test so a scene is always set up - and torn down - the
   same way. Both call ui_invalidate(), so the composite is up to date before
   the frame is captured. The zoom is pinned to 100% by test_run_all, so a
   probe can compare a screen pixel with the media pixel under it one for one.
*/
Frame* test_open_scene(int w, int h)
{
    window_set_size(w, h);
    render_set_status_text(NULL);
    ui_invalidate();
    input_pump();
    return frame_capture();
}

void test_close_scene(Frame* f)
{
    frame_free(f);
    config_reset();
    config_set("default-zoom", "100");   /* the harness zoom pin, see doc/harness.md */
    render_set_status_text("no media loaded");
    window_set_size_logical(config()->logical_w, config()->logical_h);
    ui_invalidate();
}

int test_control_shown(HWND h)
{
    if (!h) return 0;
    return (GetWindowLongPtrW(h, GWL_STYLE) & WS_VISIBLE) != 0;
}

int test_ink_extent(const Frame* f, int y0, int y1, int* left, int* right)
{
    if (!f || y0 < 0 || y1 > f->h || y0 >= y1) return -1;
    const Config* c = config();
    int n = 0;
    *left = f->w;
    *right = -1;
    for (int y = y0; y < y1; ++y)
        for (int x = 0; x < f->w; ++x) {
            int r, g, b, a;
            if (!frame_px(f, x, y, &r, &g, &b, &a)) return -1;
            if (r == c->display_bg[0] && g == c->display_bg[1] && b == c->display_bg[2])
                continue;
            ++n;
            if (x < *left) *left = x;
            if (x > *right) *right = x;
        }
    return n;
}

int test_run_all(int phase, const char* only_id)
{
    init_paths();
    QueryPerformanceFrequency(&g_qpc_freq);

    int ran = 0;
    int passed = 0;

    printf("self-test suite: %d registered test(s)\n", g_test_count);
    fflush(stdout);

    for (int i = 0; i < g_test_count; ++i) {
        if (phase >= 0 && g_tests[i].phase != phase) continue;
        if (only_id && strcmp(g_tests[i].id, only_id) != 0) continue;

        /* Every test starts from the documented defaults. The zoom pin keeps
           the composite 1:1, so pixel probes can compare screen pixels with
           media pixels directly; the zoom and pan tests set their own mode. */
        config_reset();
        config_set("default-zoom", "100");

        int failures_before = g_failure_count;
        g_current_id = g_tests[i].id;
        QueryPerformanceCounter(&g_test_start);

        int crashed = run_guarded(g_tests[i].fn);
        long long elapsed = live_elapsed_ms();

        if (crashed) {
            char* why = heap_format("unhandled exception: %s",
                                   test_last_exception_code());
            record_failure(why);
            free(why);
        }

        if (elapsed > TEST_BUDGET_MS) {
            char* why = heap_format("budget exceeded: %lld ms > %d ms",
                                   elapsed, TEST_BUDGET_MS);
            record_failure(why);
            free(why);
        }

        ran++;
        if (g_failure_count == failures_before) {
            printf("PASS %-8s %-42s (%lld ms)\n",
                   g_tests[i].id, g_tests[i].name, elapsed);
            passed++;
        }
    }

    g_current_id = "";

    printf("\n");
    if (ran == 0) {
        printf("no test matched the filter (phase=%d, id=%s)\n",
               phase, only_id ? only_id : "(any)");
        return 2;
    }

    if (g_failure_count == 0) {
        printf("ALL TESTS PASSED (%d)\n", ran);
        return 0;
    }

    printf("%d assertion(s) failed, %d test(s) passed\n", g_failure_count, passed);
    return 1;
}

void test_list(void)
{
    printf("%d test(s) registered:\n", g_test_count);
    for (int i = 0; i < g_test_count; ++i)
        printf("  %-8s  phase %2d  %s\n",
               g_tests[i].id, g_tests[i].phase, g_tests[i].name);
    fflush(stdout);
}
