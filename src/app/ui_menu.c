#include "definc.h"
//

#include "ui_menu.h"

#include <string.h>
#include "config.h"
#include "input.h"
#include "ui_bar.h"
#include "icons.h"
#include "window.h"
#include "util.h"
#include "stubs.h"   /* selftest_mode() */
#include "media.h"
#include "vieworder.h"

/* --------------------------------------------------------------------------
   The right-click menu. Every command with a key binding gets an entry, so the
   menu and the keys are the same list by construction. Actions that exist only
   in the UI (volume, settings) are added when the media on screen can use them.
   Commands belonging to a dialog that is not open - the rename popup's
   Confirm/Cancel - have no label and never appear here.

   Entries are MF_OWNERDRAW: each one shows the glyph of its command followed by
   the command name. The item's id is the command (offset by MENU_COMMAND_BASE)
   and its lpNewItem is the command too, so the drawing code never needs the
   system's copy of the text. An entry the current state cannot use is MF_GRAYED:
    the system refuses the click and the entry is painted dimmed.
   -------------------------------------------------------------------------- */

/* Logical sizes of an owner-drawn menu entry. */
#define MENU_ICON_LOGICAL      20
#define MENU_ITEM_PAD_LOGICAL  4
#define MENU_LEFT_LOGICAL      8
#define MENU_GAP_LOGICAL       8
#define MENU_RIGHT_LOGICAL     8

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
        case CMD_PREV_FRAME:        return L"Previous frame";
        case CMD_NEXT_FRAME:        return L"Next frame";
        case CMD_VOLUME_UP:         return L"Volume up";
        case CMD_VOLUME_DOWN:       return L"Volume down";
        case CMD_VOLUME_MUTE:       return L"Mute / unmute";
        case CMD_SETTINGS:          return L"Settings...";
        case CMD_OPEN_EXTERNALLY:   return L"Open in default program";
        case CMD_COPY_FILENAME:     return L"Copy filename";
        case CMD_CLOSE_APP:         return L"Close";
        default:                    return NULL;
    }
}

/* An entry is on the menu only when the media on screen can carry the action. */
static bool menu_action_shown(Command cmd)
{
    switch (cmd) {
        case CMD_PLAY_PAUSE:        return ui_bar_playable();
        case CMD_PREV_FRAME:
        case CMD_NEXT_FRAME:        return media_is_animated();
        case CMD_VOLUME_UP:
        case CMD_VOLUME_DOWN:
        case CMD_VOLUME_MUTE:  return ui_bar_has_audio();
        default:               return true;
    }
}

/* An entry that is on the menu is clickable only when the current state can
   carry it: no neighbour, no fullscreen to leave, nothing on screen to pan or
   zoom. Opening a file externally, revealing it in Explorer, renaming it and
   copying its name need only the file, not a decoded item. */
static bool menu_action_clickable(Command cmd)
{
    bool viewable = media_can_display();

    switch (cmd) {
        case CMD_PREV:            return vo_has_prev();
        case CMD_NEXT:            return vo_has_next();
        case CMD_EXIT_FULLSCREEN: return window_is_fullscreen();
        case CMD_ZOOM_CYCLE:
        case CMD_ZOOM_IN:
        case CMD_ZOOM_OUT:        return viewable && media_kind() != KIND_TEXT;
        case CMD_PAN_LEFT:
        case CMD_PAN_RIGHT:
        case CMD_PAN_UP:
        case CMD_PAN_DOWN:        return viewable;
        case CMD_OPEN_EXTERNALLY:
        case CMD_SHOW_IN_EXPLORER:
        case CMD_RENAME:
        case CMD_COPY_FILENAME:   return media_current_path() != NULL;
        default:                  return true;
    }
}

/* The font the entries are lettered in: config ui-font at the window's DPI. */
static HFONT g_menu_font      = NULL;
static int   g_menu_font_size = 0;

static HFONT menu_font(void)
{
    int size = dpi_scale(config()->ui_font_size, window_dpi());
    if (g_menu_font && g_menu_font_size == size) return g_menu_font;

    if (g_menu_font) DeleteObject(g_menu_font);

    const char* name = config()->ui_font_name ? config()->ui_font_name : "Segoe UI";
    wchar_t* wide = wide_from_utf8(name);
    g_menu_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                              wide ? wide : L"Segoe UI");
    free(wide);

    g_menu_font_size = size;
    return g_menu_font;
}

