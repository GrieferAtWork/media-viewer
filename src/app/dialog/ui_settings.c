#include "../application_windows.h"
#include "ui_settings_priv.h"

#include "../window.h"
#include "../icons.h"
#include "../dialogs.h"
#include "../session.h"
#include "../stubs.h"
#include "../util.h"

/* --------------------------------------------------------------------------
   ui_settings.c - the settings window object: its creation, its messages and
   the staged copy of the config it edits.

   Every control of every config key is created in WM_CREATE and lives until
   the window is destroyed. A layout pass measures the bands and places the
   controls of the page that is in view; it creates nothing.

   The dialog edits a staged copy of the config. Apply commits it to the live
   model, Save commits and writes the .ini, Cancel throws the stage away. A
   rejected value is not stored: it shows up as a warning line in the status
   band. Layout rules: doc/rendering.md.
   -------------------------------------------------------------------------- */

const SettingsTab g_tabs[SETTINGS_TAB_COUNT] = {
    { "general",     "General"      },
    { "colors",      "Colours"      },
    { "layout",      "Layout"       },
    { "text",        "Text view"    },
    { "zoom",        "Zoom + pan"   },
    { "playback",    "Playback"     },
    { "list",        "Media list"   },
    { "menu",        "Menu"         },
    { "bindings",    "Bindings"     },
    { "devices",     "Devices"      },
    { "integration", "Integration"  },
    { "all",         "All settings" },
};

/* ---------------------------------------------------------------- helpers */

static SettingsWindow* settings_object(HWND settings);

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

char* settings_window_text_utf8(Application* app, HWND h)
{
    SetLastError(0);
    int len = app_GetWindowTextLengthW(app, h);
    gle_warnif(!len);
    wchar_t* wide = (wchar_t*)heap_alloc_zero(sizeof(wchar_t) * (size_t)(len + 1));
    if (!wide) return NULL;
    gle_warnif(!app_GetWindowTextW(app, h, wide, len + 1));
    char* utf8 = heap_dup_w(wide);
    free(wide);
    return utf8;
}

void settings_set_control_text(SettingsWindow* s, HWND h, const char* utf8)
{
    wchar_t* wide = wide_from_utf8(utf8 ? utf8 : "");
    if (!wide) return;
    s->_self_text = h;   /* the EN_CHANGE this write sends is not a typed attempt */
    gle_warnif(!app_SetWindowTextW(s->_app, h, wide));
    free(wide);
}

/* The tab strip and the up-down controls are comctl32 common controls: the
   library has to register their classes before they can be created. */
static bool init_common_classes(void)
{
    static bool ready = false;
    if (ready) return true;

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC  = ICC_TAB_CLASSES | ICC_UPDOWN_CLASS;
    if (!InitCommonControlsEx(&icc)) {
        util_set_error("could not initialize the common controls");
        return false;
    }
    ready = true;
    return true;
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
    lstrcpynW(lf.lfFaceName, wide, LF_FACESIZE);
    free(wide);
    HFONT font = CreateFontIndirectW(&lf);
    gle_warnif(!font);
    return font;
}

void settings_make_fonts(SettingsWindow* s)
{
    const Config* c = app_config(s->_app);
    UINT dpi = app_GetDpiForWindow(s->_app, s->_hwnd);

    if (s->_head_font)   gle_warnif(!DeleteObject(s->_head_font));
    if (s->_label_font)  gle_warnif(!DeleteObject(s->_label_font));
    if (s->_small_font)  gle_warnif(!DeleteObject(s->_small_font));
    if (s->_mono_font)   gle_warnif(!DeleteObject(s->_mono_font));
    if (s->_italic_font) gle_warnif(!DeleteObject(s->_italic_font));

    int mono = c->font_size < 8 ? 8 : c->font_size;

    s->_head_font   = make_font(dpi, c->ui_font_size + 1, c->ui_font_name, false, true);
    s->_label_font  = make_font(dpi, c->ui_font_size,     c->ui_font_name, false, false);
    s->_small_font  = make_font(dpi, c->ui_font_size - 2, c->ui_font_name, false, false);
    s->_mono_font   = make_font(dpi, mono,                c->font_name,    false, false);
    s->_italic_font = make_font(dpi, c->ui_font_size,     c->ui_font_name, true,  false);

    /* Every measured width belongs to the font that is gone. */
    s->_label_w = 0;
    s->_strip_w = 0;

    app_SendMessageW(s->_app, s->_tabs, WM_SETFONT, (WPARAM)s->_label_font, TRUE);
    app_SendMessageW(s->_app, s->_filter, WM_SETFONT, (WPARAM)s->_mono_font, TRUE);
    for (int i = 0; i < config_key_count(); ++i) {
        SettingsControl* ctl = &s->_ctl[i];
        HFONT font = (config_key_table()[i].kind == CFG_ENUM) ? s->_label_font
                                                                  : s->_mono_font;
        if (ctl->value)  app_SendMessageW(s->_app, ctl->value,  WM_SETFONT, (WPARAM)font, TRUE);
        if (ctl->revert) app_SendMessageW(s->_app, ctl->revert, WM_SETFONT, (WPARAM)s->_label_font, TRUE);
        if (ctl->reset)  app_SendMessageW(s->_app, ctl->reset,  WM_SETFONT, (WPARAM)s->_label_font, TRUE);
        for (int k = 0; k < MAX_BINDINGS_PER_COMMAND; ++k)
            if (ctl->chip[k]) app_SendMessageW(s->_app, ctl->chip[k], WM_SETFONT, (WPARAM)s->_label_font, TRUE);
    }
}

