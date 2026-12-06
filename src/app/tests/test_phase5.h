#ifndef APP_TESTS_TEST_PHASE5_H
#define APP_TESTS_TEST_PHASE5_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   test_phase5.c - asynchronous loading, embedded previews and cancellation
   on navigation.

   T5.1..T5.5  the PLAN tests: thumbnail first, overlay, no overlay for fast
               decodes, the previous media stays, cancel on navigate
   T5.6        zoom survives the promotion from preview to full media
   T5.7        the UI thread composites while a decode is in flight
   T5.8        50 rapid navigation requests: one loaded item, no leaked buffers
   T5.9        the PSD preview plane arrives before the full planes
   T5.10       a cancelled request publishes no stage
   -------------------------------------------------------------------------- */

extern const Test phase5_tests[];

#endif
