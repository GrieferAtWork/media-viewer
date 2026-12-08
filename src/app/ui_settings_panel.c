#include "ui_settings_priv.h"

#include "config.h"
#include "render.h"
#include "util.h"
#include "window.h"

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
    wc.lpszClassName = SETTINGS_PANEL_CLASS;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        util_set_error("could not register the settings page class");
        return false;
    }
    return true;
}

/* The width of the panel's scroll bar. A range is set temporarily so the bar
   exists and can be measured. */
int settings_panel_bar_width(SettingsWindow* s)
{
    app_assert(s != NULL);

    UINT dpi = GetDpiForWindow(s->_panel);
    if (s->_bar_w > 0 && s->_bar_dpi == (int)dpi) return s->_bar_w;

    SCROLLINFO si;
    si.cbSize = sizeof(si);
    si.fMask  = SIF_RANGE | SIF_PAGE;
    si.nMin   = 0;
    si.nMax   = 100;
    si.nPage  = 10;
    si.nPos   = 0;
    SetScrollInfo(s->_panel, SB_VERT, &si, TRUE);

    int w = 0;
    SCROLLBARINFO sbi;
    sbi.cbSize = sizeof(sbi);
    if (GetScrollBarInfo(s->_panel, OBJID_VSCROLL, &sbi) &&
        !(sbi.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)))
        w = sbi.rcScrollBar.right - sbi.rcScrollBar.left;

    si.nMax  = 0;
    si.nPage = 0;
    SetScrollInfo(s->_panel, SB_VERT, &si, TRUE);

    s->_bar_w   = w;
    s->_bar_dpi = (int)dpi;
    return w;
}

/* The panel's scroll bar in panel client coordinates. No rectangle when the
   page fits and the bar is not shown. */
bool settings_panel_bar_rect(const SettingsWindow* s, int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);

    SCROLLBARINFO sbi;
    sbi.cbSize = sizeof(sbi);
    if (!GetScrollBarInfo(s->_panel, OBJID_VSCROLL, &sbi)) return false;
    if (sbi.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)) return false;

    POINT tl = { sbi.rcScrollBar.left, sbi.rcScrollBar.top };
    POINT br = { sbi.rcScrollBar.right, sbi.rcScrollBar.bottom };
    if (!ScreenToClient(s->_panel, &tl) || !ScreenToClient(s->_panel, &br)) return false;

    *x = tl.x; *y = tl.y; *w = br.x - tl.x; *h = br.y - tl.y;
    return true;
}

/* The page background, the row labels, the section headings and the colour
   swatches. The scroll bar is part of the client area, so the fill stops in
   front of it. */
void settings_paint_panel(SettingsWindow* s, HDC dc, const RECT* area)
{
    RECT client;
    if (!GetClientRect(s->_panel, &client)) return;

    const Config* c = config();
    COLORREF ink = RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2]);

    RECT page = { 0, 0, client.right, client.bottom };
    int bx, by, bw, bh;
    if (settings_panel_bar_rect(s, &bx, &by, &bw, &bh) && bx < page.right)
        page.right = bx;

    RECT part = page;
    if (IntersectRect(&part, &part, area)) FillRect(dc, &part, s->_bg_brush);

    SetBkMode(dc, TRANSPARENT);
    IntersectClipRect(dc, page.left, page.top, page.right, page.bottom);

    for (int r = 0; r < s->_row_count; ++r) {
        const SettingsRow* row = &s->_rows[r];
        int ty = row->cy - s->_panel_y;
        if (ty >= page.bottom || ty + row->h <= page.top) continue;

        if (row->type == ROW_FILTER) {
            settings_draw_text(dc, "Filter",
                      (RECT){ s->_pad - s->_panel_x, ty, row->cx - s->_panel_x, ty + row->h },
                      s->_label_font, ink);
            continue;
        }
        if (row->type == ROW_SECTION) {
            settings_draw_text(dc, row->head,
                      (RECT){ s->_pad - s->_panel_x, ty, page.right, ty + row->h },
                      s->_head_font, ink);
            continue;
        }
        if (row->type != ROW_CONTROL) continue;

        const ConfigKey* key = &config_key_table(NULL)[row->key];
        settings_draw_text(dc, row->head,
                  (RECT){ s->_pad + s->_indent - s->_panel_x, ty, row->cx - s->_panel_x, ty + row->h },
                  (s->_tab == ALL_TAB && s->_changed[row->key]) ? s->_italic_font : s->_label_font,
                  ink);

        if (key->kind == CFG_COLOUR) {
            char* text = config_value_text(&s->_stage, key);
            int cr, cg, cb;
            if (settings_hex_to_rgb(text, &cr, &cg, &cb)) {
                HBRUSH br = CreateSolidBrush(RGB(cr, cg, cb));
                RECT sw = { row->sx - s->_panel_x, ty,
                            row->sx - s->_panel_x + row->sw, ty + row->sh };
                FillRect(dc, &sw, br);
                DeleteObject(br);
                FrameRect(dc, &sw, s->_band_brush);   /* dark swatches on a dark panel */
            }
            free(text);
        }
    }
}

