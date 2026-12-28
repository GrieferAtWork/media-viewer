#include "../application_windows.h"
#include "ui_settings_priv.h"

#include "../render.h"
#include "../util.h"
#include "../window.h"

/* --------------------------------------------------------------------------
 * ui_settings_page.c - the page: the rows of the tab in view, the visibility of
 * the controls belonging to them, and their placement inside the page window.
 * Nothing here creates or destroys a window: every control of every key exists
 * since WM_CREATE (ui_settings.c).

 * A row is stored in page-content coordinates: `y` is its offset inside the
 * content, the scroll offset is applied when it is placed.
 * -------------------------------------------------------------------------- */

static bool key_listed(const SettingsWindow* s, const ConfigKey* key, const char* filter)
{
    if (s->_tab == ALL_TAB) return settings_contains_ci(key->name, filter);
    return key->tab && _stricmp(key->tab, g_tabs[s->_tab].id) == 0;
}

static int compare_names(const void* a, const void* b)
{
    const ConfigKey* table = config_key_table();
    return _stricmp(table[*(const int*)a].name, table[*(const int*)b].name);
}

#ifndef WITHOUT_TESTS
bool test_settings_key_on_page(const SettingsWindow* s, int key_index)
{
    app_assert(s != NULL);
    if (key_index < 0 || key_index >= config_key_count()) return false;
    return s->_ctl[key_index].on_page;
}
#endif // !WITHOUT_TESTS

/* Height of a control: a dropdown is one row per option plus the selection
 * field, so its dropped list holds every value without a scroll bar. */
static int control_height(const ConfigKey* key, int row_h, UINT dpi)
{
    if (key->kind == CFG_LONG_STRING) return row_h;
    if (key->kind == CFG_ENUM)   return dpi_scale(SET_EDIT_H, dpi) * (key->enum_count + 2);
    return dpi_scale(SET_EDIT_H, dpi);
}

/* ---------------------------------------------------------------- measuring */

static int measure_label_width(SettingsWindow* s, const ConfigKey* table,
                               const char* filter, HDC dc, UINT dpi)
{
    perf_span(labels);

    int widest = 0;
    for (int i = 0; i < config_key_count(); ++i) {
        if (!key_listed(s, &table[i], filter)) continue;
        const char* head = (s->_tab == ALL_TAB) ? table[i].name : table[i].label;
        wchar_t* wide = wide_from_utf8(head);
        if (!wide) continue;
        SIZE sz;
        gle_warnif(!GetTextExtentPoint32W(dc, wide, (int)wcslen(wide), &sz));
        free(wide);
        if (sz.cx > widest) widest = sz.cx;
    }

    perf_span_end(labels, "settings label widths over %d keys", config_key_count());
    return widest;
}

/* The width of a trigger chip: the cross, a space and the trigger name. */
static int chip_width(const char* trigger, HDC dc, UINT dpi)
{
    wchar_t* label = wide_from_utf8(trigger);
    if (!label) return 0;
    SIZE sz;
    gle_warnif(!GetTextExtentPoint32W(dc, label, (int)wcslen(label), &sz));
    free(label);
    return sz.cx + dpi_scale(16, dpi);
}

/* Letter the chips of a binding key and return the width its control keeps: the
 * chips that fit in the column are shown, the control takes exactly the rest,
 * so the last chip of the row ends at the page edge. Returns the width the
 * control keeps. */
