#include "ui_settings_priv.h"

#include "render.h"
#include "util.h"
#include "window.h"

/* --------------------------------------------------------------------------
   ui_settings_page.c - the page: the rows of the tab in view, the visibility of
   the controls belonging to them, and their placement inside the page window.
   Nothing here creates or destroys a window: every control of every key exists
   since WM_CREATE (ui_settings.c).

   A row is stored in page-content coordinates: `y` is its offset inside the
   content, the scroll offset is applied when it is placed.
   -------------------------------------------------------------------------- */

static bool key_listed(const SettingsWindow* s, const ConfigKey* key, const char* filter)
{
    if (s->_tab == ALL_TAB) return settings_contains_ci(key->name, filter);
    return key->tab && _stricmp(key->tab, g_tabs[s->_tab].id) == 0;
}

static int compare_names(const void* a, const void* b)
{
    const ConfigKey* table = config_key_table(NULL);
    return _stricmp(table[*(const int*)a].name, table[*(const int*)b].name);
}

bool settings_key_on_page(const SettingsWindow* s, int key_index)
{
    app_assert(s != NULL);
    if (key_index < 0 || key_index >= config_key_count()) return false;
    return s->_ctl[key_index].on_page;
}

/* Height of a control: a dropdown is one row per option plus the selection
   field, so its dropped list holds every value without a scroll bar. */
static int control_height(const ConfigKey* key, int row_h, UINT dpi)
{
    if (key->kind == CFG_LAYOUT) return row_h;
    if (key->kind == CFG_ENUM)   return dpi_scale(SET_EDIT_H, dpi) * (key->enum_count + 2);
    return dpi_scale(SET_EDIT_H, dpi);
}

/* ---------------------------------------------------------------- visibility */

static void set_visible(HWND h, bool shown)
{
    if (!h) return;
    bool is_shown = (GetWindowLongPtrW(h, GWL_STYLE) & WS_VISIBLE) != 0;
    if (is_shown != shown) ShowWindow(h, shown ? SW_SHOW : SW_HIDE);
}

/* The only place that decides what is on screen: every window of every key is
   accounted for, so a page cannot leave one behind. */
static void page_visibility(SettingsWindow* s)
{
    bool glyphs = (s->_tab == ALL_TAB);

    set_visible(s->_filter, s->_tab == ALL_TAB);

    for (int i = 0; i < config_key_count(); ++i) {
        SettingsControl* ctl = &s->_ctl[i];
        bool on = ctl->on_page;

        set_visible(ctl->value,  on);
        set_visible(ctl->swatch, on);
        set_visible(ctl->revert, on && glyphs);
        set_visible(ctl->reset,  on && glyphs);

        for (int k = 0; k < MAX_BINDINGS_PER_COMMAND; ++k)
            set_visible(ctl->chip[k], on && k < ctl->chip_count);
    }
}

/* ---------------------------------------------------------------- measuring */

static int measure_label_width(SettingsWindow* s, const ConfigKey* table,
                               const char* filter, HDC dc, UINT dpi)
{
    int widest = 0;
    for (int i = 0; i < config_key_count(); ++i) {
        if (!key_listed(s, &table[i], filter)) continue;
        const char* head = (s->_tab == ALL_TAB) ? table[i].name : table[i].label;
        wchar_t* wide = wide_from_utf8(head);
        if (!wide) continue;
        SIZE sz;
        GetTextExtentPoint32W(dc, wide, (int)wcslen(wide), &sz);
        free(wide);
        if (sz.cx > widest) widest = sz.cx;
    }
    return widest;
}

/* The width of a trigger chip: the cross, a space and the trigger name. */
static int chip_width(const char* trigger, HDC dc, UINT dpi)
{
    wchar_t* label = wide_from_utf8(trigger);
    if (!label) return 0;
    SIZE sz;
    GetTextExtentPoint32W(dc, label, (int)wcslen(label), &sz);
    free(label);
    return sz.cx + dpi_scale(16, dpi);
}

/* Letter the chips of a binding key and return the width its control keeps: the
   chips take their space off the column first, and the ones that then no longer
   fit are not shown. Returns the width the control keeps. */
