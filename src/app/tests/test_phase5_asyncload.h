#ifndef APP_TESTS_TEST_PHASE5_ASYNCLOAD_H
#define APP_TESTS_TEST_PHASE5_ASYNCLOAD_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 5 (asynchronous loading, embedded previews and cancellation on
   navigation) is tested from two files: test_phase5_asyncload.c covers the load itself,
   test_phase5_overlay.c the "Loading..." overlay, the pipelines a navigation
   abandoned and the Media objects that own a decode.
   -------------------------------------------------------------------------- */

extern const Test phase5_tests[];         /* T5.1 - T5.10 */
extern const Test phase5_overlay_tests[]; /* T5.11 - T5.16 */

#endif
