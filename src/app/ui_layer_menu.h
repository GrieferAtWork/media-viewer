#ifndef APP_UI_LAYER_MENU_H
#define APP_UI_LAYER_MENU_H

#include "definc.h"

#include <windows.h>
#include <stdbool.h>
#include "menu_layout.h"   /* MenuEntry */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

struct Media;

/* --------------------------------------------------------------------------
   ui_layer_menu.c - the layer list the control bar's Layers button opens: a
   popup window inside the client area holding one entry per layer of the media
   on screen, lettered like an entry of the right-click menu. A press on the
   button hands that press to the list, so the pointer can be carried onto an
   entry and released there. doc/rendering.md.
   -------------------------------------------------------------------------- */

/* A layer list instance: the popup, its entries and the entry the pointer is on. */
typedef struct LayerMenu {
    Window*    _owner_window;   /* [1..1] [const] the window the popup sits in */
    HWND       _hwnd;           /* [0..1] [owned] the popup window; NULL while closed */
    int        _x, _y, _w, _h;  /* [valid_if(_hwnd != NULL)] the popup box, client px */
    MenuEntry* _entries;        /* [0..1] [owned] [0.._count] one entry per layer */
    int        _count;          /* entries in _entries */
    int        _item_h;         /* [valid_if(_count > 0)] entry height, device px */
    int        _hot;            /* entry the pointer or the keyboard cursor is on; -1 for none */
    int        _anchor_x;       /* [valid_if(_hwnd != NULL)] the press point the list opened at */
    int        _anchor_y;       /* likewise */
    struct Media* _media;       /* [0..1] the item the entries were built from */
} LayerMenu;

/* Prepare the instance for a window. Nothing is shown yet. */
void layer_menu_init(LayerMenu* menu, Window* owner_window);

/* Destroy the popup and its entries; the storage belongs to the caller. */
void layer_menu_fini(LayerMenu* menu);

bool layer_menu_is_open(const LayerMenu* menu);

/* Show the list for the media on screen, anchored at the press point (client px). */
void layer_menu_open(LayerMenu* menu, int press_x, int press_y);

/* Hide the list and release the popup. Safe when it is already closed. */
void layer_menu_close(LayerMenu* menu);

/* Pointer events in client coordinates. True when the list took the event. */
bool layer_menu_pointer_down(LayerMenu* menu, int x, int y);
bool layer_menu_pointer_up  (LayerMenu* menu, int x, int y);
bool layer_menu_pointer_move(LayerMenu* menu, int x, int y);

#ifndef WITHOUT_TESTS
HWND      test_layer_menu_handle(LayerMenu* menu);
bool      test_layer_menu_rect(LayerMenu* menu, int* x, int* y, int* w, int* h);
int       test_layer_menu_entry_count(LayerMenu* menu);
const char* test_layer_menu_entry_text(LayerMenu* menu, int index);
int       test_layer_menu_entry_icon(LayerMenu* menu, int index);
bool      test_layer_menu_entry_marked(LayerMenu* menu, int index);
int       test_layer_menu_hot_entry(LayerMenu* menu);
#endif // !WITHOUT_TESTS
#endif
