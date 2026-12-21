#ifndef APP_TESTS_TEST_PHASE35_LAYERS_H
#define APP_TESTS_TEST_PHASE35_LAYERS_H

#include "../definc.h"
#include "test_core.h"

/* Phase 35 (layer selection): a layered picture reports its layers through
   FrameInfo, composes itself with the visibility the caller asks for, and the
   right-click menu offers one entry per layer that flips it. */

extern const Test phase35_layer_tests[];

#endif
