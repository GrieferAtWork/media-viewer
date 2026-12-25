#include "../application_windows.h"
#include "ui_settings_priv.h"

#include "../config.h"
#include "../render.h"
#include "../util.h"
#include "../window.h"

/* --------------------------------------------------------------------------
   ui_settings_panel.c - the page: a child window of the settings window that
   owns the controls of the current tab, the standard WS_VSCROLL scroll bar and
   the row text.
   -------------------------------------------------------------------------- */

bool settings_panel_register(void)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = settings_panel_proc;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    gle_warnif(!wc.hCursor);
    wc.lpszClassName = SETTINGS_PANEL_CLASS;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        util_set_error("could not register the settings page class");
        return false;
    }
    return true;
}

/* The width of the panel's scroll bar: zero when the page fits and the system
   draws no bar. The scroll range must already be set for the bar to exist. */
int settings_panel_bar_width(SettingsWindow* s)
{
    app_assert(s != NULL);

    SCROLLBARINFO sbi;
    sbi.cbSize = sizeof(sbi);
    if (!app_GetScrollBarInfo(s->_app, s->_panel, OBJID_VSCROLL, &sbi)) return 0;
    if (sbi.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)) return 0;

    int w = sbi.rcScrollBar.right - sbi.rcScrollBar.left;
    return w > 0 ? w : 0;
}

/* The panel's scroll bar in panel client coordinates. No rectangle when the
   page fits and the bar is not shown. */
bool settings_panel_bar_rect(const SettingsWindow* s, int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);

    SCROLLBARINFO sbi;
    sbi.cbSize = sizeof(sbi);
    if (!app_GetScrollBarInfo(s->_app, s->_panel, OBJID_VSCROLL, &sbi)) return false;
    if (sbi.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)) return false;

    POINT tl = { sbi.rcScrollBar.left, sbi.rcScrollBar.top };
    POINT br = { sbi.rcScrollBar.right, sbi.rcScrollBar.bottom };
    if (!app_ScreenToClient(s->_app, s->_panel, &tl) || !app_ScreenToClient(s->_app, s->_panel, &br)) return false;

    *x = tl.x; *y = tl.y; *w = br.x - tl.x; *h = br.y - tl.y;
    return true;
}

/* The page background, the row labels, the section headings and the colour
   swatches. The scroll bar is part of the client area, so the fill stops in
   front of it. */
void settings_paint_panel(SettingsWindow* s, HDC dc, const RECT* area)
{
    perf_span(paint);

    RECT client;
    if (!app_GetClientRect(s->_app, s->_panel, &client)) return;

    const Config* c = app_config(s->_app);
    COLORREF ink = RGB(color_bgr_getr(c->text_fg),
                       color_bgr_getg(c->text_fg),
                       color_bgr_getb(c->text_fg));

    RECT page = { 0, 0, client.right, client.bottom };
    int bx, by, bw, bh;
    if (settings_panel_bar_rect(s, &bx, &by, &bw, &bh) && bx < page.right)
        page.right = bx;

    RECT part = page;
    if (IntersectRect(&part, &part, area)) gle_warnif(!FillRect(dc, &part, s->_bg_brush));

    gle_warnif(!SetBkMode(dc, TRANSPARENT));
    gle_warnif(!IntersectClipRect(dc, page.left, page.top, page.right, page.bottom));

    for (int r = 0; r < s->_row_count; ++r) {
        const SettingsRow* row = &s->_rows[r];
        int ty = row->y - s->_scroll_pos;
        if (ty >= page.bottom || ty + row->h <= page.top) continue;

        if (row->type == ROW_FILTER) {
            settings_draw_text(dc, "Filter",
                      (RECT){ 0, ty, row->x, ty + row->h },
                      s->_label_font, ink);
            continue;
        }
        if (row->type == ROW_SECTION) {
            settings_draw_text(dc, row->head,
                      (RECT){ 0, ty, page.right, ty + row->h },
                      s->_head_font, ink);
            continue;
        }
        if (row->type != ROW_CONTROL) continue;

        settings_draw_text(dc, row->head,
                  (RECT){ s->_indent, ty, row->x, ty + row->h },
                  (s->_tab == ALL_TAB && s->_ctl[row->key].changed) ? s->_italic_font : s->_label_font,
                  ink);
    }

    perf_span_end(paint, "settings page paint of %d rows", s->_row_count);
}

static LRESULT panel_button_color(SettingsWindow* s, HDC dc, HWND btn)
{
    const Config* c = app_config(s->_app);
    gle_warnif(SetTextColor(dc, RGB(color_bgr_getr(c->text_fg),
                                    color_bgr_getg(c->text_fg),
                                    color_bgr_getb(c->text_fg))) == CLR_INVALID);
    return (LRESULT)(INT_PTR)s->_bg_brush;
}

LRESULT CALLBACK settings_panel_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    Application* app = mainthread_try_getapp();
    SettingsWindow* s = (SettingsWindow*)app_GetWindowLongPtrW(app, hwnd, GWLP_USERDATA);
    if (!s) return app_DefWindowProcW(app, hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;   /* WM_PAINT fills the page itself */

        case WM_PRINTCLIENT:
            /* WM_PRINT asks the page to draw itself into the given DC. */
            {
                RECT client;
                if (app_GetClientRect(s->_app, hwnd, &client))
                    settings_paint_panel(s, (HDC)wp, &client);
            }
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            gle_warnif(!app_BeginPaint(s->_app, hwnd, &ps));
            settings_paint_panel(s, ps.hdc, &ps.rcPaint);
            app_EndPaint(s->_app, hwnd, &ps);
            return 0;
        }

        case WM_CTLCOLORBTN:
        case WM_CTLCOLORSTATIC:
            return panel_button_color(s, (HDC)wp, (HWND)lp);

        case WM_VSCROLL:
            /* A scroll-bar control reports its own movement to its owner: the
               up-down arrows of an int setting are such a control, and only the
               page's standard scroll bar (lParam NULL) scrolls the page. */
            if (lp) return 0;

            switch (LOWORD(wp)) {
                case SB_LINEUP:        settings_set_scroll(s, s->_scroll_pos - dpi_scale(SET_ROW_H, app_GetDpiForWindow(s->_app, hwnd))); break;
                case SB_LINEDOWN:      settings_set_scroll(s, s->_scroll_pos + dpi_scale(SET_ROW_H, app_GetDpiForWindow(s->_app, hwnd))); break;
                case SB_PAGEUP:        settings_set_scroll(s, s->_scroll_pos - s->_panel_h); break;
                case SB_PAGEDOWN:      settings_set_scroll(s, s->_scroll_pos + s->_panel_h); break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION:
                    /* The thumb's position is in the high word. */
                    settings_set_scroll(s, (int)HIWORD(wp));
                    break;
                default: break;
            }
            return 0;

        case WM_MOUSEWHEEL:
            settings_set_scroll(s, s->_scroll_pos -
                                  settings_wheel_notches(wp) * dpi_scale(SET_ROW_H, app_GetDpiForWindow(s->_app, hwnd)));
            return 0;

        case WM_COMMAND:
            return settings_command(s, wp, lp);

        case WM_DRAWITEM:
            settings_draw_item(s, (const DRAWITEMSTRUCT*)lp);
            return 0;
    }
    return app_DefWindowProcW(s->_app, hwnd, msg, wp, lp);
}
