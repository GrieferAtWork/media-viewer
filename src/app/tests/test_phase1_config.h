#ifndef APP_TESTS_TEST_PHASE1_CONFIG_H
#define APP_TESTS_TEST_PHASE1_CONFIG_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 1 (the .ini configuration subsystem) is tested from two files:
   test_phase1_config.c covers the config itself - defaults, parsing, validation - and
   test_phase1_window.c the window geometry it remembers: the placement (origin
   and show state), the size, and the rules that decide when either is written to
   the file.
   -------------------------------------------------------------------------- */

extern const Test phase1_tests[];         /* T1.1 - T1.9, T1.11, T1.14, T1.15, T1.17 - T1.19 */
extern const Test phase1_window_tests[];  /* T1.10, T1.12, T1.13, T1.16, T1.20, T1.21 */

#endif
