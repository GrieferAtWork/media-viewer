#include "ui_settings_priv.h"

#include "render.h"
#include "icons.h"
#include "stubs.h"
#include "util.h"
#include "window.h"

/* --------------------------------------------------------------------------
   ui_settings.c - the settings window object.

   The dialog is built from the config key table: the tabs group the keys, and
   "All settings" lists every key the app knows about, including keys with no
   tab of their own. Adding a setting needs no change here.

   Edits go into a staged copy of the config. Apply commits the stage to the
   live model and repaints the main window; Save commits and writes the .ini;
   Cancel throws the stage away. A rejected value is not stored: it shows up as
   a warning line under the tab strip. Layout rules: doc/rendering.md.
   -------------------------------------------------------------------------- */

const SettingsTab g_tabs[SETTINGS_TAB_COUNT] = {
    { "general",     "General"      },
    { "colors",      "Colours"      },
    { "layout",      "Layout"       },
    { "text",        "Text view"    },
    { "zoom",        "Zoom & pan"   },
    { "playback",    "Playback"     },
    { "list",        "Media list"   },
    { "menu",        "Menu"         },
    { "bindings",    "Bindings"     },
    { "devices",     "Devices"      },
    { "integration", "Integration"  },
    { "all",         "All settings" },
};

/* ---------------------------------------------------------------- helpers */

/* The tab strip is a SysTabControl32 common control: comctl32 has to register
   its window class before the control can be created. */
static bool settings_init_tabs(void)
{
    static bool ready = false;
    if (ready) return true;

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC  = ICC_TAB_CLASSES;
    if (!InitCommonControlsEx(&icc)) {
        util_set_error("could not initialize the tab control");
        return false;
    }
    ready = true;
    return true;
}

int settings_smaller(int a, int b) { return a < b ? a : b; }
int settings_larger(int a, int b)  { return a > b ? a : b; }

int settings_tab_index(const char* id)
{
    if (!id) return -1;
    for (int i = 0; i < SETTINGS_TAB_COUNT; ++i)
        if (_stricmp(g_tabs[i].id, id) == 0) return i;
    return -1;
}

/* Case-insensitive substring test. */
bool settings_contains_ci(const char* haystack, const char* needle)
{
    if (!needle || !needle[0]) return true;
    if (!haystack) return false;
    size_t nl = strlen(needle);
    for (const char* p = haystack; *p; ++p)
        if (_strnicmp(p, needle, nl) == 0) return true;
    return false;
}

static char* window_text_utf8(HWND h)
{
    int len = GetWindowTextLengthW(h);
    wchar_t* wide = (wchar_t*)heap_alloc_zero(sizeof(wchar_t) * (size_t)(len + 1));
    if (!wide) return NULL;
    GetWindowTextW(h, wide, len + 1);
    char* utf8 = heap_dup_w(wide);
    free(wide);
    return utf8;
}

void settings_set_control_text(SettingsWindow* s, HWND h, const char* utf8)
{
    wchar_t* wide = wide_from_utf8(utf8 ? utf8 : "");
    if (!wide) return;

    /* The control answers with EN_CHANGE while its text is being written. */
    s->_echo = true;
    SetWindowTextW(h, wide);
    s->_echo = false;
    free(wide);
}

/* ---------------------------------------------------------------- fonts and brushes */

static HFONT make_font(UINT dpi, int logical_size, const char* name, bool italic, bool bold)
{
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = -MulDiv(logical_size, (int)dpi, 96);
    lf.lfItalic = italic ? 1 : 0;
    lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;

    wchar_t* wide = wide_from_utf8(name ? name : "Segoe UI");
    if (!wide) return NULL;
    lstrcpynW(lf.lfFaceName, wide, 32);
    free(wide);
    return CreateFontIndirectW(&lf);
}

