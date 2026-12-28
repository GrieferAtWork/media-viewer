#include "definc.h"
#include "application_windows.h"

#include "ui_menu.h"

#include <string.h>
#include "config.h"
#include "config_bindings.h"
#include "input.h"
#include "ui_bar.h"
#include "icons.h"
#include "icon_ids.h"
#include "window.h"
#include "util.h"
#include "stubs.h"   /* stubs_active() */
#include "media.h"
#include "render.h"
#include "vieworder.h"
#include "transform.h"
#include "split.h"
#include "menu_layout.h"

/* --------------------------------------------------------------------------
 * The right-click menu: its entries and their order come from the `menu-items`
 * config key (doc/config.md), so the layout is the one the user asked for.
 * Entries are MF_OWNERDRAW (glyph, name, and the key binding in a second
 * column) with id MENU_COMMAND_BASE + Command for a command, and
 * MENU_LABEL_ID_BASE + n for a label-only entry. Sub-menus are MF_POPUP items
 * whose id is the sub-menu handle, opened on hover or click; the layout writes
 * a command header again as the first entry of its own sub-menu. A UIMenu is an
 * instance the caller supplies.
 * Greying and coverage: doc/rendering.md.
 * -------------------------------------------------------------------------- */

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
        case CMD_LAYERS:            return "Layers";
        case CMD_RESET_LAYERS:      return "Reset layers";
        case CMD_AUTO_SEPARATOR:    return "Position the separator";
        case CMD_PLAY_PAUSE:        return "Play / pause";
        case CMD_PLAY:              return "Play";
        case CMD_PAUSE:             return "Pause";
        case CMD_PREV_FRAME:        return "Previous frame";
        case CMD_NEXT_FRAME:        return "Next frame";
        case CMD_SEEK_BACK:         return "Seek back";
        case CMD_SEEK_FORWARD:      return "Seek forward";
        case CMD_TIME_LABEL_MODE:   return "Time label: elapsed / left";
        case CMD_VOLUME_UP:         return "Volume up";
        case CMD_VOLUME_DOWN:       return "Volume down";
        case CMD_VOLUME_MUTE:       return "Mute / unmute";
        case CMD_RENAME_CONFIRM:    return "Confirm rename";
        case CMD_RENAME_CANCEL:     return "Cancel rename";
        case CMD_SETTINGS:          return "Settings...";
        case CMD_SETTINGS_CLOSE:    return "Close settings";
        case CMD_OPEN_EXTERNALLY:   return "Open in default program";
        case CMD_RELOAD:            return "Reload";
        case CMD_COPY_FILENAME:     return "Copy filename";
        case CMD_COPY_REFERENCE:    return "Copy reference";
        case CMD_MOVE_TO_TRASH:     return "Move to trash";
        case CMD_CLOSE_APP:         return "Close";
        case CMD_ABOUT:             return "About";
        case CMD_OPEN_MENU:         return "Open menu";
        default:                    return NULL;
    }
}

/* An entry is on the menu only when the media on screen can carry the action. */
static bool menu_action_shown(const UIMenu* m, Command cmd)
{
    switch (cmd) {
        case CMD_PLAY_PAUSE:        return ui_bar_playable(window_bar(m->_owner_window));
        case CMD_PLAY:
        case CMD_PAUSE:             return ui_bar_playable(window_bar(m->_owner_window));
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
        case CMD_LAYERS:
        case CMD_RESET_LAYERS: {
            Media* item = render_media(window_render(m->_owner_window));
            return item && media_layer_count(item) > 0;
        }
        default:               return true;
    }
}

