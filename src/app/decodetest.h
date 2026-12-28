#ifndef APP_DECODETEST_H
#define APP_DECODETEST_H

#include "definc.h"

#ifndef WITHOUT_TESTS
/* --------------------------------------------------------------------------
 * decodetest.c - `--test-decode <file>`: one file driven through the entry
 * points of the handler its media type routes to, on the calling thread, with
 * every step and its result printed. No window is created. doc/decodetest.md.
 * -------------------------------------------------------------------------- */

/* 0 when every step succeeded, 1 when one failed (the failing step and
 * util_last_error() are printed). */
int test_decode_test_run(const char* path);
#endif // !WITHOUT_TESTS

#endif
