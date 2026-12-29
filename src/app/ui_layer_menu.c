#include "definc.h"
#include "application_windows.h"

#include "ui_layer_menu.h"

#include <string.h>
#include "window.h"
#include "config.h"
#include "util.h"
#include "icons.h"
#include "icon_ids.h"
#include "input.h"
#include "render.h"
#include "media.h"
#include "ui_bar.h"
#include "ui_menu.h"
#include "stubs.h"

/* --------------------------------------------------------------------------
 * The layer list the Layers button of the control bar opens: a pop-up window
 * owned by the main window, painted with one entry per layer of the media on
 * screen. It faces the centre of the window; the press that opened it is handed
 * to it, so the pointer can be dragged onto an entry and released there.
 * -------------------------------------------------------------------------- */

static LRESULT CALLBACK layer_menu_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

/* The entry the client point (x, y) falls on, -1 when it falls outside the list. */
static int menu_hit(const LayerMenu* m, int x, int y)
{
    if (!m->_hwnd || m->_count <= 0) return -1;
    if (x < m->_x || x >= m->_x + m->_w) return -1;
    if (y < m->_y || y >= m->_y + m->_h) return -1;

    int index = (y - m->_y) / m->_item_h;
    if (index < 0) index = 0;
    if (index >= m->_count) index = m->_count - 1;
    return index;
}

static void menu_repaint(LayerMenu* m)
{
    if (m->_hwnd) gle_warnif(!app_RedrawWindow(window_app(m->_owner_window), m->_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW));
}

/* The box the list takes and where it sits: its edge along the bar lines up with
 * the far edge of the button, its edge across the bar touches the pointer, and
 * it grows towards the centre of the window. */
static bool menu_place(LayerMenu* m, int press_x, int press_y)
{
    app_assert(m != NULL);

    int client_w = 0, client_h = 0;
    window_get_client_size(m->_owner_window, &client_w, &client_h);
    if (client_w < 1 || client_h < 1) return false;

    int bx = 0, by = 0, bw = 0, bh = 0;
    if (!ui_bar_control_box(window_bar(m->_owner_window), SLOT_LAYERS, &bx, &by, &bw, &bh))
        return false;

    UIMenu* menu = window_menu(m->_owner_window);
    int w = 0, h = 0;
    for (int i = 0; i < m->_count; ++i) {
        int ew = 0, eh = 0;
        if (!ui_menu_entry_size(menu, &m->_entries[i], &ew, &eh)) continue;
        if (ew > w) w = ew;
        h += eh;
    }
    if (m->_count > 0) m->_item_h = h / m->_count;
    if (w < 1 || h < 1) return false;

    const Config* cfg = window_config(m->_owner_window);
    bool from_end = (cfg->bar_align == BAR_ALIGN_END);

    if (cfg->bar_position == BAR_POS_TOP || cfg->bar_position == BAR_POS_BOTTOM) {
        m->_x = from_end ? bx : bx + bw - w;
        m->_y = (cfg->bar_position == BAR_POS_BOTTOM) ? press_y - h : press_y;
    } else {
        m->_y = from_end ? by : by + bh - h;
        m->_x = (cfg->bar_position == BAR_POS_LEFT) ? press_x : press_x - w;
    }

    /* Kept inside the client area when the client area is big enough for it. */
    if (w <= client_w) {
        if (m->_x < 0)            m->_x = 0;
        if (m->_x + w > client_w) m->_x = client_w - w;
    }
    if (h <= client_h) {
        if (m->_y < 0)            m->_y = 0;
        if (m->_y + h > client_h) m->_y = client_h - h;
    }

    m->_w = w;
    m->_h = h;
    return true;
}

/* The list is a pop-up window owned by the main window rather than a child of it:
 * the band is painted into the window's own client area, so a child window sitting
 * in that area is overpainted by it. The box is kept in client coordinates; the
 * window is placed in screen coordinates. */
static void menu_window_pos(LayerMenu* m)
{
    POINT origin = { m->_x, m->_y };
    gle_warnif(!app_ClientToScreen(window_app(m->_owner_window), window_handle(m->_owner_window), &origin));
    gle_warnif(!app_SetWindowPos(window_app(m->_owner_window), m->_hwnd, HWND_TOP, origin.x, origin.y, m->_w, m->_h, 0));
}

