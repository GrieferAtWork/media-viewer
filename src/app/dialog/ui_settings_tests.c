#include "../application_windows.h"
#include "ui_settings_priv.h"

#include "../render.h"
#include "../icons.h"
#include "../stubs.h"
#include "../util.h"
#include "../window.h"
#include "../tests/test_frame.h"

/* --------------------------------------------------------------------------
 * ui_settings_tests.c - the hooks the self-test suite uses to reach the
 * settings dialog: tab selection, control handles, row and band rectangles.
 * They exist only in a build that carries the tests.
 * -------------------------------------------------------------------------- */

#ifndef WITHOUT_TESTS

static int test_key_index(const SettingsWindow* s, const char* key)
{
    (void)s;
    const ConfigKey* found = config_find_key(key);
    if (!found) return -1;
    return (int)(found - config_key_table());
}

/* A window's rectangle in the settings window's client coordinates. */
static bool window_rect_in_owner(HWND h, const SettingsWindow* s,
                                 int* x, int* y, int* w, int* hh)
{
    if (!h || !x || !y || !w || !hh) return false;
    RECT r;
    if (!app_GetWindowRect(s->_app, h, &r)) return false;
    POINT tl = { r.left, r.top };
    if (!app_ScreenToClient(s->_app, s->_hwnd, &tl)) return false;
    *x = (int)tl.x;
    *y = (int)tl.y;
    *w = (int)(r.right - r.left);
    *hh = (int)(r.bottom - r.top);
    return true;
}

int test_settings_tab_count(const SettingsWindow* s)
{
    app_assert(s != NULL);
    return SETTINGS_TAB_COUNT;
}

const char* test_settings_tab_id(const SettingsWindow* s, int index)
{
    app_assert(s != NULL);
    if (index < 0 || index >= SETTINGS_TAB_COUNT) return NULL;
    return g_tabs[index].id;
}

/* A capture of the whole settings window, child controls included. */
Frame* test_settings_capture(const SettingsWindow* s)
{
    app_assert(s != NULL);
    return test_window_capture(s->_hwnd);
}

HWND test_settings_tab_control(const SettingsWindow* s)
{
    app_assert(s != NULL);
    return s->_tabs;
}

/* Select a tab through the tab control and rebuild the page. */
bool test_settings_select_tab(SettingsWindow* s, int index)
{
    app_assert(s != NULL);
    if (index < 0 || index >= SETTINGS_TAB_COUNT) return false;
    if (app_SendMessageW(s->_app, s->_tabs, TCM_SETCURSEL, (WPARAM)index, 0) < 0) return false;
    s->_dirty = true;
    settings_layout(s);
    return true;
}

int test_settings_active_tab(const SettingsWindow* s)
{
    app_assert(s != NULL);
    return s->_tab;
}

int test_settings_control_count(const SettingsWindow* s)
{
    app_assert(s != NULL);
    int n = 0;
    for (int r = 0; r < s->_row_count; ++r)
        if (s->_rows[r].type == ROW_CONTROL) ++n;
    return n;
}

const char* test_settings_control_name(const SettingsWindow* s, int index)
{
    app_assert(s != NULL);
    int n = 0;
    for (int r = 0; r < s->_row_count; ++r) {
        if (s->_rows[r].type != ROW_CONTROL) continue;
        if (n == index) return config_key_table()[s->_rows[r].key].name;
        ++n;
    }
    return NULL;
}

HWND test_settings_control(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    if (ki < 0) return NULL;
    return test_settings_key_on_page(s, ki) ? s->_ctl[ki].value : NULL;
}

bool test_settings_set_text(SettingsWindow* s, const char* key, const char* text)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    if (ki < 0) return false;
    const ConfigKey* found = &config_key_table()[ki];
    if (!settings_accept(s, found, text)) return false;
    settings_refresh_control(s, ki);
    settings_layout(s);
    return true;
}

bool test_settings_set_bool(SettingsWindow* s, const char* key, bool value)
{
    return test_settings_set_text(s, key, value ? "true" : "false");
}

bool test_settings_set_enum(SettingsWindow* s, const char* key, const char* value)
{
    return test_settings_set_text(s, key, value);
}

char* test_settings_stage_text(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    const ConfigKey* found = config_find_key(key);
    return found ? config_value_text(&s->_stage, found) : NULL;
}

int test_settings_pending(const SettingsWindow* s)
{
    app_assert(s != NULL);
    return s->_pending;
}

int test_settings_warning_count(const SettingsWindow* s)
{
    app_assert(s != NULL);
    return config_warnings_count(&s->_warnings);
}