void settings_make_brushes(SettingsWindow* s)
{
    const Config* c = app_config(s->_app);

    if (s->_bg_brush)   gle_warnif(!DeleteObject(s->_bg_brush));
    if (s->_band_brush) gle_warnif(!DeleteObject(s->_band_brush));
    if (s->_ink_brush)  gle_warnif(!DeleteObject(s->_ink_brush));

    s->_bg_brush   = CreateSolidBrush(RGB(color_bgr_getr(c->display_bg),
                                          color_bgr_getg(c->display_bg),
                                          color_bgr_getb(c->display_bg)));
    s->_band_brush = CreateSolidBrush(RGB(color_bgr_getr(c->bar_bg),
                                          color_bgr_getg(c->bar_bg),
                                          color_bgr_getb(c->bar_bg)));
    s->_ink_brush  = CreateSolidBrush(RGB(color_bgr_getr(c->text_fg),
                                          color_bgr_getg(c->text_fg),
                                          color_bgr_getb(c->text_fg)));
    gle_warnif(!s->_bg_brush);
    gle_warnif(!s->_band_brush);
    gle_warnif(!s->_ink_brush);
}

/* ---------------------------------------------------------------- staging */

/* One key's staged value moved: compare it with the live config. */
static void settings_mark_changed(SettingsWindow* s, int key_index)
{
    const ConfigKey* table = config_key_table();
    const ConfigKey* key = &table[key_index];
    SettingsControl* ctl = &s->_ctl[key_index];

    char* now  = config_value_text(&s->_stage, key);
    char* live = config_value_text(app_config(s->_app), key);

    bool changed = now && live && strcmp(now, live) != 0;
    bool off_default = now && key->def && strcmp(now, key->def) != 0;
    free(now);
    free(live);

    if (changed != ctl->changed) s->_pending += changed ? 1 : -1;
    ctl->changed = changed;
    ctl->off_default = off_default;
}

static void settings_update_changed(SettingsWindow* s)
{
    for (int i = 0; i < config_key_count(); ++i) s->_ctl[i].changed = false;
    s->_pending = 0;
    for (int i = 0; i < config_key_count(); ++i) settings_mark_changed(s, i);
}

/* The colour preview paints the staged value, so a stage change reaches it
   straight away: the preview window alone is invalidated. An invisible preview
   is painted when its page shows it. */
static void settings_refresh_swatch(SettingsWindow* s, int key_index)
{
    app_assert(s != NULL);
    app_assert(key_index >= 0 && key_index < config_key_count());

    HWND swatch = s->_ctl[key_index].swatch;
    if (!swatch) return;
    if (!(app_GetWindowLongPtrW(s->_app, swatch, GWL_STYLE) & WS_VISIBLE)) return;

    gle_warnif(!app_InvalidateRect(s->_app, swatch, NULL, TRUE));
}

/* Store `text` for `key` in the stage; false when the value was rejected. A
   text that is already staged is no attempt at all: nothing changes, but its
   complaints are gone. */
bool settings_accept(SettingsWindow* s, const ConfigKey* key, const char* text)
{
    app_assert(s != NULL);
    app_assert(key != NULL);

    config_warnings_drop(&s->_warnings, key->name);

    char* current = config_value_text(&s->_stage, key);
    bool same = current && text && strcmp(current, text) == 0;
    free(current);
    if (same) {
        s->_dirty = true;   /* the status band holds fewer lines now */
        return true;
    }

    bool ok = config_stage_set(&s->_stage, key->name, text ? text : "", &s->_warnings);

    int index = (int)(key - config_key_table());
    app_assert(index >= 0 && index < config_key_count());
    settings_mark_changed(s, index);
    if (ok) settings_refresh_swatch(s, index);

    s->_dirty = true;
    return ok;
}