static void panel_measure_item(SettingsWindow* s, MEASUREITEMSTRUCT* mis)
{
    UINT dpi = GetDpiForWindow(s->_panel);
    mis->itemHeight = dpi_scale(SET_EDIT_H, dpi);
    mis->itemWidth  = dpi_scale(SET_W_ENUM, dpi);

    /* A dropdown list is as wide as its longest option. The width of a key's
       list is measured once and kept: the system asks for every option. */
    int id = (int)mis->CtlID;
    if (id >= SET_ID_CONTROL && id < SET_ID_CONTROL + config_key_count()) {
        int ki = id - SET_ID_CONTROL;
        if (s->_list_w[ki] == 0) {
            const ConfigKey* key = &config_key_table(NULL)[ki];
            int widest = 0;
            HDC dc = GetDC(s->_panel);
            if (dc) {
                SelectObject(dc, s->_label_font);
                for (int i = 0; i < key->enum_count; ++i) {
                    wchar_t* wide = wide_from_utf8(key->enums[i]);
                    if (!wide) continue;
                    SIZE sz; GetTextExtentPoint32W(dc, wide, (int)wcslen(wide), &sz);
                    free(wide);
                    if (sz.cx > widest) widest = sz.cx;
                }
                ReleaseDC(s->_panel, dc);
            }
            s->_list_w[ki] = widest;
        }
        if (s->_list_w[ki] > (int)mis->itemWidth) mis->itemWidth = (UINT)s->_list_w[ki];
    }
}

LRESULT CALLBACK settings_panel_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    SettingsWindow* s = (SettingsWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!s) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;   /* WM_PAINT fills the page itself */

        case WM_PRINTCLIENT:
            /* WM_PRINT asks the page to draw itself into the given DC. */
            {
                RECT client;
                if (GetClientRect(hwnd, &client))
                    settings_paint_panel(s, (HDC)wp, &client);
            }
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            settings_paint_panel(s, ps.hdc, &ps.rcPaint);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_VSCROLL:
            switch (LOWORD(wp)) {
                case SB_LINEUP:        settings_set_scroll(s, s->_scroll_pos - dpi_scale(SET_ROW_H, GetDpiForWindow(hwnd))); break;
                case SB_LINEDOWN:      settings_set_scroll(s, s->_scroll_pos + dpi_scale(SET_ROW_H, GetDpiForWindow(hwnd))); break;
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
                                  settings_wheel_notches(wp) * dpi_scale(SET_ROW_H, GetDpiForWindow(hwnd)));
            return 0;

        case WM_COMMAND:
            return settings_command(s, wp, lp);

        case WM_DRAWITEM:
            settings_draw_item(s, (const DRAWITEMSTRUCT*)lp);
            return 0;

        case WM_MEASUREITEM:
            panel_measure_item(s, (MEASUREITEMSTRUCT*)lp);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