const char* test_settings_warning(const SettingsWindow* s, int index)
{
    app_assert(s != NULL);
    return config_warnings_at(&s->_warnings, index);
}

HWND test_settings_button(const SettingsWindow* s, const char* which)
{
    app_assert(s != NULL);
    if (!which) return NULL;
    if (_stricmp(which, "apply") == 0)  return s->_apply;
    if (_stricmp(which, "save") == 0)   return s->_save;
    if (_stricmp(which, "cancel") == 0) return s->_cancel;
    return NULL;
}

HWND test_settings_revert(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    return ki >= 0 ? s->_ctl[ki].revert : NULL;
}

HWND test_settings_reset(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    return ki >= 0 ? s->_ctl[ki].reset : NULL;
}

int test_settings_chip_count(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    return ki >= 0 ? s->_ctl[ki].chip_count : 0;
}

HWND test_settings_chip(const SettingsWindow* s, const char* key, int index)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    if (ki < 0 || index < 0 || index >= s->_ctl[ki].chip_count) return NULL;
    return s->_ctl[ki].chip[index];
}

HWND test_settings_swatch_button(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    return ki >= 0 ? s->_ctl[ki].swatch : NULL;
}

HWND test_settings_spin(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    return ki >= 0 ? s->_ctl[ki].spin : NULL;
}

HWND test_settings_filter(const SettingsWindow* s)
{
    app_assert(s != NULL);
    return s->_filter;
}

bool test_settings_scroll(const SettingsWindow* s, int* max, int* pos)
{
    app_assert(s != NULL);
    if (!max || !pos) return false;
    *max = settings_larger(0, s->_content_h - s->_panel_h);
    *pos = s->_scroll_pos;
    return true;
}

/* Scroll the page until the row of `key` is inside the page window: rows below
 * its bottom are clipped by it and paint nothing. */
bool test_settings_reveal_row(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    if (ki < 0) return false;

    for (int r = 0; r < s->_row_count; ++r) {
        const SettingsRow* row = &s->_rows[r];
        if (row->type != ROW_CONTROL || row->key != ki) continue;

        int bottom = s->_scroll_pos + s->_panel_h;
        int want = (row->y >= s->_scroll_pos) ? row->y + row->h - s->_panel_h
                                             : row->y;
        settings_set_scroll((SettingsWindow*)s, want);
        return true;
    }
    return false;
}

bool test_settings_panel_rect(const SettingsWindow* s, int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    if (!x || !y || !w || !h) return false;
    *x = s->_pad;
    *y = s->_panel_top;
    *w = s->_panel_w;
    *h = s->_panel_h;
    return s->_panel_h > 0;
}

/* The page window carries the scroll bar; it is returned when the bar is shown. */
HWND test_settings_scrollbar(const SettingsWindow* s)
{
    app_assert(s != NULL);
    int x, y, w, h;
    return settings_panel_bar_rect(s, &x, &y, &w, &h) ? s->_panel : NULL;
}

bool test_settings_scrollbar_rect(const SettingsWindow* s, int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    if (!x || !y || !w || !h) return false;

    int bx, by, bw, bh;
    if (!settings_panel_bar_rect(s, &bx, &by, &bw, &bh)) return false;
    *x = s->_pad + bx;
    *y = s->_panel_top + by;
    *w = bw;
    *h = bh;
    return true;
}

bool test_settings_scroll_info(const SettingsWindow* s, SCROLLINFO* si)
{
    app_assert(s != NULL);
    if (!si) return false;
    si->cbSize = sizeof(*si);
    si->fMask  = SIF_ALL;
    return app_GetScrollInfo(s->_app, s->_panel, SB_VERT, si) != 0;
}

int test_settings_strip_height(const SettingsWindow* s)
{
    app_assert(s != NULL);
    return s->_tab_h;
}

/* Rows the strip wrapped the tabs into: the tab items sit on that many distinct
 * rows. */
int test_settings_strip_rows(const SettingsWindow* s)
{
    app_assert(s != NULL);
    int rows = 0;
    int tops[SETTINGS_TAB_COUNT];
    for (int i = 0; i < SETTINGS_TAB_COUNT; ++i) {
        RECT ir;
        if (!app_SendMessageW(s->_app, s->_tabs, TCM_GETITEMRECT, (WPARAM)i, (LPARAM)&ir)) continue;
        bool seen = false;
        for (int r = 0; r < rows && !seen; ++r) seen = tops[r] == ir.top;
        if (!seen) tops[rows++] = ir.top;
    }
    return rows;
}

/* The rectangle a key's control occupies, in the settings window's client
 * coordinates. */
