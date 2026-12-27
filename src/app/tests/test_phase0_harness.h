#ifndef APP_TESTS_TEST_PHASE0_HARNESS_H
#define APP_TESTS_TEST_PHASE0_HARNESS_H

#include "test_core.h"

/* --------------------------------------------------------------------------
 * Phase 0 (the harness itself) is tested from three files: test_phase0_harness.c covers
 * the harness - assertions, negative probes, the report, the test budget -
 * test_phase0_util.c the utility layer it leans on: buffers, heap blocks,
 * strings, paths, file I/O, error slots and DPI scaling, and
 * test_phase0_pixel.c the pixel type: packing, byte order and channel edits.
 * -------------------------------------------------------------------------- */

extern const Test phase0_tests[];      /* T0.1 - T0.9, T0.35, T0.36 */
extern const Test phase0_util_tests[];   /* T0.10 - T0.32 */
extern const Test phase0_pixel_tests[];  /* T0.33 - T0.34 */

#endif