void settings_make_fonts(SettingsWindow* s)
{
    const Config* c = config();
    UINT dpi = GetDpiForWindow(s->_hwnd);

    if (s->_head_font)   DeleteObject(s->_head_font);
    if (s->_label_font)  DeleteObject(s->_label_font);
    if (s->_small_font)  DeleteObject(s->_small_font);
    if (s->_mono_font)   DeleteObject(s->_mono_font);
    if (s->_italic_font) DeleteObject(s->_italic_font);

    int mono = c->font_size < 8 ? 8 : c->font_size;

    s->_head_font   = make_font(dpi, c->ui_font_size + 1, c->ui_font_name, false, true);
    s->_label_font  = make_font(dpi, c->ui_font_size,     c->ui_font_name, false, false);
    s->_small_font  = make_font(dpi, c->ui_font_size - 2, c->ui_font_name, false, false);
    s->_mono_font   = make_font(dpi, mono,               c->font_name,    false, false);
    s->_italic_font = make_font(dpi, c->ui_font_size,    c->ui_font_name, true,  false);
    s->_strip_w     = 0;   /* the tab labels re-measure with the new font */

    /* The old handles are gone: every control has to be given the new one. */
    if (s->_tabs) SendMessageW(s->_tabs, WM_SETFONT, (WPARAM)s->_label_font, TRUE);
    for (int i = 0; i < config_key_count(); ++i) {
        HWND h = s->_control[i];
        if (!h) continue;
        HFONT font = (config_key_table(NULL)[i].kind == CFG_ENUM) ? s->_label_font
                                                                  : s->_mono_font;
        SendMessageW(h, WM_SETFONT, (WPARAM)font, TRUE);
    }
    for (int i = 0; i < config_key_count() * MAX_BINDINGS_PER_COMMAND; ++i)
        if (s->_chip[i]) SendMessageW(s->_chip[i], WM_SETFONT, (WPARAM)s->_label_font, TRUE);
}

void settings_make_brushes(SettingsWindow* s)
{
    const Config* c = config();

    if (s->_bg_brush)   DeleteObject(s->_bg_brush);
    if (s->_band_brush) DeleteObject(s->_band_brush);
    if (s->_ink_brush)  DeleteObject(s->_ink_brush);

    s->_bg_brush   = CreateSolidBrush(RGB(c->display_bg[0], c->display_bg[1], c->display_bg[2]));
    s->_band_brush = CreateSolidBrush(RGB(c->bar_bg[0], c->bar_bg[1], c->bar_bg[2]));
    s->_ink_brush  = CreateSolidBrush(RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2]));
}

/* ---------------------------------------------------------------- staging */

void settings_update_changed(SettingsWindow* s)
{
    int count = config_key_count();
    const ConfigKey* table = config_key_table(NULL);
    s->_pending = 0;

    for (int i = 0; i < count; ++i) {
        char* now    = config_value_text(&s->_stage,  &table[i]);
        char* before = config_value_text(&s->_opened, &table[i]);
        s->_changed[i] = now && before && strcmp(now, before) != 0;
        free(now);
        free(before);
        if (s->_changed[i]) ++s->_pending;
    }
}

/* Store `text` for `key` in the stage; false when the value was rejected. */
bool settings_accept(SettingsWindow* s, const ConfigKey* key, const char* text)
{
    app_assert(s != NULL);
    app_assert(key != NULL);

    /* A real attempt replaces the warnings recorded about its key. */
    if (!s->_echo) config_warnings_drop(&s->_warnings, key->name);

    bool ok = config_stage_set(&s->_stage, key->name, text ? text : "", &s->_warnings);
    settings_update_changed(s);
    return ok;
}

/* Put the staged value of `key` back into its control. */
void settings_refresh_control(SettingsWindow* s, int key_index)
{
    const ConfigKey* key = &config_key_table(NULL)[key_index];
    HWND h = s->_control[key_index];
    if (!h) return;

    char* text = config_value_text(&s->_stage, key);
    if (!text) return;

    if (key->kind == CFG_BOOL) {
        SendMessageW(h, BM_SETCHECK, strcmp(text, "true") == 0 ? BST_CHECKED : BST_UNCHECKED, 0);
    } else if (key->kind == CFG_ENUM) {
        int sel = 0;
        for (int i = 0; i < key->enum_count; ++i)
            if (_stricmp(key->enums[i], text) == 0) { sel = i; break; }
        SendMessageW(h, CB_SETCURSEL, sel, 0);
    } else {
        settings_set_control_text(s, h, text);
    }
    free(text);
}