/* An entry is clickable only when the current state carries it: no neighbour, no
 * fullscreen to enter or leave, nothing on screen to pan or zoom. Reloading,
 * opening a file externally, revealing it in Explorer, renaming it and copying its
 * name need only the file. */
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
        case CMD_AUTO_SEPARATOR:  return split_active(render_split(window_render(m->_owner_window)));
        /* Of the two playback entries, only the one the state calls for runs:
         * a running media has nothing to play, a stopped one nothing to pause. */
        case CMD_PLAY:            return ui_bar_playable(window_bar(m->_owner_window)) &&
                                     !ui_bar_playing(window_bar(m->_owner_window));
        case CMD_PAUSE:           return ui_bar_playing(window_bar(m->_owner_window));
        case CMD_OPEN_EXTERNALLY:
        case CMD_RELOAD:
        case CMD_SHOW_IN_EXPLORER:
        case CMD_RENAME:
        case CMD_COPY_FILENAME:
        case CMD_COPY_REFERENCE:
        case CMD_MOVE_TO_TRASH:   return item && media_current_path(item) != NULL;
        case CMD_RENAME_CONFIRM:
        case CMD_RENAME_CANCEL:   return false;
        case CMD_SETTINGS_CLOSE:  return false;
        default:                  return true;
    }
}

/* true when the current state can run the entry's action. */
static bool menu_action_usable(const UIMenu* m, Command cmd)
{
    if (cmd == CMD_NONE) return true;
    return menu_action_shown(m, cmd) && menu_action_clickable(m, cmd);
}

static int menu_dpi(const UIMenu* m)
{
    return (int)window_dpi(m->_owner_window);
}

/* The text an entry carries: the label written in the layout, otherwise the
 * command's own. */
static const char* menu_entry_label(const MenuEntry* e)
{
    if (e->label) return e->label;
    const char* own = ui_menu_label(e->cmd);
    return own ? own : "";
}

/* The glyph of an entry: the id written in the layout, otherwise the command's. */
static int menu_entry_icon(const MenuEntry* e)
{
    if (e->icon_id) return e->icon_id;
    return icon_id_for_command(e->cmd);
}

/* Lettering of a key trigger in the menu: every word capitalised, `_` shown as
 * a space ("Ctrl+Shift+F11"). The .ini text is untouched. */
static void titlecase_trigger(char* s)
{
    bool word_start = true;
    for (; *s; ++s) {
        if (*s == '_') *s = ' ';
        if (word_start && *s >= 'a' && *s <= 'z') *s = (char)(*s - 'a' + 'A');
        word_start = (*s == '+' || *s == ' ' || *s == ',');
    }
}

/* The command an entry is one half of: enter/exit fullscreen are the two
 * directions of the toggle, play/pause the two states of the flip. CMD_NONE for
 * every other command. */
static Command shortcut_pair_cmd(Command cmd)
{
    switch (cmd) {
        case CMD_ENTER_FULLSCREEN:
        case CMD_EXIT_FULLSCREEN: return CMD_TOGGLE_FULLSCREEN;
        case CMD_PLAY:
        case CMD_PAUSE:           return CMD_PLAY_PAUSE;
        default:                  return CMD_NONE;
    }
}

/* The key bindings of an entry, in a second column: its own command's triggers,
 * then those of the combined command it is one half of. Heap string, NULL when
 * there is no key trigger. */
static char* menu_entry_shortcut(const UIMenu* m, const MenuEntry* e)
{
    if (e->cmd == CMD_NONE) return NULL;

    const Config* c = window_config(m->_owner_window);
    const Command cmds[2] = { e->cmd, shortcut_pair_cmd(e->cmd) };

    Buf b;
    buf_init(&b);
    int shown = 0;

    for (int k = 0; k < 2; ++k) {
        if (cmds[k] == CMD_NONE) continue;

        const Binding* row = c->bindings[cmds[k]];
        for (int i = 0; i < c->binding_count[cmds[k]]; ++i) {
            if (row[i].kind != TRIG_KEY) continue;

            char* one = binding_trigger_text(&row[i]);
            if (!one) continue;
            titlecase_trigger(one);
            if (shown) buf_append_str(&b, ", ");
            buf_append_str(&b, one);
            free(one);
            ++shown;
        }
    }

    return shown ? buf_take(&b) : NULL;
}

/* true when `cmd` is one of the four zoom rules and the media on screen is under
 * exactly that rule. */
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
HFONT ui_menu_entry_font(UIMenu* m)
{
    int size = dpi_scale(window_config(m->_owner_window)->ui_font_size, (UINT)menu_dpi(m));
    if (m->_entry_font && m->_entry_font_size == size) return m->_entry_font;

    if (m->_entry_font) gle_warnif(!DeleteObject(m->_entry_font));

    const char* name = window_config(m->_owner_window)->ui_font_name ? window_config(m->_owner_window)->ui_font_name : "Segoe UI";
    wchar_t* wide = wide_from_utf8(name);
    m->_entry_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                 wide ? wide : L"Segoe UI");
    free(wide);

    m->_entry_font_size = size;
    return m->_entry_font;
}