/* The size an entry needs: the glyph plus padding, wide enough for the label. */
static bool menu_item_size(Command cmd, int* out_w, int* out_h)
{
    const wchar_t* text = menu_label(cmd);
    int dpi = (int)window_dpi();

    int gs = dpi_scale(MENU_ICON_LOGICAL, dpi);
    if (gs < 1) gs = 1;

    int tw = 0;
    if (text) {
        HDC dc = CreateCompatibleDC(NULL);
        if (dc) {
            HFONT old = SelectObject(dc, menu_font());
            SIZE sz;
            if (GetTextExtentPoint32W(dc, text, (int)wcslen(text), &sz)) tw = sz.cx;
            if (old) SelectObject(dc, old);
            DeleteDC(dc);
        }
    }

    *out_w = dpi_scale(MENU_LEFT_LOGICAL, dpi) + gs +
             dpi_scale(MENU_GAP_LOGICAL, dpi) + tw +
             dpi_scale(MENU_RIGHT_LOGICAL, dpi);
    *out_h = gs + 2 * dpi_scale(MENU_ITEM_PAD_LOGICAL, dpi);
    return true;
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

    /* In enum order: every command the media on screen can carry, bound or not.
       The id is the command, offset by MENU_COMMAND_BASE so a menu click is
       distinguishable from a button click. */
    for (Command cmd = 1; cmd < CMD_COUNT; ++cmd) {
        const wchar_t* text = menu_label(cmd);
        if (!text) continue;
        if (!menu_action_shown(cmd)) continue;

        /* MF_OWNERDRAW: lpNewItem is application data, here the command itself.
           MF_GRAYED marks an entry the current state cannot carry. */
        UINT flags = MF_OWNERDRAW;
        if (!menu_action_clickable(cmd)) flags |= MF_GRAYED;

        if (!AppendMenuW(menu, flags, (UINT_PTR)(MENU_COMMAND_BASE + cmd),
                         (LPCWSTR)(UINT_PTR)cmd)) {
            char* utf8 = heap_dup_w(text);
            util_set_error("could not add the menu entry \"%s\" (error %lu)",
                           utf8, (unsigned long)GetLastError());
            free(utf8);
        }
    }

    return menu;
}

int test_ui_menu_item_count(void)
{
    HMENU menu = ui_menu_build();
    if (!menu) return 0;
    int n = GetMenuItemCount(menu);
    DestroyMenu(menu);
    return n < 0 ? 0 : n;
}

/* Labels are short compile-time strings, so a fixed buffer is enough. */
const char* test_ui_menu_item_text(int index)
{
    static char text[64];
    const wchar_t* label = menu_label(test_ui_menu_item_command(index));
    if (!label) return "";
    WideCharToMultiByte(CP_UTF8, 0, label, -1, text, (int)sizeof(text), NULL, NULL);
    return text;
}

Command test_ui_menu_item_command(int index)
{
    HMENU menu = ui_menu_build();
    if (!menu) return CMD_NONE;

    UINT_PTR id = (UINT_PTR)GetMenuItemID(menu, index);
    DestroyMenu(menu);

    if (id < (UINT_PTR)MENU_COMMAND_BASE) return CMD_NONE;
    Command cmd = (Command)((int)id - MENU_COMMAND_BASE);
    return (cmd > 0 && cmd < CMD_COUNT) ? cmd : CMD_NONE;
}

/* true when entry `index` is on the menu and its command can run right now. */
bool test_ui_menu_item_enabled(int index)
{
    Command cmd = test_ui_menu_item_command(index);
    if (cmd == CMD_NONE) return false;
    return menu_action_shown(cmd) && menu_action_clickable(cmd);
}

static int colour_luminance(COLORREF c)
{
    return ((c & 0xFF) * 114 + ((c >> 8) & 0xFF) * 587 + ((c >> 16) & 0xFF) * 299) / 1000;
}

static COLORREF mix_colors(COLORREF a, COLORREF b, int percent_b)
{
    int ar = (int)(a & 0xFF), ag = (int)((a >> 8) & 0xFF), ab = (int)((a >> 16) & 0xFF);
    int br = (int)(b & 0xFF), bg = (int)((b >> 8) & 0xFF), bb = (int)((b >> 16) & 0xFF);
    return RGB((ar * (100 - percent_b) + br * percent_b) / 100,
               (ag * (100 - percent_b) + bg * percent_b) / 100,
               (ab * (100 - percent_b) + bb * percent_b) / 100);
}

/* WM_MEASUREITEM: the system asks for the size of an owner-drawn entry. */
void ui_menu_measure_item(MEASUREITEMSTRUCT* mis)
{
    if (!mis) return;
    Command cmd = (Command)((int)mis->itemID - MENU_COMMAND_BASE);
    int w = 0, h = 0;
    if (menu_item_size(cmd, &w, &h)) {
        mis->itemWidth  = (size_t)w;
        mis->itemHeight = (size_t)h;
    }
}

