#include "definc.h"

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
#include "transform.h"

/* --------------------------------------------------------------------------
   The right-click menu: every command with a label gets an entry, so the menu and
   the key bindings are the same list. Entries are MF_OWNERDRAW (glyph plus name)
   with id MENU_COMMAND_BASE + Command. A UIMenu is an instance the caller
   supplies. Greying and coverage: doc/rendering.md.
   -------------------------------------------------------------------------- */

/* Logical sizes of an owner-drawn menu entry. */
#define MENU_ICON_LOGICAL      20
#define MENU_ITEM_PAD_LOGICAL  4
#define MENU_LEFT_LOGICAL      8
#define MENU_GAP_LOGICAL       8
#define MENU_RIGHT_LOGICAL     8

/* The square drawn behind the glyph of a zoom rule that is in effect: `pad`
   logical px of clearance around the glyph, tinted `tint` percent towards the
   ink. */
#define MENU_ACTIVE_PAD_LOGICAL 2
#define MENU_ACTIVE_TINT        30

/* Labels are ASCII: every one is a static literal handed out as-is. */
const char* ui_menu_label(Command cmd)
{
    switch (cmd) {
        case CMD_PREV:              return "Previous";
        case CMD_NEXT:              return "Next";
        case CMD_TOGGLE_FULLSCREEN: return "Fullscreen";
        case CMD_ENTER_FULLSCREEN:  return "Enter fullscreen";
        case CMD_EXIT_FULLSCREEN:   return "Exit fullscreen";
        case CMD_RENAME:            return "Rename file";
        case CMD_SHOW_IN_EXPLORER:  return "Show in Explorer";
        case CMD_ZOOM_CYCLE:        return "Zoom: fit / fill / 100%";
        case CMD_ZOOM_AUTO:         return "Zoom: auto-fit";
        case CMD_ZOOM_FIT:          return "Zoom: fit";
        case CMD_ZOOM_FILL:         return "Zoom: fill";
        case CMD_ZOOM_HUNDRED:      return "Zoom: 100%";
        case CMD_ZOOM_IN:           return "Zoom in";
        case CMD_ZOOM_OUT:          return "Zoom out";
        case CMD_PAN_LEFT:          return "Pan left";
        case CMD_PAN_RIGHT:         return "Pan right";
        case CMD_PAN_UP:            return "Pan up";
        case CMD_PAN_DOWN:          return "Pan down";
        case CMD_PLAY_PAUSE:        return "Play / pause";
        case CMD_PREV_FRAME:        return "Previous frame";
        case CMD_NEXT_FRAME:        return "Next frame";
        case CMD_SEEK_BACK:         return "Seek back";
        case CMD_SEEK_FORWARD:      return "Seek forward";
        case CMD_VOLUME_UP:         return "Volume up";
        case CMD_VOLUME_DOWN:       return "Volume down";
        case CMD_VOLUME_MUTE:       return "Mute / unmute";
        case CMD_SETTINGS:          return "Settings...";
        case CMD_OPEN_EXTERNALLY:   return "Open in default program";
        case CMD_RELOAD:            return "Reload";
        case CMD_COPY_FILENAME:     return "Copy filename";
        case CMD_COPY_REFERENCE:    return "Copy reference";
        case CMD_MOVE_TO_TRASH:     return "Move to trash";
        case CMD_CLOSE_APP:         return "Close";
        default:                    return NULL;
    }
}

/* An entry is on the menu only when the media on screen can carry the action. */
static bool menu_action_shown(const UIMenu* m, Command cmd)
{
    switch (cmd) {
        case CMD_PLAY_PAUSE:        return ui_bar_playable(window_bar(m->_owner_window));
        case CMD_PREV_FRAME:
        case CMD_NEXT_FRAME:
        case CMD_SEEK_BACK:
        case CMD_SEEK_FORWARD: {
            Media* item = render_media(window_render(m->_owner_window));
            return item && media_is_animated(item);
        }
        case CMD_VOLUME_UP:
        case CMD_VOLUME_DOWN:
        case CMD_VOLUME_MUTE:  return ui_bar_has_audio(window_bar(m->_owner_window));
        default:               return true;
    }
}

/* An entry is clickable only when the current state carries it: no neighbour, no
   fullscreen to enter or leave, nothing on screen to pan or zoom. Reloading,
   opening a file externally, revealing it in Explorer, renaming it and copying its
   name need only the file. */
