#ifndef APP_UI_MENU_H
#define APP_UI_MENU_H

#include "definc.h"

#include <windows.h>
#include "input.h"
#include "menu_layout.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   ui_menu.c - the right-click menu, laid out by the `menu-items` config key.
   Command entries carry the id MENU_COMMAND_BASE + Command; a label-only entry
   carries MENU_LABEL_ID_BASE + n and runs nothing. An entry that opens a
   sub-menu is a header: MF_POPUP gives it the sub-menu handle as its id, so
   clicking it only opens the sub-menu. The layout names a header command again
   as the first item of its own sub-menu. A layer entry carries
   MENU_LAYER_ID_BASE + its index and flips that layer. In self-test mode the
   popup is not shown but the menu is built and inspected. doc/rendering.md.
   -------------------------------------------------------------------------- */

#define MENU_COMMAND_BASE    0x1000
#define MENU_LABEL_ID_BASE   (MENU_COMMAND_BASE + CMD_COUNT)
#define MENU_LAYER_ID_BASE   (MENU_COMMAND_BASE + 0x1000)   /* above every label id */

/* Logical sizes of an owner-drawn menu entry. */
#define MENU_ICON_LOGICAL      20
#define MENU_ITEM_PAD_LOGICAL  4
#define MENU_LEFT_LOGICAL      8
#define MENU_GAP_LOGICAL       8
#define MENU_SHORTCUT_GAP      16
#define MENU_RIGHT_LOGICAL     8

/* Logical px an entry that opens a sub-menu keeps free at its right edge for the
   arrow the system paints there. */
#define MENU_ARROW_LOGICAL   12

/* The square drawn behind the glyph of a zoom rule that is in effect: `pad`
   logical px of clearance around the glyph, tinted `tint` percent towards the ink. */
#define MENU_ACTIVE_PAD_LOGICAL 2
#define MENU_ACTIVE_TINT        30

/* A menu instance: the popup it holds, the entries it was built from, the font
   its entries are lettered in and the window the popup is tracked on. */