static int prepare_chips(SettingsWindow* s, const ConfigKey* key, SettingsControl* ctl,
                         HDC dc, int cw, UINT dpi)
{
    app_assert(ctl != NULL);
    perf_span(chips);

    int staged = s->_stage.binding_count[key->slot];
    if (staged > MAX_BINDINGS_PER_COMMAND) staged = MAX_BINDINGS_PER_COMMAND;

    int gap  = dpi_scale(SET_CHIP_GAP, dpi);
    int room = settings_larger(SET_EDIT_MIN_W, cw - SET_EDIT_MIN_W);
    int taken = 0;
    int count = 0;

    for (int i = 0; i < staged; ++i) {
        char* trig = binding_trigger_text(&s->_stage.bindings[key->slot][i]);
        if (!trig) continue;

        int w = chip_width(trig, dc, dpi);
        if (taken + w + gap > room) { free(trig); break; }

        ctl->chip_w[i] = w;
        taken += w + gap;
        ++count;

        wchar_t* text = (wchar_t*)calloc(sizeof(wchar_t) * (strlen(trig) + 3), 1);
        if (text) {
            text[0] = L'\u00d7'; text[1] = L' ';
            for (size_t k = 0; trig[k]; ++k) text[2 + k] = (wchar_t)trig[k];
            gle_warnif(!app_SetWindowTextW(s->_app, ctl->chip[i], text));
            free(text);
        }

        free(trig);
    }

    ctl->chip_count = count;
    perf_span_end(chips, "settings chips of '%s': %d shown", key->name, count);
    return cw - taken;
}

/* The tab strip wraps its items into rows on its own: lay it out tall, measure
 * the rows it used, then shrink to exactly that height so the band and the
 * control end at the same pixel. The rows only depend on the width and the
 * font, so this runs only when one of them changes. */
static void measure_strip(SettingsWindow* s, int w, UINT dpi)
{
    if (s->_strip_w == w && s->_strip_dpi == (int)dpi) {
        RECT tr;
        if (app_GetWindowRect(s->_app, s->_tabs, &tr) && tr.bottom - tr.top != s->_tab_h)
            gle_warnif(!app_MoveWindow(s->_app, s->_tabs, 0, 0, w, s->_tab_h, TRUE));
        return;
    }

    s->_strip_w   = w;
    s->_strip_dpi = (int)dpi;

    int tab_row_h = dpi_scale(SET_TAB_H, dpi);
    gle_warnif(!app_MoveWindow(s->_app, s->_tabs, 0, 0, w, tab_row_h * 3, TRUE));

    int used = 0;
    for (int i = 0; i < SETTINGS_TAB_COUNT; ++i) {
        RECT ir;
        if (app_SendMessageW(s->_app, s->_tabs, TCM_GETITEMRECT, (WPARAM)i, (LPARAM)&ir) && ir.bottom > used) used = (int)ir.bottom;
    }
    s->_tab_h = used > 0 ? used : tab_row_h;
    gle_warnif(!app_MoveWindow(s->_app, s->_tabs, 0, 0, w, s->_tab_h, TRUE));
}

/* ---------------------------------------------------------------- the rows */

static void grow_rows(SettingsWindow* s, int needed)
{
    if (s->_row_cap >= needed) return;

    SettingsRow* grown = (SettingsRow*)calloc((size_t)needed, sizeof(SettingsRow));
    if (!grown) return;
    free(s->_rows);
    s->_rows    = grown;
    s->_row_cap = needed;
}

/* The rows of the page: which keys it lists and how tall each row is. The row
 * set and its height do not depend on the column widths, so they come first. */
static void build_rows(SettingsWindow* s, const ConfigKey* table,
                       const char* filter, UINT dpi)
{
    perf_span(rows);

    int keys = config_key_count();
    int listed = 0;
    for (int i = 0; i < keys; ++i) {
        s->_ctl[i].on_page = key_listed(s, &table[i], filter);
        s->_ctl[i].chip_count = 0;
        if (s->_ctl[i].on_page) ++listed;
    }
    grow_rows(s, listed * 3 + 2);
    s->_row_count = 0;

    int* order = (int*)calloc(sizeof(int) * (size_t)settings_larger(1, listed), 1);
    if (!order) return;
    int n = 0;
    for (int i = 0; i < keys; ++i)
        if (s->_ctl[i].on_page) order[n++] = i;
    if (s->_tab == ALL_TAB) qsort(order, (size_t)listed, sizeof(int), compare_names);

    int y = 0;
    const char* section = NULL, *sub = NULL;

    if (s->_tab == ALL_TAB) {
        SettingsRow* fr = &s->_rows[s->_row_count++];
        fr->key = -1; fr->type = ROW_FILTER; fr->head = NULL;
        fr->y = 0;
        fr->h = dpi_scale(SET_ROW_H, dpi);
        y += fr->h;
    }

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
         * has no room to wrap. */
        row->h    = (key->kind == CFG_LONG_STRING) ? dpi_scale(SET_TALL_H, dpi)
                                                  : dpi_scale(SET_ROW_H, dpi);

        y += row->h;
    }

    free(order);
    s->_content_h = y;

    perf_span_end(rows, "settings rows: %d of %d keys listed, %d rows", listed, keys, s->_row_count);
}

