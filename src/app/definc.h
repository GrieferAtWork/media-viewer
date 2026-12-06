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
#else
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
#endif

#include <crtdbg.h>
#include <stdbool.h>


/* Debugging helpers... */
#include <stdio.h>
#define DBG_HERE() printf("DBG_HERE:%s:%d:%s\n", __FILE__, __LINE__, __func__)

#endif
