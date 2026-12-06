#include "mini_util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static __declspec(thread) char* g_last_error;

void* heap_alloc(size_t n)
{
    return n ? malloc(n) : NULL;
}

const char* path_basename(const char* path)
{
    if (!path) return "";
    const char* cut = strrchr(path, '\\');
    const char* fwd = strrchr(path, '/');
    if (fwd && (cut == NULL || fwd > cut)) cut = fwd;
    return cut ? cut + 1 : path;
}

void util_set_error(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) n = 0;

    char* msg = (char*)malloc((size_t)n + 1u);
    if (!msg) return;

    va_start(ap, fmt);
    vsnprintf(msg, (size_t)n + 1u, fmt, ap);
    va_end(ap);

    free(g_last_error);
    g_last_error = msg;
}

const char* util_last_error(void)
{
    return g_last_error;
}

void util_thread_shutdown(void)
{
    free(g_last_error);
    g_last_error = NULL;
}
