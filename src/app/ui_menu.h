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
const char* ui_menu_item_text(int index);    /* the entry's label, owned here */
int         ui_menu_item_command(int index); /* Command value, or CMD_NONE    */

/* WM_MEASUREITEM / WM_DRAWITEM for the owner-drawn entries: each one shows the
   glyph of its command followed by the command name. */
void ui_menu_measure_item(MEASUREITEMSTRUCT* mis);
void ui_menu_draw_item(const DRAWITEMSTRUCT* dis);

/* Where the glyph of entry `index` sits inside that entry (device px, relative
   to the entry's rectangle). */
int ui_menu_item_glyph(int index, int* x, int* y, int* size);

/* Paint entry `index` into a heap-allocated RGBA buffer (w*h*4 bytes) using the
   drawing code above, without ever displaying the menu. */
int ui_menu_render_item(int index, unsigned char** rgba, int* w, int* h);

/* Post the WM_COMMAND menu item `index` would send, and pump it. */
int ui_menu_invoke(int index);

int ui_menu_show_count(void);               /* how many times it was opened */

void ui_menu_shutdown(void);

#endif