static int prepare_chips(SettingsWindow* s, const ConfigKey* key, SettingsControl* ctl,
                         HDC dc, int x, int cw, int edge, UINT dpi)
{
    app_assert(ctl != NULL);

    int staged = s->_stage.binding_count[key->slot];
    if (staged > MAX_BINDINGS_PER_COMMAND) staged = MAX_BINDINGS_PER_COMMAND;

    int gap = dpi_scale(SET_CHIP_GAP, dpi);
    int taken = 0;

    for (int i = 0; i < staged; ++i) {
        char* trig = binding_trigger_text(&s->_stage.bindings[key->slot][i]);
        if (!trig) continue;

        int w = chip_width(trig, dc, dpi);
        ctl->chip_w[i] = w;

        wchar_t* text = (wchar_t*)heap_alloc_zero(sizeof(wchar_t) * (strlen(trig) + 3));
        if (text) {
            text[0] = L'\u00d7'; text[1] = L' ';
            for (size_t k = 0; trig[k]; ++k) text[2 + k] = (wchar_t)trig[k];
            SetWindowTextW(ctl->chip[i], text);
            free(text);
        }

        taken += w + gap;
        free(trig);
    }

    int control_w = settings_larger(20, cw - taken);

    int count = 0;
    int px = x + control_w + gap;
    for (int i = 0; i < staged; ++i) {
        if (px + ctl->chip_w[i] > edge) break;
        px += ctl->chip_w[i] + gap;
        ++count;
    }

    ctl->chip_count = count;
    return control_w;
}

/* The tab strip wraps its items into rows on its own: lay it out tall, measure
   the rows it used, then shrink to exactly that height so the band and the
   control end at the same pixel. The rows only depend on the width and the
   font, so this runs only when one of them changes. */
static void measure_strip(SettingsWindow* s, int w, UINT dpi)
{
    if (s->_strip_w == w && s->_strip_dpi == (int)dpi) {
        RECT tr;
        if (GetWindowRect(s->_tabs, &tr) && tr.bottom - tr.top != s->_tab_h)
            MoveWindow(s->_tabs, 0, 0, w, s->_tab_h, TRUE);
        return;
    }

    s->_strip_w   = w;
    s->_strip_dpi = (int)dpi;

    int tab_row_h = dpi_scale(SET_TAB_H, dpi);
    MoveWindow(s->_tabs, 0, 0, w, tab_row_h * 3, TRUE);

    int used = 0;
    for (int i = 0; i < SETTINGS_TAB_COUNT; ++i) {
        RECT ir;
        if (TabCtrl_GetItemRect(s->_tabs, i, &ir) && ir.bottom > used) used = (int)ir.bottom;
    }
    s->_tab_h = used > 0 ? used : tab_row_h;
    MoveWindow(s->_tabs, 0, 0, w, s->_tab_h, TRUE);
}

/* ---------------------------------------------------------------- the rows */

static void grow_rows(SettingsWindow* s, int needed)
{
    if (s->_row_cap >= needed) return;

    SettingsRow* grown = (SettingsRow*)heap_alloc_zero(sizeof(SettingsRow) * (size_t)needed);
    if (!grown) return;
    free(s->_rows);
    s->_rows    = grown;
    s->_row_cap = needed;
}

/* Builds the rows of the page: which keys it lists, where their controls sit
   and how wide they are. */