/* Put the staged value of `key` back into its control. */
void settings_refresh_control(SettingsWindow* s, int key_index)
{
    const ConfigKey* key = &config_key_table()[key_index];
    HWND h = s->_ctl[key_index].value;
    if (!h) return;

    char* text = config_value_text(&s->_stage, key);
    if (!text) return;

    if (key->kind == CFG_BOOL) {
        WPARAM want = strcmp(text, "true") == 0 ? BST_CHECKED : BST_UNCHECKED;
        if (app_SendMessageW(s->_app, h, BM_GETCHECK, 0, 0) != want) app_SendMessageW(s->_app, h, BM_SETCHECK, want, 0);
    } else if (key->kind == CFG_ENUM) {
        int sel = 0;
        for (int i = 0; i < key->enum_count; ++i)
            if (_stricmp(key->enums[i], text) == 0) { sel = i; break; }
        if ((int)app_SendMessageW(s->_app, h, CB_GETCURSEL, 0, 0) != sel) app_SendMessageW(s->_app, h, CB_SETCURSEL, sel, 0);
    } else {
        char* shown = settings_window_text_utf8(s->_app, h);
        if (!shown || strcmp(shown, text) != 0) settings_set_control_text(s, h, text);
        free(shown);
    }

    /* The arrows only follow the edit through an explicit position: writing the
       buddy's text does not move them. */
    if (key->kind == CFG_INT && s->_ctl[key_index].spin) {
        long long v = strtoll(text, NULL, 10);
        app_SendMessageW(s->_app, s->_ctl[key_index].spin, UDM_SETPOS32, 0, (LPARAM)(int)v);
    }
    free(text);
}

void settings_sync_values(SettingsWindow* s)
{
    for (int i = 0; i < config_key_count(); ++i) settings_refresh_control(s, i);
}

/* Keys the window itself records: the dialog does not change them, so they
   carry the geometry of the main window at the time of Apply. */
static void settings_sync_geometry(SettingsWindow* s)
{
    app_assert(s != NULL);

    const ConfigKey* table = config_key_table();
    const Config* live = app_config(s->_app);

    for (int i = 0; i < config_key_count(); ++i) {
        const ConfigKey* key = &table[i];
        if (!config_is_placement_key(key) || s->_ctl[i].changed) continue;

        char* text = config_value_text(live, key);
        if (text) {
            config_stage_set(&s->_stage, key->name, text, &s->_warnings);
            free(text);
        }
    }
}

