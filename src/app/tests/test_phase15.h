#ifndef APP_TESTS_TEST_PHASE15_H
#define APP_TESTS_TEST_PHASE15_H

#include "test_core.h"

#include <windows.h>
#include "../render.h"
#include "../window.h"

/* --------------------------------------------------------------------------
   Phase 15 (the settings window): coverage of every config key, the staged
   edits, Apply/Save/Cancel, validation and scrolling.
   -------------------------------------------------------------------------- */

extern const Test phase15_settings_tests[];    /* T15.1 - T15.18, T15.44, T15.48 */
extern const Test phase15_input_tests[];       /* T15.19 - T15.47, T15.58 - T15.65 */
extern const Test phase15_scroll_tests[];      /* T15.31 - T15.49, T15.60 */
extern const Test phase15_layout_tests[];      /* T15.34, T15.37, T15.50 - T15.54 */
extern const Test phase15_edit_tests[];        /* T15.55, T15.56 */

/* Shared by the tables above. */
SettingsWindow* test_settings_open(void);
void            test_settings_tab(SettingsWindow* s, const char* tab_id);
void            test_settings_click(SettingsWindow* s, const char* which);
void            test_settings_close(SettingsWindow* s);

#endif
