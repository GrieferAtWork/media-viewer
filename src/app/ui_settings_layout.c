#include "ui_settings_priv.h"

#include "render.h"
#include "util.h"
#include "window.h"

/* --------------------------------------------------------------------------
   ui_settings_layout.c - the pages of the settings window: the tab strip, the
   section headings, one control per listed key, the "All settings" filter and
   the scroll range of the page window. Keys come from the config key table;
   nothing here is tied to a particular setting.
   -------------------------------------------------------------------------- */

static SettingsRow* find_row(SettingsWindow* s, int key_index)
{
    for (int r = 0; r < s->_row_count; ++r)
        if (s->_rows[r].type == ROW_CONTROL && s->_rows[r].key == key_index)
            return &s->_rows[r];
    return NULL;
}

/* The rectangle a control gets. A row outside the panel band is parked below
   the page: every child inside it takes part of its owner's clip region, and
   a filtered page has hundreds of children. */
static void control_rect(int x, int y, int w, int h, int band_top, int band_bottom,
                         int park_y, int* ox, int* oy, int* ow, int* oh)
{
    if (y < band_top || y >= band_bottom) { *ox = 0; *oy = park_y; *ow = w; *oh = h; return; }
    if (y + h > band_bottom) h = band_bottom - y;
    *ox = x; *oy = y; *ow = w; *oh = settings_larger(1, h);
}

/* One owner-drawn chip per trigger of a binding key; a chip removes its trigger. */
void settings_build_chips(SettingsWindow* s, int key_index, const SettingsRow* row)
{
    const ConfigKey* key = &config_key_table(NULL)[key_index];
    UINT dpi = GetDpiForWindow(s->_hwnd);

    for (int i = 0; i < MAX_BINDINGS_PER_COMMAND; ++i) {
        HWND old = s->_chip[key_index * MAX_BINDINGS_PER_COMMAND + i];
        if (old) { DestroyWindow(old); s->_chip[key_index * MAX_BINDINGS_PER_COMMAND + i] = NULL; }
    }

    RECT client;
    if (!GetClientRect(s->_hwnd, &client)) return;
    int edge = client.right - s->_pad - (s->_tab == ALL_TAB ? 2 * dpi_scale(SET_ICON_W, dpi) : 0);

    HDC dc = GetDC(s->_hwnd);
    SelectObject(dc, s->_label_font);
    int x = row->cx + row->cw + dpi_scale(8, dpi);
    int count = s->_stage.binding_count[key->slot];

    for (int i = 0; i < count; ++i) {
        char* trig = binding_trigger_text(&s->_stage.bindings[key->slot][i]);
        if (!trig) continue;

        wchar_t* label = wide_from_utf8(trig);
        if (!label) { free(trig); continue; }

        SIZE sz; GetTextExtentPoint32W(dc, label, (int)wcslen(label), &sz);
        int w = sz.cx + dpi_scale(16, dpi);
        if (x + w > edge) { free(label); free(trig); break; }

        wchar_t* text = (wchar_t*)heap_alloc_zero(sizeof(wchar_t) * (wcslen(label) + 3));
        if (text) { text[0] = L'\u00d7'; text[1] = L' '; lstrcpynW(text + 2, label, (int)wcslen(label) + 1); }
        free(label);

        int cx, cy, cw, ch;
        control_rect(x, row->cy, w, row->ch, s->_panel_top, s->_panel_top + s->_panel_h,
                     client.bottom + 1, &cx, &cy, &cw, &ch);

        HWND b = CreateWindowExW(0, L"BUTTON", text ? text : L"",
                                 WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                 cx - s->_panel_x, cy - s->_panel_y, cw, ch, s->_panel,
                                 (HMENU)(UINT_PTR)(SET_ID_CHIP + key_index * MAX_BINDINGS_PER_COMMAND + i),
                                 GetModuleHandleW(NULL), s);
        free(text);

        if (b) {
            s->_chip[key_index * MAX_BINDINGS_PER_COMMAND + i] = b;
            SendMessageW(b, WM_SETFONT, (WPARAM)s->_label_font, TRUE);
            x += w + dpi_scale(6, dpi);
        }
        free(trig);
    }
    ReleaseDC(s->_hwnd, dc);
}

