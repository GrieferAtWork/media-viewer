#ifndef APP_TESTS_TEST_PHASE5_H
#define APP_TESTS_TEST_PHASE5_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 5 (asynchronous loading, embedded previews and cancellation on
   navigation) is tested from three files: test_phase5.c covers the load itself,
   test_phase5_overlay.c the "Loading..." overlay, the pipelines a navigation
   abandoned and the Media objects that own a decode, and test_phase5_pool.c the
   loader worker pool: claiming, parking, and the idle timeout that retires a
   parked worker.
   -------------------------------------------------------------------------- */

extern const Test phase5_tests[];         /* T5.1 - T5.10 */
extern const Test phase5_overlay_tests[]; /* T5.11 - T5.16 */
extern const Test phase5_pool_tests[];    /* T5.17 - T5.18 */

#endif
