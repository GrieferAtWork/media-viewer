#ifndef APP_TESTS_TEST_PHASE4_H
#define APP_TESTS_TEST_PHASE4_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   test_phase4.c - still-image decoding and the error view.

   T4.1..T4.6  one golden test per still format (bmp, jpg, png, tga, ppm/pgm)
   T4.7        grayscale becomes R=G=B
   T4.8        PNG alpha survives the decode
   T4.9        16-bit PNG samples are rounded, not truncated
   T4.10       the uncompressed PSD fixture
   T4.11       a truncated file shows the library's own technical message
   T4.12       1x1 and 8000x2000 decode: no hard-coded limits
   T4.13       the "Open Externally" control
   T4.14       decoding stills loads no DLL
   -------------------------------------------------------------------------- */

extern const Test phase4_tests[];

#endif