static int menu_text_width(UIMenu* m, const char* text)
{
    if (!text || !*text) return 0;

    HDC dc = CreateCompatibleDC(NULL);
    if (!dc) return 0;

    int w = 0;
    HFONT old = SelectObject(dc, ui_menu_entry_font(m));
    gle_warnif(old == HGDI_ERROR);
    SIZE sz;
    if (GetTextExtentPoint32A(dc, text, (int)strlen(text), &sz)) w = sz.cx;
    if (old) gle_warnif(SelectObject(dc, old) == HGDI_ERROR);
    gle_warnif(!DeleteDC(dc));

    return w;
}

/* The width the system's sub-menu arrow takes at the right edge of an entry
 * that opens a sub-menu: 0 when it opens none. */
static int menu_arrow_px(UIMenu* m, const MenuEntry* e)
{
    if (!e->submenu) return 0;
    return dpi_scale(MENU_ARROW_LOGICAL, menu_dpi(m));
}

/* The size an entry needs: glyph, label, and the binding column when there is
 * one. */
bool ui_menu_entry_size(UIMenu* m, MenuEntry* e, int* out_w, int* out_h)
{
    int dpi = menu_dpi(m);

    int gs = dpi_scale(MENU_ICON_LOGICAL, dpi);
    if (gs < 1) gs = 1;

    int tw = menu_text_width(m, menu_entry_label(e));

    char* shortcut = menu_entry_shortcut(m, e);
    int sw = menu_text_width(m, shortcut);
    free(shortcut);

    *out_w = dpi_scale(MENU_LEFT_LOGICAL, dpi) + gs +
             dpi_scale(MENU_GAP_LOGICAL, dpi) + tw +
             (sw ? dpi_scale(MENU_SHORTCUT_GAP, dpi) + sw : 0) +
             menu_arrow_px(m, e) +
             dpi_scale(MENU_RIGHT_LOGICAL, dpi);
    *out_h = gs + 2 * dpi_scale(MENU_ITEM_PAD_LOGICAL, dpi);
    return true;
}

/* --------------------------------------------------------- building the popup */

static void node_register(UIMenu* m, MenuEntry* e, HMENU parent, UINT_PTR id, int position)
{
    if (m->_node_count == m->_node_cap) {
        int cap = m->_node_cap ? m->_node_cap * 2 : 32;
        MenuEntry** grown = (MenuEntry**)realloc(m->_nodes, (size_t)cap * sizeof(MenuEntry*));
        if (!grown) return;
        m->_nodes = grown;
        m->_node_cap = cap;
    }

    e->parent   = parent;
    e->position = position;
    e->item_id  = id;
    m->_nodes[m->_node_count++] = e;
}

/* The entries of the "Layers" sub-menu: one per layer of the media on screen,
 * in the order the file lists them. A painted layer carries the tick glyph; a
 * hidden one carries none. The name comes from the file, or from the layer's
 * position when the file gives none. */
MenuEntry* ui_menu_layer_entries(UIMenu* m, int* out_count)
{
    app_assert(m != NULL);
    app_assert(out_count != NULL);

    Media* item = render_media(window_render(m->_owner_window));
    int n = item ? media_layer_count(item) : 0;
    if (n <= 0) { *out_count = 0; return NULL; }

    MenuEntry* kids = (MenuEntry*)calloc((size_t)n, sizeof(MenuEntry));
    if (!kids) { util_set_error("out of memory while listing the layers");
                 *out_count = 0; return NULL; }

    for (int i = 0; i < n; ++i) {
        const char* name = media_layer_name(item, i);
        kids[i].label      = (name && name[0]) ? heap_strdup(name)
                                              : heap_format("Layer %d", i + 1);
        kids[i].icon_id    = media_layer_visible(item, i) ? CMD_ICON_LAYER_ON : 0;
        kids[i].mark       = media_layer_differs(item, i);
        kids[i].layer_index = i;
    }

    *out_count = n;
    return kids;
}

