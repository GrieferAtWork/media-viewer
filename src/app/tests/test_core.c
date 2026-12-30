#include "../definc.h"
#include "../application_windows.h"
//

#include "test_core.h"
#include "test_debug.h"
#include "../test_context.h"
#include "../util.h"
#include "../window.h"
#include "../config.h"
#include "../media.h"
#include "../posstore.h"
#include "../stubs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <ole2.h>

#include "test_phase0_harness.h"
#include "test_phase1_config.h"
#include "test_phase2_shell.h"
#include "test_phase3_formats.h"
#include "test_phase4_decoders.h"
#include "test_phase5_asyncload.h"
#include "test_phase6_zoompan.h"
#include "test_phase7_controls.h"
#include "test_phase8_anim.h"
#include "test_phase9_svg.h"
#include "test_phase10_vieworder.h"
#include "test_phase11_split.h"
#include "test_phase12_watchreload.h"
#include "test_phase13_video.h"
#include "test_phase14_rename.h"
#include "test_phase15_settings.h"
#include "test_phase40_session.h"
#include "test_phase41_psd.h"
#include "test_phase42_gpu.h"
#include "test_phase42_pan.h"
#include "test_phase42_input.h"
#include "test_phase42_video.h"
#include "test_phase43_touch.h"
#include "test_phase44_pannav.h"
#include "test_phase45_gpu_preview.h"
#include "test_phase16_preload.h"
#include "test_phase17_cursors.h"
#include "test_phase18_fallback.h"
#include "test_phase19_webp.h"
#include "test_phase20_raw.h"
#include "test_phase21_pcx.h"
#include "test_phase22_tiff.h"
#include "test_phase23_jbig.h"
#include "test_phase24_lerc.h"
#include "test_phase25_j2k.h"
#include "test_phase26_jxl.h"
#include "test_phase27_ff.h"
#include "test_phase28_jxr.h"
#include "test_phase29_avif.h"
#include "test_phase30_wbmp.h"
#include "test_phase31_rast.h"
#include "test_phase32_sgi.h"
#include "test_phase33_dds.h"
#include "test_phase34_pdn.h"
#include "test_phase35_layers.h"
#include "test_phase36_layer_list.h"
#include "test_phase37_jxl_layers.h"
#include "test_phase38_psd.h"
#include "test_phase39_layer_memory.h"

/* --------------------------------------------------------------------------
 * Fake windows. Every attempt runs with the app's mock window table; a test
 * registered with a *_REAL_* macro runs against system windows instead.
 * doc/win-wrappers.md.
 * -------------------------------------------------------------------------- */


/* --------------------------------------------------------------------------
 * The suite is fixed at build time: every phase file exports its own table of
 * tests, terminated by a NULL entry. This lists them in run order.
 * -------------------------------------------------------------------------- */