/* Re-read the entries of the media on screen. False when it has no layers. */
static bool menu_entries(LayerMenu* m)
{
    app_assert(m != NULL);

    Media* item = render_media(window_render(m->_owner_window));
    if (!item || media_layer_count(item) <= 0) return false;

    int count = 0;
    MenuEntry* entries = ui_menu_layer_entries(window_menu(m->_owner_window), &count);
    if (count <= 0) { menu_layout_free(entries, count); return false; }

    menu_layout_free(m->_entries, m->_count);
    m->_entries = entries;
    m->_count   = count;
    m->_media   = item;
    return true;
}

/* Rebuild the entries and the popup for the media on screen. */
static void menu_show(LayerMenu* m, int press_x, int press_y)
{
    app_assert(m != NULL);

    if (!menu_entries(m)) return;

    m->_hot        = -1;
    m->_anchor_x   = press_x;
    m->_anchor_y   = press_y;

    if (!menu_place(m, press_x, press_y)) {
        menu_layout_free(m->_entries, m->_count);
        m->_entries = NULL;
        m->_count   = 0;
        return;
    }

    if (m->_hwnd) {
        menu_window_pos(m);
    } else {
        wchar_t class_name[64];
        if (!app_GetClassNameW(window_app(m->_owner_window), window_handle(m->_owner_window), class_name, countof(class_name)))
            return;

        POINT origin = { m->_x, m->_y };
        gle_warnif(!app_ClientToScreen(window_app(m->_owner_window), window_handle(m->_owner_window), &origin));

        /* A pop-up window is its own window, so it is only shown where windows
         * are shown at all: the self-test keeps it off the screen. */
        DWORD style = WS_POPUP | (stubs_active() ? 0 : WS_VISIBLE);

        m->_hwnd = app_CreateWindowExW(window_app(m->_owner_window), 0, class_name, L"Layers", style,
                                   origin.x, origin.y, m->_w, m->_h,
                                   window_handle(m->_owner_window), NULL, NULL, NULL);
        if (!m->_hwnd) {
            char* why = win_error_text(GetLastError());
            util_set_error("could not open the layer list (error %s)", why);
            free(why);
            return;
        }
        gle_warnif(!app_SetWindowLongPtrW(window_app(m->_owner_window), m->_hwnd, GWLP_WNDPROC, (LONG_PTR)layer_menu_proc));
        gle_warnif(!app_SetWindowLongPtrW(window_app(m->_owner_window), m->_hwnd, GWLP_USERDATA, (LONG_PTR)m));
    }

    gle_warnif(!app_SetFocus(window_app(m->_owner_window), m->_hwnd));
    menu_repaint(m);
}

/* The entries follow the media: a different item on screen rebuilds the list. */
void layer_menu_sync(LayerMenu* m)
{
    app_assert(m != NULL);
    if (!m->_hwnd) return;
    if (render_media(window_render(m->_owner_window)) == m->_media) return;

    layer_menu_close(m);
    if (render_media(window_render(m->_owner_window))) menu_show(m, m->_anchor_x, m->_anchor_y);
}

/* Tear the list down; `give_back_focus` hands the focus to the owner window. */
static void menu_close(LayerMenu* menu, bool give_back_focus)
{
    if (menu->_hwnd) {
        HWND hwnd = menu->_hwnd;
        menu->_hwnd = NULL;                 /* the proc must not see events of a closing list */
        gle_warnif(!app_DestroyWindow(window_app(menu->_owner_window), hwnd));
    }
    menu_layout_free(menu->_entries, menu->_count);
    menu->_entries    = NULL;
    menu->_count      = 0;
    menu->_item_h     = 0;
    menu->_hot        = -1;
    menu->_press_open = false;
    menu->_media      = NULL;

    if (!give_back_focus) return;
    HWND parent = window_handle(menu->_owner_window);
    if (parent && app_GetFocus(window_app(menu->_owner_window)) != parent)
        gle_warnif(!app_SetFocus(window_app(menu->_owner_window), parent));
}

void layer_menu_init(LayerMenu* menu, Window* owner_window)
{
    app_assert(menu != NULL);
    app_assert(owner_window != NULL);

    memset(menu, 0, sizeof(*menu));
    menu->_owner_window = owner_window;
}

void layer_menu_fini(LayerMenu* menu)
{
    app_assert(menu != NULL);
    menu_close(menu, false);
    DBG_memset(menu, sizeof(LayerMenu));
}

bool layer_menu_is_open(const LayerMenu* menu)
{
    app_assert(menu != NULL);
    return menu->_hwnd != NULL;
}

