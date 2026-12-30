#include "definc.h"

#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "test_context.h"
#include "stubs.h"         /* stubs_active() */

/* --------------------------------------------------------------------------
 * test_context.c - the self-test suite's single state object. Everything the
 * stubs record and the harness counts lives here; the suite's lifetime is
 * init -> run -> fini.
 * -------------------------------------------------------------------------- */

#ifndef WITHOUT_TESTS
/* State for how many tests were ran. (all of these are atomic) */
LONG _g_test_ran = 0;
LONG _g_test_re_ran = 0;
LONG _g_test_passed = 0;
LONG _g_test_failures = 0;
LONG _g_test_timefailures = 0;

void test_track_increment_run(void)
{
	(void)InterlockedIncrement(&_g_test_ran);
}

void test_track_increment_rerun(void)
{
	(void)InterlockedIncrement(&_g_test_re_ran);
}

void test_track_increment_pass(void)
{
	(void)InterlockedIncrement(&_g_test_passed);
}

void test_track_increment_failures(int amount)
{
	(void)InterlockedAdd(&_g_test_failures, (LONG)amount);
}

void test_track_increment_timefailures(void)
{
	(void)InterlockedIncrement(&_g_test_timefailures);
}

int test_track_get_run(void)
{
	return (int)InterlockedAdd(&_g_test_ran, 0);
}

int test_track_get_rerun(void)
{
	return (int)InterlockedAdd(&_g_test_re_ran, 0);
}

int test_track_get_pass(void)
{
	return (int)InterlockedAdd(&_g_test_passed, 0);
}

int test_track_get_failures(void)
{
	return (int)InterlockedAdd(&_g_test_failures, 0);
}

int test_track_get_timefailures(void)
{
	return (int)InterlockedAdd(&_g_test_timefailures, 0);
}


bool _g_selftest = false; /* [const] */
bool _g_test_verbose_logging = false; /* [const] */
bool _g_test_fast_fail = false; /* [const] */
static char* g_selftest_dir = NULL; /* [1..1] [owned] build\selftest */
static char* g_media_dir = NULL;    /* [1..1] [owned] build\selftest\media */
static CRITICAL_SECTION g_test_output_lock;

/* Global init/fini functions (called one before tests are started) */
void test_subsystem_init(bool verbose, bool fast_fail)
{
    InitializeCriticalSection(&g_test_output_lock);
    _g_selftest = true;
    _g_test_verbose_logging = verbose;
    _g_test_fast_fail = fast_fail;
    _g_test_ran = 0;
    _g_test_re_ran = 0;
    _g_test_passed = 0;
    _g_test_failures = 0;
    _g_test_timefailures = 0;

    /* Paths are initialised lazily so fixtures can be prepared before the
     * first test runs; without this fixture_path() returns a bare relative
     * name and the files land in whatever the current directory is. */
    char* module_dir = heap_module_dir();
    char* root       = heap_parent_dir(module_dir);   /* exe lives in <root>\out */
    const char* base = root ? root : module_dir;

    g_selftest_dir = heap_join_path(base, "build\\selftest");
    g_media_dir    = heap_join_path(g_selftest_dir, "media");

    wchar_t* w_dir   = wide_from_utf8(g_selftest_dir);
    wchar_t* w_media = wide_from_utf8(g_media_dir);
    (void)CreateDirectoryW(w_dir, NULL); /* Assumed to fail with ERROR_ALREADY_EXISTS */
    (void)CreateDirectoryW(w_media, NULL); /* ditto */
    free(w_dir);
    free(w_media);

    /* `base` is an alias of root or module_dir: free the owners, not the alias. */
    free(root);
    free(module_dir);
}

void test_subsystem_fini(void)
{
    free(g_selftest_dir);
    free(g_media_dir);
    g_selftest_dir = NULL;
    g_media_dir = NULL;
    _g_selftest = false;
    DeleteCriticalSection(&g_test_output_lock);
}

void _test_subsystem_output_lock(void)
{
    EnterCriticalSection(&g_test_output_lock);
}

void _test_subsystem_output_unlock(void)
{
    LeaveCriticalSection(&g_test_output_lock);
}

const char* selftest_dir(void)       { return g_selftest_dir; }
const char* selftest_media_dir(void) { return g_media_dir; }



static __declspec(thread) TestContext g_test_context;

TestContext* test_context_dbg(const char* file, int line, const char* func)
{
    if (g_test_context.current_id == NULL)
        _app_assert("test_context(): no context test active", file, line, func);
    return &g_test_context;
}

/* Like `test_context()`, but returns `NULL` if there is no context */
TestContext* test_try_getcontext(void)
{
    TestContext* ctx = &g_test_context;
    return ctx->current_id ? ctx : NULL;
}

Application* mainthread_try_getapp(void)
{
    /* Outside of test-mode, this will stay 0-initialized, meaning that
     * `fake_windows=false`, which in turn will mean stuff like `app_CreateWindowExW`
     * will dispatch to the real window APIs. */
    app_assert((!stubs_active() || g_test_context.current_id) &&
               "Called from non-main thread in selftest context");
    return &g_test_context._app;
}


TestContext* test_context_init(const char* id)
{
    app_assert(id != NULL);
    TestContext *ctx = &g_test_context;
    memset(ctx, 0, sizeof(TestContext));
    ctx->current_id = id;
    app_init(&ctx->_app);
    gle_warnif(!QueryPerformanceFrequency(&ctx->qpc_freq));
    return ctx;
}

void test_context_reset(TestContext* ctx)
{
    app_fini(&ctx->_app);
    app_init(&ctx->_app);
    ctx->failure_images = 0; /* each attempt writes its own review images */
}

void test_context_fini(TestContext* ctx)
{
    buf_free(&ctx->_out);

    app_fini(&ctx->_app);

    DBG_memset(ctx, sizeof(TestContext));
    ctx->current_id = NULL; /* Needed as indicator that outside of a test */
}



/* Every test_context_printf() lands in `_out`; flush writes it to the process's
 * stdout handle and empties the buffer, so nothing is lost between attempts. */
void test_context_flush(TestContext* ctx)
{
    if (!ctx->_out.len) return;
    _test_subsystem_output_lock();
    /* Intentional: can't gle_warnif() here */
    (void)WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), ctx->_out.data,
                    (DWORD)ctx->_out.len, NULL, NULL);
    _test_subsystem_output_unlock();
    buf_free(&ctx->_out);
}

void test_context_vprintf(const char* format, va_list args)
{
    if (_g_selftest) {
        TestContext* ctx = test_try_getcontext();
        if (ctx != NULL) { /* Inside of test */
            buf_append_vformat(&ctx->_out, format, args);
            return;
        }
    }
    vprintf(format, args);
    fflush(stdout);
}

void test_context_printf(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    test_context_vprintf(format, args);
    va_end(args);
}

#endif // !WITHOUT_TESTS