/* Append one level of the layout. An optional entry that the current state
 * cannot carry - and everything under it - is left out entirely. */
static HMENU menu_build_level(UIMenu* m, MenuEntry* entries, int count)
{
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not create the context menu (error %s)", why);
        free(why);
        return NULL;
    }

    for (int i = 0; i < count; ++i) {
        MenuEntry* e = &entries[i];

        if (e->spacer) {
            int pos = GetMenuItemCount(menu);
            if (AppendMenuW(menu, MF_SEPARATOR, 0, NULL)) node_register(m, e, menu, 0, pos);
            continue;
        }

        if (e->optional && !menu_action_usable(m, e->cmd)) continue;

        bool usable = menu_action_usable(m, e->cmd);

        HMENU sub = NULL;
        if (e->cmd == CMD_LAYERS && e->child_count == 0) {
            e->children    = ui_menu_layer_entries(m, &e->child_count);
            e->item_id     = 0;
            Media* layered = render_media(window_render(m->_owner_window));
            e->mark        = layered && media_layers_differ_from_file(layered);
        }
        if (e->child_count > 0) {
            sub = menu_build_level(m, e->children, e->child_count);
            e->submenu = sub;
        }

        UINT flags = MF_OWNERDRAW;
        if (!usable) flags |= MF_GRAYED;

        UINT_PTR id;
        if (sub) {
            /* MF_POPUP: the system needs the submenu handle as the item's id. */
            flags |= MF_POPUP;
            id = (UINT_PTR)sub;
        } else if (e->cmd != CMD_NONE) {
            id = (UINT_PTR)(MENU_COMMAND_BASE + e->cmd);
        } else if (e->layer_index >= 0) {
            id = (UINT_PTR)(MENU_LAYER_ID_BASE + e->layer_index);
        } else {
            id = (UINT_PTR)(MENU_LABEL_ID_BASE + m->_next_label_id++);
        }

        int pos = GetMenuItemCount(menu);
        if (!AppendMenuW(menu, flags, id, (LPCWSTR)(UINT_PTR)e)) {
            char* why = win_error_text(GetLastError());
            util_set_error("could not add the menu entry \"%s\" (error %s)",
                           menu_entry_label(e), why);
            free(why);
            continue;
        }

        node_register(m, e, menu, id, pos);
    }

    return menu;
}

/* A shortcut menu for the state right now. */
static HMENU menu_build(UIMenu* m)
{
    if (m->_layout) menu_layout_free(m->_layout, m->_layout_count);
    m->_layout = NULL;
    m->_layout_count = 0;

    char* why = NULL;
    m->_layout = menu_layout_parse(window_config(m->_owner_window)->menu_items, &m->_layout_count, &why);
    if (!m->_layout) {
        util_set_error("the menu layout \"%s\" is not usable: %s",
                       window_config(m->_owner_window)->menu_items ? window_config(m->_owner_window)->menu_items : "",
                       why ? why : "unreadable");
        free(why);
        m->_layout_count = 0;
    } else {
        free(why);
    }

    m->_next_label_id = 0;
    m->_node_count = 0;

    return menu_build_level(m, m->_layout, m->_layout_count);
}

/* The popup and every sub-menu it holds. */
static void menu_destroy(UIMenu* m)
{
    for (int i = 0; i < m->_node_count; ++i) {
        if (m->_nodes[i] && m->_nodes[i]->submenu) {
            gle_warnif(!DestroyMenu(m->_nodes[i]->submenu));
            m->_nodes[i]->submenu = NULL;
        }
    }
    if (m->_shortcut_menu) gle_warnif(!DestroyMenu(m->_shortcut_menu));
    m->_shortcut_menu = NULL;
}

/* The entry a menu position refers to, NULL for a separator-less gap. */
static MenuEntry* menu_node_by_id(UIMenu* m, UINT_PTR id)
{
    if (!id) return NULL;
    /* WM_DRAWITEM/WM_MEASUREITEM report the item id as a 32-bit value, so a
     * sub-menu handle is compared truncated. */
    for (int i = 0; i < m->_node_count; ++i)
        if ((UINT_PTR)(UINT)m->_nodes[i]->item_id == (UINT_PTR)(UINT)id) return m->_nodes[i];
    return NULL;
}