static const TestTable g_tables[] = {
    { 0, phase0_tests },
    { 0, phase0_util_tests },
    { 0, phase0_pixel_tests },
    { 1, phase1_tests },
    { 1, phase1_window_tests },
    { 2, phase2_tests },
    { 2, phase2_bar_tests },
    { 2, phase2_bar_position_tests },
    { 2, phase2_drop_tests },
    { 3, phase3_tests },
    { 4, phase4_tests },
    { 4, phase4_5_tests },
    { 5, phase5_tests },
    { 5, phase5_overlay_tests },
    { 6, phase6_tests },
    { 6, phase6_render_tests },
    { 6, phase6_refine_tests },
    { 7, phase7_tests },
    { 7, phase7_input_tests },
    { 7, phase7_touchpad_tests },
    { 7, phase7_menu_tests },
    { 7, phase7_icon_tests },
    { 7, phase7_binding_tests },
    { 7, phase7_about_tests },
    { 7, phase7_zoom_tests },
    { 8, phase8_play_tests },
    { 8, phase8_gif_tests },
    { 8, phase8_apng_tests },
    { 8, phase8_ico_tests },
    { 9, phase9_svg_tests },
    { 10, phase10_tests },
    { 11, phase11_tests },
    { 11, phase11_split_tests },
    { 11, phase11_backdrop_tests },
    { 12, phase12_watch_tests },
    { 12, phase12_reference_tests },
    { 12, phase12_trash_tests },
    { 12, phase12_reload_tests },
    { 13, phase13_video_tests },
    { 13, phase13_controls_tests },
    { 13, phase13_position_tests },
    { 14, phase14_dialog_tests },
    { 14, phase14_pair_tests },
    { 15, phase15_settings_tests },
    { 15, phase15_input_tests },
    { 15, phase15_scroll_tests },
    { 15, phase15_layout_tests },
    { 15, phase15_edit_tests },
    { 16, phase16_preload_tests },
    { 16, phase16_cache_tests },
    { 17, phase17_cursor_tests },
    { 18, phase18_fallback_tests },
    { 19, phase19_webp_tests },
    { 20, phase20_raw_tests },
    { 21, phase21_pcx_tests },
    { 22, phase22_tiff_tests },
    { 23, phase23_jbig_tests },
    { 24, phase24_lerc_tests },
    { 25, phase25_j2k_tests },
    { 26, phase26_jxl_tests },
    { 27, phase27_ff_tests },
    { 28, phase28_jxr_tests },
    { 29, phase29_avif_tests },
    { 30, phase30_wbmp_tests },
    { 31, phase31_rast_tests },
    { 32, phase32_sgi_tests },
    { 33, phase33_dds_tests },
    { 34, phase34_pdn_tests },
    { 35, phase35_layer_tests },
    { 36, phase36_layer_list_tests },
    { 37, phase37_jxl_layer_tests },
    { 38, phase38_psd_tests },
    { 39, phase39_layer_memory_tests },
    { 40, phase40_session_tests },
    { 41, phase41_psd_tests },
    { 42, phase42_gpu_tests },
    { 42, phase42_pan_tests },
    { 42, phase42_input_tests },
    { 42, phase42_video_tests },
    { 43, phase43_touch_tests },
    { 44, phase44_pannav_tests },
    { 45, phase45_gpu_preview_tests },
};


const TestTable* test_registry_tables(int* count)
{
    app_assert(count != NULL);
    *count = (int)countof(g_tables);
    return g_tables;
}

static int test_total(void)
{
    int n = 0;
    for (int t = 0; t < (int)countof(g_tables); ++t)
        for (const Test* test = g_tables[t].tests; test->id; ++test) ++n;
    return n;
}

static void test_posstore_pin(Window* win)
{
    app_assert(win != NULL);

    PosStore* store = window_posstore(win);
    if (!store) return;

    char* path = test_posstore_path();
    if (!path || !test_posstore_set_path(store, path))
        expect(false, "the position store could not be moved to its own file");
    free(path);
}

static void run_test(TestContext* ctx, const Test *test)
{
    switch (test->kind) {
        case TEST_KIND_UNIT:
            test->fn();
            break;

        case TEST_KIND_INTEGRATION: {
            Window* win = window_create(test_context_app(ctx), NULL);
            if (!win) {
                expect(false, "the test window could not be created");
                return;
            }
            test_posstore_pin(win);
            ((void(*)(Window*))test->fn)(win);
            window_destroy(win);
            break;
        }

        default:
            expect(false, "Unknown test kind %d", (int)test->kind);
            break;
    }
}


/* One attempt at a test: reset the shared state, run it, measure it. An attempt
 * that runs past the budget is discarded - its assertions are rolled back, so
 * the next attempt decides on its own. Returns false when it was too slow. */
