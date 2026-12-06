#ifndef APP_TESTS_TEST_PHASE0_H
#define APP_TESTS_TEST_PHASE0_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 0 (the harness itself) is tested from two files: test_phase0.c covers
   the harness - assertions, negative probes, the report, the test budget - and
   test_phase0_util.c the utility layer it leans on: buffers, heap blocks,
   strings, paths, file I/O, error slots and DPI scaling.
   -------------------------------------------------------------------------- */

extern const Test phase0_tests[];        /* T0.1 - T0.9, T0.26 */
extern const Test phase0_util_tests[];   /* T0.10 - T0.25 */

#endif
