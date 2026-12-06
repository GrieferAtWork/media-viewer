#ifndef APP_UI_MENU_H
#define APP_UI_MENU_H

#include "definc.h"
//

#include <windows.h>
#include "input.h"

/* --------------------------------------------------------------------------
   ui_menu.c - the right-click menu.

   The menu is built from the keyboard binding table: every command that has a
   key bound to it gets a menu entry carrying that command, so the two lists
   can never drift apart. "Open in default program" is the one extra entry -
   it has no key.

   Menu items carry `MENU_COMMAND_BASE + command` as their id, which is how a
   WM_COMMAND from the menu is told apart from a WM_COMMAND from a bar button.

   In self-test mode the popup is not shown (nothing is on screen to show it);
   the menu is still built and inspected, and an item can be invoked with
   ui_menu_invoke(), which posts the very WM_COMMAND a real click would.
   -------------------------------------------------------------------------- */

#define MENU_COMMAND_BASE 0x1000

/* A freshly built menu. The caller destroys it. NULL on failure. */
HMENU ui_menu_build(void);

/* Show the menu at client coordinates (x, y). */
void ui_menu_show(int x, int y);

/* Inspecting the menu without showing it. */
int         ui_menu_item_count(void);
const char* ui_menu_item_text(int index);   /* owned by this module */
int         ui_menu_item_command(int index); /* Command value, or CMD_NONE */

/* Post the WM_COMMAND menu item `index` would send, and pump it. */
int ui_menu_invoke(int index);

int ui_menu_show_count(void);               /* how many times it was opened */

void ui_menu_shutdown(void);

#endif
