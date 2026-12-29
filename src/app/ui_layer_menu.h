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
 * ui_layer_menu.c - the layer list the control bar's Layers button opens: a
 * popup window inside the client area holding one entry per layer of the media
 * on screen, lettered like an entry of the right-click menu. Opening it takes
 * the pointer's press: the popup captures the mouse until that press is
 * released, so the release reaches the list wherever the cursor is.
 * doc/rendering.md.
 * -------------------------------------------------------------------------- */

/* A layer list instance: the popup, its entries and the entry the pointer is on. */
typedef struct LayerMenu {
    Window*    _owner_window;   /* [1..1] [const] the window the popup sits in */
    HWND       _hwnd;           /* [0..1] [owned] the popup window; NULL while closed */
    int        _x, _y;          /* [valid_if(_hwnd != NULL)] the popup's top left, in the owner window's client px */
    int        _w, _h;          /* [valid_if(_hwnd != NULL)] the popup's size, device px */
    MenuEntry* _entries;        /* [0..1] [owned] [0.._count] one entry per layer */
    int        _count;          /* entries in _entries */
    int        _item_h;         /* [valid_if(_count > 0)] entry height, device px */
    int        _hot;            /* entry the pointer or the keyboard cursor is on; -1 for none */
    bool       _leave_tracked;  /* [valid_if(_hwnd != NULL)] an outstanding WM_MOUSELEAVE request is armed on the popup */
    bool       _press_open;     /* [valid_if(_hwnd != NULL)] the press that opened the list has not been released yet */
    int        _anchor_x;       /* [valid_if(_hwnd != NULL)] the press point the list opened at */
    int        _anchor_y;       /* likewise */
    struct Media* _media;       /* [0..1] the item the entries were built from */
} LayerMenu;

/* Prepare the instance for a window. Nothing is shown yet. */
void layer_menu_init(LayerMenu* menu, Window* owner_window);

/* Destroy the popup and its entries; the storage belongs to the caller. */
void layer_menu_fini(LayerMenu* menu);

bool layer_menu_is_open(const LayerMenu* menu);

/* Close the list when it stands, show it when it does not, anchored at the press
 * point (client px). A shown list takes the mouse capture. */
void layer_menu_toggle(LayerMenu* menu, int press_x, int press_y);

/* Hide the list and release the popup. Safe when it is already closed. */
void layer_menu_close(LayerMenu* menu);

/* Re-read the entries from the media on screen; a media without layers closes
 * the list. Does nothing while the list is closed. */
void layer_menu_sync(LayerMenu* menu);

/* Pointer events of the popup, given as points of the popup's own client area. */
void layer_menu_pointer_move(LayerMenu* menu, int px, int py);
void layer_menu_pointer_up  (LayerMenu* menu, int px, int py);

#ifndef WITHOUT_TESTS
HWND      test_layer_menu_handle(LayerMenu* menu);
void      test_layer_menu_pointer(LayerMenu* menu, UINT msg, int client_x, int client_y);
bool      test_layer_menu_rect(LayerMenu* menu, int* x, int* y, int* w, int* h);
int       test_layer_menu_entry_count(LayerMenu* menu);
const char* test_layer_menu_entry_text(LayerMenu* menu, int index);
int       test_layer_menu_entry_icon(LayerMenu* menu, int index);
bool      test_layer_menu_entry_marked(LayerMenu* menu, int index);
int       test_layer_menu_hot_entry(LayerMenu* menu);
#endif // !WITHOUT_TESTS
#endif
