#ifndef APP_TESTS_TEST_PHASE16_PRELOAD_H
#define APP_TESTS_TEST_PHASE16_PRELOAD_H

#include "test_core.h"

#include <windows.h>
#include "../render.h"
#include "../window.h"

/* --------------------------------------------------------------------------
   Phase 16: preloading the view-order entries around the cursor. The pipeline
   keeps a Media object per cached entry, decodes it off screen, and hands it to
   the side the cursor lands on.
   -------------------------------------------------------------------------- */

extern const Test phase16_preload_tests[];
extern const Test phase16_cache_tests[];

#endif
