#ifndef APP_TESTS_TEST_PHASE37_JXL_LAYERS_H
#define APP_TESTS_TEST_PHASE37_JXL_LAYERS_H

#include "../definc.h"
#include "test_core.h"

/* Phase 37 (layers in JPEG XL): the libjxl handler reads the codestream
   uncoalesced, composites the frames itself with the visibility the caller
   asks for, and reports one entry per frame; an animation carries that
   visibility through every frame it produces. */

extern const Test phase37_jxl_layer_tests[];

#endif /* APP_TESTS_TEST_PHASE37_JXL_LAYERS_H */
