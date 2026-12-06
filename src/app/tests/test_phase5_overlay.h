#ifndef APP_TESTS_TEST_PHASE5_OVERLAY_H
#define APP_TESTS_TEST_PHASE5_OVERLAY_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   test_phase5_overlay.c - the "Loading..." overlay, the pipelines a navigation
   abandoned, and the Media objects that own a decode.

   T5.11       the overlay appears and disappears on the loader's nudge alone
   T5.12       the overlay is painted over the media already on screen and
               removed when the decode behind it is abandoned
   T5.13       a pipeline a navigation abandoned is gone: its record and its
               stages are freed
   T5.14       the overlay's glyphs carry a shadow whose ink stands apart from
               the glyphs
   T5.15       the title bar names the file whose decode has just landed
   T5.16       two Media objects own their threads, queues and buffers without
               sharing state
   -------------------------------------------------------------------------- */

extern const Test phase5_overlay_tests[];

#endif
