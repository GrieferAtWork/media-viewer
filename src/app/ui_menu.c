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
#include "stubs.h"   /* stubs_active() */
#include "media.h"
#include "render.h"
#include "vieworder.h"

/* --------------------------------------------------------------------------
   The right-click menu. Every command with a key binding gets an entry, so the
   menu and the keys are the same list by construction. Actions that exist only
   in the UI (volume, settings) are added when the media on screen can use them.
   Commands belonging to a dialog that is not open - the rename popup's
   Confirm/Cancel - have no label and never appear here.

   Each menu is a UIMenu object: the shortcut menu, the font its entries are
   lettered in and the number of times it was opened belong to it. The caller
   supplies the storage: ui_menu_init() fills it, ui_menu_fini() releases what
   the instance holds.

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
        case CMD_RELOAD:            return L"Reload";
        case CMD_COPY_FILENAME:     return L"Copy filename";
        case CMD_COPY_REFERENCE:    return L"Copy reference";
        case CMD_MOVE_TO_TRASH:     return L"Move to trash";
        case CMD_CLOSE_APP:         return L"Close";
        default:                    return NULL;
    }
}

/* An entry is on the menu only when the media on screen can carry the action. */
static bool menu_action_shown(const UIMenu* m, Command cmd)
{
    switch (cmd) {
        case CMD_PLAY_PAUSE:        return ui_bar_playable(window_bar(m->_owner_window));
        case CMD_PREV_FRAME:
        case CMD_NEXT_FRAME: {
            Media* item = render_media(window_render(m->_owner_window));
            return item && media_is_animated(item);
        }
        case CMD_VOLUME_UP:
        case CMD_VOLUME_DOWN:
        case CMD_VOLUME_MUTE:  return ui_bar_has_audio(window_bar(m->_owner_window));
        default:               return true;
    }
}

/* An entry that is on the menu is clickable only when the current state can
   carry it: no neighbour, no fullscreen to leave, nothing on screen to pan or
   zoom. Reading the item again, opening a file externally, revealing it in
   Explorer, renaming it and copying its name need only the file, not a decoded
   item. */
static bool menu_action_clickable(const UIMenu* m, Command cmd)
{
    Render* r = window_render(m->_owner_window);
    Media* item = render_media(r);
    bool viewable = item && media_can_display(item);

    switch (cmd) {
        case CMD_PREV:            return vo_has_prev(window_view_order(m->_owner_window));
        case CMD_NEXT:            return vo_has_next(window_view_order(m->_owner_window));
        case CMD_EXIT_FULLSCREEN: return window_is_fullscreen(m->_owner_window);
        case CMD_ZOOM_CYCLE:
        case CMD_ZOOM_IN:
        case CMD_ZOOM_OUT:        return viewable && media_kind(item) != KIND_TEXT;
        case CMD_PAN_LEFT:
        case CMD_PAN_RIGHT:
        case CMD_PAN_UP:
        case CMD_PAN_DOWN:        return viewable;
        case CMD_OPEN_EXTERNALLY:
        case CMD_RELOAD:
        case CMD_SHOW_IN_EXPLORER:
        case CMD_RENAME:
        case CMD_COPY_FILENAME:
        case CMD_COPY_REFERENCE:
        case CMD_MOVE_TO_TRASH:   return item && media_current_path(item) != NULL;
        default:                  return true;
    }
}

static int menu_dpi(const UIMenu* m)
{
    return (int)window_dpi(m->_owner_window);
}

/* The font the entries are lettered in: config ui-font at the owner's DPI. */
static HFONT menu_font(UIMenu* m)
{
    int size = dpi_scale(config()->ui_font_size, (UINT)menu_dpi(m));
    if (m->_entry_font && m->_entry_font_size == size) return m->_entry_font;

    if (m->_entry_font) DeleteObject(m->_entry_font);

    const char* name = config()->ui_font_name ? config()->ui_font_name : "Segoe UI";
    wchar_t* wide = wide_from_utf8(name);
    m->_entry_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                          wide ? wide : L"Segoe UI");
    free(wide);

    m->_entry_font_size = size;
    return m->_entry_font;
}

