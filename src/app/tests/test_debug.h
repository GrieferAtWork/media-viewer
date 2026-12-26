#ifndef APP_TESTS_TEST_DEBUG_H
#define APP_TESTS_TEST_DEBUG_H

#include "../definc.h"

/* --------------------------------------------------------------------------
   test_debug.c - the crash, assertion and last-error reporting of the suite:
   the stack trace of a caught exception, the message of a failing
   `app_assert()`, the warning a `gle_warnif()` raises. Everything a test body
   needs is in `test_utils.c`; running the tests is in `test_core.c`.
   -------------------------------------------------------------------------- */

#ifndef WITHOUT_TESTS
#ifdef _DEBUG
/* Print the stack of every thread of the process except the calling one. */
void test_dump_thread_stacks(void);
#endif
#endif

#endif