static bool test_attempt(const Test *test, long long *elapsed_out, bool force_real_windows)
{
    TestContext* ctx = test_context();
    test_context_reset(ctx); /* Also resets config to defaults */
    /* Windows are stand-ins from the app's mock table, unless `--real-windows` was
     * given or the test is registered with a *_REAL_* macro. doc/win-wrappers.md. */
    test_context_app(ctx)->fake_windows = !(force_real_windows || test->real_windows);
    Config* cfg = app_config(test_context_app(ctx));
    config_set(cfg, "default-zoom-image",     "100");
    config_set(cfg, "default-zoom-animation", "100");
    config_set(cfg, "default-zoom-video",     "100");
    config_set(cfg, "video-hardware-decode",  "none");
    /* Panning is unclamped in every test but the ones that name a mode. */
    config_set(cfg, "pan-beyond-edges",       "always");
    /* The media pane is composed by the CPU in every test but the ones that turn
     * the GPU path on themselves. */
    config_set(cfg, "video-gpu-rendering",    "none");
    /* The bar takes client area from the media: tests that measure the display area
     * from the client size set the visibility themselves. */
    config_set(cfg, "control-bar-visibility", "never");
    test_config_set_int(cfg, "preload-prev-count", 0);
    test_config_set_int(cfg, "preload-next-count", 0);
    test_config_set_int(cfg, "preload-threads", 0);
    /* No test touches the position database unless it asks for it. */
    config_set(cfg, "remember-video-position", "false");
    config_set(cfg, "remember-text-position",  "false");
    config_set(cfg, "remember-layer-visibility", "false");
    config_set(cfg, "preserve-access-time", "false");
    /* Every test starts from a lone file: the ones that walk a folder set their
     * own fallback order. */
    config_set(cfg, "view-order-fallback", "none");

    int failures_before = ctx->failure_count;
    gle_warnif(!QueryPerformanceCounter(&ctx->test_start));

    run_test(ctx, test);

    long long elapsed = test_elapsed_ms();
    *elapsed_out = elapsed;

    if (elapsed > TEST_BUDGET_MS) {
        ctx->failure_count = failures_before;
        return false;
    }
    return true;
}

/* Filter helpers: an empty list matches everything. */
static bool int_in_list(const int* list, int count, int value)
{
    for (int i = 0; i < count; ++i) if (list[i] == value) return true;
    return false;
}

/* Each entry is a wildcard pattern ('*' any run of characters, '?' exactly one),
 * case-insensitive: `T1.*` matches every id of phase 1. */
static bool string_in_list(const char** list, int count, const char* value)
{
    for (int i = 0; i < count; ++i) if (name_matches_patterns(list[i], value)) return true;
    return false;
}

void test_run_one(const Test* test, bool force_real_windows)
{
    TestContext* ctx = test_context_init(test->id);
    long long ms[TEST_BUDGET_ATTEMPTS] = {0};
    int attempts = 0;
    bool inside_budget = false;

    /* A test that runs past its budget is re-run (up to
     * TEST_BUDGET_ATTEMPTS times in total) and only failed if every
     * attempt is slow. */
    for (int attempt = 1; attempt <= TEST_BUDGET_ATTEMPTS; ++attempt) {
        /* A clean slate: every system's state, then the documented defaults.
         * The zoom pin keeps the composite 1:1, so pixel probes can compare a
         * screen pixel with a media pixel directly; the zoom and pan tests set
         * their own mode. */
        if (!test_attempt(test, &ms[attempts], force_real_windows)) {
            if (!test_budget_is_last_attempt(attempt)) {
                test_context_printf("WARN  %-8s %-42s attempt %d/%d ran past the budget "
                                    "(%lld ms > %d ms): re-running\n",
                                    test->id, test->name, attempt, TEST_BUDGET_ATTEMPTS,
                                    ms[attempts], TEST_BUDGET_MS);
                fflush(stdout);
            }
        } else {
            inside_budget = true;
        }
        attempts++;
        if (inside_budget) break;
    }

    if (!inside_budget) {
        char* why = heap_format("budget exceeded on all %d attempts: "
                                "%lld ms, %lld ms, %lld ms (limit %d ms)",
                                attempts, ms[0], ms[1], ms[2], TEST_BUDGET_MS);
        test_context_printf("  TIME  %-8s %s\n", test->id, why);
        free(why);
        fflush(stdout);
        test_track_increment_timefailures();
    }

    test_track_increment_run();
    if (inside_budget && ctx->failure_count == 0) {
        if (attempts > 1) {
            test_track_increment_rerun();
            long long slowest = 0;
            for (int i = 0; i < attempts - 1; ++i)
                if (ms[i] > slowest) slowest = ms[i];

            test_context_printf("WARN  %-8s %-42s passed on attempt %d/%d: %d earlier "
                                "attempt(s) ran past the budget (slowest %lld ms > %d ms)\n",
                                test->id, test->name, attempts, TEST_BUDGET_ATTEMPTS,
                                attempts - 1, slowest, TEST_BUDGET_MS);
            test_context_printf("      Re-running a slow test is allowed and does not "
                                "count as a failure, but it should be avoided: fix the "
                                "test so it fits the budget.\n");
            fflush(stdout);
        }
        if (test_verbose_logging())
            test_context_printf("PASS %-8s %-42s (%lld ms)\n",
                                test->id, test->name, ms[attempts - 1]);
        test_track_increment_pass();
    } else if (ctx->failure_count > 0) {
        test_track_increment_failures(ctx->failure_count);
    }
    test_context_flush(ctx);
    test_context_fini(ctx);
}

