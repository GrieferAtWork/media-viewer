#ifndef APP_TESTS_TEST_PHASE6_ZOOMPAN_H
#define APP_TESTS_TEST_PHASE6_ZOOMPAN_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 6 (zoom, pan and the media background) is tested from three files:
   test_phase6_zoompan.c the zoom/pan maths and the background beside the media,
   test_phase6_render.c the resampling kernels, the single-pass blend of media
   and background, and the scene a pan reuses, and test_phase6_refine.c the
   nearest-first paint, the row-by-row exact pass and the destination cell cache
   a pan reuses.
   -------------------------------------------------------------------------- */

extern const Test phase6_tests[];         /* T6.1 - T6.7, T6.12 - T6.19, T6.23, T6.26 - T6.31, T6.34, T6.40 */
extern const Test phase6_render_tests[];  /* T6.8 - T6.11, T6.35, T6.36, T6.41, T6.44 */
extern const Test phase6_refine_tests[];  /* T6.20 - T6.22, T6.24, T6.25, T6.32, T6.33 */

#endif
