#ifndef APP_TESTS_TEST_PHASE8_APNG_H
#define APP_TESTS_TEST_PHASE8_APNG_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 8 - APNG parsing through the loader interface (T8.40 upwards; the
   mandatory animation tests T8.1 - T8.13 come with the playback clock).

   acTL/fcTL geometry, frame and loop counts, frame order and delays, canvas
   compositing, disposal, blending, interlaced frames, hidden first frames,
   still PNGs, seeking, malformed chunks, cancellation and the buffers a
   streaming decode keeps alive.
   -------------------------------------------------------------------------- */

extern const Test phase8_apng_tests[];

#endif