/* ---------------------------------------------------------------- the test pool
 * The filtered tests sit in one list; every worker takes the next pending test,
 * runs it, then takes the next one. `last_take` is the stall anchor: the hand-out
 * happens right after a test finished, so the join gives up 20 s after the last
 * test finished, not 20 s after the list ran out.
 * ---------------------------------------------------------------- */

#define TEST_JOIN_TIMEOUT_MS  15000  /* no test handed out for this long: stalled */
#define TEST_STALL_EXIT_CODE  7
#define TEST_BUDGET_EXIT_CODE 8      /* every test passed, but some ran past the budget on every attempt */

typedef struct TestPool {
    const Test** tests;          /* [owned] [1..1] [0..count] the filtered tests */
    int count;                   /* tests in `tests` */
    int next;                    /* index of the next test to hand out */
    char* running;               /* [owned] [1..1] [0..count] non-zero while it runs */
    int running_count;           /* tests in progress right now */
    int solo_running;            /* > 0 while a solo test is in progress */
    int worker_count;            /* threads feeding the pool */
    bool force_real_windows;     /* every test of this run uses system windows */
    CRITICAL_SECTION lock;       /* [lock] next, running, running_count, last_take */
    LARGE_INTEGER last_take;     /* QPC reading of the most recent hand-out */
    HANDLE drain;                /* [owned] [1..1] set while no test is running */
    char** old_fail_files;       /* [owned] [1..1] [0..old_fail_count] fail-* names in selftest_dir() */
    int old_fail_count;          /* tests in `old_fail_files` */
} TestPool;

/* `fail-<id>.png`, `fail-<id>-<thread id>.png` and `fail-<id>-<thread id>-<n>.png`
 * belong to the test with that id; `fail-<id>...` of a longer id does not. */
static bool old_fail_names_test(const char* name, const char* id)
{
    static const char prefix[] = "fail-";
    if (strncmp(name, prefix, sizeof(prefix) - 1) != 0) return false;

    const char* rest = name + (sizeof(prefix) - 1);
    size_t id_len = strlen(id);
    if (strncmp(rest, id, id_len) != 0) return false;
    rest += id_len;

    if (*rest == '.') return true;         /* fail-<id>.<ext> */
    if (*rest != '-') return false;
    ++rest;
    int digits = 0;
    for (;;) {
        while (*rest >= '0' && *rest <= '9') { ++rest; ++digits; }
        if (*rest != '-') break;
        ++rest;
    }
    return digits > 0 && *rest == '.';     /* fail-<id>-<thread id>[-<n>].<ext> */
}

/* Every `fail-*` review image still lying in build\selftest, read once before the
 * first test of the run starts. */
static void test_pool_scan_failures(TestPool* pool)
{
    char* pattern_utf8 = heap_join_path(selftest_dir(), "fail-*");
    if (!pattern_utf8) return;
    wchar_t* pattern = wide_from_utf8(pattern_utf8);
    free(pattern_utf8);
    if (!pattern) return;

    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW(pattern, &data);
    free(pattern);
    if (find == INVALID_HANDLE_VALUE) return;   /* none: ERROR_FILE_NOT_FOUND */

    int capacity = 8;
    pool->old_fail_files = malloc((size_t)capacity * sizeof(char*));
    while (pool->old_fail_files) {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            char* name = heap_dup_w(data.cFileName);
            if (name) {
                if (pool->old_fail_count == capacity) {
                    capacity *= 2;
                    char** grown = realloc(pool->old_fail_files, (size_t)capacity * sizeof(char*));
                    if (!grown) { pool->old_fail_files = NULL; break; }
                    pool->old_fail_files = grown;
                }
                pool->old_fail_files[pool->old_fail_count++] = name;
            }
        }
        if (!FindNextFileW(find, &data)) break;
    }
    FindClose(find);
}