/* Give every row its control column: the label takes its measured width, the
 * swatch and the trigger chips take their space off the rest of the column, and
 * the chips that no longer fit are not shown. */
static void size_columns(SettingsWindow* s, const ConfigKey* table, HDC dc, UINT dpi)
{
    int gap  = dpi_scale(8, dpi);
    int icon = dpi_scale(SET_ICON_W, dpi);
    int glyph = 2 * icon + gap;

    for (int r = 0; r < s->_row_count; ++r) {
        SettingsRow* row = &s->_rows[r];
        row->x = s->_indent + s->_label_w + gap;

        int cw = s->_panel_w - (row->type == ROW_FILTER ? 0 : glyph) - row->x;
        const ConfigKey* key = (row->key < 0) ? NULL : &table[row->key];

        if (key && key->kind == CFG_COLOUR) cw -= gap + dpi_scale(SET_SWATCH_W, dpi);
        if (key && key->kind == CFG_INT)   cw -= gap + dpi_scale(SET_SPIN_W, dpi);

        if (key && key->kind == CFG_BINDING && dc)
            row->w = prepare_chips(s, key, &s->_ctl[row->key], dc, cw, dpi);
        else
            row->w = settings_larger(SET_EDIT_MIN_W, cw);
    }
}

/* Signature of the chip set a page shows: the count and the width of every
 * shown chip, so a trigger whose text gets longer or shorter counts as a
 * change even when the number of chips stays the same. */
static unsigned chip_signature(const SettingsWindow* s)
{
    unsigned sig = 0;
    for (int i = 0; i < config_key_count(); ++i) {
        const SettingsControl* ctl = &s->_ctl[i];
        sig = sig * 1000003u + (unsigned)ctl->chip_count;
        for (int k = 0; k < ctl->chip_count; ++k)
            sig = sig * 31u + (unsigned)ctl->chip_w[k];
    }
    return sig;
}

/* ---------------------------------------------------------------- placement */

/* Showing or hiding a window repaints on its own, so visibility travels with
 * the move: every window of every key is accounted for in one deferred batch
 * and lands in a single screen-refreshing cycle. A control is entered only
 * when its state or its geometry changed, since each deferred entry costs a
 * pass over the parent's children. A row scrolled out of the page window is
 * clipped by it and keeps the geometry the layout gave it. */
static void place_control(SettingsWindow* s, HDWP* batch, HWND h,
                          int x, int y, int w, int hh, bool shown)
{
    if (!h) return;

    bool is_shown = (app_GetWindowLongPtrW(s->_app, h, GWL_STYLE) & WS_VISIBLE) != 0;
    UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;

    if (!shown) {
        if (!is_shown) return;
        flags |= SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE;
    } else {
        flags |= SWP_SHOWWINDOW;

        RECT cur;
        if (is_shown && app_GetWindowRect(s->_app, h, &cur)) {
            POINT tl = { cur.left, cur.top };
            if (app_ScreenToClient(s->_app, s->_panel, &tl) &&
                tl.x == x && tl.y == y && (int)(cur.right - cur.left) == w)
                return;
        }
        hh = settings_larger(1, hh);
    }

    if (*batch) {
        HDWP next = app_DeferWindowPos(s->_app, *batch, h, NULL, x, y, w, hh, flags);
        if (next) { *batch = next; return; }
        /* A deferral that fails ends the batch: the rest go one by one. */
        *batch = NULL;
    }

    app_ShowWindow(s->_app, h, shown ? SW_SHOWNA : SW_HIDE);
    if (shown) gle_warnif(!app_MoveWindow(s->_app, h, x, y, w, hh, TRUE));
}

