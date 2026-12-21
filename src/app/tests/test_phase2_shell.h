#ifndef APP_TESTS_TEST_PHASE2_SHELL_H
#define APP_TESTS_TEST_PHASE2_SHELL_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 2 (the window shell and the flicker-free rendering pipeline) is tested
   from two files: test_phase2_shell.c asserts on real pixels and real HWND geometry,
   never sleeping; test_phase2_bar.c covers the control bar - which controls
   exist, when they are shown, and how the status text is clipped.
   -------------------------------------------------------------------------- */

extern const Test phase2_tests[];         /* T2.1 - T2.11, T2.16 - T2.18 */
extern const Test phase2_bar_tests[];          /* T2.12 - T2.15 */
extern const Test phase2_bar_position_tests[]; /* T2.28 - T2.33 */
extern const Test phase2_drop_tests[];    /* T2.19 - T2.26 */

#endif