#ifndef WITHOUT_TESTS
static MenuEntry* menu_node_at(UIMenu* m, HMENU menu, int index)
{
    for (int i = 0; i < m->_node_count; ++i)
        if (m->_nodes[i]->parent == menu && m->_nodes[i]->position == index)
            return m->_nodes[i];
    return NULL;
}
#endif // !WITHOUT_TESTS

/* The entries follow the media on screen: the held menu is rebuilt whenever it
 * is looked at or shown. */
static HMENU menu_current(UIMenu* m)
{
    app_assert(m != NULL);
    menu_destroy(m);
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
    menu_destroy(menu);
    if (menu->_entry_font)    gle_warnif(!DeleteObject(menu->_entry_font));
    menu_layout_free(menu->_layout, menu->_layout_count);
    free(menu->_nodes);
    DBG_memset(menu, sizeof(UIMenu));
}

HMENU ui_menu_handle(UIMenu* m) { return menu_current(m); }

/* WM_MEASUREITEM: the system asks for the size of an owner-drawn entry. */
void ui_menu_measure_item(UIMenu* m, MEASUREITEMSTRUCT* mis)
{
    app_assert(m != NULL);
    app_assert(mis != NULL);

    MenuEntry* e = menu_node_by_id(m, (UINT_PTR)mis->itemID);
    if (!e) return;

    int w = 0, h = 0;
    if (ui_menu_entry_size(m, e, &w, &h)) {
        mis->itemWidth  = (size_t)w;
        mis->itemHeight = (size_t)h;
    }
}

static int colour_luminance(COLORREF c)
{
    return ((c & 0xFF) * 114 + ((c >> 8) & 0xFF) * 587 + ((c >> 16) & 0xFF) * 299) / 1000;
}

COLORREF ui_menu_mix(COLORREF a, COLORREF b, int percent_b)
{
    int ar = (int)(a & 0xFF), ag = (int)((a >> 8) & 0xFF), ab = (int)((a >> 16) & 0xFF);
    int br = (int)(b & 0xFF), bg = (int)((b >> 8) & 0xFF), bb = (int)((b >> 16) & 0xFF);
    return RGB((ar * (100 - percent_b) + br * percent_b) / 100,
               (ag * (100 - percent_b) + bg * percent_b) / 100,
               (ab * (100 - percent_b) + bb * percent_b) / 100);
}

/* WM_DRAWITEM for one entry: the glyph, the name, and the key binding of the
 * command right-aligned in the entry. */