static bool menu_action_clickable(const UIMenu* m, Command cmd)
{
    Render* r = window_render(m->_owner_window);
    Media* item = render_media(r);
    bool viewable = item && media_can_display(item);

    switch (cmd) {
        case CMD_PREV:            return vo_has_prev(window_view_order(m->_owner_window));
        case CMD_NEXT:            return vo_has_next(window_view_order(m->_owner_window));
        case CMD_TOGGLE_FULLSCREEN: return true;
        case CMD_ENTER_FULLSCREEN:  return !window_is_fullscreen(m->_owner_window);
        case CMD_EXIT_FULLSCREEN:   return window_is_fullscreen(m->_owner_window);
        case CMD_ZOOM_CYCLE:
        case CMD_ZOOM_AUTO:
        case CMD_ZOOM_FIT:
        case CMD_ZOOM_FILL:
        case CMD_ZOOM_HUNDRED:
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

/* true when `cmd` is one of the four zoom rules and the media on screen is under
   exactly that rule. */
static bool menu_rule_is_active(const UIMenu* m, Command cmd)
{
    if (cmd < CMD_ZOOM_AUTO || cmd > CMD_ZOOM_HUNDRED) return false;

    Media* item = render_media(window_render(m->_owner_window));
    if (!item || !media_can_display(item)) return false;

    ZoomMode mode = transform_mode(media_view(item));
    switch (cmd) {
        case CMD_ZOOM_AUTO:    return mode == ZOOM_AUTO_FIT;
        case CMD_ZOOM_FIT:     return mode == ZOOM_FIT;
        case CMD_ZOOM_FILL:    return mode == ZOOM_FILL;
        case CMD_ZOOM_HUNDRED: return mode == ZOOM_HUNDRED;
        default:               return false;
    }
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
    const char* text = ui_menu_label(cmd);
    int dpi = menu_dpi(m);

    int gs = dpi_scale(MENU_ICON_LOGICAL, dpi);
    if (gs < 1) gs = 1;

    int tw = 0;
    if (text) {
        HDC dc = CreateCompatibleDC(NULL);
        if (dc) {
            HFONT old = SelectObject(dc, menu_font(m));
            SIZE sz;
            if (GetTextExtentPoint32A(dc, text, (int)strlen(text), &sz)) tw = sz.cx;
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
        char* why = win_error_text(GetLastError());
        util_set_error("could not create the context menu (error %s)", why);
        free(why);
        return NULL;
    }

    /* In enum order: every command the media on screen can carry, bound or not.
       The id is the command, offset by MENU_COMMAND_BASE so a menu click is
       distinguishable from a button click. */
    for (Command cmd = 1; cmd < CMD_COUNT; ++cmd) {
        const char* text = ui_menu_label(cmd);
        if (!text) continue;
        if (!menu_action_shown(m, cmd)) continue;

        /* MF_OWNERDRAW: lpNewItem is application data, here the command itself.
           MF_GRAYED marks an entry the current state cannot carry. */
        UINT flags = MF_OWNERDRAW;
        if (!menu_action_clickable(m, cmd)) flags |= MF_GRAYED;

        if (!AppendMenuW(menu, flags, (UINT_PTR)(MENU_COMMAND_BASE + cmd),
                         (LPCWSTR)(UINT_PTR)cmd)) {
            char* why = win_error_text(GetLastError());
            util_set_error("could not add the menu entry \"%s\" (error %s)", text, why);
            free(why);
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

    int gx = r.left + dpi_scale(MENU_LEFT_LOGICAL, dpi);
    int gy = r.top + (h - gs) / 2;

    /* The zoom rule the media on screen is under: its glyph sits on a square
       tinted towards the ink, so the four rule entries show which one is in
       effect. */
    if (menu_rule_is_active(m, cmd)) {
        int pad = dpi_scale(MENU_ACTIVE_PAD_LOGICAL, dpi);
        RECT face = { gx - pad, gy - pad, gx + gs + pad, gy + gs + pad };
        HBRUSH face_brush = CreateSolidBrush(mix_colors(bg, ink, MENU_ACTIVE_TINT));
        if (face_brush) {
            FillRect(dis->hDC, &face, face_brush);
            DeleteObject(face_brush);
        }
    }

    if (gs > 0)
        icon_draw(dis->hDC, cmd, gx, gy, gs,
                  (unsigned char)((ink >> 16) & 0xFF),
                  (unsigned char)((ink >> 8) & 0xFF),
                  (unsigned char)(ink & 0xFF));

    const char* text = ui_menu_label(cmd);
    if (text) {
        HFONT old = SelectObject(dis->hDC, menu_font(m));
        SIZE sz;
        int ty = r.top + h / 2;
        if (GetTextExtentPoint32A(dis->hDC, text, (int)strlen(text), &sz))
            ty = r.top + (h - sz.cy) / 2;

        SetTextColor(dis->hDC, ink);
        SetBkColor(dis->hDC, bg);
        TextOutA(dis->hDC,
                 r.left + dpi_scale(MENU_LEFT_LOGICAL, dpi) + gs +
                 dpi_scale(MENU_GAP_LOGICAL, dpi),
                 ty, text, (int)strlen(text));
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
        char* why = win_error_text(GetLastError());
        util_set_error("could not display the context menu (error %s)", why);
        free(why);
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

    const char* label = ui_menu_label(test_ui_menu_item_command(m, index));
    return label ? label : "";
}

/* true when entry `index` is on the menu and its command can run right now. */
bool test_ui_menu_item_enabled(UIMenu* m, int index)
{
    Command cmd = test_ui_menu_item_command(m, index);
    if (cmd == CMD_NONE) return false;
    return menu_action_shown(m, cmd) && menu_action_clickable(m, cmd);
}

/* true when entry `index` is a zoom rule the media on screen is under: its glyph
   is drawn on a tinted square. */
bool test_ui_menu_item_active(UIMenu* m, int index)
{
    Command cmd = test_ui_menu_item_command(m, index);
    return menu_rule_is_active(m, cmd);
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