typedef struct UIMenu {
    Window* _owner_window;      /* [1..1] [const] the window the popup is tracked on */
    HMENU _shortcut_menu;       /* [0..1] [owned] the popup, rebuilt as the state changes */
    MenuEntry* _layout;         /* [0..1] [owned] the parsed `menu-items` layout */
    int   _layout_count;        /* entries in _layout */
    MenuEntry** _nodes;         /* [0..1] [owned] [0.._node_count] every appended entry */
    int   _node_count;          /* entries in _nodes */
    int   _node_cap;            /* [valid_if(_nodes != NULL)] capacity of _nodes */
    int   _next_label_id;       /* id counter for label-only entries */
    HFONT _entry_font;          /* [0..1] [owned] the font the entries are lettered in */
    int   _entry_font_size;     /* [valid_if(_entry_font != NULL)] the size that font was made for */
#ifndef WITHOUT_TESTS
    int   _show_count;          /* how many times this instance was opened */
#endif // !WITHOUT_TESTS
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

/* The label a command carries in the menu (a static ASCII literal); NULL for a
   command that is not in the current layout. */
const char* ui_menu_label(Command cmd);

/* The entries of the "Layers" sub-menu for the media on screen: one per layer,
   in the order the file lists them. The caller frees the array with
   menu_layout_free. */
MenuEntry* ui_menu_layer_entries(UIMenu* menu, int* out_count);

/* The size an entry of this menu needs, in device px. */
bool    ui_menu_entry_size(UIMenu* menu, MenuEntry* entry, int* out_w, int* out_h);

/* The font its entries are lettered in: the config ui-font at the owner's DPI. */
HFONT   ui_menu_entry_font(UIMenu* menu);

/* `a` mixed `percent_b` percent towards `b`. */
COLORREF ui_menu_mix(COLORREF a, COLORREF b, int percent_b);

/* WM_MEASUREITEM / WM_DRAWITEM for the owner-drawn entries: each one shows the
   glyph of its command, the command name, and its key bindings right-aligned. */
void ui_menu_measure_item(UIMenu* menu, MEASUREITEMSTRUCT* mis);
void ui_menu_draw_item(UIMenu* menu, const DRAWITEMSTRUCT* dis);


#ifndef WITHOUT_TESTS
/* Inspecting the menu without showing it. `parent` is the index of the top-level
   entry whose sub-menu is wanted, or -1 for the popup itself. */
int         test_ui_menu_item_count(UIMenu* menu);                     /* top level */
int         test_ui_menu_submenu_count(UIMenu* menu, int index);       /* -1: no sub-menu */
int         test_ui_menu_submenu_count_at(UIMenu* menu, int parent, int index);
bool        test_ui_menu_item_has_submenu(UIMenu* menu, int index);
bool        test_ui_menu_item_has_submenu_at(UIMenu* menu, int parent, int index);
const char* test_ui_menu_item_text(UIMenu* menu, int index);
const char* test_ui_menu_item_text_at(UIMenu* menu, int parent, int index);
Command     test_ui_menu_item_command(UIMenu* menu, int index);
Command     test_ui_menu_item_command_at(UIMenu* menu, int parent, int index);
bool        test_ui_menu_item_enabled(UIMenu* menu, int index);
bool        test_ui_menu_item_enabled_at(UIMenu* menu, int parent, int index);
bool        test_ui_menu_item_spacer(UIMenu* menu, int index);
bool        test_ui_menu_item_spacer_at(UIMenu* menu, int parent, int index);
UINT_PTR    test_ui_menu_item_id(UIMenu* menu, int parent, int index);          /* the id WM_DRAWITEM reports */
int         test_ui_menu_item_icon_at(UIMenu* menu, int parent, int index);
/* true when the entry's glyph carries the top-right mark: its layer selection
   differs from the visibility the file gives. */
bool        test_ui_menu_item_mark_at(UIMenu* menu, int parent, int index);
bool        test_ui_menu_item_mark(UIMenu* menu, int index);

/* The key bindings shown beside an entry (heap string, NULL when it has none).
   The caller frees it. */
char*       test_ui_menu_item_shortcut_at(UIMenu* menu, int parent, int index); /* heap string, NULL when no key trigger */

/* true when entry `index` is a zoom rule the media on screen is under: its glyph
   is drawn on a tinted square. */
bool        test_ui_menu_item_active(UIMenu* menu, int index);
bool        test_ui_menu_item_active_at(UIMenu* menu, int parent, int index);

/* Where the glyph of entry `index` sits inside that entry (device px, relative
   to the entry's rectangle). */
bool test_ui_menu_item_glyph(UIMenu* menu, int index, int* x, int* y, int* size);
bool test_ui_menu_item_glyph_at(UIMenu* menu, int parent, int index,
                                int* x, int* y, int* size);

/* Post the WM_COMMAND menu item `index` would send, and pump it. */
bool test_ui_menu_invoke(UIMenu* menu, int index);
bool test_ui_menu_invoke_at(UIMenu* menu, int parent, int index);

/* Where the entry that runs `cmd` sits: *out_parent is -1 for the top level,
   otherwise the index of the top-level entry owning the sub-menu. false when
   the layout does not include it. */
bool test_ui_menu_find(UIMenu* menu, Command cmd, int* out_parent, int* out_index);

/* true when a top-level entry with a sub-menu carries `cmd`; *out_index is its
   position in the top level. A header runs nothing; a layout that wants its
   command clickable repeats it as the first entry of that sub-menu. */
bool test_ui_menu_header_of(UIMenu* menu, Command cmd, int* out_index);

int test_ui_menu_show_count(UIMenu* menu); /* how many times it was opened */
#endif // !WITHOUT_TESTS
#endif