void layer_menu_toggle(LayerMenu* menu, int press_x, int press_y, bool press_held)
{
    app_assert(menu != NULL);
    if (menu->_hwnd) { layer_menu_close(menu); return; }

    menu_show(menu, press_x, press_y);
    menu->_press_open = (menu->_hwnd != NULL) && press_held;
}

void layer_menu_close(LayerMenu* menu)
{
    app_assert(menu != NULL);
    menu_close(menu, true);
}

bool layer_menu_pointer_down(LayerMenu* menu, int x, int y)
{
    app_assert(menu != NULL);
    if (!menu->_hwnd) return false;

    layer_menu_sync(menu);
    if (!menu->_hwnd) return false;

    int hit = menu_hit(menu, x, y);
    if (hit < 0) { layer_menu_close(menu); return false; }

    menu->_hot = hit;
    menu_repaint(menu);
    return true;
}

bool layer_menu_pointer_up(LayerMenu* menu, int x, int y)
{
    app_assert(menu != NULL);
    if (!menu->_hwnd) return false;

    layer_menu_sync(menu);
    if (!menu->_hwnd) return false;

    int hit = menu_hit(menu, x, y);
    if (hit < 0) {
        /* A release on the button that opened the list leaves it standing; one
         * anywhere else is a click outside it. */
        int bx = 0, by = 0, bw = 0, bh = 0;
        if (ui_bar_control_box(window_bar(menu->_owner_window), SLOT_LAYERS, &bx, &by, &bw, &bh) &&
            x >= bx && x < bx + bw && y >= by && y < by + bh) {
            menu->_press_open = false;
            return false;
        }

        layer_menu_close(menu);
        return false;
    }

    /* The release of the press that opened the list ends it; a press started
     * while the list already stood only flips the entry it landed on. */
    bool opened_by_press = menu->_press_open;
    menu->_press_open = false;

    menu->_hot = hit;
    input_handle_command(menu->_owner_window, (int)(MENU_LAYER_ID_BASE + hit), BN_CLICKED);

    if (!opened_by_press) {
        if (menu_entries(menu)) {
            menu_repaint(menu);
            gle_warnif(!app_SetFocus(window_app(menu->_owner_window), menu->_hwnd));
        } else {
            layer_menu_close(menu);
        }
        return true;
    }

    layer_menu_close(menu);
    return true;
}

bool layer_menu_pointer_move(LayerMenu* menu, int x, int y)
{
    app_assert(menu != NULL);
    if (!menu->_hwnd) return false;

    layer_menu_sync(menu);
    if (!menu->_hwnd) return false;

    int hit = menu_hit(menu, x, y);
    if (hit == menu->_hot) return hit >= 0;

    menu->_hot = hit;
    menu_repaint(menu);
    return hit >= 0;
}

/* WM_PAINT and the pointer events of the popup window: its coordinates are
 * relative to itself, the client point is the list's box plus them. */