/* ---------------------------------------------------------------- commands */

/* Keys the window itself records: the dialog does not change them, so they
   carry the geometry of the main window at the time of Apply. */
static void settings_sync_geometry(SettingsWindow* s)
{
    app_assert(s != NULL);

    const ConfigKey* table = config_key_table(NULL);
    const Config* live = config();
    int count = config_key_count();

    for (int i = 0; i < count; ++i) {
        const ConfigKey* key = &table[i];
        if (!config_is_placement_key(key) || s->_changed[i]) continue;

        char* text = config_value_text(live, key);
        if (text) {
            config_stage_set(&s->_stage, key->name, text, &s->_warnings);
            free(text);
        }
    }
}

static void settings_apply(SettingsWindow* s, bool write)
{
    app_assert(s != NULL);

    settings_sync_geometry(s);
    bool changed = config_apply(&s->_stage);
    if (write) config_save();

    config_snapshot_free(&s->_opened);
    if (!config_snapshot(&s->_opened)) return;

    config_warnings_clear(&s->_warnings);
    settings_update_changed(s);

    settings_make_fonts(s);
    settings_make_brushes(s);
    settings_layout(s);

    if (changed) ui_invalidate(window_render(s->_owner));
}

static void settings_cancel(SettingsWindow* s)
{
    config_snapshot_free(&s->_stage);
    if (!config_snapshot(&s->_stage)) return;

    config_warnings_clear(&s->_warnings);
    settings_update_changed(s);

    int count = config_key_count();
    for (int i = 0; i < count; ++i) settings_refresh_control(s, i);
    settings_layout(s);
}

static void settings_remove_trigger(SettingsWindow* s, int key_index, int trig_index)
{
    const ConfigKey* key = &config_key_table(NULL)[key_index];
    Binding list[MAX_BINDINGS_PER_COMMAND];
    int count = 0;

    for (int i = 0; i < s->_stage.binding_count[key->slot]; ++i) {
        if (i == trig_index) continue;
        list[count++] = s->_stage.bindings[key->slot][i];
    }

    char* text = binding_list_text(list, count);
    if (!text) return;

    if (settings_accept(s, key, text)) {
        settings_refresh_control(s, key_index);
        SettingsRow* row = settings_find_row(s, key_index);
        if (row) settings_build_chips(s, key_index, row);
    }
    free(text);
    InvalidateRect(s->_hwnd, NULL, TRUE);
}

static LRESULT settings_command(SettingsWindow* s, WPARAM wp, LPARAM lp)
{
    int id = LOWORD(wp);
    int note = HIWORD(wp);
    HWND src = (HWND)lp;
    const ConfigKey* table = config_key_table(NULL);

    if (id == SET_ID_FILTER) {
        if (note == EN_CHANGE) {
            char* text = window_text_utf8(src);
            if (text) {
                free(s->_filter_text);
                s->_filter_text = text;
                settings_layout(s);
            }
        }
        return 0;
    }

    if (id == SET_ID_APPLY)  { settings_apply(s, false); return 0; }
    if (id == SET_ID_SAVE)   { settings_apply(s, true);  return 0; }
    if (id == SET_ID_CANCEL) { settings_cancel(s);       return 0; }

    if (id >= SET_ID_CHIP) {
        int base = id - SET_ID_CHIP;
        settings_remove_trigger(s, base / MAX_BINDINGS_PER_COMMAND, base % MAX_BINDINGS_PER_COMMAND);
        return 0;
    }

    if (id >= SET_ID_REVERT && id < SET_ID_REVERT + config_key_count()) {
        int ki = id - SET_ID_REVERT;
        const ConfigKey* key = &table[ki];
        char* before = config_value_text(&s->_opened, key);
        if (before) {
            settings_accept(s, key, before);
            settings_refresh_control(s, ki);
            free(before);
        }
        settings_layout(s);
        return 0;
    }

    if (id >= SET_ID_RESET && id < SET_ID_RESET + config_key_count()) {
        int ki = id - SET_ID_RESET;
        settings_accept(s, &table[ki], table[ki].def);
        settings_refresh_control(s, ki);
        settings_layout(s);
        return 0;
    }

    if (id >= SET_ID_CONTROL && id < SET_ID_REVERT) {
        int ki = id - SET_ID_CONTROL;
        const ConfigKey* key = &table[ki];
        if (!s->_control[ki]) return 0;   /* the control is still being built */

        if (key->kind == CFG_BOOL && note == BN_CLICKED) {
            bool on = SendMessageW(src, BM_GETCHECK, 0, 0) == BST_CHECKED;
            settings_accept(s, key, on ? "true" : "false");
        } else if (key->kind == CFG_ENUM) {
            /* A dropdown reports a changed selection as CBN_SELCHANGE (list
               pick) or EN_CHANGE (its edit part). */
            int sel = (int)SendMessageW(src, CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < key->enum_count) settings_accept(s, key, key->enums[sel]);
        } else if (note == EN_CHANGE) {
            char* text = window_text_utf8(src);
            if (text) {
                settings_accept(s, key, text);
                free(text);
            }
            if (key->kind == CFG_BINDING) {
                SettingsRow* row = settings_find_row(s, ki);
                if (row) settings_build_chips(s, ki, row);
            }
        }
        settings_layout(s);
        return 0;
    }

    return 0;
}

