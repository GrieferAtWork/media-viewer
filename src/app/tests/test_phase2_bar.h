#ifndef APP_TESTS_TEST_PHASE2_BAR_H
#define APP_TESTS_TEST_PHASE2_BAR_H

/* --------------------------------------------------------------------------
   test_phase2_bar.c - Phase 2, control-bar half (T2.12 - T2.15): the fullscreen
   toggle, controls that are hidden and must not be clickable, and the status
   text clipped to the media area. register_phase2_tests() calls it, so main.c
   only ever sees one registration entry point per phase.
   -------------------------------------------------------------------------- */

void register_phase2_bar_tests(void);

#endif