/* WM_DRAWITEM for one entry: the command's glyph, then the command name. */
void ui_menu_draw_item(const DRAWITEMSTRUCT* dis)
{
    if (!dis || dis->hDC == NULL) return;

    Command cmd = (Command)((int)dis->itemID - MENU_COMMAND_BASE);
    if (cmd <= 0 || cmd >= CMD_COUNT) return;

    RECT r = dis->rcItem;
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return;

    COLORREF bg = GetSysColor(COLOR_MENU);
    if (dis->itemState & ODS_SELECTED)
        bg = mix_colors(bg, GetSysColor(COLOR_HIGHLIGHT), 40);

    HBRUSH br = CreateSolidBrush(bg);
    FillRect(dis->hDC, &r, br);
    DeleteObject(br);

    COLORREF ink = GetSysColor(COLOR_MENUTEXT);
    if (colour_luminance(bg) >= 128 && colour_luminance(ink) >= 192) ink = RGB(0, 0, 0);
    if (colour_luminance(bg) <  128 && colour_luminance(ink) <  128) ink = RGB(255, 255, 255);
    /* A greyed entry is drawn dimmed towards the menu background. */
    if (dis->itemState & ODS_DISABLED) ink = mix_colors(ink, bg, DISABLED_INK_DIM);

    int dpi = (int)window_dpi();
    int gs = dpi_scale(MENU_ICON_LOGICAL, dpi);
    if (gs > h) gs = h;

    if (gs > 0)
        icon_draw(dis->hDC, cmd,
                  r.left + dpi_scale(MENU_LEFT_LOGICAL, dpi),
                  r.top + (h - gs) / 2, gs,
                  (unsigned char)((ink >> 16) & 0xFF),
                  (unsigned char)((ink >> 8) & 0xFF),
                  (unsigned char)(ink & 0xFF));

    const wchar_t* text = menu_label(cmd);
    if (text) {
        HFONT old = SelectObject(dis->hDC, menu_font());
        SIZE sz;
        int ty = r.top + h / 2;
        if (GetTextExtentPoint32W(dis->hDC, text, (int)wcslen(text), &sz))
            ty = r.top + (h - sz.cy) / 2;

        SetTextColor(dis->hDC, ink);
        SetBkColor(dis->hDC, bg);
        TextOutW(dis->hDC,
                 r.left + dpi_scale(MENU_LEFT_LOGICAL, dpi) + gs +
                 dpi_scale(MENU_GAP_LOGICAL, dpi),
                 ty, text, (int)wcslen(text));
        if (old) SelectObject(dis->hDC, old);
    }

    if (dis->itemState & ODS_FOCUS) DrawFocusRect(dis->hDC, &r);
}

/* Where an entry's glyph sits inside that entry (device px, relative to the
   entry's rectangle). false when the entry has no room for one. */
bool test_ui_menu_item_glyph(int index, int* x, int* y, int* size)
{
    Command cmd = test_ui_menu_item_command(index);
    if (cmd == CMD_NONE) return false;

    int w = 0, h = 0;
    if (!menu_item_size(cmd, &w, &h)) return false;

    int gs = dpi_scale(MENU_ICON_LOGICAL, (int)window_dpi());
    if (gs <= 0) return false;
    if (x)    *x = dpi_scale(MENU_LEFT_LOGICAL, (int)window_dpi());
    if (y)    *y = (h - gs) / 2;
    if (size) *size = gs;
    return true;
}

static int g_show_count = 0;

int test_ui_menu_show_count(void) { return g_show_count; }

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

/* Post exactly the WM_COMMAND the system would send when that item is clicked.
   A greyed entry is not clicked: nothing is posted and the call returns false. */
bool test_ui_menu_invoke(int index)
{
    Command cmd = test_ui_menu_item_command(index);
    if (cmd == CMD_NONE || !menu_action_clickable(cmd)) return false;

    HWND hwnd = window_handle();
    if (!hwnd) return false;

    PostMessageW(hwnd, WM_COMMAND,
                 (WPARAM)(MENU_COMMAND_BASE + cmd),
                 (LPARAM)0);
    test_input_pump();
    return true;
}

void ui_menu_shutdown(void)
{
    if (g_menu_font) { DeleteObject(g_menu_font); g_menu_font = NULL; }
    g_menu_font_size = 0;
    g_show_count = 0;
}