/* The object of the window a child control belongs to. Subclassing a control
   keeps its own painting: the hooks only answer WM_ERASEBKGND and hand the rest
   to the original procedure. */
static SettingsWindow* settings_of_child(HWND hwnd)
{
    HWND parent = GetParent(hwnd);
    if (!parent) return NULL;
    return (SettingsWindow*)GetWindowLongPtrW(parent, GWLP_USERDATA);
}

static LRESULT CALLBACK strip_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    SettingsWindow* s = settings_of_child(hwnd);
    if (!s || !s->_tabs_proc) return DefWindowProcW(hwnd, msg, wp, lp);

    if (msg == WM_ERASEBKGND) {
        RECT r;
        if (s->_band_brush && GetClientRect(hwnd, &r)) FillRect((HDC)wp, &r, s->_band_brush);
        return 1;
    }
    return CallWindowProcW(s->_tabs_proc, hwnd, msg, wp, lp);
}

/* A checkbox paints its own face with the system button colour. Subclassing
   draws it in the panel's colours instead: the face is the display background,
   the box is framed with the band colour and filled with the ink when checked.
   The control keeps its own message handling, so BM_GETCHECK and BN_CLICKED
   still work. */
static void settings_paint_checkbox(HWND hwnd, HDC dc, const SettingsWindow* s)
{
    RECT face;
    if (!GetClientRect(hwnd, &face)) return;

    UINT dpi = GetDpiForWindow(hwnd);
    int size = dpi_scale(SET_BOX_W, dpi);
    int left = ((face.right - face.left) - size) / 2;
    int top  = ((face.bottom - face.top) - size) / 2;

    RECT box = { left, top, left + size, top + size };

    FillRect(dc, &face, s->_bg_brush);
    FrameRect(dc, &box, s->_band_brush);
    if (SendMessageW(hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED)
        FillRect(dc, &box, s->_ink_brush);
}

/* A wheel notch is WHEEL_DELTA units; a forward rotation moves the page up. */
static int wheel_notches(WPARAM wp)
{
    int delta    = (int)(short)HIWORD(wp);
    int notches  = delta / WHEEL_DELTA;
    if (!notches && delta) notches = delta > 0 ? 1 : -1;
    return notches;
}

static void settings_set_scroll(SettingsWindow* s, int pos)
{
    int max = settings_larger(0, s->_content_h - s->_panel_h);
    s->_scroll_pos = settings_smaller(settings_larger(0, pos), max);
    settings_layout(s);
}

LRESULT CALLBACK settings_checkbox_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    SettingsWindow* s = settings_of_child(hwnd);
    if (!s || !s->_box_proc) return DefWindowProcW(hwnd, msg, wp, lp);

    if (msg == WM_ERASEBKGND) {
        settings_paint_checkbox(hwnd, (HDC)wp, s);
        return 1;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        settings_paint_checkbox(hwnd, ps.hdc, s);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return CallWindowProcW(s->_box_proc, hwnd, msg, wp, lp);
}

static bool settings_create_tabs(SettingsWindow* s)
{
    app_assert(s != NULL);

    if (!settings_init_tabs()) return false;

    s->_tabs = CreateWindowExW(0, WC_TABCONTROLW, L"",
                               WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TCS_MULTILINE,
                               0, 0, 1, 1, s->_hwnd, NULL,
                               GetModuleHandleW(NULL), NULL);
    if (!s->_tabs) {
        util_set_error("could not create the tab control");
        return false;
    }
    SendMessageW(s->_tabs, TCM_SETUNICODEFORMAT, 1, 0);

    for (int i = 0; i < SETTINGS_TAB_COUNT; ++i) {
        wchar_t* wide = wide_from_utf8(g_tabs[i].label);
        if (!wide) {
            util_set_error("out of memory for a tab label");
            return false;
        }
        TCITEMW item;
        memset(&item, 0, sizeof(item));
        item.mask    = TCIF_TEXT;
        item.pszText = wide;
        int ok = (int)SendMessageW(s->_tabs, TCM_INSERTITEMW, (WPARAM)i, (LPARAM)&item) >= 0;
        free(wide);
        if (!ok) {
            util_set_error("could not add the '%s' tab", g_tabs[i].label);
            return false;
        }
    }

    s->_tabs_proc = (WNDPROC)SetWindowLongPtrW(s->_tabs, GWLP_WNDPROC, (LONG_PTR)strip_proc);
    if (!s->_tabs_proc) {
        util_set_error("could not hook the tab control");
        return false;
    }
    return true;
}

static LRESULT CALLBACK settings_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    SettingsWindow* s = (SettingsWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_SIZE:
            if (s) settings_layout(s);
            return 0;

        case WM_DPICHANGED: {
            if (!s) return 0;
            const RECT* suggested = (const RECT*)lp;
            settings_make_fonts(s);
            SetWindowPos(hwnd, NULL, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            settings_layout(s);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;   /* WM_PAINT fills the client area itself */

        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            if (s) settings_paint(s, ps.hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_VSCROLL:
            if (!s || !s->_scroll) return 0;
            switch (LOWORD(wp)) {
                case SB_LINEUP:        settings_set_scroll(s, s->_scroll_pos - dpi_scale(SET_ROW_H, GetDpiForWindow(hwnd))); break;
                case SB_LINEDOWN:      settings_set_scroll(s, s->_scroll_pos + dpi_scale(SET_ROW_H, GetDpiForWindow(hwnd))); break;
                case SB_PAGEUP:        settings_set_scroll(s, s->_scroll_pos - s->_panel_h); break;
                case SB_PAGEDOWN:      settings_set_scroll(s, s->_scroll_pos + s->_panel_h); break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION:
                    /* The control passes the thumb's position in the high word. */
                    settings_set_scroll(s, (int)HIWORD(wp));
                    break;
                default: break;
            }
            return 0;

        case WM_MOUSEWHEEL:
            if (!s || !s->_scroll) return 0;
            settings_set_scroll(s, s->_scroll_pos -
                                  wheel_notches(wp) * dpi_scale(SET_ROW_H, GetDpiForWindow(hwnd)));
            return 0;

        case WM_NOTIFY: {
            if (!s) return 0;
            const NMHDR* hdr = (const NMHDR*)lp;
            if (hdr->hwndFrom == s->_tabs && hdr->code == TCN_SELCHANGE) {
                int sel = (int)TabCtrl_GetCurSel(s->_tabs);
                if (sel >= 0 && sel < SETTINGS_TAB_COUNT) {
                    s->_tab = sel;
                    settings_layout(s);
                }
            }
            return 0;
        }

        case WM_COMMAND:
            if (s) return settings_command(s, wp, lp);
            return 0;

        case WM_DRAWITEM:
            if (s) settings_draw_item(s, (const DRAWITEMSTRUCT*)lp);
            return 0;

        case WM_MEASUREITEM: {
            MEASUREITEMSTRUCT* mis = (MEASUREITEMSTRUCT*)lp;
            UINT dpi = GetDpiForWindow(hwnd);
            mis->itemHeight = dpi_scale(SET_EDIT_H, dpi);
            mis->itemWidth  = dpi_scale(SET_W_ENUM, dpi);

            /* A dropdown list is as wide as its longest option. */
            int id = (int)mis->CtlID;
            if (s && id >= SET_ID_CONTROL && id < SET_ID_CONTROL + config_key_count()) {
                const ConfigKey* key = &config_key_table(NULL)[id - SET_ID_CONTROL];
                HDC dc = GetDC(s->_hwnd);
                if (dc) {
                    SelectObject(dc, s->_label_font);
                    for (int i = 0; i < key->enum_count; ++i) {
                        wchar_t* wide = wide_from_utf8(key->enums[i]);
                        if (!wide) continue;
                        SIZE sz; GetTextExtentPoint32W(dc, wide, (int)wcslen(wide), &sz);
                        free(wide);
                        if (sz.cx > (int)mis->itemWidth) mis->itemWidth = (UINT)sz.cx;
                    }
                    ReleaseDC(s->_hwnd, dc);
                }
            }
            return 0;
        }

        case WM_CLOSE:
            /* Closing goes through the owner, which owns this object. */
            if (s) window_close_settings(s->_owner);
            else   DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            return 0;   /* the message loop belongs to the main window */
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

SettingsWindow* settings_window_create(Window* owner)
{
    app_assert(owner != NULL);

    HWND parent = window_handle(owner);
    if (!parent) {
        util_set_error("the settings window has no owner window");
        return NULL;
    }

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = settings_proc;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon         = app_icon_handle(32);
    wc.lpszClassName = SETTINGS_CLASS;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        util_set_error("could not register the settings window class");
        return NULL;
    }

    UINT dpi = window_dpi(owner);

    SettingsWindow* s = (SettingsWindow*)heap_alloc_zero(sizeof(SettingsWindow));
    if (!s) {
        util_set_error("out of memory for the settings window");
        return NULL;
    }
    s->_owner     = owner;
    s->_tab       = 0;
    s->_page_tab  = 0;
    s->_filter_text = heap_strdup("");
    s->_page_filter = heap_strdup("");
    if (!s->_filter_text || !s->_page_filter) {
        free(s);
        util_set_error("out of memory for the settings filter");
        return NULL;
    }

    s->_hwnd = CreateWindowExW(0, SETTINGS_CLASS, L"Settings",
                               WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                               CW_USEDEFAULT, CW_USEDEFAULT,
                               dpi_scale(SET_CLIENT_W, dpi), dpi_scale(SET_CLIENT_H, dpi),
                               parent, NULL, GetModuleHandleW(NULL), s);
    if (!s->_hwnd) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not create the settings window (%s)", why);
        free(why);
        free(s->_filter_text);
        free(s->_page_filter);
        free(s);
        return NULL;
    }
    SetWindowLongPtrW(s->_hwnd, GWLP_USERDATA, (LONG_PTR)s);

    int key_count = config_key_count();
    s->_control = (HWND*)heap_alloc_zero(sizeof(HWND) * (size_t)key_count);
    s->_revert  = (HWND*)heap_alloc_zero(sizeof(HWND) * (size_t)key_count);
    s->_reset   = (HWND*)heap_alloc_zero(sizeof(HWND) * (size_t)key_count);
    s->_chip    = (HWND*)heap_alloc_zero(sizeof(HWND) * (size_t)key_count * MAX_BINDINGS_PER_COMMAND);
    s->_changed = (bool*)heap_alloc_zero(sizeof(bool) * (size_t)key_count);
    s->_rows    = (SettingsRow*)heap_alloc_zero(sizeof(SettingsRow) * (size_t)(key_count * 3 + 2));
    s->_row_cap = key_count * 3 + 2;

    if (!s->_control || !s->_revert || !s->_reset || !s->_chip || !s->_changed || !s->_rows) {
        util_set_error("out of memory for the settings controls");
        settings_window_destroy(s);
        return NULL;
    }

    if (!config_snapshot(&s->_stage) || !config_snapshot(&s->_opened)) {
        settings_window_destroy(s);
        return NULL;
    }
    s->_stage_ready = true;
    settings_update_changed(s);

    if (!settings_create_tabs(s)) {
        settings_window_destroy(s);
        return NULL;
    }

    s->_apply  = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                 0, 0, 1, 1, s->_hwnd, (HMENU)SET_ID_APPLY,
                                 GetModuleHandleW(NULL), s);
    s->_save   = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                 0, 0, 1, 1, s->_hwnd, (HMENU)SET_ID_SAVE,
                                 GetModuleHandleW(NULL), s);
    s->_cancel = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                 0, 0, 1, 1, s->_hwnd, (HMENU)SET_ID_CANCEL,
                                 GetModuleHandleW(NULL), s);
    s->_filter = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                 0, 0, 1, 1, s->_hwnd, (HMENU)SET_ID_FILTER,
                                 GetModuleHandleW(NULL), s);
    if (!s->_apply || !s->_save || !s->_cancel || !s->_filter) {
        util_set_error("could not create the settings footer controls");
        settings_window_destroy(s);
        return NULL;
    }
    ShowWindow(s->_filter, SW_HIDE);

    settings_make_fonts(s);
    settings_make_brushes(s);
    settings_layout(s);

    SendMessageW(s->_hwnd, WM_SETICON, ICON_SMALL, (WPARAM)app_icon_handle(16));
    SendMessageW(s->_hwnd, WM_SETICON, ICON_BIG,   (WPARAM)app_icon_handle(32));

    if (!stubs_active()) ShowWindow(s->_hwnd, SW_SHOW);
    return s;
}

