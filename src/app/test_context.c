#include "definc.h"

#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "test_context.h"

/* --------------------------------------------------------------------------
   test_context.c - the self-test suite's single state object. Everything the
   stubs record and the harness counts lives here; the suite's lifetime is
   init -> run -> fini.
   -------------------------------------------------------------------------- */

#ifndef WITHOUT_TESTS
bool _g_selftest = false;

static TestContext g_test_context;

TestContext* test_context(void) { return &g_test_context; }

void test_context_init(bool verbose)
{
    _g_selftest = true;
    memset(&g_test_context, 0, sizeof(g_test_context));
    g_test_context.current_id = "";
    app_init(&g_test_context._app);
    gle_warnif(!QueryPerformanceFrequency(&g_test_context.qpc_freq));

    /* Paths are initialised lazily so fixtures can be prepared before the
       first test runs; without this fixture_path() returns a bare relative
       name and the files land in whatever the current directory is. */
    char* module_dir = heap_module_dir();
    char* root       = heap_parent_dir(module_dir);   /* exe lives in <root>\out */
    const char* base = root ? root : module_dir;

    g_test_context.selftest_dir = heap_join_path(base, "build\\selftest");
    g_test_context.media_dir    = heap_join_path(g_test_context.selftest_dir, "media");

    wchar_t* w_dir   = wide_from_utf8(g_test_context.selftest_dir);
    wchar_t* w_media = wide_from_utf8(g_test_context.media_dir);
    (void)CreateDirectoryW(w_dir, NULL); /* Assumed to fail with ERROR_ALREADY_EXISTS */
    (void)CreateDirectoryW(w_media, NULL); /* ditto */
    free(w_dir);
    free(w_media);

    /* `base` is an alias of root or module_dir: free the owners, not the alias. */
    free(root);
    free(module_dir);

    g_test_context.ran = 0;
    g_test_context.passed = 0;
    g_test_context.re_ran = 0;
    g_test_context.verbose = verbose;
}

void test_context_reset(TestContext* ctx)
{
    app_fini(&ctx->_app);
    app_init(&ctx->_app);
    ctx->decode_hold = false;
}

void test_context_fini(void)
{
    free(g_test_context.last_open);
    free(g_test_context.last_explorer);
    free(g_test_context.last_clipboard);
    free(g_test_context.last_restart);
    for (size_t i = 0; i < g_test_context.trash_count; ++i)
        free(g_test_context.trash_paths[i]);
    free(g_test_context.trash_paths);
    free(g_test_context.last_confirm);
    free(g_test_context.selftest_dir);
    free(g_test_context.media_dir);
    buf_free(&g_test_context.audio_pcm);

    app_fini(&g_test_context._app);

    DBG_memset(&g_test_context, sizeof(TestContext));
    _g_selftest = false;
}


void test_context_vprintf(const char* format, va_list args)
{
    vprintf(format, args); /* For now, just this... */
}
void test_context_printf(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    test_context_vprintf(format, args);
    va_end(args);
}

#endif // !WITHOUT_TESTS