void ui_menu_draw_item(UIMenu* m, const DRAWITEMSTRUCT* dis)
{
    app_assert(m != NULL);
    app_assert(dis != NULL);
    app_assert(dis->hDC != NULL);

    MenuEntry* e = menu_node_by_id(m, (UINT_PTR)dis->itemID);
    if (!e) return;

    RECT r = dis->rcItem;
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return;

    COLORREF bg = GetSysColor(COLOR_MENU);
    if (dis->itemState & ODS_SELECTED)
        bg = ui_menu_mix(bg, GetSysColor(COLOR_HIGHLIGHT), 40);

    HBRUSH br = CreateSolidBrush(bg);
    gle_warnif(!br);
    gle_warnif(!FillRect(dis->hDC, &r, br));
    gle_warnif(!DeleteObject(br));

    COLORREF ink = GetSysColor(COLOR_MENUTEXT);
    if (colour_luminance(bg) >= 128 && colour_luminance(ink) >= 192) ink = RGB(0, 0, 0);
    if (colour_luminance(bg) <  128 && colour_luminance(ink) <  128) ink = RGB(255, 255, 255);
    /* A greyed entry is drawn dimmed towards the menu background. */
    if (dis->itemState & ODS_DISABLED) ink = ui_menu_mix(ink, bg, DISABLED_INK_DIM);

    int dpi = menu_dpi(m);
    int gs = dpi_scale(MENU_ICON_LOGICAL, dpi);
    if (gs > h) gs = h;

    int gx = r.left + dpi_scale(MENU_LEFT_LOGICAL, dpi);
    int gy = r.top + (h - gs) / 2;

    /* The zoom rule the media on screen is under: its glyph sits on a square
     * tinted towards the ink, so the four rule entries show which one is in
     * effect. */
    if (menu_rule_is_active(m, e->cmd)) {
        int pad = dpi_scale(MENU_ACTIVE_PAD_LOGICAL, dpi);
        RECT face = { gx - pad, gy - pad, gx + gs + pad, gy + gs + pad };
        HBRUSH face_brush = CreateSolidBrush(ui_menu_mix(bg, ink, MENU_ACTIVE_TINT));
        if (face_brush) {
            gle_warnif(!FillRect(dis->hDC, &face, face_brush));
            gle_warnif(!DeleteObject(face_brush));
        }
    }

    int icon_id = menu_entry_icon(e);
    if (gs > 0 && icon_id > 0)
        icon_draw_id(dis->hDC, icon_id, gx, gy, gs, ink);
    if (gs > 0 && e->mark)
        icon_draw_layer_mark(dis->hDC, gx, gy, gs);

    int text_x = gx + gs + dpi_scale(MENU_GAP_LOGICAL, dpi);
    HFONT old = SelectObject(dis->hDC, ui_menu_entry_font(m));
    gle_warnif(old == HGDI_ERROR);

    const char* text = menu_entry_label(e);
    if (text) {
        SIZE sz;
        int ty = r.top + h / 2;
        if (GetTextExtentPoint32A(dis->hDC, text, (int)strlen(text), &sz))
            ty = r.top + (h - sz.cy) / 2;

        gle_warnif(SetTextColor(dis->hDC, ink) == CLR_INVALID);
        gle_warnif(SetBkColor(dis->hDC, bg) == CLR_INVALID);
        gle_warnif(!TextOutA(dis->hDC, text_x, ty, text, (int)strlen(text)));
    }

    char* shortcut = menu_entry_shortcut(m, e);
    if (shortcut) {
        SIZE sz;
        int ty = r.top + h / 2;
        if (GetTextExtentPoint32A(dis->hDC, shortcut, (int)strlen(shortcut), &sz))
            ty = r.top + (h - sz.cy) / 2;

        gle_warnif(SetTextColor(dis->hDC, ink) == CLR_INVALID);
        gle_warnif(SetBkColor(dis->hDC, bg) == CLR_INVALID);
        int right = r.right - dpi_scale(MENU_RIGHT_LOGICAL, dpi) - menu_arrow_px(m, e);
        gle_warnif(!TextOutA(dis->hDC, right - sz.cx, ty, shortcut, (int)strlen(shortcut)));
    }
    free(shortcut);

    if (old) gle_warnif(SelectObject(dis->hDC, old) == HGDI_ERROR);

    if (dis->itemState & ODS_FOCUS) DrawFocusRect(dis->hDC, &r);
}

