#include "ui_settings_priv.h"

#include "render.h"
#include "icons.h"
#include "stubs.h"
#include "util.h"
#include "window.h"

/* --------------------------------------------------------------------------
   ui_settings_tests.c - the hooks the self-test suite uses to reach the
   settings dialog: tab selection, control handles, row and band rectangles.
   They exist only in a build that carries the tests.
   -------------------------------------------------------------------------- */

#ifndef WITHOUT_TESTS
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
    if (TabCtrl_SetCurSel(s->_tabs, index) < 0) return false;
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
        if (n == index) return config_key_table(NULL)[s->_rows[r].key].name;
        ++n;
    }
    return NULL;
}

HWND test_settings_control(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    const ConfigKey* found = config_find_key(key);
    if (!found) return NULL;
    const ConfigKey* table = config_key_table(NULL);
    for (int i = 0; i < config_key_count(); ++i)
        if (found == &table[i])
            /* Controls of keys the active page does not list are hidden. */
            return ((GetWindowLongPtrW(s->_control[i], GWL_STYLE) & WS_VISIBLE) != 0)
                   ? s->_control[i] : NULL;
    return NULL;
}

bool test_settings_set_text(SettingsWindow* s, const char* key, const char* text)
{
    app_assert(s != NULL);
    const ConfigKey* found = config_find_key(key);
    if (!found) return false;
    if (!settings_accept(s, found, text)) return false;
    settings_refresh_control(s, (int)(found - config_key_table(NULL)));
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

char* test_settings_opened_text(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    const ConfigKey* found = config_find_key(key);
    return found ? config_value_text(&s->_opened, found) : NULL;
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

static int test_key_index(const SettingsWindow* s, const char* key)
{
    const ConfigKey* found = config_find_key(key);
    if (!found) return -1;
    return (int)(found - config_key_table(NULL));
}

HWND test_settings_revert(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    return ki >= 0 ? s->_revert[ki] : NULL;
}

HWND test_settings_reset(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    return ki >= 0 ? s->_reset[ki] : NULL;
}

int test_settings_chip_count(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    if (ki < 0) return 0;
    int n = 0;
    for (int i = 0; i < MAX_BINDINGS_PER_COMMAND; ++i)
        if (s->_chip[ki * MAX_BINDINGS_PER_COMMAND + i]) ++n;
    return n;
}

HWND test_settings_chip(const SettingsWindow* s, const char* key, int index)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    if (ki < 0 || index < 0 || index >= MAX_BINDINGS_PER_COMMAND) return NULL;
    return s->_chip[ki * MAX_BINDINGS_PER_COMMAND + index];
}

HWND test_settings_swatch_button(const SettingsWindow* s, const char* key)
{
    app_assert(s != NULL);
    int ki = test_key_index(s, key);
    return ki >= 0 ? s->_swatch[ki] : NULL;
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
    *x = s->_panel_x + bx;
    *y = s->_panel_y + by;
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
    return GetScrollInfo(s->_panel, SB_VERT, si) != 0;
}

int test_settings_strip_height(const SettingsWindow* s)
{
    app_assert(s != NULL);
    return s->_tab_h;
}

/* Rows the strip wrapped the tabs into: the tab items sit on that many distinct
    rows. */
int test_settings_strip_rows(const SettingsWindow* s)
{
    app_assert(s != NULL);
    int rows = 0;
    int tops[SETTINGS_TAB_COUNT];
    for (int i = 0; i < SETTINGS_TAB_COUNT; ++i) {
        RECT ir;
        if (!TabCtrl_GetItemRect(s->_tabs, i, &ir)) continue;
        bool seen = false;
        for (int r = 0; r < rows && !seen; ++r) seen = tops[r] == ir.top;
        if (!seen) tops[rows++] = ir.top;
    }
    return rows;
}

bool test_settings_row_rect(const SettingsWindow* s, const char* key, int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    const ConfigKey* found = config_find_key(key);
    if (!found || !x || !y || !w || !h) return false;

    const ConfigKey* table = config_key_table(NULL);
    int ki = -1;
    for (int i = 0; i < config_key_count(); ++i)
        if (found == &table[i]) { ki = i; break; }
    if (ki < 0) return false;

    for (int r = 0; r < s->_row_count; ++r) {
        if (s->_rows[r].type == ROW_CONTROL && s->_rows[r].key == ki) {
            *x = s->_rows[r].cx;
            *y = s->_rows[r].cy;
            *w = s->_rows[r].cw;
            *h = s->_rows[r].ch;
            return true;
        }
    }
    return false;
}

bool test_settings_tab_rect(const SettingsWindow* s, int index, int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    if (!x || !y || !w || !h || index < 0 || index >= SETTINGS_TAB_COUNT) return false;

    RECT rc;
    if (!TabCtrl_GetItemRect(s->_tabs, index, &rc)) return false;

    /* Item rectangles are relative to the tab control's client area. */
    RECT box;
    if (!GetWindowRect(s->_tabs, &box)) return false;
    POINT tl = { box.left, box.top };
    if (!ScreenToClient(s->_hwnd, &tl)) return false;

    *x = tl.x + (int)rc.left;
    *y = tl.y + (int)rc.top;
    *w = (int)(rc.right - rc.left);
    *h = (int)(rc.bottom - rc.top);
    return true;
}

static int key_index_of(const char* key)
{
    const ConfigKey* found = config_find_key(key);
    if (!found) return -1;
    const ConfigKey* table = config_key_table(NULL);
    for (int i = 0; i < config_key_count(); ++i)
        if (found == &table[i]) return i;
    return -1;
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
        *y = row->cy;
        *h = row->h;
        return true;
    }
    return false;
}