static void build_page(SettingsWindow* s, const ConfigKey* table,
                       const char* filter, UINT dpi)
{
    int gap  = dpi_scale(8, dpi);
    int icon = dpi_scale(SET_ICON_W, dpi);
    int glyph = (s->_tab == ALL_TAB) ? 2 * icon + gap : 0;

    int keys = config_key_count();
    int listed = 0;
    for (int i = 0; i < keys; ++i) {
        s->_ctl[i].on_page = key_listed(s, &table[i], filter);
        s->_ctl[i].chip_count = 0;
        if (s->_ctl[i].on_page) ++listed;
    }
    grow_rows(s, listed * 3 + 2);
    s->_row_count = 0;

    int* order = (int*)heap_alloc_zero(sizeof(int) * (size_t)settings_larger(1, listed));
    if (!order) return;
    int n = 0;
    for (int i = 0; i < keys; ++i)
        if (s->_ctl[i].on_page) order[n++] = i;
    if (s->_tab == ALL_TAB) qsort(order, (size_t)listed, sizeof(int), compare_names);

    HDC dc = GetDC(s->_panel);
    if (dc) SelectObject(dc, s->_label_font);

    int y = 0;
    const char* section = NULL, *sub = NULL;

    if (s->_tab == ALL_TAB) {
        SettingsRow* fr = &s->_rows[s->_row_count++];
        fr->key = -1; fr->type = ROW_FILTER; fr->head = NULL;
        fr->y = 0;
        fr->h = dpi_scale(SET_ROW_H, dpi);
        fr->x = s->_indent + s->_label_w + gap;
        fr->w = settings_larger(20, s->_panel_w - fr->x);
        y += fr->h;
    }

    for (int r = 0; r < listed; ++r) {
        int ki = order[r];
        const ConfigKey* key = &table[ki];
        SettingsControl* ctl = &s->_ctl[ki];

        if (s->_tab != ALL_TAB) {
            if (!section || _stricmp(section, key->section) != 0) {
                section = key->section;
                sub = NULL;
                SettingsRow* hr = &s->_rows[s->_row_count++];
                hr->key = -1; hr->type = ROW_SECTION; hr->head = key->section;
                hr->y = y; hr->h = dpi_scale(SET_HEAD_H, dpi);
                y += hr->h;
            }
            if (key->sub && (!sub || _stricmp(sub, key->sub) != 0)) {
                sub = key->sub;
                SettingsRow* hr = &s->_rows[s->_row_count++];
                hr->key = -1; hr->type = ROW_SUB; hr->head = key->sub;
                hr->y = y; hr->h = dpi_scale(SET_SUB_H, dpi);
                y += hr->h;
            }
        }

        SettingsRow* row = &s->_rows[s->_row_count++];
        memset(row, 0, sizeof(*row));
        row->key  = ki;
        row->type = ROW_CONTROL;
        row->head = (s->_tab == ALL_TAB) ? key->name : key->label;
        row->y    = y;
        /* A multiline row needs its own height: a one-line-tall multiline edit
           refuses the ENTER key. */
        row->h    = (key->kind == CFG_LAYOUT) ? dpi_scale(SET_TALL_H, dpi)
                                             : dpi_scale(SET_ROW_H, dpi);

        /* A control spans the row from its label to the end of the control
           column; a swatch or the chips of a binding share that column and take
           their space off the control. */
        row->x = s->_indent + s->_label_w + gap;
        int cw = s->_panel_w - glyph - row->x;
        if (key->kind == CFG_COLOUR) cw -= gap + dpi_scale(SET_SWATCH_W, dpi);

        if (key->kind == CFG_BINDING && dc) row->w = prepare_chips(s, key, ctl, dc,
                                                                   row->x, cw,
                                                                   s->_panel_w - glyph, dpi);
        else row->w = settings_larger(20, cw);

        y += row->h;
    }

    if (dc) ReleaseDC(s->_panel, dc);
    free(order);
    s->_content_h = y;

    page_visibility(s);
}

/* ---------------------------------------------------------------- placement */

/* Every row of the page gets its geometry, visible or not: a row scrolled out
   of the page window is clipped by it, and its windows still have to hold the
   size the layout gave them so they read right when the page scrolls back. */

/* MoveWindow updates the parent's child clip region, which costs a pass over
   every child of the page: a control is only moved when its position or width
   actually changed. Moves are deferred so a whole page is repositioned in one
   screen-refreshing cycle. */
static void place_control(SettingsWindow* s, HDWP* batch, HWND h,
                          int x, int y, int w, int hh)
{
    if (!h || !(GetWindowLongPtrW(h, GWL_STYLE) & WS_VISIBLE)) return;

    RECT cur;
    if (GetWindowRect(h, &cur)) {
        POINT tl = { cur.left, cur.top };
        if (ScreenToClient(s->_panel, &tl) &&
            tl.x == x && tl.y == y && (int)(cur.right - cur.left) == w)
            return;
    }

    int th = settings_larger(1, hh);

    if (*batch) {
        HDWP next = DeferWindowPos(*batch, h, NULL, x, y, w, th, SWP_NOZORDER);
        if (next) { *batch = next; return; }
        /* A deferral that fails ends the batch: the rest move one by one. */
        *batch = NULL;
    }
    MoveWindow(h, x, y, w, th, TRUE);
}

