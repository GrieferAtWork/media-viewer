#ifndef APP_TESTS_TEST_PHASE42_PAN_H
#define APP_TESTS_TEST_PHASE42_PAN_H

#include "test_core.h"

/* Phase 42, panning and zooming a media rect the device draws: the pane keeps
   the media's pixels, the backdrop stays behind an opaque picture, and the view
   changes do not accumulate memory. doc/gpu.md. */

extern const Test phase42_pan_tests[];

#endif /* APP_TESTS_TEST_PHASE42_PAN_H */