/* ---------------------------------------------------------------- key selection */

static bool key_listed(const SettingsWindow* s, const ConfigKey* key)
{
    if (s->_tab == ALL_TAB) return settings_contains_ci(key->name, s->_filter_text);
    return key->tab && _stricmp(key->tab, g_tabs[s->_tab].id) == 0;
}

static int compare_names(const void* a, const void* b)
{
    const ConfigKey* table = config_key_table(NULL);
    return _stricmp(table[*(const int*)a].name, table[*(const int*)b].name);
}

/* ---------------------------------------------------------------- controls */

/* MoveWindow updates the owner's child clip region, which costs a pass over
   every child of the page: a control is only moved when its rectangle actually
   changed. Moves are deferred so the children are repositioned in one
   screen-refreshing cycle. */
static void place_control(SettingsWindow* s, HDWP* batch, HWND h, int x, int y, int w, int hh,
                          int band_top, int band_bottom, int park_y)
{
    if (!h) return;

    int tx, ty, tw, th;
    control_rect(x, y, w, hh, band_top, band_bottom, park_y, &tx, &ty, &tw, &th);

    RECT cur;
    if (GetWindowRect(h, &cur)) {
        POINT tl = { cur.left, cur.top };
        if (ScreenToClient(s->_panel, &tl) &&
            tl.x == tx - s->_panel_x && tl.y == ty - s->_panel_y &&
            (int)(cur.right - cur.left) == tw && (int)(cur.bottom - cur.top) == th)
            return;
    }

    if (!*batch) *batch = BeginDeferWindowPos(1);
    if (!*batch) { MoveWindow(h, tx - s->_panel_x, ty - s->_panel_y, tw, th, TRUE); return; }

    HDWP next = DeferWindowPos(*batch, h, NULL, tx - s->_panel_x, ty - s->_panel_y, tw, th,
                               SWP_NOZORDER);
    if (next) *batch = next;
    else      MoveWindow(h, tx - s->_panel_x, ty - s->_panel_y, tw, th, TRUE);
}

