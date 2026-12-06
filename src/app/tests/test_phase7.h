#ifndef APP_TESTS_TEST_PHASE7_H
#define APP_TESTS_TEST_PHASE7_H

#include <windows.h>
#include "../render.h"

/* --------------------------------------------------------------------------
   Phase 7 (control bar, keyboard, mouse, right-click menu) is tested from three
   files: test_phase7.c covers the bar itself - which controls exist, when they
   are enabled, how they are laid out - test_phase7_input.c the input that drives
   them, and test_phase7_icons.c the command glyphs painted on them.
   register_phase7_tests() registers all three halves.
   -------------------------------------------------------------------------- */

void register_phase7_tests(void);
void register_phase7_input_tests(void);   /* T7.15 - T7.26, in test_phase7_input.c */
void register_phase7_icon_tests(void);    /* T7.28 - T7.36, in test_phase7_icons.c */

/* Helpers shared by the Phase-7 test files: the only non-static symbols in
   them, hence the `p7_` prefix. Every test function itself is static. */
void   p7_bar_always(void);
Frame* p7_open_media(const char* fixture, int w, int h);
Frame* p7_open_media_logical(const char* fixture, int logical_w, int logical_h);
char*  p7_control_text(const char* id);
int    p7_shown_bar_controls(void);
int    p7_menu_index_of(int cmd);         /* menu entry carrying `cmd`, or -1 */

#endif