bool test_settings_row_rect(const SettingsWindow* s, const char* key,
                            int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    if (ki < 0) return false;
    return window_rect_in_owner(s->_ctl[ki].value, s, x, y, w, h);
}

bool test_settings_tab_rect(const SettingsWindow* s, int index,
                            int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    if (!x || !y || !w || !h || index < 0 || index >= SETTINGS_TAB_COUNT) return false;

    RECT rc;
    if (!app_SendMessageW(s->_app, s->_tabs, TCM_GETITEMRECT, (WPARAM)index, (LPARAM)&rc)) return false;

    /* Item rectangles are relative to the tab control's client area. */
    RECT box;
    if (!app_GetWindowRect(s->_app, s->_tabs, &box)) return false;
    POINT tl = { box.left, box.top };
    if (!app_ScreenToClient(s->_app, s->_hwnd, &tl)) return false;

    *x = (int)(tl.x + rc.left);
    *y = (int)(tl.y + rc.top);
    *w = (int)(rc.right - rc.left);
    *h = (int)(rc.bottom - rc.top);
    return true;
}

int test_settings_heading_count(const SettingsWindow* s)
{
    app_assert(s != NULL);
    int n = 0;
    for (int r = 0; r < s->_row_count; ++r)
        if (s->_rows[r].type == ROW_SECTION) ++n;
    return n;
}

bool test_settings_heading_rect(const SettingsWindow* s, int index,
                                int* x, int* y, int* h)
{
    app_assert(s != NULL);
    if (!x || !y || !h) return false;

    int seen = 0;
    for (int r = 0; r < s->_row_count; ++r) {
        const SettingsRow* row = &s->_rows[r];
        if (row->type != ROW_SECTION) continue;
        if (seen++ != index) continue;
        *x = s->_pad;
        *y = s->_panel_top + row->y - s->_scroll_pos;
        *h = row->h;
        return true;
    }
    return false;
}

bool test_settings_label_rect(const SettingsWindow* s, const char* key,
                              int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    if (ki < 0 || !x || !y || !w || !h) return false;

    for (int r = 0; r < s->_row_count; ++r) {
        const SettingsRow* row = &s->_rows[r];
        if (row->type != ROW_CONTROL || row->key != ki) continue;
        *x = s->_pad + s->_indent;
        *y = s->_panel_top + row->y - s->_scroll_pos;
        *w = row->x - s->_indent;
        *h = row->h;
        return true;
    }
    return false;
}

bool test_settings_swatch_rect(const SettingsWindow* s, const char* key,
                               int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    if (ki < 0) return false;
    return window_rect_in_owner(s->_ctl[ki].swatch, s, x, y, w, h);
}

bool test_settings_status_rect(const SettingsWindow* s, int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    if (!x || !y || !w || !h) return false;

    RECT client;
    if (!app_GetClientRect(s->_app, s->_hwnd, &client)) return false;
    UINT dpi = app_GetDpiForWindow(s->_app, s->_hwnd);
    *x = s->_pad;
    *y = (client.bottom - client.top) - dpi_scale(SET_FOOT_H, dpi) + dpi_scale(6, dpi);
    *w = (client.right - client.left) - 4 * dpi_scale(SET_BTN_W, dpi) - s->_pad;
    *h = (client.bottom - client.top) - *y;
    return true;
}

/* One warning line of the status band. */
bool test_settings_warning_rect(const SettingsWindow* s, int index,
                                int* x, int* y, int* w, int* hh)
{
    app_assert(s != NULL);
    if (!x || !y || !w || !hh) return false;

    int lines = config_warnings_count(&s->_warnings);
    if (lines > SET_MAX_WARN) lines = SET_MAX_WARN;
    if (index < 0 || index >= lines) return false;

    RECT client;
    if (!app_GetClientRect(s->_app, s->_hwnd, &client)) return false;
    UINT dpi = app_GetDpiForWindow(s->_app, s->_hwnd);

    *x = s->_pad;
    *y = (client.bottom - client.top) - s->_foot_h + index * dpi_scale(SET_WARN_H, dpi);
    *w = (client.right - client.left) - s->_pad;
    *hh = dpi_scale(SET_WARN_H, dpi);
    return true;
}

bool test_settings_swatch(const SettingsWindow* s, const char* key, color_bgr* out)
{
    app_assert(s != NULL);
    const ConfigKey* found = config_find_key(key);
    if (!found || !out) return false;

    char* text = config_value_text(&s->_stage, found);
    bool ok = settings_hex_to_rgb(text, out);
    free(text);
    return ok;
}

#endif // !WITHOUT_TESTS