/* Remove the review images this test wrote in an earlier run before it runs again. */
static void test_pool_clear_failures(const TestPool* pool, const char* id)
{
    for (int i = 0; i < pool->old_fail_count; ++i) {
        if (!old_fail_names_test(pool->old_fail_files[i], id)) continue;
        char* path = heap_join_path(selftest_dir(), pool->old_fail_files[i]);
        if (!path) continue;
        if (!file_delete(path)) gle_warnif(GetLastError() != ERROR_FILE_NOT_FOUND);
        free(path);
    }
}

static void test_pool_init(TestPool* pool, const Test** tests, int count, int workers,
                           bool force_real_windows)
{
    app_assert(pool != NULL);
    memset(pool, 0, sizeof(*pool));
    pool->tests        = tests;
    pool->count        = count;
    pool->worker_count = workers;
    pool->force_real_windows = force_real_windows;
    pool->running      = calloc((size_t)count, sizeof(char));
    pool->drain        = CreateEvent(NULL, TRUE, TRUE, NULL);
    app_assert(pool->drain != NULL);
    InitializeCriticalSection(&pool->lock);
    gle_warnif(!QueryPerformanceCounter(&pool->last_take));
    test_pool_scan_failures(pool);
}

static void test_pool_fini(TestPool* pool)
{
    DeleteCriticalSection(&pool->lock);
    if (pool->drain) CloseHandle(pool->drain);
    for (int i = 0; i < pool->old_fail_count; ++i) free(pool->old_fail_files[i]);
    free(pool->old_fail_files);
    free(pool->running);
    free(pool->tests);
}

/* The next pending test, or -1 when the list is exhausted. Handing one out is
 * what resets the stall timer. A solo test - one that counts a process-wide
 * resource - is handed out only when the pool is empty, and nothing is handed
 * out while it runs, so the workers waiting for it are blocked on `drain`. */
static int test_pool_take(TestPool* pool)
{
    for (;;) {
        EnterCriticalSection(&pool->lock);
        if (pool->next >= pool->count) {
            LeaveCriticalSection(&pool->lock);
            return -1;
        }
        bool solo_next = pool->tests[pool->next]->solo;
        if (pool->solo_running || (solo_next && pool->running_count > 0)) {
            LeaveCriticalSection(&pool->lock);
            WaitForSingleObject(pool->drain, INFINITE);
            continue;
        }
        int idx = pool->next++;
        pool->running[idx]    = 1;
        pool->running_count++;
        if (pool->tests[idx]->solo) pool->solo_running = 1;
        ResetEvent(pool->drain);
        gle_warnif(!QueryPerformanceCounter(&pool->last_take));
        LeaveCriticalSection(&pool->lock);
        return idx;
    }
}

static void test_pool_finish(TestPool* pool, int idx)
{
    EnterCriticalSection(&pool->lock);
    pool->running[idx]    = 0;
    pool->running_count--;
    if (pool->tests[idx]->solo) pool->solo_running = 0;
    if (pool->running_count == 0) SetEvent(pool->drain);
    LeaveCriticalSection(&pool->lock);
}

static DWORD WINAPI test_pool_worker(void* arg)
{
    TestPool* pool = (TestPool*)arg;

    /* OLE is per thread: a worker that registers a drop target needs its own
     * OleInitialize, the main thread's does not cover it. */
    bool ole = SUCCEEDED(OleInitialize(NULL));
    TRACE_THREAD_CRASHES_BEGIN();
    for (;;) {
        int idx = test_pool_take(pool);
        if (idx < 0) break;
        test_pool_clear_failures(pool, pool->tests[idx]->id);
        test_run_one(pool->tests[idx], pool->force_real_windows);
        test_pool_finish(pool, idx);
    }
    TRACE_THREAD_CRASHES_END("test worker thread");
    if (ole) OleUninitialize();
    util_thread_shutdown();   /* this thread's last-error slot */
    return 0;
}