static void place_page(SettingsWindow* s, const ConfigKey* table, UINT dpi)
{
    int gap  = dpi_scale(8, dpi);
    int icon = dpi_scale(SET_ICON_W, dpi);
    int glyph = (s->_tab == ALL_TAB) ? 2 * icon + gap : 0;

    HDWP batch = BeginDeferWindowPos(s->_row_count * 4 + 1);

    for (int r = 0; r < s->_row_count; ++r) {
        const SettingsRow* row = &s->_rows[r];

        int y = row->y - s->_scroll_pos;

        if (row->type == ROW_FILTER) {
            place_control(s, &batch, s->_filter, row->x, y, row->w, dpi_scale(SET_EDIT_H, dpi));
            continue;
        }
        if (row->type != ROW_CONTROL) continue;

        const ConfigKey* key = &table[row->key];
        SettingsControl* ctl = &s->_ctl[row->key];

        place_control(s, &batch, ctl->value, row->x, y, row->w, control_height(key, row->h, dpi));

        if (key->kind == CFG_COLOUR) {
            int sx = row->x + row->w + gap;
            int sw = settings_larger(1, s->_panel_w - glyph - sx);
            place_control(s, &batch, ctl->swatch, sx, y, sw, row->h);
        }

        if (s->_tab == ALL_TAB) {
            int gx = s->_panel_w - glyph;
            place_control(s, &batch, ctl->revert, gx - icon, y, icon, icon);
            place_control(s, &batch, ctl->reset,  gx, y, icon, icon);
        }

        if (key->kind == CFG_BINDING) {
            int chip_gap = dpi_scale(SET_CHIP_GAP, dpi);
            int chip_x = row->x + row->w + chip_gap;
            for (int i = 0; i < ctl->chip_count; ++i) {
                place_control(s, &batch, ctl->chip[i], chip_x, y, ctl->chip_w[i], row->h);
                chip_x += ctl->chip_w[i] + chip_gap;
            }
        }
    }

    if (batch) EndDeferWindowPos(batch);
}

static void set_button_state(HWND h, bool enabled)
{
    if (!h) return;
    if (IsWindowEnabled(h) != (BOOL)enabled) {
        EnableWindow(h, enabled);
        InvalidateRect(h, NULL, FALSE);   /* EnableWindow does not repaint */
    }
}

static void refresh_states(SettingsWindow* s)
{
    bool ready = s->_pending > 0;
    set_button_state(s->_apply, ready);
    set_button_state(s->_save, ready);
    set_button_state(s->_cancel, ready);

    for (int i = 0; i < config_key_count(); ++i) {
        SettingsControl* ctl = &s->_ctl[i];
        if (!ctl->on_page) continue;
        set_button_state(ctl->revert, ctl->changed);
        set_button_state(ctl->reset, ctl->off_default);
    }
}

/* The page window's scroll bar: a page that covers the whole range shows no
   thumb. nMax is the last position, hence content_h - 1. */
static void apply_scroll_info(SettingsWindow* s)
{
    SCROLLINFO si;
    si.cbSize = sizeof(si);
    si.fMask  = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin   = 0;
    si.nMax   = settings_larger(0, s->_content_h - 1);
    si.nPage  = (UINT)s->_panel_h;
    si.nPos   = s->_scroll_pos;
    SetScrollInfo(s->_panel, SB_VERT, &si, TRUE);
}

/* The footer buttons sit at the right edge of the footer band. */
static void place_footer(SettingsWindow* s, int w, int h, UINT dpi)
{
    int btn_w = dpi_scale(SET_BTN_W, dpi);
    int btn_h = dpi_scale(SET_BTN_H, dpi);
    int gap   = dpi_scale(SET_CHIP_GAP, dpi);
    int y     = h - dpi_scale(SET_FOOT_H, dpi) + dpi_scale(6, dpi);
    int right = w - s->_pad;

    MoveWindow(s->_cancel, right - btn_w,               y, btn_w, btn_h, TRUE);
    MoveWindow(s->_save,   right - 2 * btn_w - gap,    y, btn_w, btn_h, TRUE);
    MoveWindow(s->_apply,  right - 3 * btn_w - 2 * gap, y, btn_w, btn_h, TRUE);
}

/* ---------------------------------------------------------------- layout */