void ui_menu_show(UIMenu* m, int x, int y)
{
    app_assert(m != NULL);
    app_assert(m->_owner_window != NULL);

#ifndef WITHOUT_TESTS
    m->_show_count++;
#endif // !WITHOUT_TESTS

    HMENU menu = menu_current(m);
    if (!menu) return;

    if (stubs_active()) {
        /* The harness never shows the window, so no popup is drawn; the menu
         * was still built, and its contents are what the tests inspect. */
        return;
    }

    /* (x, y) are client coordinates; TrackPopupMenu wants screen coordinates. */
    POINT pt;
    pt.x = x;
    pt.y = y;
    gle_warnif(!app_ClientToScreen(window_app(m->_owner_window), window_handle(m->_owner_window), &pt));

    /* TPM_RIGHTBUTTON: the menu was opened with the right button, so the right
     * button is what picks an item. */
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

int test_ui_menu_submenu_count(UIMenu* m, int index)
{
    return test_ui_menu_submenu_count_at(m, -1, index);
}

static MenuEntry* menu_entry_at(UIMenu* m, int parent, int index)
{
    HMENU menu = (parent < 0) ? m->_shortcut_menu
                              : ((m->_shortcut_menu && menu_node_at(m, m->_shortcut_menu, parent))
                                 ? menu_node_at(m, m->_shortcut_menu, parent)->submenu
                                 : NULL);
    if (!menu) return NULL;
    return menu_node_at(m, menu, index);
}

int test_ui_menu_submenu_count_at(UIMenu* m, int parent, int index)
{
    app_assert(m != NULL);

    MenuEntry* e = menu_entry_at(m, parent, index);
    if (!e || !e->submenu) return -1;

    int n = GetMenuItemCount(e->submenu);
    return n < 0 ? 0 : n;
}

Command test_ui_menu_item_command_at(UIMenu* m, int parent, int index)
{
    app_assert(m != NULL);
    MenuEntry* e = menu_entry_at(m, parent, index);
    return e ? e->cmd : CMD_NONE;
}

Command test_ui_menu_item_command(UIMenu* m, int index)
{
    return test_ui_menu_item_command_at(m, -1, index);
}

const char* test_ui_menu_item_text_at(UIMenu* m, int parent, int index)
{
    app_assert(m != NULL);
    MenuEntry* e = menu_entry_at(m, parent, index);
    return e ? menu_entry_label(e) : "";
}

const char* test_ui_menu_item_text(UIMenu* m, int index)
{
    return test_ui_menu_item_text_at(m, -1, index);
}

char* test_ui_menu_item_shortcut_at(UIMenu* m, int parent, int index)
{
    app_assert(m != NULL);
    MenuEntry* e = menu_entry_at(m, parent, index);
    return e ? menu_entry_shortcut(m, e) : NULL;
}

bool test_ui_menu_item_spacer_at(UIMenu* m, int parent, int index)
{
    app_assert(m != NULL);
    MenuEntry* e = menu_entry_at(m, parent, index);
    return e && e->spacer;
}

UINT_PTR test_ui_menu_item_id(UIMenu* m, int parent, int index)
{
    app_assert(m != NULL);
    MenuEntry* e = menu_entry_at(m, parent, index);
    return e ? e->item_id : 0;
}

bool test_ui_menu_item_spacer(UIMenu* m, int index)
{
    return test_ui_menu_item_spacer_at(m, -1, index);
}

int test_ui_menu_item_icon_at(UIMenu* m, int parent, int index)
{
    app_assert(m != NULL);
    MenuEntry* e = menu_entry_at(m, parent, index);
    return e ? menu_entry_icon(e) : 0;
}

bool test_ui_menu_item_mark_at(UIMenu* m, int parent, int index)
{
    app_assert(m != NULL);
    menu_current(m);
    MenuEntry* e = menu_entry_at(m, parent, index);
    return e && e->mark;
}

bool test_ui_menu_item_mark(UIMenu* m, int index)
{
    return test_ui_menu_item_mark_at(m, -1, index);
}

/* true when entry `index` opens a sub-menu. */
bool test_ui_menu_item_has_submenu_at(UIMenu* m, int parent, int index)
{
    app_assert(m != NULL);
    MenuEntry* e = menu_entry_at(m, parent, index);
    return e && e->submenu != NULL;
}

bool test_ui_menu_item_has_submenu(UIMenu* m, int index)
{
    return test_ui_menu_item_has_submenu_at(m, -1, index);
}

/* true when entry `index` is on the menu and its command can run right now. */
bool test_ui_menu_item_enabled_at(UIMenu* m, int parent, int index)
{
    MenuEntry* e = menu_entry_at(m, parent, index);
    if (!e || e->spacer) return false;
    return menu_action_usable(m, e->cmd);
}

bool test_ui_menu_item_enabled(UIMenu* m, int index)
{
    return test_ui_menu_item_enabled_at(m, -1, index);
}

/* true when entry `index` is a zoom rule the media on screen is under: its glyph
 * is drawn on a tinted square. */
bool test_ui_menu_item_active_at(UIMenu* m, int parent, int index)
{
    MenuEntry* e = menu_entry_at(m, parent, index);
    return e && menu_rule_is_active(m, e->cmd);
}

bool test_ui_menu_item_active(UIMenu* m, int index)
{
    return test_ui_menu_item_active_at(m, -1, index);
}

/* Where an entry's glyph sits inside that entry (device px, relative to the
 * entry's rectangle). false when the entry has no room for one. */
bool test_ui_menu_item_glyph_at(UIMenu* m, int parent, int index, int* x, int* y, int* size)
{
    app_assert(m != NULL);

    MenuEntry* e = menu_entry_at(m, parent, index);
    if (!e || menu_entry_icon(e) <= 0) return false;

    int w = 0, h = 0;
    if (!ui_menu_entry_size(m, e, &w, &h)) return false;

    int dpi = menu_dpi(m);
    int gs = dpi_scale(MENU_ICON_LOGICAL, dpi);
    if (gs <= 0) return false;
    if (x)    *x = dpi_scale(MENU_LEFT_LOGICAL, dpi);
    if (y)    *y = (h - gs) / 2;
    if (size) *size = gs;
    return true;
}

bool test_ui_menu_item_glyph(UIMenu* m, int index, int* x, int* y, int* size)
{
    return test_ui_menu_item_glyph_at(m, -1, index, x, y, size);
}

/* Post exactly the WM_COMMAND the system would send when that item is clicked.
 * A greyed entry is not clicked: nothing is posted and the call returns false. */
bool test_ui_menu_invoke_at(UIMenu* m, int parent, int index)
{
    app_assert(m != NULL);
    app_assert(m->_owner_window != NULL);

    MenuEntry* e = menu_entry_at(m, parent, index);
    if (!e || e->spacer) return false;
    if (e->submenu) return false;               /* a header: its id is the sub-menu handle */
    if (!menu_action_usable(m, e->cmd)) return false;

    if (e->layer_index >= 0) {
        gle_warnif(!app_PostMessageW(window_app(m->_owner_window), window_handle(m->_owner_window), WM_COMMAND,
                                 (WPARAM)(MENU_LAYER_ID_BASE + e->layer_index),
                                 (LPARAM)0));
        test_input_pump(m->_owner_window);
        return true;
    }

    if (e->cmd == CMD_NONE) return true;    /* a label-only entry: nothing runs */

    gle_warnif(!app_PostMessageW(window_app(m->_owner_window), window_handle(m->_owner_window), WM_COMMAND,
                             (WPARAM)(MENU_COMMAND_BASE + e->cmd),
                             (LPARAM)0));
    test_input_pump(m->_owner_window);
    return true;
}

bool test_ui_menu_invoke(UIMenu* m, int index)
{
    return test_ui_menu_invoke_at(m, -1, index);
}

/* Locate the entry that runs `cmd`: *out_parent is -1 for the top level,
 * otherwise the index of the header whose sub-menu holds it. A header carries
 * the command's label but runs nothing, so it is never the match. false when
 * the layout has no such entry. */
bool test_ui_menu_find(UIMenu* m, Command cmd, int* out_parent, int* out_index)
{
    app_assert(m != NULL);
    menu_current(m);

    if (!m->_shortcut_menu) return false;

    for (int i = 0; i < m->_node_count; ++i) {
        MenuEntry* e = m->_nodes[i];
        if (e->cmd != cmd || e->submenu) continue;
        if (e->parent == m->_shortcut_menu) {
            if (out_parent) *out_parent = -1;
            if (out_index)  *out_index  = e->position;
            return true;
        }
        for (int j = 0; j < m->_node_count; ++j) {
            MenuEntry* p = m->_nodes[j];
            if (p->submenu == e->parent) {
                if (out_parent) *out_parent = p->position;
                if (out_index)  *out_index  = e->position;
                return true;
            }
        }
        return false;   /* deeper than one level down */
    }
    return false;
}

/* The top-level header that owns the sub-menu of `cmd`, false when the layout
 * has no such header. *out_index is its position in the top level. */
bool test_ui_menu_header_of(UIMenu* m, Command cmd, int* out_index)
{
    app_assert(m != NULL);
    menu_current(m);

    for (int i = 0; i < m->_node_count; ++i) {
        MenuEntry* e = m->_nodes[i];
        if (e->cmd == cmd && e->submenu && e->parent == m->_shortcut_menu) {
            if (out_index) *out_index = e->position;
            return true;
        }
    }
    return false;
}

int test_ui_menu_show_count(UIMenu* m) { app_assert(m != NULL); return m->_show_count; }
#endif // !WITHOUT_TESTS