/* The size an entry needs: the glyph plus padding, wide enough for the label. */
static bool menu_item_size(UIMenu* m, Command cmd, int* out_w, int* out_h)
{
    const wchar_t* text = menu_label(cmd);
    int dpi = menu_dpi(m);

    int gs = dpi_scale(MENU_ICON_LOGICAL, dpi);
    if (gs < 1) gs = 1;

    int tw = 0;
    if (text) {
        HDC dc = CreateCompatibleDC(NULL);
        if (dc) {
            HFONT old = SelectObject(dc, menu_font(m));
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

/* A shortcut menu for the state right now. A shortcut menu, not a menu bar:
   TrackPopupMenu displays menus, submenus and shortcut menus, but never a
   menu bar. */
static HMENU menu_build(UIMenu* m)
{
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
        if (!menu_action_shown(m, cmd)) continue;

        /* MF_OWNERDRAW: lpNewItem is application data, here the command itself.
           MF_GRAYED marks an entry the current state cannot carry. */
        UINT flags = MF_OWNERDRAW;
        if (!menu_action_clickable(m, cmd)) flags |= MF_GRAYED;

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

/* The entries follow the media on screen: the held menu is rebuilt whenever it
   is looked at or shown. */
static HMENU menu_current(UIMenu* m)
{
    app_assert(m != NULL);
    if (m->_shortcut_menu) DestroyMenu(m->_shortcut_menu);
    m->_shortcut_menu = menu_build(m);
    return m->_shortcut_menu;
}

void ui_menu_init(UIMenu* menu, Window* owner_window)
{
    app_assert(menu != NULL);
    app_assert(owner_window != NULL);

    memset(menu, 0, sizeof(*menu));
    menu->_owner_window = owner_window;
    menu->_shortcut_menu = menu_build(menu);
}

void ui_menu_fini(UIMenu* menu)
{
    app_assert(menu != NULL);
    if (menu->_shortcut_menu) DestroyMenu(menu->_shortcut_menu);
    if (menu->_entry_font)    DeleteObject(menu->_entry_font);
    DBG_memset(menu, sizeof(UIMenu));
}

HMENU ui_menu_handle(UIMenu* m) { return menu_current(m); }

/* WM_MEASUREITEM: the system asks for the size of an owner-drawn entry. */
void ui_menu_measure_item(UIMenu* m, MEASUREITEMSTRUCT* mis)
{
    app_assert(m != NULL);
    app_assert(mis != NULL);

    Command cmd = (Command)((int)mis->itemID - MENU_COMMAND_BASE);
    int w = 0, h = 0;
    if (menu_item_size(m, cmd, &w, &h)) {
        mis->itemWidth  = (size_t)w;
        mis->itemHeight = (size_t)h;
    }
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

/* WM_DRAWITEM for one entry: the command's glyph, then the command name. */
void ui_menu_draw_item(UIMenu* m, const DRAWITEMSTRUCT* dis)
{
    app_assert(m != NULL);
    app_assert(dis != NULL);
    app_assert(dis->hDC != NULL);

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

    int dpi = menu_dpi(m);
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
        HFONT old = SelectObject(dis->hDC, menu_font(m));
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

void ui_menu_show(UIMenu* m, int x, int y)
{
    app_assert(m != NULL);
    app_assert(m->_owner_window != NULL);

    m->_show_count++;

    HMENU menu = menu_current(m);
    if (!menu) return;

    if (stubs_active()) {
        /* The harness never shows the window, so no popup is drawn; the menu
           was still built, and its contents are what the tests inspect. */
        return;
    }

    /* (x, y) are client coordinates; TrackPopupMenu wants screen coordinates. */
    POINT pt;
    pt.x = x;
    pt.y = y;
    ClientToScreen(window_handle(m->_owner_window), &pt);

    /* TPM_RIGHTBUTTON: the menu was opened with the right button, so the right
       button is what picks an item. */
    if (!TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON,
                        pt.x, pt.y, 0, window_handle(m->_owner_window), NULL)) {
        util_set_error("could not display the context menu (error %lu)",
                       (unsigned long)GetLastError());
    }
}

#ifndef WITHOUT_TESTS
int test_ui_menu_item_count(UIMenu* m)
{
    HMENU menu = menu_current(m);
    if (!menu) return 0;
    int n = GetMenuItemCount(menu);
    return n < 0 ? 0 : n;
}

Command test_ui_menu_item_command(UIMenu* m, int index)
{
    HMENU menu = menu_current(m);
    if (!menu) return CMD_NONE;

    UINT_PTR id = (UINT_PTR)GetMenuItemID(menu, index);
    if (id < (UINT_PTR)MENU_COMMAND_BASE) return CMD_NONE;

    Command cmd = (Command)((int)id - MENU_COMMAND_BASE);
    return (cmd > 0 && cmd < CMD_COUNT) ? cmd : CMD_NONE;
}

const char* test_ui_menu_item_text(UIMenu* m, int index)
{
    app_assert(m != NULL);

    const wchar_t* label = menu_label(test_ui_menu_item_command(m, index));
    m->_label_scratch[0] = '\0';
    if (label)
        WideCharToMultiByte(CP_UTF8, 0, label, -1, m->_label_scratch,
                            (int)sizeof(m->_label_scratch), NULL, NULL);
    return m->_label_scratch;
}

/* true when entry `index` is on the menu and its command can run right now. */
bool test_ui_menu_item_enabled(UIMenu* m, int index)
{
    Command cmd = test_ui_menu_item_command(m, index);
    if (cmd == CMD_NONE) return false;
    return menu_action_shown(m, cmd) && menu_action_clickable(m, cmd);
}

/* Where an entry's glyph sits inside that entry (device px, relative to the
   entry's rectangle). false when the entry has no room for one. */
bool test_ui_menu_item_glyph(UIMenu* m, int index, int* x, int* y, int* size)
{
    app_assert(m != NULL);

    Command cmd = test_ui_menu_item_command(m, index);
    if (cmd == CMD_NONE) return false;

    int w = 0, h = 0;
    if (!menu_item_size(m, cmd, &w, &h)) return false;

    int dpi = menu_dpi(m);
    int gs = dpi_scale(MENU_ICON_LOGICAL, dpi);
    if (gs <= 0) return false;
    if (x)    *x = dpi_scale(MENU_LEFT_LOGICAL, dpi);
    if (y)    *y = (h - gs) / 2;
    if (size) *size = gs;
    return true;
}

/* Post exactly the WM_COMMAND the system would send when that item is clicked.
   A greyed entry is not clicked: nothing is posted and the call returns false. */
bool test_ui_menu_invoke(UIMenu* m, int index)
{
    app_assert(m != NULL);
    app_assert(m->_owner_window != NULL);
    Command cmd = test_ui_menu_item_command(m, index);
    if (cmd == CMD_NONE || !menu_action_clickable(m, cmd)) return false;

    PostMessageW(window_handle(m->_owner_window), WM_COMMAND,
                 (WPARAM)(MENU_COMMAND_BASE + cmd),
                 (LPARAM)0);
    test_input_pump(m->_owner_window);
    return true;
}

int test_ui_menu_show_count(UIMenu* m) { app_assert(m != NULL); return m->_show_count; }
#endif // !WITHOUT_TESTS