/* Every main window of this process, found by its window class. */
static BOOL CALLBACK settings_notify_window(HWND hwnd, LPARAM unused)
{
    (void)unused;

    DWORD pid = 0;
    app_GetWindowThreadProcessId(mainthread_try_getapp(), hwnd, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;

    wchar_t cls[countof(WINDOW_CLASS_NAME)];
    if (app_GetClassNameW(mainthread_try_getapp(), hwnd, cls, (int)countof(cls)) > 0 &&
        _wcsicmp(cls, WINDOW_CLASS_NAME) == 0)
        gle_warnif(!app_PostMessageW(mainthread_try_getapp(), hwnd, WM_SETTINGS_CHANGED, 0, 0));
    return TRUE;
}

/* The committed config reaches every window of the app: each one repaints. */
static void settings_notify_main_windows(void)
{
    gle_warnif(!EnumWindows(settings_notify_window, 0));
}

static void settings_apply(SettingsWindow* s)
{
    app_assert(s != NULL);

    const bool reopen_before = app_config(s->_app)->reopen_after_restart;

    settings_sync_geometry(s);
    bool changed = config_apply(app_config(s->_app), &s->_stage);

    /* Arming or disarming the reboot relaunch is a process-wide decision: the
       command line always names this process's session file. */
    if (app_config(s->_app)->reopen_after_restart != reopen_before) {
        if (app_config(s->_app)->reopen_after_restart) {
            char* session = heap_session_filename();
            if (session) {
                char* cli = heap_format("--restore-session=\"%s\"", session);
                if (cli) register_restart(s->_app, cli);
                free(cli);
                free(session);
            }
        } else {
            unregister_restart(s->_app);
        }
    }

    config_warnings_clear(&s->_warnings);
    settings_update_changed(s);

    settings_make_fonts(s);
    settings_make_brushes(s);

    s->_dirty = true;
    settings_layout(s);
    gle_warnif(!app_InvalidateRect(s->_app, s->_hwnd,  NULL, TRUE));
    gle_warnif(!app_InvalidateRect(s->_app, s->_panel, NULL, TRUE));
    gle_warnif(!app_InvalidateRect(s->_app, s->_foot,  NULL, TRUE));
    gle_warnif(!app_InvalidateRect(s->_app, s->_tabs,  NULL, TRUE));

    if (changed) settings_notify_main_windows();
}

static void settings_cancel(SettingsWindow* s)
{
    config_snapshot_free(&s->_stage);
    config_snapshot(app_config(s->_app), &s->_stage);
    config_warnings_clear(&s->_warnings);
    settings_update_changed(s);
    settings_sync_values(s);
    for (int i = 0; i < config_key_count(); ++i) settings_refresh_swatch(s, i);

    s->_dirty = true;
    settings_layout(s);
}

static void settings_remove_trigger(SettingsWindow* s, int key_index, int trig_index)
{
    const ConfigKey* key = &config_key_table()[key_index];
    SettingsControl* ctl = &s->_ctl[key_index];
    Binding list[MAX_BINDINGS_PER_COMMAND];
    int count = 0;

    for (int i = 0; i < s->_stage.binding_count[key->slot]; ++i)
        if (i != trig_index) list[count++] = s->_stage.bindings[key->slot][i];

    char* text = binding_list_text(list, count);
    if (!text) return;

    if (settings_accept(s, key, text)) settings_refresh_control(s, key_index);
    free(text);
    settings_layout(s);
    (void)ctl;
}

/* ---------------------------------------------------------------- commands */

LRESULT settings_command(SettingsWindow* s, WPARAM wp, LPARAM lp)
{
    int id = LOWORD(wp);
    int note = HIWORD(wp);
    HWND src = (HWND)lp;
    const ConfigKey* table = config_key_table();

    if (id == SET_ID_FILTER) {
        if (note == EN_CHANGE) { s->_dirty = true; settings_layout(s); }
        return 0;
    }

    if (id == SET_ID_APPLY)  { settings_apply(s); return 0; }
    if (id == SET_ID_SAVE)   { settings_apply(s); gle_warnif(!app_DestroyWindow(s->_app, s->_hwnd)); return 0; }
    if (id == SET_ID_CANCEL) { settings_cancel(s);       return 0; }

    if (id >= SET_ID_SWATCH && id < SET_ID_SWATCH + config_key_count()) {
        int ki = id - SET_ID_SWATCH;
        const ConfigKey* key = &table[ki];

        char* current = config_value_text(&s->_stage, key);
        color_bgr picked_colour = color_bgr_of(0, 0, 0);
        settings_hex_to_rgb(current, &picked_colour);
        free(current);

        COLORREF picked = 0;
        if (dialog_pick_color(s->_hwnd, RGB(color_bgr_getr(picked_colour),
                                            color_bgr_getg(picked_colour),
                                            color_bgr_getb(picked_colour)), &picked)) {
            char hex[8];
            sprintf(hex, "#%02x%02x%02x", GetRValue(picked), GetGValue(picked), GetBValue(picked));
            settings_accept(s, key, hex);
            settings_refresh_control(s, ki);
            settings_layout(s);
        }
        return 0;
    }

    if (id >= SET_ID_CHIP && id < SET_ID_CHIP + config_key_count() * MAX_BINDINGS_PER_COMMAND) {
        int base = id - SET_ID_CHIP;
        settings_remove_trigger(s, base / MAX_BINDINGS_PER_COMMAND, base % MAX_BINDINGS_PER_COMMAND);
        return 0;
    }

    if (id >= SET_ID_REVERT && id < SET_ID_REVERT + config_key_count()) {
        int ki = id - SET_ID_REVERT;
        char* live = config_value_text(app_config(s->_app), &table[ki]);
        if (live) {
            settings_accept(s, &table[ki], live);
            settings_refresh_control(s, ki);
            free(live);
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

        if (key->kind == CFG_FONT && note == BN_CLICKED) {
            char* current = config_value_text(&s->_stage, key);
            char* face = NULL;
            if (dialog_pick_font(s->_hwnd, current, &face)) {
                settings_accept(s, key, face);
                settings_refresh_control(s, ki);
                free(face);
            }
            free(current);
        } else if (key->kind == CFG_BOOL && note == BN_CLICKED) {
            bool on = app_SendMessageW(s->_app, src, BM_GETCHECK, 0, 0) == BST_CHECKED;
            settings_accept(s, key, on ? "true" : "false");
        } else if (key->kind == CFG_ENUM) {
            /* A dropdown reports a new selection as CBN_SELCHANGE. */
            int sel = (int)app_SendMessageW(s->_app, src, CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < key->enum_count) settings_accept(s, key, key->enums[sel]);
        } else if (note == EN_CHANGE) {
            if (src == s->_self_text) { s->_self_text = NULL; return 0; }
            char* text = settings_window_text_utf8(s->_app, src);
            if (text) {
                settings_accept(s, key, text);
                free(text);
            }
        }

        settings_layout(s);
        return 0;
    }

    return 0;
}

/* ---------------------------------------------------------------- creation */

/* The tab strip is subclassed so its face uses the band brush instead of the
   system colour. */
static SettingsWindow* settings_of_child(HWND hwnd)
{
    HWND parent = app_GetParent(mainthread_try_getapp(), hwnd);
    gle_warnif(!parent);
    return settings_object(parent);
}

static LRESULT CALLBACK strip_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    SettingsWindow* s = settings_of_child(hwnd);
    if (!s || !s->_tabs_proc) return app_DefWindowProcW(mainthread_try_getapp(), hwnd, msg, wp, lp);

    if (msg == WM_ERASEBKGND) {
        RECT r;
        if (s->_band_brush && app_GetClientRect(s->_app, hwnd, &r)) gle_warnif(!FillRect((HDC)wp, &r, s->_band_brush));
        return 1;
    }
    return app_CallWindowProcW(s->_app, s->_tabs_proc, hwnd, msg, wp, lp);
}

/* The windows of one key. They are created hidden and stay until the dialog is
   destroyed; a page shows the ones of the keys it lists. */
static void create_key_windows(SettingsWindow* s, int key_index)
{
    const ConfigKey* key = &config_key_table()[key_index];
    SettingsControl* ctl = &s->_ctl[key_index];
    HMENU id = (HMENU)(UINT_PTR)(SET_ID_CONTROL + key_index);
    DWORD base = WS_CHILD | WS_TABSTOP;   /* no WS_VISIBLE: the page shows it */

    if (key->kind == CFG_BOOL) {
        ctl->value = app_CreateWindowExW(s->_app, 0, L"BUTTON", L"", base | BS_AUTOCHECKBOX,
                                     0, 0, 1, 1, s->_panel, id, NULL, s);
    } else if (key->kind == CFG_FONT) {
        /* The face name is the label of a button: clicking it opens the system
           font dialog. */
        ctl->value = app_CreateWindowExW(s->_app, 0, L"BUTTON", L"", base | BS_OWNERDRAW,
                                     0, 0, 1, 1, s->_panel, id, NULL, s);
    } else if (key->kind == CFG_ENUM) {
        ctl->value = app_CreateWindowExW(s->_app, 0, L"COMBOBOX", NULL,
                                     base | CBS_DROPDOWNLIST | WS_VSCROLL,
                                     0, 0, 1, 1, s->_panel, id, NULL, s);
        for (int i = 0; i < key->enum_count; ++i) {
            wchar_t* wide = wide_from_utf8(key->enums[i]);
            if (wide) { app_SendMessageW(s->_app, ctl->value, CB_ADDSTRING, 0, (WPARAM)wide); free(wide); }
        }
    } else {
        /* No edit refuses a keystroke: a single-line control scrolls with
           ES_AUTOHSCROLL rather than dropping characters at its right edge, a
           multiline one wraps at its own width. */
        DWORD style = (key->kind == CFG_LONG_STRING) ? ES_MULTILINE | ES_AUTOVSCROLL
                                                    : ES_AUTOHSCROLL;
        ctl->value = app_CreateWindowExW(s->_app, 0, L"EDIT", L"", base | style,
                                     0, 0, 1, 1, s->_panel, id, NULL, s);
    }

    if (key->kind == CFG_COLOUR)
        ctl->swatch = app_CreateWindowExW(s->_app, 0, L"BUTTON", L"", WS_CHILD | BS_OWNERDRAW,
                                      0, 0, 1, 1, s->_panel,
                                      (HMENU)(UINT_PTR)(SET_ID_SWATCH + key_index),
                                      NULL, s);

    /* An int edit gets arrows: the up-down control is the buddy's partner, its
       range is the key's range, and every position it takes it writes into the
       edit, which stages it like a typed value. */
    if (key->kind == CFG_INT) {
        ctl->spin = app_CreateWindowExW(s->_app, 0, UPDOWN_CLASSW, L"",
                                    base | UDS_SETBUDDYINT | UDS_ARROWKEYS | UDS_NOTHOUSANDS,
                                    0, 0, 1, 1, s->_panel,
                                    (HMENU)(UINT_PTR)(SET_ID_SPIN + key_index),
                                    NULL, s);
        if (ctl->spin) {
            app_SendMessageW(s->_app, ctl->spin, UDM_SETBUDDY, (WPARAM)ctl->value, 0);
            int lo = key->has_range ? (int)key->min : INT_MIN;
            int hi = key->has_range ? (int)key->max : INT_MAX;
            app_SendMessageW(s->_app, ctl->spin, UDM_SETRANGE32, (WPARAM)lo, (LPARAM)hi);
        }
    }

    ctl->revert = app_CreateWindowExW(s->_app, 0, L"BUTTON", L"", WS_CHILD | BS_OWNERDRAW | WS_DISABLED,
                                  0, 0, 1, 1, s->_panel,
                                  (HMENU)(UINT_PTR)(SET_ID_REVERT + key_index),
                                  NULL, s);
    ctl->reset  = app_CreateWindowExW(s->_app, 0, L"BUTTON", L"", WS_CHILD | BS_OWNERDRAW | WS_DISABLED,
                                  0, 0, 1, 1, s->_panel,
                                  (HMENU)(UINT_PTR)(SET_ID_RESET + key_index),
                                  NULL, s);

    if (key->kind == CFG_BINDING) {
        for (int i = 0; i < MAX_BINDINGS_PER_COMMAND; ++i)
            ctl->chip[i] = app_CreateWindowExW(s->_app, 0, L"BUTTON", L"", WS_CHILD | BS_OWNERDRAW,
                                           0, 0, 1, 1, s->_panel,
                                           (HMENU)(UINT_PTR)(SET_ID_CHIP + key_index * MAX_BINDINGS_PER_COMMAND + i),
                                           NULL, s);
    }
}

static bool create_content(HWND hwnd, SettingsWindow* s)
{
    app_assert(s != NULL);

    s->_hwnd = hwnd;   /* the children and the layout need the handle now */

    if (!init_common_classes()) return false;

    if (!config_snapshot(app_config(s->_app), &s->_stage)) return false;
    s->_stage_ready = true;

    int keys = config_key_count();
    s->_ctl  = (SettingsControl*)heap_alloc_zero(sizeof(SettingsControl) * (size_t)keys);
    s->_rows = (SettingsRow*)heap_alloc_zero(sizeof(SettingsRow) * (size_t)(keys * 3 + 2));
    s->_row_cap = keys * 3 + 2;
    if (!s->_ctl || !s->_rows) return false;

    settings_make_brushes(s);
    settings_update_changed(s);

    s->_tabs = app_CreateWindowExW(s->_app, 0, WC_TABCONTROLW, L"",
                               WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TCS_MULTILINE,
                               0, 0, 1, 1, hwnd, NULL, NULL, s);
    if (!s->_tabs) { util_set_error("could not create the tab control"); return false; }
    app_SendMessageW(s->_app, s->_tabs, TCM_SETUNICODEFORMAT, 1, 0);

    for (int i = 0; i < SETTINGS_TAB_COUNT; ++i) {
        wchar_t* wide = wide_from_utf8(g_tabs[i].label);
        if (!wide) { util_set_error("out of memory for a tab label"); return false; }
        TCITEMW item;
        memset(&item, 0, sizeof(item));
        item.mask    = TCIF_TEXT;
        item.pszText = wide;
        int ok = (int)app_SendMessageW(s->_app, s->_tabs, TCM_INSERTITEMW, (WPARAM)i, (LPARAM)&item) >= 0;
        free(wide);
        if (!ok) { util_set_error("could not add the '%s' tab", g_tabs[i].label); return false; }
    }

    s->_tabs_proc = (WNDPROC)app_SetWindowLongPtrW(s->_app, s->_tabs, GWLP_WNDPROC, (LONG_PTR)strip_proc);
    if (!s->_tabs_proc) { util_set_error("could not hook the tab control"); return false; }

    if (!settings_panel_register() || !settings_foot_register()) return false;
    s->_panel = app_CreateWindowExW(s->_app, 0, SETTINGS_PANEL_CLASS, L"",
                                WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_VSCROLL,
                                0, 0, 1, 1, hwnd, NULL, NULL, s);
    if (!s->_panel) { util_set_error("could not create the settings page"); return false; }
    gle_warnif(!app_SetWindowLongPtrW(s->_app, s->_panel, GWLP_USERDATA, (LONG_PTR)s));

    s->_foot = app_CreateWindowExW(s->_app, 0, SETTINGS_FOOT_CLASS, L"",
                               WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                               0, 0, 1, 1, hwnd, NULL, NULL, s);
    if (!s->_foot) { util_set_error("could not create the status band"); return false; }
    gle_warnif(!app_SetWindowLongPtrW(s->_app, s->_foot, GWLP_USERDATA, (LONG_PTR)s));

    s->_filter = app_CreateWindowExW(s->_app, 0, L"EDIT", L"",
                                 WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL,
                                 0, 0, 1, 1, s->_panel, (HMENU)SET_ID_FILTER,
                                 NULL, s);
    s->_apply  = app_CreateWindowExW(s->_app, 0, L"BUTTON", L"", WS_CHILD | WS_TABSTOP | WS_VISIBLE | BS_OWNERDRAW,
                                 0, 0, 1, 1, s->_foot, (HMENU)SET_ID_APPLY, NULL, s);
    s->_save   = app_CreateWindowExW(s->_app, 0, L"BUTTON", L"", WS_CHILD | WS_TABSTOP | WS_VISIBLE | BS_OWNERDRAW,
                                 0, 0, 1, 1, s->_foot, (HMENU)SET_ID_SAVE, NULL, s);
    s->_cancel = app_CreateWindowExW(s->_app, 0, L"BUTTON", L"", WS_CHILD | WS_TABSTOP | WS_VISIBLE | BS_OWNERDRAW,
                                 0, 0, 1, 1, s->_foot, (HMENU)SET_ID_CANCEL, NULL, s);
    if (!s->_filter || !s->_apply || !s->_save || !s->_cancel) {
        util_set_error("could not create the settings footer controls");
        return false;
    }

    for (int i = 0; i < keys; ++i) create_key_windows(s, i);

    /* Fonts belong to controls that exist: the font is set here, after every
       child window has been created. */
    settings_make_fonts(s);
    settings_sync_values(s);

    s->_dirty = true;
    settings_layout(s);
    return true;
}

/* The object behind the window: made here, freed in WM_DESTROY. */
static void settings_object_free(SettingsWindow* s)
{
    if (!s) return;

    if (s->_head_font)   gle_warnif(!DeleteObject(s->_head_font));
    if (s->_label_font)  gle_warnif(!DeleteObject(s->_label_font));
    if (s->_small_font)  gle_warnif(!DeleteObject(s->_small_font));
    if (s->_mono_font)   gle_warnif(!DeleteObject(s->_mono_font));
    if (s->_italic_font) gle_warnif(!DeleteObject(s->_italic_font));
    if (s->_bg_brush)    gle_warnif(!DeleteObject(s->_bg_brush));
    if (s->_band_brush)  gle_warnif(!DeleteObject(s->_band_brush));
    if (s->_ink_brush)   gle_warnif(!DeleteObject(s->_ink_brush));

    if (s->_stage_ready) {
        config_snapshot_free(&s->_stage);

    }
    config_warnings_free(&s->_warnings);

    free(s->_ctl);
    free(s->_rows);
    free(s->_placed_filter);

    DBG_memset(s, sizeof(*s));
    free(s);
}

/* ---------------------------------------------------------------- messages */

static LRESULT CALLBACK settings_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_CREATE) {
        /* WM_CREATE carries a CREATESTRUCT, not the lpParam itself: the app this
           dialog belongs to is its lpCreateParams member. */
        const CREATESTRUCTW* cs = (const CREATESTRUCTW*)lp;
        SettingsWindow* me = (SettingsWindow*)heap_alloc_zero(sizeof(SettingsWindow));
        if (!me) { util_set_error("out of memory for the settings window"); return -1; }
        me->_hwnd = hwnd;
        me->_tab  = 0;
        me->_app  = (Application*)cs->lpCreateParams;
        if (!me->_app) { util_set_error("the settings window has no app"); settings_object_free(me); return -1; }
        gle_warnif(!app_SetWindowLongPtrW(me->_app, hwnd, GWLP_USERDATA, (LONG_PTR)me));
        if (!create_content(hwnd, me)) { settings_object_free(me); return -1; }
        app_SendMessageW(me->_app, hwnd, WM_SETICON, ICON_SMALL, (WPARAM)app_icon_handle(16));
        app_SendMessageW(me->_app, hwnd, WM_SETICON, ICON_BIG,   (WPARAM)app_icon_handle(32));
        return 0;
    }

    /* Every message after creation runs on the object; a window without one is
       not a settings window anymore. */
    SettingsWindow* s = settings_object(hwnd);
    if (!s) return app_DefWindowProcW(mainthread_try_getapp(), hwnd, msg, wp, lp);

    switch (msg) {
        case WM_SIZE:
            s->_dirty = true;
            settings_layout(s);
            return 0;

        case WM_DPICHANGED: {
            const RECT* suggested = (const RECT*)lp;
            settings_make_fonts(s);
            gle_warnif(!app_SetWindowPos(s->_app, hwnd, NULL, suggested->left, suggested->top,
                                     suggested->right - suggested->left,
                                     suggested->bottom - suggested->top,
                                     SWP_NOZORDER | SWP_NOACTIVATE));
            /* The WM_SIZE that follows runs the layout. */
            return 0;
        }

        case WM_NOTIFY: {
            const NMHDR* hdr = (const NMHDR*)lp;
            if (hdr->hwndFrom == s->_tabs && hdr->code == TCN_SELCHANGE) {
                perf_span(tab);
                s->_dirty = true;
                settings_layout(s);
                perf_span_end(tab, "settings tab '%s' opened", g_tabs[s->_tab].label);
            }
            return 0;
        }

        /* The strip, the page and the status band are child windows that paint
           themselves; this window only shows the margin around them. */
        case WM_ERASEBKGND:
        case WM_PRINTCLIENT: {
            RECT client;
            if (app_GetClientRect(s->_app, hwnd, &client)) gle_warnif(!FillRect((HDC)wp, &client, s->_bg_brush));
            return (msg == WM_ERASEBKGND) ? 1 : 0;
        }

        case WM_MOUSEWHEEL:
            settings_set_scroll(s, s->_scroll_pos -
                                 settings_wheel_notches(wp) *
                                 dpi_scale(SET_ROW_H, app_GetDpiForWindow(s->_app, hwnd)));
            return 0;

        case WM_CLOSE:
            gle_warnif(!app_DestroyWindow(s->_app, hwnd));
            return 0;

        case WM_DESTROY:
            /* The object the window was built from goes with it; the page gets
               its handle first, so its WM_DESTROY cannot use a freed object. The
               app forgets the handle through the validity check on its getter. */
            gle_warnif(!app_SetWindowLongPtrW(s->_app, s->_panel, GWLP_USERDATA, 0));
            gle_warnif(!app_SetWindowLongPtrW(s->_app, s->_foot,  GWLP_USERDATA, 0));
            gle_warnif(!app_SetWindowLongPtrW(s->_app, hwnd, GWLP_USERDATA, 0));
            settings_object_free(s);
            return 0;
    }
    return app_DefWindowProcW(s->_app, hwnd, msg, wp, lp);
}

