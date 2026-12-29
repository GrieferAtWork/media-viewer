#ifndef APP_TESTS_TEST_PHASE7_CONTROLS_H
#define APP_TESTS_TEST_PHASE7_CONTROLS_H

#include "test_core.h"

#include <windows.h>
#include "../render.h"
#include "../ui_bar.h"
#include "../window.h"

/* --------------------------------------------------------------------------
 * Phase 7 (control bar, keyboard, mouse, right-click menu) is tested from seven
 * files: test_phase7_bar.c covers the bar itself - which controls exist, when they
 * are enabled, how they are laid out - test_phase7_input.c the input that drives
 * them, test_phase7_touchpad.c the two-finger pad gestures, test_phase7_menu.c
 * the menu and its entries, test_phase7_icons.c the command glyphs painted on
 * them, test_phase7_bindings.c the trigger lists that map keys and gestures to
 * commands, and test_phase7_zoom_modes.c the zoom rules and the glyph the zoom
 * button shows for the rule in effect.
 * -------------------------------------------------------------------------- */

extern const Test phase7_tests[];          /* T7.1 - T7.10, T7.12 - T7.14, T7.49, T7.79 - T7.81, T7.83 - T7.84 */
extern const Test phase7_input_tests[];    /* T7.15 - T7.26, T7.50 */
extern const Test phase7_touchpad_tests[]; /* T7.37 - T7.44, T7.48, T7.66 */
extern const Test phase7_menu_tests[];     /* T7.11, T7.27, T7.45, T7.47, T7.51 - T7.53, T7.65, T7.92, T7.94 - T7.96 */
extern const Test phase7_icon_tests[];     /* T7.28 - T7.36, T7.46, T7.63, T7.64, T7.82, T7.87 */
extern const Test phase7_binding_tests[];  /* T7.54 - T7.62, T7.85 - T7.87, T7.109 */
extern const Test phase7_about_tests[];    /* T7.67 - T7.77 */
extern const Test phase7_zoom_tests[];     /* T7.88 - T7.91 */

/* Helpers shared by the Phase-7 test files: the only non-static symbols in
 * them, hence the `p7_` prefix. Scene setup comes from test_core.c. Every test
 * function itself is static. */
void   test_p7_bar_always(void);
char*  test_p7_control_text(Window* win, BarSlot slot);
int    test_p7_shown_bar_controls(Window* win);
int    test_p7_menu_index_of(Window* win, Command cmd);     /* top-level entry carrying `cmd`, or -1 */
bool   test_p7_menu_spot(Window* win, Command cmd, int* out_parent, int* out_index); /* entry carrying `cmd`; parent -1 = top level */

#endif
