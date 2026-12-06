#ifndef APP_TESTS_TEST_PHASE8_GIF_H
#define APP_TESTS_TEST_PHASE8_GIF_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 8 - GIF parsing through the loader interface (T8.20 upwards; the
   mandatory animation tests T8.1 - T8.13 come with the playback clock).

   Header geometry, frame and loop counts, frame order and delays, rewinding,
   seeking, transparency, disposal, interlacing, local palettes, malformed
   files, cancellation and the buffers a streaming decode keeps alive.
   -------------------------------------------------------------------------- */

extern const Test phase8_gif_tests[];

#endif