bool test_settings_label_rect(const SettingsWindow* s, const char* key,
                              int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    int ki = key_index_of(key);
    if (ki < 0 || !x || !y || !w || !h) return false;

    for (int r = 0; r < s->_row_count; ++r) {
        const SettingsRow* row = &s->_rows[r];
        if (row->type != ROW_CONTROL || row->key != ki) continue;
        *x = s->_pad + s->_indent;
        *y = row->cy;
        *w = row->cx - (s->_pad + s->_indent);
        *h = row->h;
        return true;
    }
    return false;
}

bool test_settings_swatch_rect(const SettingsWindow* s, const char* key,
                               int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    int ki = key_index_of(key);
    if (ki < 0 || !x || !y || !w || !h) return false;

    for (int r = 0; r < s->_row_count; ++r) {
        const SettingsRow* row = &s->_rows[r];
        if (row->type != ROW_CONTROL || row->key != ki) continue;
        *x = row->sx; *y = row->sy; *w = row->sw; *h = row->sh;
        return true;
    }
    return false;
}

bool test_settings_status_rect(const SettingsWindow* s, int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    if (!x || !y || !w || !h) return false;

    RECT client;
    if (!GetClientRect(s->_hwnd, &client)) return false;
    UINT dpi = GetDpiForWindow(s->_hwnd);
    *x = s->_pad;
    *y = (client.bottom - client.top) - dpi_scale(SET_FOOT_H, dpi) + dpi_scale(6, dpi);
    *w = (client.right - client.left) - 4 * dpi_scale(SET_BTN_W, dpi) - s->_pad;
    *h = dpi_scale(SET_WARN_H, dpi);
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
    if (!GetClientRect(s->_hwnd, &client)) return false;
    UINT dpi = GetDpiForWindow(s->_hwnd);

    *x = s->_pad;
    *y = (client.bottom - client.top) - s->_foot_h + index * dpi_scale(SET_WARN_H, dpi);
    *w = (client.right - client.left) - s->_pad;
    *hh = dpi_scale(SET_WARN_H, dpi);
    return true;
}

bool test_settings_swatch(const SettingsWindow* s, const char* key, int* r, int* g, int* b)
{
    app_assert(s != NULL);
    const ConfigKey* found = config_find_key(key);
    if (!found || !r || !g || !b) return false;

    char* text = config_value_text(&s->_stage, found);
    bool ok = settings_hex_to_rgb(text, r, g, b);
    free(text);
    return ok;
}
#endif // !WITHOUT_TESTS
