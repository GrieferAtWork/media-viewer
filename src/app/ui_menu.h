#ifndef APP_UI_MENU_H
#define APP_UI_MENU_H

#include "definc.h"
//

#include <windows.h>
#include "input.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   ui_menu.c - the right-click menu.

   A menu is an object: the caller owns its storage, ui_menu_init() fills it and
   ui_menu_fini() ends it, and every call works on that instance, so several
   menus can live in one process at the same time. The window that displays it
   owns the instance.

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

   Every entry point asserts the menu instance it is given, and every member of
   UIMenu is private to ui_menu.c.
   -------------------------------------------------------------------------- */

#define MENU_COMMAND_BASE 0x1000

/* A menu instance: the popup it holds, the font its entries are lettered in and
   the window the popup is tracked on. */
typedef struct UIMenu {
    Window* _owner_window;      /* [1..1] [const] the window the popup is tracked on */
    HMENU _shortcut_menu;       /* [0..1] [owned] the popup, rebuilt as the state changes */
    HFONT _entry_font;          /* [0..1] [owned] the font the entries are lettered in */
    int   _entry_font_size;     /* [valid_if(_entry_font != NULL)] the size that font was made for */
    int   _show_count;          /* how many times this instance was opened */
    char  _label_scratch[64];   /* scratch buffer: UTF-8 text of the last label asked for;
                                   every menu label fits in it */
} UIMenu;

/* Prepare the menu the caller supplies: it belongs to `owner_window` and comes
   up with the shortcut menu for the state right now. */
void ui_menu_init(UIMenu* menu, Window* owner_window);

/* Destroy the popup and the font and end the instance; the storage belongs to the
   caller. */
void ui_menu_fini(UIMenu* menu);

/* The shortcut menu the instance holds, rebuilt to match the current state. */
HMENU   ui_menu_handle(UIMenu* menu);

/* Show the menu at client coordinates (x, y). */
void ui_menu_show(UIMenu* menu, int x, int y);

/* WM_MEASUREITEM / WM_DRAWITEM for the owner-drawn entries: each one shows the
   glyph of its command followed by the command name. */
void ui_menu_measure_item(UIMenu* menu, MEASUREITEMSTRUCT* mis);
void ui_menu_draw_item(UIMenu* menu, const DRAWITEMSTRUCT* dis);


#ifndef WITHOUT_TESTS
/* Inspecting the menu without showing it. */
int         test_ui_menu_item_count(UIMenu* menu);
const char* test_ui_menu_item_text(UIMenu* menu, int index);  /* the entry's label, owned here */
Command     test_ui_menu_item_command(UIMenu* menu, int index); /* the entry's command, or CMD_NONE */
bool        test_ui_menu_item_enabled(UIMenu* menu, int index); /* false for a greyed entry        */

/* Where the glyph of entry `index` sits inside that entry (device px, relative
   to the entry's rectangle). */
bool test_ui_menu_item_glyph(UIMenu* menu, int index, int* x, int* y, int* size);

/* Post the WM_COMMAND menu item `index` would send, and pump it. */
bool test_ui_menu_invoke(UIMenu* menu, int index);

int test_ui_menu_show_count(UIMenu* menu); /* how many times it was opened */
#endif // !WITHOUT_TESTS
#endif
