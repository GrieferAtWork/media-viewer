#include "test_core.h"
#include "../util.h"
#include "../window.h"
#include "../render.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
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

/* Failure messages, heap allocated, no fixed count. */
static char** g_failures      = NULL;
static int    g_failure_count = 0;
static int    g_failure_cap   = 0;

static int      g_probe_depth    = 0;
static int      g_probe_failures = 0;
static long long g_elapsed_ms    = 0;
static int      g_budget_tripped = 0;
static DWORD    g_last_exception = 0;
static char     g_exception_text[128];

/* Windows exception codes worth naming, so a crash is legible in the report. */
static const char* exception_name(DWORD code)
{
    switch (code) {
        case 0xC0000005: return "access violation";
        case 0xC0000006: return "array bounds exceeded";
        case 0xC0000007: return "unhandled floating-point exception";
        case 0xC0000008: return "divide by zero";
        case 0xC0000009: return "int overflow";
        case 0xC0000011: return "stack overflow";
        case 0xC0000409: return "stack buffer overrun / guard failure";
        case 0xC00000FD: return "stack overflow";
        default:         return "unhandled exception";
    }
}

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
    _snprintf(g_exception_text, sizeof(g_exception_text), "0x%08lx (%s)",
              (unsigned long)g_last_exception, exception_name(g_last_exception));
    return g_exception_text;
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

static void record_failure(const char* test_id, const char* message)
{
    if (g_probe_depth > 0) {
        g_probe_failures++;          /* expected: a probe deliberately fails */
        return;
    }

    if (g_failure_count == g_failure_cap) {
        int new_cap = g_failure_cap ? g_failure_cap * 2 : 16;
        char** grown = (char**)realloc(g_failures, (size_t)new_cap * sizeof(char*));
        if (!grown) return;
        g_failures = grown;
        g_failure_cap = new_cap;
    }
    g_failures[g_failure_count++] = heap_format("%s: %s", test_id, message);
    printf("  FAIL  %-8s %s\n", test_id, message);
    fflush(stdout);
}

void expect(int cond, const char* test_id, const char* fmt, ...)
{
    if (cond) return;

    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    record_failure(test_id, buf);
}

static void mark_red(unsigned char* px, int w, int h, int x, int y)
{
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4;
    px[i] = 255; px[i + 1] = 0; px[i + 2] = 0; px[i + 3] = 255;
}

/* Write a PNG of the captured frame with the offending region outlined in
   red, so a failing assertion is debuggable without eyeballing the GUI. */
static void dump_failure_frame(const Frame* f, int x0, int y0, int x1, int y1,
                               const char* test_id)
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

    char* dir  = heap_strdup(g_selftest_dir);
    char* path = heap_join_path(dir, heap_format("fail-%s.png", test_id));
    if (path) {
        write_png_rgba(path, f->w, f->h, copy);
        free(path);
    }
    free(dir);
    free(copy);
}

void expect_region_is(const Frame* f, int x0, int y0, int x1, int y1,
                      int r, int g, int b, int a,
                      const char* test_id, const char* what)
{
    if (!f) {
        record_failure(test_id, "no frame to compare against");
        return;
    }

    int bad_x = -1, bad_y = -1, pr = 0, pg = 0, pb = 0, pa = 0;
    for (int y = y0; y <= y1 && bad_x < 0; ++y) {
        for (int x = x0; x <= x1; ++x) {
            if (!frame_px(f, x, y, &pr, &pg, &pb, &pa)) continue;
            if (pr != r || pg != g || pb != b || pa != a) {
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
    record_failure(test_id, msg);
    free(msg);

    dump_failure_frame(f, x0, y0, x1, y1, test_id);
}

void test_probe_begin(void) { g_probe_depth++; g_probe_failures = 0; }
int  test_probe_end(void)   { if (g_probe_depth > 0) g_probe_depth--; return g_probe_failures; }

int      test_failure_count(void) { return g_failure_count; }
long long test_elapsed_ms(void)   { return g_elapsed_ms; }
int      test_budget_tripped(void) { return g_budget_tripped; }

/* Pure predicate so the budget rule itself is verifiable without burning
   wall-clock time. */
int test_budget_would_trip(long long ms) { return ms > TEST_BUDGET_MS; }

static void init_paths(void);

/* Paths are initialised lazily so fixtures can be prepared before the first
   test runs; without this fixture_path() returns a bare relative name and the
   files land in whatever the current directory happens to be. */
const char* selftest_dir(void)       { init_paths(); return g_selftest_dir; }
const char* selftest_media_dir(void) { init_paths(); return g_media_dir; }

static void init_paths(void)
{
    if (g_selftest_dir) return;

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

    /* `base` aliases either root or module_dir: never free it separately. */
    free(module_dir);
    free(root);
}

int test_run_all(int phase, const char* only_id)
{
    init_paths();

    LARGE_INTEGER qpc_freq, start, now;
    QueryPerformanceFrequency(&qpc_freq);

    int ran = 0;
    int passed = 0;

    printf("self-test suite: %d registered test(s)\n", g_test_count);
    fflush(stdout);

    for (int i = 0; i < g_test_count; ++i) {
        if (phase >= 0 && g_tests[i].phase != phase) continue;
        if (only_id && strcmp(g_tests[i].id, only_id) != 0) continue;

        int failures_before = g_failure_count;
        g_budget_tripped = 0;

        QueryPerformanceCounter(&start);
        int crashed = run_guarded(g_tests[i].fn);
        QueryPerformanceCounter(&now);

        g_elapsed_ms = (now.QuadPart - start.QuadPart) * 1000 / qpc_freq.QuadPart;

        if (crashed) {
            char* why = heap_format("unhandled exception: %s",
                                    test_last_exception_code());
            record_failure(g_tests[i].id, why);
            free(why);
        }

        if (g_elapsed_ms > TEST_BUDGET_MS) {
            g_budget_tripped = 1;
            char budget_msg[128];
            _snprintf(budget_msg, sizeof(budget_msg),
                      "budget exceeded: %lld ms > %d ms", g_elapsed_ms, TEST_BUDGET_MS);
            record_failure(g_tests[i].id, budget_msg);
        }

        ran++;
        if (g_failure_count == failures_before) {
            printf("PASS %-8s %-42s (%lld ms)\n",
                   g_tests[i].id, g_tests[i].name, g_elapsed_ms);
            passed++;
        }
    }

    printf("\n");
    if (g_failure_count == 0) {
        printf("ALL TESTS PASSED (%d)\n", ran);
        return 0;
    }

    printf("%d TEST(S) FAILED, %d PASSED\n", g_failure_count, passed);
    for (int i = 0; i < g_failure_count; ++i) {
        printf("  - %s\n", g_failures[i]);
        free(g_failures[i]);
        g_failures[i] = NULL;
    }
    g_failure_count = 0;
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
