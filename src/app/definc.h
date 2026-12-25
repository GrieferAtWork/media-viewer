#ifndef APP_DEFINC_H
#define APP_DEFINC_H

/* Must be included by every other file -- configures CRT for debug */

#ifdef _DEBUG
#define _CRTDBG_MAP_ALLOC 1
#define LEAK_DBG_PARAMS               const char* leak_file, int leak_line
#define LEAK_DBG__PARAMS              , const char* leak_file, int leak_line
#define LEAK_DBG_PARAMS_              const char* leak_file, int leak_line,
#define LEAK_DBG_ARGS                 leak_file, leak_line
#define LEAK_DBG__ARGS                , leak_file, leak_line
#define LEAK_DBG_ARGS_                leak_file, leak_line,
#define LEAK_DBG_HERE                 __FILE__, __LINE__
#define LEAK_DBG__HERE                , __FILE__, __LINE__
#define LEAK_DBG_HERE_                __FILE__, __LINE__,
#define LEAK_DBG_GETFILE()            leak_file
#define LEAK_DBG_GETLINE()            leak_line
#define dbg_malloc(n, file, line)     _malloc_dbg(n, _NORMAL_BLOCK, file, line)
#define dbg_calloc(n, s, file, line)  _calloc_dbg(n, s, _NORMAL_BLOCK, file, line)
#define dbg_realloc(p, s, file, line) _realloc_dbg(p, s, _NORMAL_BLOCK, file, line)
#else // _DEBUG
#undef _CRTDBG_MAP_ALLOC
#define LEAK_DBG_PARAMS               void
#define LEAK_DBG__PARAMS              // nothing
#define LEAK_DBG_PARAMS_              // nothing
#define LEAK_DBG_ARGS                 // nothing
#define LEAK_DBG__ARGS                // nothing
#define LEAK_DBG_ARGS_                // nothing
#define LEAK_DBG_HERE                 // nothing
#define LEAK_DBG__HERE                // nothing
#define LEAK_DBG_HERE_                // nothing
#define LEAK_DBG_GETFILE()            __FILE__
#define LEAK_DBG_GETLINE()            __LINE__
#define dbg_malloc(n, file, line)     malloc(n)
#define dbg_calloc(n, s, file, line)  calloc(n, s)
#define dbg_realloc(p, s, file, line) realloc(p, s)
#endif // !_DEBUG

#include <crtdbg.h>
#include <stdbool.h>


/* Programming aids */
#define countof(A) (sizeof(A) / sizeof(*(A)))



/* ====================================================================================
      Test/debug runtime helpers (written by a human -- NO UNSOLICITED EDITS)
   ==================================================================================== */

#include <stdio.h>
#define DBG_HERE() printf("DBG_HERE:%s:%d:%s\n", __FILE__, __LINE__, __func__)

#ifdef WITHOUT_TESTS
#define app_assert(expr) (void)0
#define DBG_memset(p, s) (void)0
#define TRACE_THREAD_CRASHES_BEGIN() {
#define TRACE_THREAD_CRASHES_END(thread_name) }
#else // WITHOUT_TESTS

/* Custom assert() that includes info on surrounding test */
__declspec(noreturn) void _app_assert(const char* expr, const char* file, int line, const char* func);
#define app_assert(expr) (void)((expr) || (_app_assert(#expr, __FILE__, __LINE__, __func__), 0))

/* For builds with tests only: fill `s` bytes at `p` with 0xCC.
   Byte-pattern that can easy be spotted in messages, and should
   cause illegal uses of uninitialized objects to crash early,
   rather than keep operating with an undefined state. */
#ifdef _DEBUG
#include <string.h>
#define DBG_memset(p, s) (void)memset(p, 0xCC, s)
#else // _DEBUG
#define DBG_memset(p, s) (void)0
#endif // !_DEBUG

int _test_exception_filter(const char* thread_name, /*DWORD*/unsigned long code, void *info);
#define TRACE_THREAD_CRASHES_BEGIN() \
    __try {
#define TRACE_THREAD_CRASHES_END(thread_name) \
    } __except (_test_exception_filter(thread_name, GetExceptionCode(), GetExceptionInformation())) { }
#endif // !WITHOUT_TESTS


/* >> gle_warnif(!InvalidateRect(...))
 * Print a warning (with GetLastError() info) to stdout if the given `expr` evaluates to `true` */
#if defined(WITHOUT_TESTS) || !defined(_DEBUG)
#define gle_warnif(expr) (void)(expr)
#else // WITHOUT_TESTS || !_DEBUG
void _gle_emit_warning(const char* expr, const char* file, int line, const char* func);
#define gle_warnif(expr) (void)((expr) && (_gle_emit_warning(#expr, __FILE__, __LINE__, __func__), 0))
#endif // !WITHOUT_TESTS && _DEBUG


#endif