/* A window of a key that is not on the page: hidden, its geometry left alone
 * until the key is listed again. */
static void hide_control(SettingsWindow* s, HDWP* batch, HWND h)
{
    place_control(s, batch, h, 0, 0, 1, 1, false);
}

static void place_page(SettingsWindow* s, const ConfigKey* table, UINT dpi)
{
    perf_span(place);

    int gap  = dpi_scale(8, dpi);
    int icon = dpi_scale(SET_ICON_W, dpi);
    int glyph = 2 * icon + gap;

    /* Every window of every key is accounted for, so a page cannot leave one
     * behind; the count is the upper bound of the batch. */
    HDWP batch = BeginDeferWindowPos(config_key_count() * (5 + MAX_BINDINGS_PER_COMMAND) + 2);
    gle_warnif(!batch);

    for (int i = 0; i < config_key_count(); ++i) {
        SettingsControl* ctl = &s->_ctl[i];
        if (ctl->on_page) continue;
        hide_control(s, &batch, ctl->value);
        hide_control(s, &batch, ctl->spin);
        hide_control(s, &batch, ctl->swatch);
        hide_control(s, &batch, ctl->revert);
        hide_control(s, &batch, ctl->reset);
        for (int k = 0; k < MAX_BINDINGS_PER_COMMAND; ++k)
            hide_control(s, &batch, ctl->chip[k]);
    }

    if (s->_tab != ALL_TAB) hide_control(s, &batch, s->_filter);

    for (int r = 0; r < s->_row_count; ++r) {
        const SettingsRow* row = &s->_rows[r];

        int y = row->y - s->_scroll_pos;

        if (row->type == ROW_FILTER) {
            place_control(s, &batch, s->_filter, row->x, y, row->w, dpi_scale(SET_EDIT_H, dpi), true);
            continue;
        }
        if (row->type != ROW_CONTROL) continue;

        const ConfigKey* key = &table[row->key];
        SettingsControl* ctl = &s->_ctl[row->key];

        place_control(s, &batch, ctl->value, row->x, y, row->w, control_height(key, row->h, dpi), true);

        if (key->kind == CFG_INT) {
            int px = row->x + row->w + gap;
            int pw = settings_larger(1, s->_panel_w - glyph - px);
            place_control(s, &batch, ctl->spin, px, y, pw, row->h, true);
        }

        if (key->kind == CFG_COLOUR) {
            int sx = row->x + row->w + gap;
            int sw = settings_larger(1, s->_panel_w - glyph - sx);
            place_control(s, &batch, ctl->swatch, sx, y, sw, row->h, true);
        }

        /* The band is flush with the page edge: revert, a gap, reset. */
        int gx = s->_panel_w - glyph;
        place_control(s, &batch, ctl->revert, gx + gap / 2, y, icon, icon, true);
        place_control(s, &batch, ctl->reset,  gx + gap + icon, y, icon, icon, true);

        if (key->kind == CFG_BINDING) {
            int chip_gap = dpi_scale(SET_CHIP_GAP, dpi);
            int chip_x = row->x + row->w + chip_gap;
            for (int i = 0; i < MAX_BINDINGS_PER_COMMAND; ++i) {
                if (i >= ctl->chip_count) { hide_control(s, &batch, ctl->chip[i]); continue; }
                place_control(s, &batch, ctl->chip[i], chip_x, y, ctl->chip_w[i], row->h, true);
                chip_x += ctl->chip_w[i] + chip_gap;
            }
        }
    }

    if (batch) gle_warnif(!EndDeferWindowPos(batch));

    perf_span_end(place, "settings placement of %d rows", s->_row_count);
}