/* Joins the workers one exit at a time: the wait ends as soon as any worker is
 * done, and lasts at most as long as the stall deadline leaves. A hand-out moves
 * that deadline, so a run is declared stalled only when no test was handed out for
 * TEST_JOIN_TIMEOUT_MS while a worker is still inside one. The stuck tests are
 * listed and the run ends with TEST_STALL_EXIT_CODE; tests that were never handed
 * out are not part of that list. */
static void test_pool_join(TestPool* pool, HANDLE* workers)
{
    LARGE_INTEGER freq;
    gle_warnif(!QueryPerformanceFrequency(&freq));
    if (freq.QuadPart <= 0) freq.QuadPart = 1;

    int live = pool->worker_count;
    while (live > 0) {
        EnterCriticalSection(&pool->lock);
        LARGE_INTEGER now;
        gle_warnif(!QueryPerformanceCounter(&now));
        long long left_ms = TEST_JOIN_TIMEOUT_MS
                          - (now.QuadPart - pool->last_take.QuadPart) * 1000 / freq.QuadPart;
        if (left_ms <= 0) {
            printf("\ntest workers stalled: no test handed out for %d s, %d test(s) still running\n",
                   TEST_JOIN_TIMEOUT_MS / 1000, pool->running_count);
            for (int i = 0; i < live; ++i)
                SuspendThread(workers[i]);
            for (int i = 0; i < pool->count; ++i)
                if (pool->running[i])
                    printf("  still running: %-8s %-42s\n",
                           pool->tests[i]->id, pool->tests[i]->name);
            _test_subsystem_output_lock();
#ifdef _DEBUG
            printf("Thread dump:\n");
            fflush(stdout);
            test_dump_thread_stacks();
#endif /* _DEBUG */
            ExitProcess(TEST_STALL_EXIT_CODE);
        }
        LeaveCriticalSection(&pool->lock);

        if (IsDebuggerPresent()) left_ms = INFINITE; /* For when a human is debugging */
        DWORD done = WaitForMultipleObjects(live, workers, FALSE, (DWORD)left_ms);
        gle_warnif(done == WAIT_FAILED);
        if (done >= WAIT_OBJECT_0 && done < WAIT_OBJECT_0 + (DWORD)live) {
            int idx = (int)(done - WAIT_OBJECT_0);   /* the worker that just exited */
            gle_warnif(!CloseHandle(workers[idx]));
            memmove(&workers[idx], &workers[idx + 1],
                    (size_t)(live - idx - 1) * sizeof(HANDLE));   /* keep the live handles contiguous */
            --live;
        }
        /* WAIT_TIMEOUT: the deadline passed; the next pass re-reads it, which a
         * late hand-out may have moved. */
    }
}

