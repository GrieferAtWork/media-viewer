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

/* Width of one trigger chip: the cross and the trigger name. */
static int chip_width(const char* trigger, HDC dc, UINT dpi)
{
    wchar_t* label = wide_from_utf8(trigger);
    if (!label) return 0;
    SIZE sz;
    GetTextExtentPoint32W(dc, label, (int)wcslen(label), &sz);
    free(label);
    return sz.cx + dpi_scale(16, dpi);
}

/* The space the chips of a binding key take from its row: the gap after the
   control, every chip, and the gaps between them. */
static int chips_width(SettingsWindow* s, const ConfigKey* key, HDC dc, UINT dpi)
{
    int count = s->_stage.binding_count[key->slot];
    if (count <= 0) return 0;

    int total = dpi_scale(8, dpi);
    for (int i = 0; i < count; ++i) {
        char* trig = binding_trigger_text(&s->_stage.bindings[key->slot][i]);
        if (!trig) continue;
        total += chip_width(trig, dc, dpi) + dpi_scale(SET_CHIP_GAP, dpi);
        free(trig);
    }
    return total - dpi_scale(SET_CHIP_GAP, dpi);
}

static void place_control(SettingsWindow* s, HDWP* batch, HWND h, int x, int y, int w, int hh);

/* One owner-drawn chip per trigger of a binding key; a chip removes its trigger. */
void settings_build_chips(SettingsWindow* s, int key_index, SettingsRow* row)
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

    /* The row was measured for the chips the key had then; a staged list of a
       different size takes its space off the control before the chips are built. */
    int needed = chips_width(s, key, dc, dpi);
    if (row->cx + row->cw + needed > edge) {
        row->cw = settings_larger(20, edge - row->cx - needed);
        row->pw = row->cw;
        HDWP batch = BeginDeferWindowPos(1);
        place_control(s, &batch, s->_control[key_index], row->cx, row->cy, row->cw, row->ch);
        if (batch) EndDeferWindowPos(batch);
    }

    int x = row->cx + row->cw + dpi_scale(8, dpi);
    int count = s->_stage.binding_count[key->slot];

    for (int i = 0; i < count; ++i) {
        char* trig = binding_trigger_text(&s->_stage.bindings[key->slot][i]);
        if (!trig) continue;

        wchar_t* label = wide_from_utf8(trig);
        if (!label) { free(trig); continue; }

        int w = chip_width(trig, dc, dpi);
        if (x + w > edge) { free(label); free(trig); break; }

        wchar_t* text = (wchar_t*)heap_alloc_zero(sizeof(wchar_t) * (wcslen(label) + 3));
        if (text) { text[0] = L'\u00d7'; text[1] = L' '; lstrcpynW(text + 2, label, (int)wcslen(label) + 1); }
        free(label);

        HWND b = CreateWindowExW(0, L"BUTTON", text ? text : L"",
                                 WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                 x - s->_panel_x, row->cy - s->_panel_y,
                                 w, settings_larger(1, row->ch), s->_panel,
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

/* Controls live as long as the settings window: a page shows the ones of the
   keys it lists and hides the rest. A window that was never created is hidden
   too. The settings window is not shown, so IsWindowVisible is not usable: the
   WS_VISIBLE style bit is what says whether a control takes part in the page. */
static bool control_shown(HWND h)
{
    return h != NULL && (GetWindowLongPtrW(h, GWL_STYLE) & WS_VISIBLE) != 0;
}

static void hide_control(HWND h)
{
    if (control_shown(h)) ShowWindow(h, SW_HIDE);
}

static void show_control(HWND h)
{
    if (h && !control_shown(h)) ShowWindow(h, SW_SHOW);
}

static void destroy_chips(SettingsWindow* s, int key_index)
{
    for (int i = 0; i < MAX_BINDINGS_PER_COMMAND; ++i) {
        HWND chip = s->_chip[key_index * MAX_BINDINGS_PER_COMMAND + i];
        if (chip) { DestroyWindow(chip); s->_chip[key_index * MAX_BINDINGS_PER_COMMAND + i] = NULL; }
    }
}

/* EnableWindow does not repaint: an owner-drawn face has to be invalidated for
   its new state to show. */
static void set_button_state(HWND h, bool enabled)
{
    if (!h) return;
    if (IsWindowEnabled(h) != (BOOL)enabled) {
        EnableWindow(h, enabled);
        InvalidateRect(h, NULL, FALSE);
    }
}

/* The states a staged value changes: the footer buttons and the revert/reset
   glyphs of the keys on the page. */
static void settings_refresh_states(SettingsWindow* s, int key_count)
{
    bool ready = s->_pending > 0;
    set_button_state(s->_apply, ready);
    set_button_state(s->_save, ready);
    set_button_state(s->_cancel, ready);

    if (s->_tab == ALL_TAB) {
        for (int i = 0; i < key_count; ++i) {
            if (!control_shown(s->_control[i])) continue;
            set_button_state(s->_revert[i], s->_changed[i]);
            set_button_state(s->_reset[i], s->_default_diff[i]);
        }
    }
}

/* MoveWindow updates the owner's child clip region, which costs a pass over
   every child of the page: a control is only moved when its position or width
   actually changed. The height of a control is fixed when it is created (a
   combo box sizes its own window), so it is not compared. Moves are deferred so
   the children are repositioned in one screen-refreshing cycle. */
static void place_control(SettingsWindow* s, HDWP* batch, HWND h, int x, int y, int w, int hh)
{
    if (!control_shown(h)) return;

    int th = settings_larger(1, hh);

    RECT cur;
    if (GetWindowRect(h, &cur)) {
        POINT tl = { cur.left, cur.top };
        if (ScreenToClient(s->_panel, &tl) &&
            tl.x == x - s->_panel_x && tl.y == y - s->_panel_y &&
            (int)(cur.right - cur.left) == w)
            return;
    }

    if (!*batch) *batch = BeginDeferWindowPos(1);
    if (!*batch) { MoveWindow(h, x - s->_panel_x, y - s->_panel_y, w, th, TRUE); return; }

    HDWP next = DeferWindowPos(*batch, h, NULL, x - s->_panel_x, y - s->_panel_y, w, th,
                               SWP_NOZORDER);
    if (next) *batch = next;
    else      MoveWindow(h, x - s->_panel_x, y - s->_panel_y, w, th, TRUE);
}

static HWND create_control(SettingsWindow* s, const ConfigKey* key, const SettingsRow* row,
                           const char* text)
{
    HMENU id = (HMENU)(UINT_PTR)(SET_ID_CONTROL + row->key);
    int px = row->px - s->_panel_x;
    int py = row->py - s->_panel_y;

    if (key->kind == CFG_BOOL) {
        HWND h = CreateWindowExW(0, L"BUTTON", L"",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                 px, py, row->pw, row->ph, s->_panel, id,
                                 GetModuleHandleW(NULL), s);
        if (h) {
            SendMessageW(h, BM_SETCHECK,
                         strcmp(text, "true") == 0 ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        return h;
    }

    if (key->kind == CFG_FONT) {
        /* The face name is the label of a button: clicking it opens the system
           font dialog. */
        wchar_t* face = wide_from_utf8(text);
        HWND h = CreateWindowExW(0, L"BUTTON", face ? face : L"",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                 px, py, row->pw, row->ph, s->_panel, id,
                                 GetModuleHandleW(NULL), s);
        free(face);
        return h;
    }

    if (key->kind == CFG_ENUM) {
        HWND h = CreateWindowExW(0, L"COMBOBOX", NULL,
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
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

    /* No edit refuses a keystroke: a single-line control scrolls with
       ES_AUTOHSCROLL rather than dropping characters at its right edge, a
       multiline one scrolls with ES_AUTOVSCROLL rather than beeping on ENTER,
       and no control filters characters. WS_TABSTOP keeps it reachable from the
       keyboard. */
    DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP;
    if (key->kind == CFG_LAYOUT) style |= ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL;
    else                        style |= ES_AUTOHSCROLL;

    HWND h = CreateWindowExW(0, L"EDIT", L"", style,
                             px, py, row->pw, row->ph, s->_panel, id,
                             GetModuleHandleW(NULL), s);
    if (h) {
        settings_set_control_text(s, h, text);
        SendMessageW(h, WM_SETFONT, (WPARAM)s->_mono_font, TRUE);
    }
    return h;
}

/* A row is on the page when its band touches the page window's client area. A
   row outside it at both the current and the previous offset has nothing on
   screen: its controls are clipped by the page window and need no move. */
static bool row_on_page(const SettingsWindow* s, const SettingsRow* row)
{
    int top    = s->_panel_y;
    int bottom = s->_panel_y + s->_panel_h;
    int back   = row->cy + (s->_scroll_pos - s->_prev_scroll);

    if (row->cy + row->h > top && row->cy < bottom) return true;
    return back + row->h > top && back < bottom;
}

/* Positions every row of the page and the controls it owns. */
static void settings_place_rows(SettingsWindow* s, const ConfigKey* table,
                                int icon, int gap, int ctrl_end)
{
    UINT dpi = GetDpiForWindow(s->_hwnd);
    HDWP batch = BeginDeferWindowPos(s->_row_count * 4 + 1);

    for (int r = 0; r < s->_row_count; ++r) {
        SettingsRow* row = &s->_rows[r];
        if (!row_on_page(s, row)) continue;

        if (row->type == ROW_FILTER) {
            place_control(s, &batch, s->_filter, row->cx, row->cy, row->cw, row->ch);
            continue;
        }
        if (row->type != ROW_CONTROL) continue;

        const ConfigKey* key = &table[row->key];
        place_control(s, &batch, s->_control[row->key], row->cx, row->cy, row->cw, row->ch);

        if (s->_tab == ALL_TAB) {
            place_control(s, &batch, s->_revert[row->key], ctrl_end, row->cy, icon, icon);
            place_control(s, &batch, s->_reset[row->key],  ctrl_end + icon + gap, row->cy, icon, icon);
        }

        if (key->kind == CFG_COLOUR)
            place_control(s, &batch, s->_swatch[row->key], row->sx, row->sy, row->sw, row->sh);

        if (key->kind == CFG_BINDING) {
            int x = row->cx + row->cw + dpi_scale(8, dpi);
            int count = s->_stage.binding_count[key->slot];
            for (int i = 0; i < count; ++i) {
                HWND chip = s->_chip[row->key * MAX_BINDINGS_PER_COMMAND + i];
                if (!chip) continue;
                RECT cr;
                if (!GetWindowRect(chip, &cr)) continue;
                int cw_chip = cr.right - cr.left;
                place_control(s, &batch, chip, x, row->cy, cw_chip, row->ch);
                x += cw_chip + dpi_scale(SET_CHIP_GAP, dpi);
            }
        }
    }

    if (batch) EndDeferWindowPos(batch);
    s->_prev_scroll = s->_scroll_pos;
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

    perf_span(all);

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
        perf_span(strip);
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
        perf_span_end(strip, "tab strip measured: %d rows used, band %d px",
                     used, s->_tab_h);
    } else {
        /* The band and the control have to end at the same pixel: a strip left
           at another height shows a bar of band colour below the tab rows. */
        RECT tr;
        if (GetWindowRect(s->_tabs, &tr) && tr.bottom - tr.top != s->_tab_h)
            MoveWindow(s->_tabs, 0, 0, w, s->_tab_h, TRUE);
    }

    int scroll_w  = settings_panel_bar_width(s);
    if (scroll_w <= 0) scroll_w = dpi_scale(SET_SCROLL_W, dpi);
    int panel_w      = settings_larger(1, w - s->_pad - scroll_w);
    int prev_panel_w = s->_panel_w;
    s->_panel_w      = panel_w;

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
       clips its children. It only has to be moved when its band changed. */
    if (s->_seen_w != w || s->_seen_h != h ||
        s->_seen_tab_h != s->_tab_h || s->_seen_foot_h != s->_foot_h)
        MoveWindow(s->_panel, s->_pad, s->_panel_top, w - s->_pad, s->_panel_h, TRUE);
    s->_panel_x = s->_pad;
    s->_panel_y = s->_panel_top;

    int icon    = dpi_scale(SET_ICON_W, dpi);
    int gap     = dpi_scale(8, dpi);
    int indent  = s->_indent;
    int right   = s->_pad + panel_w;
    int ctrl_end = (s->_tab == ALL_TAB) ? right - 2 * icon - gap : right;

    /* Nothing about the page geometry changed since the last layout: the rows are
       already built and every control sits where it belongs. Only the states a
       staged value touches are refreshed. */
    if (!page_changed && s->_row_count > 0 &&
        s->_seen_w == w && s->_seen_h == h &&
        s->_seen_tab_h == s->_tab_h && s->_seen_foot_h == s->_foot_h &&
        s->_seen_panel_top == s->_panel_top && s->_seen_panel_h == s->_panel_h &&
        s->_seen_label_w == label_w && prev_panel_w == panel_w &&
        s->_seen_scroll == s->_scroll_pos) {
        settings_refresh_states(s, key_count);
        if (s->_seen_pending != s->_pending) {
            RECT band = { 0, h - s->_foot_h, w, h };
            InvalidateRect(s->_hwnd, &band, TRUE);
        }
        InvalidateRect(s->_panel, NULL, FALSE);
        s->_seen_pending = s->_pending;
        perf_span_end(all, "settings layout tab=%d filter='%s' (as before)",
                      s->_tab, s->_filter_text);
        return;
    }

    /* A page change hides the controls of the previous one instead of destroying
       them: a control that comes back on a later page is shown again rather than
       built from scratch. */
    if (page_changed) {
        perf_span(rebuild);
        for (int i = 0; i < key_count; ++i) {
            if (key_listed(s, &table[i])) continue;
            hide_control(s->_control[i]);
            hide_control(s->_revert[i]);
            hide_control(s->_reset[i]);
            hide_control(s->_swatch[i]);
            destroy_chips(s, i);
        }
        s->_page_tab = s->_tab;
        s->_scroll_pos = 0;   /* a new page starts at its top */
        char* copy = heap_strdup(s->_filter_text);
        if (copy) {
            free(s->_page_filter);
            s->_page_filter = copy;
        }
        ShowWindow(s->_filter, s->_tab == ALL_TAB ? SW_SHOW : SW_HIDE);
        perf_span_end(rebuild, "page %d switched (filter '%s')", s->_tab, s->_filter_text);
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
        fr->cw = settings_larger(20, right - fr->cx);
        fr->ch = dpi_scale(SET_EDIT_H, dpi);
        fr->cy = s->_panel_top - s->_scroll_pos;
        y += fr->h;
    }

    perf_span(rows);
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
        /* Every control spans the row from its label to the end of the control
           column; a swatch or a row of chips shares the column and takes its
           share off the control. */
        int cw = ctrl_end - cx;
        if (key->kind == CFG_COLOUR) {
            cw -= gap + dpi_scale(SET_SWATCH_W, dpi);
        } else if (key->kind == CFG_BINDING) {
            HDC dc = GetDC(s->_panel);
            if (dc) {
                SelectObject(dc, s->_label_font);
                cw -= chips_width(s, key, dc, dpi);
                ReleaseDC(s->_panel, dc);
            }
        }
        cw = settings_larger(20, cw);

        row->cx = cx;
        row->cy = s->_panel_top + y - s->_scroll_pos;
        row->cw = cw;
        /* A layout edit needs the whole row height: a one-line-tall multiline
           edit refuses the ENTER key. A dropdown's list drops below its
           selection field, so it needs a row per option plus one
           for the field. */
        row->ch = (key->kind == CFG_LAYOUT) ? row->h
                                            : dpi_scale(SET_EDIT_H, dpi);
        if (key->kind == CFG_ENUM) row->ch *= key->enum_count + 2;
        row->px = cx; row->py = row->cy; row->pw = cw; row->ph = row->ch;

        if (key->kind == CFG_COLOUR) {
            row->sx = cx + cw + gap;
            row->sy = row->cy;
            row->sw = dpi_scale(SET_SWATCH_W, dpi);
            row->sh = row->ch;
            if (row->sx + row->sw > s->_pad + panel_w)
                row->sw = settings_larger(1, s->_pad + panel_w - row->sx);

            /* The swatch is a button: clicking it opens the system color picker. */
            if (!s->_swatch[ki]) {
                s->_swatch[ki] = CreateWindowExW(0, L"BUTTON", L"",
                                                 WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                                 row->sx - s->_panel_x, row->sy - s->_panel_y,
                                                 row->sw, row->sh, s->_panel,
                                                 (HMENU)(UINT_PTR)(SET_ID_SWATCH + ki),
                                                 GetModuleHandleW(NULL), s);
            }
            show_control(s->_swatch[ki]);
        }

        if (!s->_control[ki]) {
            char* text = config_value_text(&s->_stage, key);
            s->_control[ki] = create_control(s, key, row, text ? text : "");
            free(text);
            if (key->kind == CFG_BINDING) settings_build_chips(s, ki, row);
        }
        else {
            /* Back on a page it was hidden from: show it again. */
            show_control(s->_control[ki]);
            if (key->kind == CFG_BINDING && page_changed) settings_build_chips(s, ki, row);
        }

        if (s->_tab == ALL_TAB) {
            /* The icons start in their current enabled state: a fresh button is
               enabled, so a page with no pending change needs no EnableWindow. */
            DWORD rev_style = WS_CHILD | WS_VISIBLE | BS_OWNERDRAW |
                              (s->_changed[ki] ? 0 : WS_DISABLED);
            DWORD res_style = WS_CHILD | WS_VISIBLE | BS_OWNERDRAW |
                              (s->_default_diff[ki] ? 0 : WS_DISABLED);
            if (!s->_revert[ki]) {
                s->_revert[ki] = CreateWindowExW(0, L"BUTTON", L"",
                                                 rev_style,
                                                 ctrl_end - s->_panel_x, row->cy - s->_panel_y,
                                                 icon, icon,
                                                 s->_panel,
                                                 (HMENU)(UINT_PTR)(SET_ID_REVERT + ki),
                                                 GetModuleHandleW(NULL), s);
            }
            if (!s->_reset[ki]) {
                s->_reset[ki] = CreateWindowExW(0, L"BUTTON", L"",
                                                res_style,
                                                ctrl_end + icon + gap - s->_panel_x,
                                                row->cy - s->_panel_y, icon, icon,
                                                s->_panel,
                                                (HMENU)(UINT_PTR)(SET_ID_RESET + ki),
                                                GetModuleHandleW(NULL), s);
            }
            show_control(s->_revert[ki]);
            show_control(s->_reset[ki]);
            set_button_state(s->_revert[ki], s->_changed[ki]);
            set_button_state(s->_reset[ki], s->_pending > 0);
        }

        y += row->h;
    }
    perf_span_end(rows, "rows built: %d listed keys, %d rows, content %d px", listed, s->_row_count, y);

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

    perf_span(place);
    settings_place_rows(s, table, icon, gap, ctrl_end);
    perf_span_end(place, "controls placed: %d rows", s->_row_count);

    int btn_w = dpi_scale(SET_BTN_W, dpi);
    int btn_h = dpi_scale(24, dpi);
    int btn_y = h - dpi_scale(SET_FOOT_H, dpi) + dpi_scale(6, dpi);
    int right_x = w - s->_pad;
    MoveWindow(s->_cancel, right_x - btn_w, btn_y, btn_w, btn_h, TRUE);
    MoveWindow(s->_save,   right_x - 2 * btn_w - gap, btn_y, btn_w, btn_h, TRUE);
    MoveWindow(s->_apply,  right_x - 3 * btn_w - 2 * gap, btn_y, btn_w, btn_h, TRUE);

    /* EnableWindow does not repaint: a changed face is invalidated on its own. */
    settings_refresh_states(s, key_count);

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
    s->_seen_w          = w;
    s->_seen_h          = h;
    s->_seen_label_w    = label_w;
    s->_seen_scroll     = s->_scroll_pos;
    perf_span_end(all, "settings layout tab=%d filter='%s'", s->_tab, s->_filter_text);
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

/* ---------------------------------------------------------------- scrolling */

/* A scroll only moves the rows: the tab strip, the footer and the page window
   itself stay where they are. The positions come from `y`, which scrolling does
   not change, so every row is re-derived from the scroll offset instead of
   running the whole layout again. */
void settings_shift_page(SettingsWindow* s)
{
    app_assert(s != NULL);

    UINT dpi = GetDpiForWindow(s->_hwnd);
    const ConfigKey* table = config_key_table(NULL);
    int icon     = dpi_scale(SET_ICON_W, dpi);
    int gap      = dpi_scale(8, dpi);
    int ctrl_end = (s->_tab == ALL_TAB) ? s->_pad + s->_panel_w - 2 * icon - gap : 0;

    perf_span(shift);

    for (int r = 0; r < s->_row_count; ++r) {
        SettingsRow* row = &s->_rows[r];
        row->cy = s->_panel_top + row->y - s->_scroll_pos;
        row->py = row->cy;
        row->sy = row->cy;                   /* the colour swatch follows the row */
    }

    settings_place_rows(s, table, icon, gap, ctrl_end);

    SCROLLINFO si;
    si.cbSize = sizeof(si);
    si.fMask  = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin   = 0;
    si.nMax   = settings_larger(0, s->_content_h - 1);
    si.nPage  = (UINT)s->_panel_h;
    si.nPos   = s->_scroll_pos;
    SetScrollInfo(s->_panel, SB_VERT, &si, TRUE);

    InvalidateRect(s->_panel, NULL, FALSE);
    perf_span_end(shift, "page scrolled to %d", s->_scroll_pos);
}

SettingsRow* settings_find_row(SettingsWindow* s, int key_index)
{
    return find_row(s, key_index);
}
