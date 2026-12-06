#include "definc.h"
//

#include "ui_menu.h"

#include <string.h>
#include "config.h"
#include "input.h"
#include "ui_bar.h"
#include "window.h"
#include "util.h"
#include "stubs.h"

/* --------------------------------------------------------------------------
   The right-click menu. Every command with a key binding gets an entry, so the
   menu and the keys are the same list by construction. Actions that exist only
   in the UI (volume, settings) are added when the media on screen can use them.
   Commands belonging to a dialog that is not open - the rename popup's
   Confirm/Cancel - have no label and never appear here.
   -------------------------------------------------------------------------- */

static const wchar_t* menu_label(Command cmd)
{
    switch (cmd) {
        case CMD_PREV:              return L"Previous";
        case CMD_NEXT:              return L"Next";
        case CMD_TOGGLE_FULLSCREEN: return L"Fullscreen";
        case CMD_EXIT_FULLSCREEN:   return L"Exit fullscreen";
        case CMD_RENAME:            return L"Rename file";
        case CMD_SHOW_IN_EXPLORER:  return L"Show in Explorer";
        case CMD_ZOOM_CYCLE:        return L"Zoom: fit / fill / 100%";
        case CMD_ZOOM_IN:           return L"Zoom in";
        case CMD_ZOOM_OUT:          return L"Zoom out";
        case CMD_PAN_LEFT:          return L"Pan left";
        case CMD_PAN_RIGHT:         return L"Pan right";
        case CMD_PAN_UP:            return L"Pan up";
        case CMD_PAN_DOWN:          return L"Pan down";
        case CMD_PLAY_PAUSE:        return L"Play / pause";
        case CMD_VOLUME_UP:         return L"Volume up";
        case CMD_VOLUME_DOWN:       return L"Volume down";
        case CMD_VOLUME_MUTE:       return L"Mute / unmute";
        case CMD_SETTINGS:          return L"Settings...";
        case CMD_OPEN_EXTERNALLY:   return L"Open in default program";
        default:                    return NULL;
    }
}

/* A command with no key is on the menu only when the media supports it; a bound
   command is always there, since the menu mirrors the keyboard. */
static int menu_action_possible(Command cmd)
{
    switch (cmd) {
        case CMD_PLAY_PAUSE:    return ui_bar_playable();
        case CMD_VOLUME_UP:
        case CMD_VOLUME_DOWN:
        case CMD_VOLUME_MUTE:   return ui_bar_has_audio();
        default:                return 1;
    }
}

HMENU ui_menu_build(void)
{
    /* A shortcut menu, not a menu bar: TrackPopupMenu displays menus, submenus
       and shortcut menus, but never a menu bar. */
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        util_set_error("could not create the context menu (error %lu)",
                       (unsigned long)GetLastError());
        return NULL;
    }

    const Config* c = config();

    /* In enum order: every bound command, plus the key-less actions the media
       allows. The id is the command, offset by MENU_COMMAND_BASE so a menu click
       is distinguishable from a button click. */
    for (int cmd = 1; cmd < CMD_COUNT; ++cmd) {
        const wchar_t* text = menu_label((Command)cmd);
        if (!text) continue;
        if (c->bindings[cmd] == 0 && !menu_action_possible((Command)cmd)) continue;

        if (!AppendMenuW(menu, MF_STRING, (UINT_PTR)(MENU_COMMAND_BASE + cmd), text)) {
            char* utf8 = heap_dup_w(text);
            util_set_error("could not add the menu entry \"%s\" (error %lu)",
                           utf8, (unsigned long)GetLastError());
            free(utf8);
        }
    }

    return menu;
}

static char* menu_item_text(HMENU menu, int index)
{
    /* GetMenuStringW copies at most one character fewer than the buffer it is
       handed, so a result of cap-1 means the text may have been cut off: only a
       shorter one is the complete string. */
    size_t cap = 32;
    for (;;) {
        wchar_t* buf = (wchar_t*)heap_alloc_zero((cap + 1) * sizeof(wchar_t));
        if (!buf) return NULL;

        int n = GetMenuStringW(menu, (UINT)index, buf, (int)cap, MF_BYPOSITION);
        if (n < 0 || (size_t)n < cap - 1) {
            char* utf8 = heap_dup_w(buf);
            free(buf);
            return utf8 ? utf8 : heap_strdup("");
        }
        free(buf);
        cap *= 2;
    }
}

int ui_menu_item_count(void)
{
    HMENU menu = ui_menu_build();
    if (!menu) return 0;
    int n = GetMenuItemCount(menu);
    DestroyMenu(menu);
    return n < 0 ? 0 : n;
}

static char* g_item_text = NULL;   /* owned here; replaced on every query */

const char* ui_menu_item_text(int index)
{
    HMENU menu = ui_menu_build();
    if (!menu) return "";

    free(g_item_text);
    g_item_text = menu_item_text(menu, index);
    DestroyMenu(menu);
    return g_item_text ? g_item_text : "";
}

int ui_menu_item_command(int index)
{
    HMENU menu = ui_menu_build();
    if (!menu) return CMD_NONE;

    UINT_PTR id = (UINT_PTR)GetMenuItemID(menu, index);
    DestroyMenu(menu);

    if (id < (UINT_PTR)MENU_COMMAND_BASE) return CMD_NONE;
    int cmd = (int)id - MENU_COMMAND_BASE;
    return (cmd > 0 && cmd < CMD_COUNT) ? cmd : CMD_NONE;
}

static int g_show_count = 0;

int ui_menu_show_count(void) { return g_show_count; }

void ui_menu_show(int x, int y)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;

    g_show_count++;

    HMENU menu = ui_menu_build();
    if (!menu) return;

    if (selftest_mode()) {
        /* The harness never shows the window, so no popup is drawn; the menu
           was still built, and its contents are what the tests inspect. */
        DestroyMenu(menu);
        return;
    }

    /* (x, y) are client coordinates; TrackPopupMenu wants screen coordinates. */
    POINT pt;
    pt.x = x;
    pt.y = y;
    ClientToScreen(hwnd, &pt);

    /* TPM_RIGHTBUTTON: the menu was opened with the right button, so the right
       button is what picks an item. */
    if (!TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON,
                        pt.x, pt.y, 0, hwnd, NULL)) {
        util_set_error("could not display the context menu (error %lu)",
                       (unsigned long)GetLastError());
    }
    DestroyMenu(menu);
}

/* Post exactly the WM_COMMAND the system would send when that item is clicked. */
int ui_menu_invoke(int index)
{
    int cmd = ui_menu_item_command(index);
    if (cmd == CMD_NONE) return 0;

    HWND hwnd = window_handle();
    if (!hwnd) return 0;

    PostMessageW(hwnd, WM_COMMAND,
                 (WPARAM)(MENU_COMMAND_BASE + cmd),
                 (LPARAM)0);
    input_pump();
    return 1;
}

void ui_menu_shutdown(void)
{
    free(g_item_text);
    g_item_text = NULL;
    g_show_count = 0;
}
