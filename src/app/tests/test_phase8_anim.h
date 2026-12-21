#ifndef APP_TESTS_TEST_PHASE8_ANIM_H
#define APP_TESTS_TEST_PHASE8_ANIM_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 8 (animated media) is tested from four files: test_phase8_play.c the
   playback of an animation - frame count, frame boundaries, pause, looping,
   streamed residency, the seek bar, transparency, autoplay and the controls
   only animated media gets; test_phase8_gif.c GIF parsing through the loader
   interface; test_phase8_apng.c APNG parsing through the same interface; and
   test_phase8_ico.c icon files: the directory, one frame per entry, the forever
   delay, and the controls media held forever leaves out.
   -------------------------------------------------------------------------- */

extern const Test phase8_play_tests[];  /* T8.1 - T8.10 */
extern const Test phase8_gif_tests[];   /* T8.20 - T8.38 */
extern const Test phase8_apng_tests[];  /* T8.40 - T8.58 */
extern const Test phase8_ico_tests[];   /* T8.60 - T8.68, T8.70 - T8.78 */

#endif
