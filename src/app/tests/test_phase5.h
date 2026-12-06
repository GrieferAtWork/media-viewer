#ifndef APP_TESTS_TEST_PHASE5_H
#define APP_TESTS_TEST_PHASE5_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   test_phase5.c - asynchronous loading, embedded previews, the "Loading..."
   overlay and cancellation on navigation.

   T5.1..T5.5  the PLAN tests: thumbnail first, overlay, no overlay for fast
               decodes, the previous media stays, cancel on navigate
   T5.6        the display rect is concentric across preview and full media
   T5.7        the UI thread composites while a decode is in flight
   T5.8        50 rapid navigation requests: one loaded item, no leaked buffers
   T5.9        the PSD preview plane arrives before the full planes
   T5.10       a cancelled request publishes no stage
   T5.11       the overlay appears and disappears on the loader's nudge alone
   T5.12       the overlay is painted over the previous media and removed when
               the decode behind it is abandoned
   T5.13       a request record is freed as soon as the loader and its handles
               are both done with it
   -------------------------------------------------------------------------- */

extern const Test phase5_tests[];

#endif