static HWND create_control(SettingsWindow* s, const ConfigKey* key, const SettingsRow* row,
                           const char* text)
{
    HMENU id = (HMENU)(UINT_PTR)(SET_ID_CONTROL + row->key);
    int px = row->px - s->_panel_x;
    int py = row->py - s->_panel_y;

    if (key->kind == CFG_BOOL) {
        HWND h = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                 px, py, row->pw, row->ph, s->_panel, id,
                                 GetModuleHandleW(NULL), s);
        if (h) {
            SendMessageW(h, BM_SETCHECK,
                         strcmp(text, "true") == 0 ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        return h;
    }

    if (key->kind == CFG_ENUM) {
        HWND h = CreateWindowExW(0, L"COMBOBOX", NULL,
                                 WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                                 px, py, row->pw, row->ph, s->_panel, id,
                                 GetModuleHandleW(NULL), s);
        if (h) {
            int sel = 0;
            for (int i = 0; i < key->enum_count; ++i) {
                wchar_t* wide = wide_from_utf8(key->enums[i]);
                if (wide) { SendMessageW(h, CB_ADDSTRING, 0, (WPARAM)wide); free(wide); }
                if (_stricmp(key->enums[i], text) == 0) sel = i;
            }
            SendMessageW(h, CB_SETCURSEL, sel, 0);
            SendMessageW(h, WM_SETFONT, (WPARAM)s->_label_font, TRUE);
        }
        return h;
    }

    DWORD style = WS_CHILD | WS_VISIBLE;
    if (key->kind == CFG_LAYOUT) style |= ES_MULTILINE | ES_WANTRETURN;
    if (key->kind == CFG_INT)    style |= ES_NUMBER;

    HWND h = CreateWindowExW(0, L"EDIT", L"", style,
                             px, py, row->pw, row->ph, s->_panel, id,
                             GetModuleHandleW(NULL), s);
    if (h) {
        settings_set_control_text(s, h, text);
        SendMessageW(h, WM_SETFONT, (WPARAM)s->_mono_font, TRUE);
    }
    return h;
}

/* ---------------------------------------------------------------- layout */

static void settings_layout_inner(SettingsWindow* s)
{
    app_assert(s != NULL);

    RECT client;
    if (!GetClientRect(s->_hwnd, &client)) return;
    int w = client.right - client.left;
    int h = client.bottom - client.top;
    if (w < 1 || h < 1) return;

    UINT dpi = GetDpiForWindow(s->_hwnd);
    const ConfigKey* table = config_key_table(NULL);
    int key_count = config_key_count();

#ifndef WITHOUT_TESTS
    perf_span(all);
#endif

    s->_pad       = dpi_scale(SET_PAD, dpi);
    s->_foot_h    = dpi_scale(SET_FOOT_H, dpi);

    int sel = (int)TabCtrl_GetCurSel(s->_tabs);
    if (sel >= 0 && sel < SETTINGS_TAB_COUNT) s->_tab = sel;

    /* The tab strip is a WC_TABCONTROL: the system sizes the tabs and wraps them
       into rows. Lay it out tall, measure the rows it used, then shrink to that
       height: a strip taller than its rows leaves the control's own tab line
       floating below the tabs. The rows only depend on the width and the font,
       so the measurement is repeated only when one of them changes. */
    int tab_row_h = dpi_scale(SET_TAB_H, dpi);
    if (s->_strip_w != w || s->_strip_dpi != (int)dpi) {
#ifndef WITHOUT_TESTS
        perf_span(strip);
#endif
        s->_strip_w   = w;
        s->_strip_dpi = (int)dpi;

        MoveWindow(s->_tabs, 0, 0, w, tab_row_h * 3, TRUE);

        int used = 0;
        for (int i = 0; i < SETTINGS_TAB_COUNT; ++i) {
            RECT ir;
            if (TabCtrl_GetItemRect(s->_tabs, i, &ir) && ir.bottom > used) used = (int)ir.bottom;
        }
        s->_tab_h = used > 0 ? used : tab_row_h;
        MoveWindow(s->_tabs, 0, 0, w, s->_tab_h, TRUE);
#ifndef WITHOUT_TESTS
        perf_span_end(strip, "tab strip measured: %d rows used, band %d px",
                     used, s->_tab_h);
#endif
    } else {
        /* The band and the control have to end at the same pixel: a strip left
           at another height shows a bar of band colour below the tab rows. */
        RECT tr;
        if (GetWindowRect(s->_tabs, &tr) && tr.bottom - tr.top != s->_tab_h)
            MoveWindow(s->_tabs, 0, 0, w, s->_tab_h, TRUE);
    }

    int scroll_w  = settings_panel_bar_width(s);
    if (scroll_w <= 0) scroll_w = dpi_scale(SET_SCROLL_W, dpi);
    int panel_w   = settings_larger(1, w - s->_pad - scroll_w);
    s->_panel_w   = panel_w;

    /* Options on a tab with sections sit under the bold headings. */
    s->_indent    = (s->_tab == ALL_TAB) ? 0 : dpi_scale(SET_INDENT, dpi);
    int text_w    = settings_larger(1, panel_w - s->_indent);

    bool page_changed = (s->_page_tab != s->_tab ||
                         strcmp(s->_page_filter, s->_filter_text) != 0);

    /* The label column is as wide as the widest label on the page. Only the
       listed keys and the font change it, so it is measured once per page. */
    if (page_changed || s->_label_extent == 0) {
        int widest = 0;
        HDC meas = GetDC(s->_hwnd);
        if (meas) {
            SelectObject(meas, s->_label_font);
            for (int i = 0; i < key_count; ++i) {
                if (!key_listed(s, &table[i])) continue;
                const char* head = (s->_tab == ALL_TAB) ? table[i].name : table[i].label;
                wchar_t* wide = wide_from_utf8(head);
                SIZE sz = { 0, 0 };
                if (wide) { GetTextExtentPoint32W(meas, wide, (int)wcslen(wide), &sz); free(wide); }
                widest = settings_larger(widest, sz.cx);
            }
            ReleaseDC(s->_hwnd, meas);
        }
        s->_label_extent = widest;
    }

    int label_w = settings_larger(dpi_scale(120, dpi),
                                  settings_smaller(s->_label_extent + dpi_scale(12, dpi), text_w * 3 / 4));

    int warn_lines = config_warnings_count(&s->_warnings);
    if (warn_lines > SET_MAX_WARN) warn_lines = SET_MAX_WARN;
    int warn_h = warn_lines ? warn_lines * dpi_scale(SET_WARN_H, dpi) + dpi_scale(SET_WARN_GAP, dpi) : 0;

    s->_foot_h    = dpi_scale(SET_FOOT_H, dpi) + warn_h;
    s->_panel_top = s->_tab_h + s->_pad;
    s->_panel_h   = settings_larger(1, h - s->_panel_top - s->_foot_h - s->_pad);

    /* The page is a window of its own: the system draws its scroll bar and
       clips its children. */
    MoveWindow(s->_panel, s->_pad, s->_panel_top, w - s->_pad, s->_panel_h, TRUE);
    s->_panel_x = s->_pad;
    s->_panel_y = s->_panel_top;

    int icon    = dpi_scale(SET_ICON_W, dpi);
    int gap     = dpi_scale(8, dpi);
    int indent  = s->_indent;
    int right   = s->_pad + panel_w;
    int ctrl_end = (s->_tab == ALL_TAB) ? right - 2 * icon - gap : right;
    int top     = s->_panel_top;
    int bottom  = s->_panel_top + s->_panel_h;
    int park_y  = h + 1;

    /* A page change throws away the controls of the previous one. */
    if (page_changed) {
#ifndef WITHOUT_TESTS
        perf_span(rebuild);
#endif
        for (int i = 0; i < key_count; ++i) {
            if (s->_control[i]) { DestroyWindow(s->_control[i]); s->_control[i] = NULL; }
            if (s->_revert[i])  { DestroyWindow(s->_revert[i]);  s->_revert[i] = NULL; }
            if (s->_reset[i])   { DestroyWindow(s->_reset[i]);   s->_reset[i] = NULL; }
            for (int j = 0; j < MAX_BINDINGS_PER_COMMAND; ++j) {
                HWND chip = s->_chip[i * MAX_BINDINGS_PER_COMMAND + j];
                if (chip) { DestroyWindow(chip); s->_chip[i * MAX_BINDINGS_PER_COMMAND + j] = NULL; }
            }
        }
        s->_page_tab = s->_tab;
        char* copy = heap_strdup(s->_filter_text);
        if (copy) {
            free(s->_page_filter);
            s->_page_filter = copy;
        }
        ShowWindow(s->_filter, s->_tab == ALL_TAB ? SW_SHOW : SW_HIDE);
#ifndef WITHOUT_TESTS
        perf_span_end(rebuild, "page %d rebuilt (%d controls destroyed/created)",
                     s->_tab, key_count);
#endif
    }

    int listed = 0;
    for (int i = 0; i < key_count; ++i)
        if (key_listed(s, &table[i])) ++listed;

    int cap = listed * 3 + 2;
    if (s->_row_cap < cap) {
        SettingsRow* grown = (SettingsRow*)heap_alloc_zero(sizeof(SettingsRow) * (size_t)cap);
        if (!grown) return;
        free(s->_rows);
        s->_rows    = grown;
        s->_row_cap = cap;
    }
    s->_row_count = 0;

    int* order = (int*)heap_alloc_zero(sizeof(int) * (size_t)settings_larger(1, listed));
    if (!order) return;
    int n = 0;
    for (int i = 0; i < key_count; ++i)
        if (key_listed(s, &table[i])) order[n++] = i;
    if (s->_tab == ALL_TAB) qsort(order, (size_t)listed, sizeof(int), compare_names);

    int y = 0;
    const char* section = NULL, *sub = NULL;

    if (s->_tab == ALL_TAB) {
        SettingsRow* fr = &s->_rows[s->_row_count++];
        fr->key = -1; fr->type = ROW_FILTER; fr->head = NULL;
        fr->y  = y; fr->h = dpi_scale(SET_ROW_H, dpi);
        fr->cx = s->_pad + label_w + gap;
        fr->cw = settings_smaller(dpi_scale(SET_W_FILTER, dpi), panel_w - label_w - gap);
        fr->ch = dpi_scale(SET_EDIT_H, dpi);
        fr->cy = s->_panel_top - s->_scroll_pos;
        y += fr->h;
    }

#ifndef WITHOUT_TESTS
    perf_span(rows);
#endif
    for (int r = 0; r < listed; ++r) {
        int ki = order[r];
        const ConfigKey* key = &table[ki];

        if (s->_tab != ALL_TAB) {
            if (!section || _stricmp(section, key->section) != 0) {
                section = key->section;
                sub = NULL;
                SettingsRow* hr = &s->_rows[s->_row_count++];
                hr->key = -1; hr->type = ROW_SECTION; hr->head = key->section;
                hr->y = y; hr->h = dpi_scale(SET_HEAD_H, dpi);
                hr->cy = s->_panel_top + y - s->_scroll_pos;
                y += hr->h;
            }
            if (key->sub && (!sub || _stricmp(sub, key->sub) != 0)) {
                sub = key->sub;
                SettingsRow* hr = &s->_rows[s->_row_count++];
                hr->key = -1; hr->type = ROW_SUB; hr->head = key->sub;
                hr->y = y; hr->h = dpi_scale(SET_SUB_H, dpi);
                hr->cy = s->_panel_top + y - s->_scroll_pos;
                y += hr->h;
            }
        }

        SettingsRow* row = &s->_rows[s->_row_count++];
        memset(row, 0, sizeof(*row));
        row->key  = ki;
        row->type = ROW_CONTROL;
        row->head = (s->_tab == ALL_TAB) ? key->name : key->label;
        row->y    = y;
        row->h    = (key->kind == CFG_LAYOUT) ? dpi_scale(SET_TALL_H, dpi)
                                              : dpi_scale(SET_ROW_H, dpi);

        int cx    = s->_pad + indent + label_w + gap;
        int cw;
        switch (key->kind) {
            case CFG_BOOL:    cw = dpi_scale(SET_W_BOOL, dpi);   break;
            case CFG_ENUM:    cw = dpi_scale(SET_W_ENUM, dpi);   break;
            case CFG_INT:
            case CFG_FLOAT:   cw = dpi_scale(SET_W_NUM, dpi);    break;
            case CFG_COLOUR:  cw = dpi_scale(SET_W_COLOUR, dpi); break;
            case CFG_BINDING: cw = dpi_scale(SET_W_BIND, dpi);   break;
            default:          cw = ctrl_end - cx;                break;
        }
        cw = settings_smaller(cw, settings_larger(20, ctrl_end - cx));

        row->cx = cx;
        row->cy = s->_panel_top + y - s->_scroll_pos;
        row->cw = cw;
        /* A layout edit needs the whole row height: a one-line-tall multiline
           edit refuses the ENTER key. A dropdown needs the height of its list:
           the dropped rectangle is as tall as the control. */
        row->ch = (key->kind == CFG_LAYOUT) ? row->h
                                            : dpi_scale(SET_EDIT_H, dpi);
        if (key->kind == CFG_ENUM)
            row->ch = settings_smaller(bottom - row->cy,
                                       row->ch + key->enum_count * row->ch);
        control_rect(cx, row->cy, cw, row->ch, top, bottom, park_y, &row->px, &row->py, &row->pw, &row->ph);

        if (key->kind == CFG_COLOUR) {
            row->sx = cx + cw + gap;
            row->sy = row->cy;
            row->sw = dpi_scale(SET_SWATCH_W, dpi);
            row->sh = row->ch;
            if (row->sx + row->sw > s->_pad + panel_w)
                row->sw = settings_larger(1, s->_pad + panel_w - row->sx);
        }

        if (!s->_control[ki]) {
#ifndef WITHOUT_TESTS
            perf_span(make);
#endif
            char* text = config_value_text(&s->_stage, key);
            s->_control[ki] = create_control(s, key, row, text ? text : "");
            free(text);
            if (key->kind == CFG_BINDING) {
#ifndef WITHOUT_TESTS
                perf_span(chipspan);
#endif
                settings_build_chips(s, ki, row);
#ifndef WITHOUT_TESTS
                perf_span_end(chipspan, "chips for '%s'", key->name);
#endif
            }
#ifndef WITHOUT_TESTS
            perf_span_end(make, "control for '%s' (%d)", key->name, (int)key->kind);
#endif
        }

        if (s->_tab == ALL_TAB) {
#ifndef WITHOUT_TESTS
            perf_span(iconspan);
#endif
            int ix, iy, iw, ih;
            control_rect(ctrl_end, row->cy, icon, icon, top, bottom, park_y, &ix, &iy, &iw, &ih);
            /* The icons start in their current enabled state: a fresh button is
               enabled, so a page with no pending change needs no EnableWindow. */
            DWORD rev_style = WS_CHILD | WS_VISIBLE | BS_OWNERDRAW |
                              (s->_changed[ki] ? 0 : WS_DISABLED);
            DWORD res_style = WS_CHILD | WS_VISIBLE | BS_OWNERDRAW |
                              (s->_pending > 0 ? 0 : WS_DISABLED);
            if (!s->_revert[ki]) {
                s->_revert[ki] = CreateWindowExW(0, L"BUTTON", L"",
                                                 rev_style,
                                                 ix - s->_panel_x, iy - s->_panel_y, iw, ih,
                                                 s->_panel,
                                                 (HMENU)(UINT_PTR)(SET_ID_REVERT + ki),
                                                 GetModuleHandleW(NULL), s);
            }
            if (!s->_reset[ki]) {
                control_rect(ctrl_end + icon + gap, row->cy, icon, icon, top, bottom, park_y, &ix, &iy, &iw, &ih);
                s->_reset[ki] = CreateWindowExW(0, L"BUTTON", L"",
                                                res_style,
                                                ix - s->_panel_x, iy - s->_panel_y, iw, ih,
                                                s->_panel,
                                                (HMENU)(UINT_PTR)(SET_ID_RESET + ki),
                                                GetModuleHandleW(NULL), s);
            }
            /* EnableWindow does not repaint: the face has to be invalidated for
               the owner-drawn glyph to show its new state. */
            if (IsWindowEnabled(s->_revert[ki]) != (BOOL)s->_changed[ki]) {
                EnableWindow(s->_revert[ki], s->_changed[ki]);
                InvalidateRect(s->_revert[ki], NULL, FALSE);
            }
            if (IsWindowEnabled(s->_reset[ki]) != (BOOL)(s->_pending > 0)) {
                EnableWindow(s->_reset[ki], s->_pending > 0);
                InvalidateRect(s->_reset[ki], NULL, FALSE);
            }
#ifndef WITHOUT_TESTS
            perf_span_end(iconspan, "revert/reset icons for '%s'", key->name);
#endif
        }

        y += row->h;
    }
#ifndef WITHOUT_TESTS
    perf_span_end(rows, "rows built: %d listed keys, %d rows, content %d px", listed, s->_row_count, y);
#endif

    free(order);
    s->_content_h = y;

    int max_scroll = settings_larger(0, s->_content_h - s->_panel_h);
    if (s->_scroll_pos > max_scroll) s->_scroll_pos = max_scroll;

    /* The page window's own scroll bar: a page that covers the whole range
       shows no thumb. nMax is the last position, hence content_h - 1. */
    SCROLLINFO si;
    si.cbSize = sizeof(si);
    si.fMask  = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin   = 0;
    si.nMax   = settings_larger(0, s->_content_h - 1);
    si.nPage  = (UINT)s->_panel_h;
    si.nPos   = s->_scroll_pos;
    SetScrollInfo(s->_panel, SB_VERT, &si, TRUE);

#ifndef WITHOUT_TESTS
    perf_span(place);
#endif
    HDWP batch = BeginDeferWindowPos(s->_row_count * 4 + 1);
    for (int r = 0; r < s->_row_count; ++r) {
        SettingsRow* row = &s->_rows[r];

        if (row->type == ROW_FILTER) {
            place_control(s, &batch, s->_filter, row->cx, row->cy, row->cw, row->ch, top, bottom, park_y);
            continue;
        }
        if (row->type != ROW_CONTROL) continue;

        const ConfigKey* key = &table[row->key];
        place_control(s, &batch, s->_control[row->key], row->cx, row->cy, row->cw, row->ch, top, bottom, park_y);

        if (s->_tab == ALL_TAB) {
            place_control(s, &batch, s->_revert[row->key], ctrl_end, row->cy, icon, icon, top, bottom, park_y);
            place_control(s, &batch, s->_reset[row->key],  ctrl_end + icon + gap, row->cy, icon, icon, top, bottom, park_y);
        }

        if (key->kind == CFG_BINDING) {
            int x = row->cx + row->cw + dpi_scale(8, dpi);
            int count = s->_stage.binding_count[key->slot];
            for (int i = 0; i < count; ++i) {
                HWND chip = s->_chip[row->key * MAX_BINDINGS_PER_COMMAND + i];
                if (!chip) continue;
                RECT cr;
                int cw_chip = dpi_scale(24, dpi);
                if (GetWindowRect(chip, &cr)) cw_chip = cr.right - cr.left;
                place_control(s, &batch, chip, x, row->cy, cw_chip, row->ch, top, bottom, park_y);
                x += cw_chip + dpi_scale(6, dpi);
            }
        }
    }
    if (batch) EndDeferWindowPos(batch);
#ifndef WITHOUT_TESTS
    perf_span_end(place, "controls placed: %d rows", s->_row_count);
#endif

    int btn_w = dpi_scale(SET_BTN_W, dpi);
    int btn_h = dpi_scale(24, dpi);
    int btn_y = h - dpi_scale(SET_FOOT_H, dpi) + dpi_scale(6, dpi);
    int right_x = w - s->_pad;
    MoveWindow(s->_cancel, right_x - btn_w, btn_y, btn_w, btn_h, TRUE);
    MoveWindow(s->_save,   right_x - 2 * btn_w - gap, btn_y, btn_w, btn_h, TRUE);
    MoveWindow(s->_apply,  right_x - 3 * btn_w - 2 * gap, btn_y, btn_w, btn_h, TRUE);

    /* EnableWindow does not repaint: a changed face is invalidated on its own. */
    bool ready = s->_pending > 0;
    if (IsWindowEnabled(s->_apply) != (BOOL)ready) {
        EnableWindow(s->_apply, ready);
        InvalidateRect(s->_apply, NULL, FALSE);
    }
    if (IsWindowEnabled(s->_save) != (BOOL)ready) {
        EnableWindow(s->_save, ready);
        InvalidateRect(s->_save, NULL, FALSE);
    }
    if (IsWindowEnabled(s->_cancel) != (BOOL)ready) {
        EnableWindow(s->_cancel, ready);
        InvalidateRect(s->_cancel, NULL, FALSE);
    }

    /* Only the bands whose contents moved are repainted. */
    RECT band;
    if (s->_seen_tab_h != s->_tab_h) {
        band = (RECT){ 0, 0, w, s->_tab_h };
        InvalidateRect(s->_hwnd, &band, TRUE);
    }
    if (s->_seen_foot_h != s->_foot_h || s->_seen_pending != s->_pending) {
        band = (RECT){ 0, h - s->_foot_h, w, h };
        InvalidateRect(s->_hwnd, &band, TRUE);
    }
    if (s->_seen_panel_top != s->_panel_top || s->_seen_panel_h != s->_panel_h)
        InvalidateRect(s->_hwnd, NULL, TRUE);
    InvalidateRect(s->_panel, NULL, FALSE);

    s->_seen_tab_h      = s->_tab_h;
    s->_seen_foot_h     = s->_foot_h;
    s->_seen_panel_top  = s->_panel_top;
    s->_seen_panel_h    = s->_panel_h;
    s->_seen_pending    = s->_pending;
#ifndef WITHOUT_TESTS
    perf_span_end(all, "settings layout tab=%d filter='%s'", s->_tab, s->_filter_text);
#endif
}

/* Creating a control writes its text, which reaches WM_COMMAND from inside the
   layout: the guard keeps that from re-entering. A layout only runs when
   something changed. */
void settings_layout(SettingsWindow* s)
{
    app_assert(s != NULL);
    if (s->_busy || !s->_dirty) return;
    s->_dirty = false;
    s->_busy = true;
    settings_layout_inner(s);
    s->_busy = false;
}

SettingsRow* settings_find_row(SettingsWindow* s, int key_index)
{
    return find_row(s, key_index);
}