/* ---------------------------------------------------------------- open/close */

static bool settings_register(void)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = settings_proc;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    gle_warnif(!wc.hCursor);
    wc.hIcon         = app_icon_handle(32);
    wc.lpszClassName = SETTINGS_CLASS;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        util_set_error("could not register the settings window class");
        return false;
    }
    return true;
}

/* The object behind a settings window handle. */
static SettingsWindow* settings_object(HWND settings)
{
    if (!settings) return NULL;
    return (SettingsWindow*)app_GetWindowLongPtrW(mainthread_try_getapp(), settings, GWLP_USERDATA);
}

SettingsWindow* settings_window_current(Application* app)
{
    app_assert(app != NULL);
    return settings_object(app_settings_window(app));
}

HWND settings_window_create(Application* app, HWND parent)
{
    app_assert(app != NULL);

    if (!settings_register()) return NULL;

    UINT dpi = app_GetDpiForWindow(app, parent ? parent : GetDesktopWindow());
    HWND h = app_CreateWindowExW(app, 0, SETTINGS_CLASS, L"Settings",
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             dpi_scale(SET_CLIENT_W, dpi), dpi_scale(SET_CLIENT_H, dpi),
                             parent, NULL, NULL, app);
    if (!h) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not create the settings window (%s)", why);
        free(why);
        return NULL;
    }
    return h;
}

void settings_window_close(SettingsWindow* settings)
{
    app_assert(settings != NULL);
    if (settings->_hwnd) gle_warnif(!app_DestroyWindow(settings->_app, settings->_hwnd));
}