static LRESULT CALLBACK layer_menu_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    LayerMenu* menu = (LayerMenu*)app_GetWindowLongPtrW(mainthread_try_getapp(), hwnd, GWLP_USERDATA);
    if (!menu) return app_DefWindowProcW(mainthread_try_getapp(), hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = app_BeginPaint(window_app(menu->_owner_window), hwnd, &ps);
            if (dc) {
                int dpi = (int)window_dpi(menu->_owner_window);
                int gs  = dpi_scale(MENU_ICON_LOGICAL, dpi);
                if (gs > menu->_item_h) gs = menu->_item_h;
                if (gs < 1) gs = 1;

                COLORREF bg  = GetSysColor(COLOR_MENU);
                COLORREF ink = GetSysColor(COLOR_MENUTEXT);

                HFONT font = ui_menu_entry_font(window_menu(menu->_owner_window));
                HFONT old = font ? SelectObject(dc, font) : (HFONT)HGDI_ERROR;
                if (old == HGDI_ERROR) old = NULL;

                for (int i = 0; i < menu->_count; ++i) {
                    RECT r = { 0, i * menu->_item_h, menu->_w, (i + 1) * menu->_item_h };
                    COLORREF face = (i == menu->_hot) ? ui_menu_mix(bg, GetSysColor(COLOR_HIGHLIGHT), 40) : bg;

                    HBRUSH brush = CreateSolidBrush(face);
                    gle_warnif(!brush);
                    gle_warnif(!FillRect(dc, &r, brush));
                    gle_warnif(!DeleteObject(brush));

                    int gx = dpi_scale(MENU_LEFT_LOGICAL, dpi);
                    int gy = r.top + (menu->_item_h - gs) / 2;
                    int icon = menu->_entries[i].icon_id;
                    if (icon > 0) icon_draw_id(dc, icon, gx, gy, gs, ink);
                    if (menu->_entries[i].mark) icon_draw_layer_mark(dc, gx, gy, gs);

                    const char* text = menu->_entries[i].label;
                    if (text) {
                        gle_warnif(SetTextColor(dc, ink) == CLR_INVALID);
                        gle_warnif(SetBkColor(dc, face) == CLR_INVALID);
                        SIZE sz;
                        int ty = r.top + (menu->_item_h - gs) / 2;
                        if (GetTextExtentPoint32A(dc, text, (int)strlen(text), &sz))
                            ty = r.top + (menu->_item_h - sz.cy) / 2;
                        gle_warnif(!TextOutA(dc, gx + gs + dpi_scale(MENU_GAP_LOGICAL, dpi), ty,
                                            text, (int)strlen(text)));
                    }
                }

                if (old) gle_warnif(SelectObject(dc, old) == HGDI_ERROR);
            }
            app_EndPaint(window_app(menu->_owner_window), hwnd, &ps);
            return 0;
        }

        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            layer_menu_pointer_down(menu, menu->_x + LOWORD(lp), menu->_y + HIWORD(lp));
            return 0;

        case WM_LBUTTONUP:
            layer_menu_pointer_up(menu, menu->_x + LOWORD(lp), menu->_y + HIWORD(lp));
            return 0;

        case WM_MOUSEMOVE:
            layer_menu_pointer_move(menu, menu->_x + LOWORD(lp), menu->_y + HIWORD(lp));
            return 0;

        case WM_KEYDOWN:
            /* With the list focused the keys steer it: the cursor walks the
             * entries, Enter or Space flips the one it stands on. */
            if (wp == VK_ESCAPE) { layer_menu_close(menu); return 0; }
            if (wp == VK_UP || wp == VK_DOWN) {
                int next = menu->_hot < 0 ? 0 : menu->_hot + (wp == VK_UP ? -1 : 1);
                if (next < 0) next = 0;
                if (next >= menu->_count) next = menu->_count - 1;
                if (next != menu->_hot) { menu->_hot = next; menu_repaint(menu); }
                return 0;
            }
            if (wp == VK_RETURN || wp == VK_SPACE) {
                if (menu->_hot >= 0 && menu->_hot < menu->_count) {
                    input_handle_command(menu->_owner_window,
                                        (int)(MENU_LAYER_ID_BASE + menu->_hot), BN_CLICKED);
                    if (menu_entries(menu)) menu_repaint(menu);
                    else layer_menu_close(menu);
                }
                return 0;
            }
            return 0;

        default:
            return app_DefWindowProcW(window_app(menu->_owner_window), hwnd, msg, wp, lp);
    }
}

#ifndef WITHOUT_TESTS
HWND test_layer_menu_handle(LayerMenu* menu)
{
    app_assert(menu != NULL);
    return menu->_hwnd;
}

bool test_layer_menu_rect(LayerMenu* menu, int* x, int* y, int* w, int* h)
{
    app_assert(menu != NULL);
    if (!menu->_hwnd) return false;
    if (x) *x = menu->_x;
    if (y) *y = menu->_y;
    if (w) *w = menu->_w;
    if (h) *h = menu->_h;
    return true;
}

int test_layer_menu_entry_count(LayerMenu* menu)
{
    app_assert(menu != NULL);
    return menu->_count;
}

const char* test_layer_menu_entry_text(LayerMenu* menu, int index)
{
    app_assert(menu != NULL);
    if (index < 0 || index >= menu->_count) return "";
    return menu->_entries[index].label ? menu->_entries[index].label : "";
}

int test_layer_menu_entry_icon(LayerMenu* menu, int index)
{
    app_assert(menu != NULL);
    if (index < 0 || index >= menu->_count) return 0;
    return menu->_entries[index].icon_id;
}

bool test_layer_menu_entry_marked(LayerMenu* menu, int index)
{
    app_assert(menu != NULL);
    if (index < 0 || index >= menu->_count) return false;
    return menu->_entries[index].mark;
}

int test_layer_menu_hot_entry(LayerMenu* menu)
{
    app_assert(menu != NULL);
    return menu->_hot;
}
#endif // !WITHOUT_TESTS