void settings_window_destroy(SettingsWindow* s)
{
    app_assert(s != NULL);

    /* Destroying the window takes its child controls with it. */
    if (s->_hwnd && IsWindow(s->_hwnd)) DestroyWindow(s->_hwnd);

    if (s->_head_font)   DeleteObject(s->_head_font);
    if (s->_label_font)  DeleteObject(s->_label_font);
    if (s->_small_font)  DeleteObject(s->_small_font);
    if (s->_mono_font)   DeleteObject(s->_mono_font);
    if (s->_italic_font) DeleteObject(s->_italic_font);
    if (s->_bg_brush)    DeleteObject(s->_bg_brush);
    if (s->_band_brush)  DeleteObject(s->_band_brush);
    if (s->_ink_brush)   DeleteObject(s->_ink_brush);

    config_snapshot_free(&s->_stage);
    config_snapshot_free(&s->_opened);
    config_warnings_free(&s->_warnings);

    free(s->_rows);
    free(s->_control);
    free(s->_revert);
    free(s->_reset);
    free(s->_chip);
    free(s->_changed);
    free(s->_filter_text);
    free(s->_page_filter);

    DBG_memset(s, sizeof(*s));
    free(s);
}

HWND settings_window_handle(const SettingsWindow* s) { return s ? s->_hwnd : NULL; }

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
        if (found == &table[i]) return s->_control[i];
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

HWND test_settings_scrollbar(const SettingsWindow* s)
{
    app_assert(s != NULL);
    return s->_scroll;
}

bool test_settings_scrollbar_rect(const SettingsWindow* s, int* x, int* y, int* w, int* h)
{
    app_assert(s != NULL);
    if (!x || !y || !w || !h) return false;
    if (!s->_scroll) return false;
    RECT rc;
    if (!GetWindowRect(s->_scroll, &rc)) return false;
    POINT tl = { rc.left, rc.top };
    if (!ScreenToClient(s->_hwnd, &tl)) return false;
    *x = tl.x; *y = tl.y; *w = rc.right - rc.left; *h = rc.bottom - rc.top;
    return true;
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
