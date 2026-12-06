#ifndef APP_UI_MENU_H
#define APP_UI_MENU_H

#include "definc.h"
//

#include <windows.h>
#include "input.h"

/* --------------------------------------------------------------------------
   ui_menu.c - the right-click menu.

   A menu is an object: ui_menu_create(window) makes one, ui_menu_destroy frees
   it, and every call works on that instance, so several menus can live in one
   process at the same time. The window that displays it owns the object.

   The menu is built from the keyboard binding table: every command that has a
   key bound to it gets a menu entry carrying that command, so the two lists
   can never drift apart. "Open in default program" is the one extra entry - it
   has no key.

   Menu items carry `MENU_COMMAND_BASE + command` as their id, which is how a
   WM_COMMAND from the menu is told apart from a WM_COMMAND from a bar button.

   The entries follow the media on screen, so the shortcut menu the instance
   holds is rebuilt every time it is shown or inspected.

   In self-test mode the popup is not shown (nothing is on screen to show it);
   the menu is still built and inspected, and an item can be invoked with
   test_ui_menu_invoke(), which posts the very WM_COMMAND a real click would. An
   entry the current state cannot use is greyed: it stays on the menu, but
   test_ui_menu_invoke() refuses it.
   -------------------------------------------------------------------------- */

#define MENU_COMMAND_BASE 0x1000

/* A menu instance. Its contents live in ui_menu.c. */
typedef struct UIMenu UIMenu;

/* The menu belonging to `owner_window`. NULL on failure. */
UIMenu* ui_menu_create(HWND owner_window);
void    ui_menu_destroy(UIMenu* m);

/* The shortcut menu the instance holds, rebuilt to match the current state. */
HMENU   ui_menu_handle(UIMenu* m);

/* Show the menu at client coordinates (x, y). */
void ui_menu_show(UIMenu* m, int x, int y);

/* WM_MEASUREITEM / WM_DRAWITEM for the owner-drawn entries: each one shows the
   glyph of its command followed by the command name. */
void ui_menu_measure_item(UIMenu* m, MEASUREITEMSTRUCT* mis);
void ui_menu_draw_item(UIMenu* m, const DRAWITEMSTRUCT* dis);

/* Inspecting the menu without showing it. */
int         test_ui_menu_item_count(UIMenu* m);
const char* test_ui_menu_item_text(UIMenu* m, int index);  /* the entry's label, owned here */
Command     test_ui_menu_item_command(UIMenu* m, int index); /* the entry's command, or CMD_NONE */
bool        test_ui_menu_item_enabled(UIMenu* m, int index); /* false for a greyed entry        */

/* Where the glyph of entry `index` sits inside that entry (device px, relative
   to the entry's rectangle). */
bool test_ui_menu_item_glyph(UIMenu* m, int index, int* x, int* y, int* size);

/* Post the WM_COMMAND menu item `index` would send, and pump it. */
bool test_ui_menu_invoke(UIMenu* m, int index);

int test_ui_menu_show_count(UIMenu* m);               /* how many times it was opened */

#endif
