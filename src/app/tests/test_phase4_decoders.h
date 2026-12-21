#ifndef APP_TESTS_TEST_PHASE4_DECODERS_H
#define APP_TESTS_TEST_PHASE4_DECODERS_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 4 (still-image decoding and the error view) is tested from two files:
   test_phase4_stills.c decodes every still format - bmp, jpg, png, tga, ppm/pgm, psd -
   asserts on the resulting pixels, and checks the error view and its "Open
   Externally" control; test_phase4_5_loader.c covers the decode interface itself: the
   status codes, the cancel predicate, frame-0 ownership, capability-by-pointer
   and the geometry a handler reports before a single pixel is decoded.
   -------------------------------------------------------------------------- */

extern const Test phase4_tests[];    /* T4.1 - T4.15, T4.25, T4.26, T4.29, T4.30 */
extern const Test phase4_5_tests[];  /* T4.16 - T4.24, T4.27, T4.28 */

#endif
