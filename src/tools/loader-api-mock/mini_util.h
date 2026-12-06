#ifndef MINI_UTIL_H
#define MINI_UTIL_H

#include <stddef.h>

/* Stand-in for src/app/util.h's per-thread last-error sink. */

void        util_set_error(const char* fmt, ...);
const char* util_last_error(void);
void        util_thread_shutdown(void);

void*       heap_alloc(size_t n);

/* Last component of a path: a pointer into the given string, never a copy. */
const char* path_basename(const char* path);

#endif