void test_run_all_impl(const int* phases, int phase_count,
                       const char** only_ids, int only_count, int times, int threads,
                       bool real_windows)
{
    app_assert(times >= 1);
    app_assert(threads >= 1);

    /* Collect everything the filter matched: the pool is what the workers pull from.
     * Each matched test is listed `times` times, so every copy is handed out like
     * any other entry of the pool. */
    int matched = 0;
    for (int t = 0; t < (int)countof(g_tables); ++t)
        for (const Test* test = g_tables[t].tests; test->id; ++test)
            if ((phase_count == 0 || int_in_list(phases, phase_count, g_tables[t].phase)) &&
                (only_count == 0 || string_in_list(only_ids, only_count, test->id)))
                ++matched;

    printf("self-test suite: %d/%d test(s). Running %d time(s) on %d thread(s)\n",
           matched, test_total(), times, threads);
    fflush(stdout);

    int total = matched * times;
    const Test** list = malloc((size_t)total * sizeof(const Test*));
    int n = 0;
    for (int rep = 0; rep < times; ++rep) {
        for (int t = 0; t < (int)countof(g_tables); ++t) {
            if (phase_count > 0 && !int_in_list(phases, phase_count, g_tables[t].phase)) continue;
            for (const Test* test = g_tables[t].tests; test->id; ++test) {
                if (only_count > 0 && !string_in_list(only_ids, only_count, test->id)) continue;
                list[n++] = test;
            }
        }
    }
    app_assert(n == total);
    if (n) test_private_clean();

    /* A worker with no test left to take would only sit idle. */
    int workers = threads < n ? threads : n;
    if (workers < 1) workers = 1;

    TestPool pool;
    test_pool_init(&pool, list, n, workers, real_windows);

    HANDLE* handles = malloc((size_t)workers * sizeof(HANDLE));
    for (int i = 0; i < workers; ++i) {
        HANDLE h = CreateThread(NULL, 0, test_pool_worker, &pool, 0, NULL);
        if (!h) {
            char* why = win_error_text(GetLastError());
            _test_subsystem_output_lock();
            printf("test worker %d could not be started (error %s): it runs on the main thread\n",
                   i + 1, why);
            fflush(stdout);
            _test_subsystem_output_unlock();
            free(why);
            test_pool_worker(&pool);   /* the remaining tests still get run */
        }
        handles[i] = h;
    }

    test_pool_join(&pool, handles);
    free(handles);
    test_pool_fini(&pool);
}

/* The report: the header line and the closing summary are always printed, a
 * `FAIL` line always accompanies an assertion failure, a `TIME` line marks a test
 * whose every attempt ran past the budget, a `WARN` line marks a test that needed a
 * re-run, and a `PASS` line per test only when `verbose` is set. */
int test_run_all(const int* phases, int phase_count,
                 const char** only_ids, int only_count, int times, int threads,
                 bool real_windows)
{
    app_assert(times >= 1);
    app_assert(threads >= 1);

    unsigned long long start = GetTickCount64();
    test_run_all_impl(phases, phase_count, only_ids, only_count, times, threads, real_windows);

    printf("\n");
    if (test_track_get_run() == 0) {
        printf("no test matched the filter (phase=");
        for (int i = 0; i < phase_count; ++i) printf(i ? ",%d" : "%d", phases[i]);
        if (phase_count == 0) printf("any");
        printf(", id=");
        for (int i = 0; i < only_count; ++i) printf(i ? ",%s" : "%s", only_ids[i]);
        if (only_count == 0) printf("any");
        printf(")\n");
        return 2;
    }
    if (test_verbose_logging()) {
        unsigned long long took = GetTickCount64() - start;
        unsigned long long took_m = took / (60 * 1000);
        unsigned int took_s = (took / 1000) % 60;
        unsigned int took_ms = took % 1000;
        printf("Test suite finished after ");
        if (took_m) printf("%llum ", took_m);
        printf("%u.%04us\n", took_s, took_ms);
    }

    if (test_track_get_rerun())
        printf("%d test(s) needed a re-run to stay inside the budget\n", test_track_get_rerun());

    int timefailures = test_track_get_timefailures();
    if (timefailures)
        printf("%d test(s) failed to stay inside the budget on all %d attempts\n",
               timefailures, TEST_BUDGET_ATTEMPTS);

    int failures = test_track_get_failures();
    if (failures == 0) {
        if (timefailures == 0) {
            printf("ALL TESTS PASSED (%d)\n", test_track_get_run());
            return 0;
        }
        printf("All tests passed (%d), but THERE ARE BUDGET ISSUES (%d)\n",
               test_track_get_run(), timefailures);
        return TEST_BUDGET_EXIT_CODE;
    }

    printf("%d assertion(s) failed, %d test(s) passed\n", failures, test_track_get_pass());
    return 1;
}

void test_list(void)
{
    printf("%d test(s):\n", test_total());
    for (int t = 0; t < (int)countof(g_tables); ++t)
        for (const Test* test = g_tables[t].tests; test->id; ++test)
            printf("  %-8s  phase %2d  %s\n", test->id, g_tables[t].phase, test->name);
    fflush(stdout);
}