static void set_button_state(HWND h, bool enabled)
{
    if (!h) return;
    if (app_IsWindowEnabled(mainthread_try_getapp(), h) != (BOOL)enabled) {
        app_EnableWindow(mainthread_try_getapp(), h, enabled);
        gle_warnif(!app_InvalidateRect(mainthread_try_getapp(), h, NULL, FALSE));   /* EnableWindow does not repaint */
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

/* ---------------------------------------------------------------- scrolling */

/* The content column of the page: everything left of the scroll bar. */
static bool page_content_rect(const SettingsWindow* s, RECT* out)
{
    app_assert(s != NULL);
    app_assert(out != NULL);

    RECT client;
    if (!app_GetClientRect(s->_app, s->_panel, &client)) return false;

    int bx, by, bw, bh;
    int right = client.right;
    if (settings_panel_bar_rect(s, &bx, &by, &bw, &bh) && bx < right) right = bx;
    if (right <= 0) return false;

    *out = (RECT){ 0, 0, right, client.bottom };
    return true;
}

/* Shift the page and its controls by `delta` content pixels: positive `delta`
 * brings content from below into view. The scroll bar stands to the right of
 * the content column and is left out of the clip; every child of the page moves
 * with the content, so no control is placed again here. */
static void scroll_page(SettingsWindow* s, int delta)
{
    RECT clip;
    if (!page_content_rect(s, &clip)) return;

    gle_warnif(!app_ScrollWindowEx(s->_app, s->_panel, 0, -delta, NULL, &clip, NULL, NULL,
                               SW_SCROLLCHILDREN | SW_INVALIDATE));
}

/* The page window's scroll bar: a page that covers the whole range shows no
 * thumb. nMax is the last position, hence content_h - 1. */
static void apply_scroll_info(SettingsWindow* s)
{
    SCROLLINFO si;
    si.cbSize = sizeof(si);
    si.fMask  = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin   = 0;
    si.nMax   = settings_larger(0, s->_content_h - 1);
    si.nPage  = (UINT)s->_panel_h;
    si.nPos   = s->_scroll_pos;
    app_SetScrollInfo(s->_app, s->_panel, SB_VERT, &si, TRUE);
}

/* The status band spans the bottom edge; the footer buttons sit at its right
 * edge, in band coordinates. */
static void place_footer(SettingsWindow* s, int w, int h, UINT dpi)
{
    int btn_w = dpi_scale(SET_BTN_W, dpi);
    int btn_h = dpi_scale(SET_BTN_H, dpi);
    int gap   = dpi_scale(SET_CHIP_GAP, dpi);
    int right = w - s->_pad;
    int y     = s->_foot_h - dpi_scale(SET_FOOT_H, dpi) + dpi_scale(6, dpi);

    gle_warnif(!app_MoveWindow(s->_app, s->_foot, 0, h - s->_foot_h, w, s->_foot_h, TRUE));
    gle_warnif(!app_MoveWindow(s->_app, s->_cancel, right - btn_w,               y, btn_w, btn_h, TRUE));
    gle_warnif(!app_MoveWindow(s->_app, s->_save,   right - 2 * btn_w - gap,    y, btn_w, btn_h, TRUE));
    gle_warnif(!app_MoveWindow(s->_app, s->_apply,  right - 3 * btn_w - 2 * gap, y, btn_w, btn_h, TRUE));
}

/* ---------------------------------------------------------------- layout */

void settings_layout(SettingsWindow* s)
{
    app_assert(s != NULL);
    if (!s->_dirty) return;
    s->_dirty = false;

    RECT client;
    if (!app_GetClientRect(s->_app, s->_hwnd, &client)) return;
    int w = client.right - client.left;
    int h = client.bottom - client.top;
    if (w < 1 || h < 1) return;

    perf_span(all);

    UINT dpi = app_GetDpiForWindow(s->_app, s->_hwnd);
    const ConfigKey* table = config_key_table();

    s->_tab = (int)app_SendMessageW(s->_app, s->_tabs, TCM_GETCURSEL, 0, 0);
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
    gle_warnif(!app_MoveWindow(s->_app, s->_panel, s->_pad, s->_panel_top, w - s->_pad, s->_panel_h, TRUE));
    place_footer(s, w, h, dpi);

    char* filter = (s->_tab == ALL_TAB) ? settings_window_text_utf8(s->_app, s->_filter) : NULL;

    /* The bar takes width off the column only when the page overflows; its width
     * is known once the scroll range is set, so the rows are built first and the
     * column sized with the bar the page has. */
    build_rows(s, table, filter, dpi);

    int max_scroll = settings_larger(0, s->_content_h - s->_panel_h);
    if (s->_scroll_pos > max_scroll) settings_set_scroll(s, max_scroll);
    apply_scroll_info(s);
    s->_bar_w = settings_panel_bar_width(s);

    s->_panel_w = settings_larger(1, w - s->_pad - s->_bar_w);

    HDC meas = app_GetDC(s->_app, s->_hwnd);
    if (meas) {
        gle_warnif(SelectObject(meas, s->_label_font) == HGDI_ERROR);
        s->_label_w = measure_label_width(s, table, filter, meas, dpi);
        app_ReleaseDC(s->_app, s->_hwnd, meas);
    }
    s->_label_w = settings_larger(dpi_scale(120, dpi),
                                  settings_smaller(s->_label_w + dpi_scale(12, dpi),
                                                   s->_panel_w - s->_indent));

    meas = app_GetDC(s->_app, s->_panel);
    if (meas) gle_warnif(SelectObject(meas, s->_label_font) == HGDI_ERROR);
    size_columns(s, table, meas, dpi);
    if (meas) app_ReleaseDC(s->_app, s->_panel, meas);

    /* The controls are placed once and touched again only when the page itself
     * changed: its tab, its filter, its dpi, the chips of a binding row or the
     * width of the content column. A height change or a scroll leaves every
     * control where it is. */
    unsigned chips = chip_signature(s);

    bool same_filter = (filter && s->_placed_filter && strcmp(filter, s->_placed_filter) == 0) ||
                       (!filter && !s->_placed_filter);
    if (s->_panel_w != s->_placed_w || s->_tab != s->_placed_tab ||
        (int)dpi != s->_placed_dpi || chips != s->_placed_chips || !same_filter) {
        place_page(s, table, dpi);

        s->_placed_w    = s->_panel_w;
        s->_placed_tab  = s->_tab;
        s->_placed_dpi  = (int)dpi;
        s->_placed_chips = chips;
        free(s->_placed_filter);
        s->_placed_filter = filter ? heap_strdup(filter) : NULL;
    }

    free(filter);

    refresh_states(s);

    /* The band repaints its own face, status line and warnings. */
    gle_warnif(!app_InvalidateRect(s->_app, s->_foot, NULL, FALSE));
    gle_warnif(!app_InvalidateRect(s->_app, s->_panel, NULL, FALSE));

    perf_span_end(all, "settings layout tab=%d rows=%d content %d px",
                  s->_tab, s->_row_count, s->_content_h);
}

void settings_set_scroll(SettingsWindow* s, int pos)
{
    app_assert(s != NULL);

    int max = settings_larger(0, s->_content_h - s->_panel_h);
    pos = settings_smaller(settings_larger(0, pos), max);
    if (pos == s->_scroll_pos) return;

    scroll_page(s, pos - s->_scroll_pos);
    s->_scroll_pos = pos;
    apply_scroll_info(s);
}

int settings_wheel_notches(WPARAM wp)
{
    int delta   = (int)GET_WHEEL_DELTA_WPARAM(wp);
    int notches = delta / WHEEL_DELTA;
    if (!notches && delta) notches = delta > 0 ? 1 : -1;
    return notches;
}