void settings_layout(SettingsWindow* s)
{
    app_assert(s != NULL);
    if (!s->_dirty) return;
    s->_dirty = false;

    RECT client;
    if (!GetClientRect(s->_hwnd, &client)) return;
    int w = client.right - client.left;
    int h = client.bottom - client.top;
    if (w < 1 || h < 1) return;

    perf_span(all);

    UINT dpi = GetDpiForWindow(s->_hwnd);
    const ConfigKey* table = config_key_table(NULL);

    s->_tab = (int)TabCtrl_GetCurSel(s->_tabs);
    if (s->_tab < 0 || s->_tab >= SETTINGS_TAB_COUNT) s->_tab = 0;

    s->_pad    = dpi_scale(SET_PAD, dpi);
    s->_indent = (s->_tab == ALL_TAB) ? 0 : dpi_scale(SET_INDENT, dpi);

    measure_strip(s, w, dpi);

    int warn_lines = config_warnings_count(&s->_warnings);
    if (warn_lines > SET_MAX_WARN) warn_lines = SET_MAX_WARN;
    int warn_h = warn_lines ? warn_lines * dpi_scale(SET_WARN_H, dpi) + dpi_scale(SET_WARN_GAP, dpi) : 0;

    s->_foot_h    = dpi_scale(SET_FOOT_H, dpi) + warn_h;
    s->_panel_top = s->_tab_h + s->_pad;
    s->_panel_h   = settings_larger(1, h - s->_panel_top - s->_foot_h - s->_pad);
    MoveWindow(s->_panel, s->_pad, s->_panel_top, w - s->_pad, s->_panel_h, TRUE);
    place_footer(s, w, h, dpi);

    char* filter = (s->_tab == ALL_TAB) ? settings_window_text_utf8(s->_filter) : NULL;

    /* The scroll bar takes width off the column only when the page needs one.
       Its width is known once the scroll range is set, so the column is measured
       with the bar the page has and rebuilt once when it appears or goes away. */
    for (int pass = 0; pass < 2; ++pass) {
        s->_panel_w = settings_larger(1, w - s->_pad - s->_bar_w);

        HDC meas = GetDC(s->_hwnd);
        if (meas) {
            SelectObject(meas, s->_label_font);
            s->_label_w = measure_label_width(s, table, filter, meas, dpi);
            ReleaseDC(s->_hwnd, meas);
        }
        s->_label_w = settings_larger(dpi_scale(120, dpi),
                                      settings_smaller(s->_label_w + dpi_scale(12, dpi),
                                                       s->_panel_w - s->_indent));

        build_page(s, table, filter, dpi);

        int max_scroll = settings_larger(0, s->_content_h - s->_panel_h);
        if (s->_scroll_pos > max_scroll) s->_scroll_pos = max_scroll;
        apply_scroll_info(s);

        int bar = settings_panel_bar_width(s);
        if (bar != s->_bar_w && pass == 0) { s->_bar_w = bar; continue; }
        break;
    }
    free(filter);

    place_page(s, table, dpi);
    refresh_states(s);

    if (s->_seen_tab_h != s->_tab_h)
        InvalidateRect(s->_hwnd, &(RECT){ 0, 0, w, s->_tab_h }, TRUE);
    if (s->_seen_foot_h != s->_foot_h)
        InvalidateRect(s->_hwnd, &(RECT){ 0, h - s->_foot_h, w, h }, TRUE);
    s->_seen_tab_h  = s->_tab_h;
    s->_seen_foot_h = s->_foot_h;
    InvalidateRect(s->_panel, NULL, FALSE);

    perf_span_end(all, "settings layout tab=%d rows=%d content %d px",
                  s->_tab, s->_row_count, s->_content_h);
}

void settings_set_scroll(SettingsWindow* s, int pos)
{
    app_assert(s != NULL);

    int max = settings_larger(0, s->_content_h - s->_panel_h);
    pos = settings_smaller(settings_larger(0, pos), max);
    if (pos == s->_scroll_pos) return;

    s->_scroll_pos = pos;
    place_page(s, config_key_table(NULL), GetDpiForWindow(s->_hwnd));
    apply_scroll_info(s);
    InvalidateRect(s->_panel, NULL, FALSE);
}

int settings_wheel_notches(WPARAM wp)
{
    int delta   = (int)GET_WHEEL_DELTA_WPARAM(wp);
    int notches = delta / WHEEL_DELTA;
    if (!notches && delta) notches = delta > 0 ? 1 : -1;
    return notches;
}
