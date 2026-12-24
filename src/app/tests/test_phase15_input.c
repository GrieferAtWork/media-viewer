#include "../application_windows.h"
#include "test_phase15_settings.h"

#include <commctrl.h>
#include <string.h>

#include "../config.h"
#include "../dialogs.h"
#include "../input.h"
#include "../render.h"
#include "../dialog/ui_settings.h"
#include "../dialog/ui_settings_priv.h"   /* SET_ID_CONTROL: the tests address controls by id */
#include "../util.h"
#include "test_frame.h"

/* --------------------------------------------------------------------------
   Phase 15, input controls: every kind of widget the settings dialog builds is
   driven the way the user drives it - a click on the checkbox, a selection in
   the dropdown, keystrokes in the edit - and the staged copy has to follow.
   -------------------------------------------------------------------------- */

static const wchar_t* class_of(HWND h)
{
    static wchar_t buf[32];
    gle_warnif(!app_GetClassNameW(test_app(), h, buf, (int)countof(buf)));
    return buf;
}

static long long style_of(HWND h) { return app_GetWindowLongPtrW(test_app(), h, GWL_STYLE); }

/* Type `text` into an edit the way the keyboard does: one WM_CHAR at a time,
   so the control sends its own notifications. */
static void type_into(HWND edit, const char* text)
{
    if (!edit || !text) return;
    wchar_t* wide = wide_from_utf8(text);
    if (!wide) return;
    for (int i = 0; wide[i]; ++i) app_SendMessageW(test_app(), edit, WM_CHAR, wide[i], 0);
    free(wide);
}

static char* control_text(HWND h)
{
    if (!h) return heap_strdup("");
    SetLastError(0);
    int len = app_GetWindowTextLengthW(test_app(), h);
    gle_warnif(!len);
    wchar_t* wide = (wchar_t*)malloc(sizeof(wchar_t) * (size_t)(len + 1));
    if (!wide) return heap_strdup("");
    gle_warnif(!app_GetWindowTextW(test_app(), h, wide, len + 1));
    char* utf8 = heap_dup_w(wide);
    free(wide);
    return utf8 ? utf8 : heap_strdup("");
}

static bool contains_ci(const char* haystack, const char* needle)
{
    if (!haystack || !needle) return false;
    size_t nl = strlen(needle);
    for (const char* p = haystack; *p; ++p)
        if (_strnicmp(p, needle, nl) == 0) return true;
    return false;
}

/* -------------------------------------------------------------- T15.19 */

/* The widget a key gets follows its kind: checkbox, dropdown, number edit,
    plain edit, multiline edit. */
static void t15_19_each_kind_uses_its_widget(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    const ConfigKey* table = config_key_table();

    for (int i = 0; i < config_key_count(); ++i) {
        const ConfigKey* key = &table[i];
        HWND h = test_settings_control(s, key->name);
        expect(h != NULL, "'%s' has no control", key->name);
        if (!h) continue;

        if (key->kind == CFG_BOOL) {
            expect(lstrcmpiW(class_of(h), L"BUTTON") == 0,
                   "'%s' is a %ls, expected a button", key->name, class_of(h));
            expect((style_of(h) & 0x3) == BS_AUTOCHECKBOX,
                   "the '%s' checkbox is not an auto-checkbox", key->name);
        } else if (key->kind == CFG_ENUM) {
            expect(lstrcmpiW(class_of(h), L"COMBOBOX") == 0,
                   "'%s' is a %ls, expected a combobox", key->name, class_of(h));
            expect((style_of(h) & 0x3) == CBS_DROPDOWNLIST,
                   "the '%s' combo is not a dropdown list", key->name);
        } else if (key->kind == CFG_FONT) {
            expect(lstrcmpiW(class_of(h), L"BUTTON") == 0,
                   "'%s' is a %ls, expected a button", key->name, class_of(h));
            expect((style_of(h) & 0x0FL) == BS_OWNERDRAW,
                   "the '%s' font button is not owner-drawn", key->name);
        } else {
            expect(lstrcmpiW(class_of(h), L"EDIT") == 0,
                   "'%s' is a %ls, expected an edit", key->name, class_of(h));
            if (key->kind == CFG_INT)
                expect((style_of(h) & ES_NUMBER) == 0,
                       "the '%s' number edit refuses everything but digits", key->name);
            if (key->kind == CFG_LONG_STRING)
                expect((style_of(h) & ES_MULTILINE) != 0,
                       "the '%s' multiline edit is not multiline", key->name);
        }
    }
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.20 */

/* Clicking a checkbox flips it, stages the new value and lights up the footer;
    clicking again returns to the applied value. */
static void t15_20_clicking_a_checkbox_stages_its_value(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "general");

    static const char* keys[] = { "autoplay", "watch-changes", "remember-video-position",
                                  "reopen-after-restart" };
    for (int i = 0; i < (int)countof(keys); ++i) {
        HWND box = test_settings_control(s, keys[i]);
        expect(box != NULL, "'%s' has no checkbox", keys[i]);
        if (!box) continue;

        long long before = app_SendMessageW(test_app(), box, BM_GETCHECK, 0, 0);
        int pending_before = test_settings_pending(s);

        app_SendMessageW(test_app(), box, BM_CLICK, 0, 0);   /* the button's own click handler */

        long long after = app_SendMessageW(test_app(), box, BM_GETCHECK, 0, 0);
        expect(after != before, "clicking the '%s' box left it at %d",
              keys[i], (int)before);

        char* staged = test_settings_stage_text(s, keys[i]);
        expect(staged && strcmp(staged, after == BST_CHECKED ? "true" : "false") == 0,
               "clicking '%s' staged '%s' although the box reads %d",
               keys[i], staged ? staged : "", (int)after);
        free(staged);

        expect(test_settings_pending(s) == pending_before + 1,
               "clicking '%s' changed %d keys, expected 1",
               keys[i], test_settings_pending(s) - pending_before);
        expect(app_IsWindowEnabled(test_app(), test_settings_button(s, "apply")),
               "Apply stayed disabled after a checkbox click");

        app_SendMessageW(test_app(), box, BM_CLICK, 0, 0);
        expect(test_settings_pending(s) == pending_before,
               "clicking '%s' again left %d pending changes",
               keys[i], test_settings_pending(s));
        expect(app_SendMessageW(test_app(), box, BM_GETCHECK, 0, 0) == before,
               "the second click did not restore the box");
    }
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.21 */

/* After Apply and after Cancel the box still shows what the stage holds. */
static void t15_21_checkbox_shows_the_staged_value(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "playback");
    HWND box = test_settings_control(s, "loop-videos");
    expect(box != NULL, "loop-videos has no checkbox");
    if (!box) { settings_window_close(s); return; }

    expect(test_settings_set_bool(s, "loop-videos", false), "loop-videos rejected");
    expect(app_SendMessageW(test_app(), box, BM_GETCHECK, 0, 0) == BST_UNCHECKED,
           "the stage says false but the box is checked");

    test_settings_click(s, "apply");
    expect(app_SendMessageW(test_app(), box, BM_GETCHECK, 0, 0) == BST_UNCHECKED,
           "Apply left the box checked");

    expect(test_settings_set_bool(s, "loop-videos", true), "loop-videos rejected");
    test_settings_click(s, "cancel");

    expect(test_settings_pending(s) == 0, "Cancel left %d pending changes",
           test_settings_pending(s));
    expect(app_SendMessageW(test_app(), box, BM_GETCHECK, 0, 0) == BST_UNCHECKED,
           "Cancel did not restore the box to the live value");
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.22 */

/* A dropdown holds every enum value, starts on the current one, and picking an
    entry stages it. */
static void t15_22_selecting_in_a_dropdown_stages_the_value(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "zoom");

    static const char* keys[] = { "upscale-image", "downscale-image", "default-zoom-image" };
    for (int i = 0; i < (int)countof(keys); ++i) {
        const ConfigKey* key = config_find_key(keys[i]);
        HWND combo = test_settings_control(s, keys[i]);
        expect(combo != NULL, "'%s' has no dropdown", keys[i]);
        if (!combo || !key) continue;

        int count = (int)app_SendMessageW(test_app(), combo, CB_GETCOUNT, 0, 0);
        expect(count == key->enum_count,
               "the '%s' dropdown offers %d values, the table lists %d",
               keys[i], count, key->enum_count);

        for (int sel = 0; sel < count; ++sel) {
            app_SendMessageW(test_app(), combo, CB_SETCURSEL, sel, 0);
            /* Picking an item in the list sends CBN_SELCHANGE to the parent. */
            app_SendMessageW(test_app(), s->_panel, WM_COMMAND,
                         MAKELONG(SET_ID_CONTROL + (int)(key - config_key_table()),
                                  CBN_SELCHANGE),
                         (LPARAM)combo);

            char* staged = test_settings_stage_text(s, keys[i]);
            expect(staged && _stricmp(staged, key->enums[sel]) == 0,
                   "choosing '%s' from the '%s' dropdown staged '%s'",
                   key->enums[sel], keys[i], staged ? staged : "");
            free(staged);

            char* shown = control_text(combo);
            expect(_stricmp(shown, key->enums[sel]) == 0,
                   "the '%s' dropdown shows '%s', not the selected '%s'",
                   keys[i], shown, key->enums[sel]);
            free(shown);

            expect((int)app_SendMessageW(test_app(), combo, CB_GETCURSEL, 0, 0) == sel,
                   "the '%s' dropdown lost its selection", keys[i]);
        }
    }
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.23 */

/* A number edit is the system ES_NUMBER control (its style is checked by
    T15.19), so only digits are ever typed into it: typed digits reach the
    stage, and a value out of range is clamped with a warning while the edit
    keeps the text that was typed. */
static void t15_23_number_edits_stage_digits_and_clamp(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "layout");

    HWND edit = test_settings_control(s, "font-size");
    expect(edit != NULL, "font-size has no edit");
    if (!edit) { settings_window_close(s); return; }

    gle_warnif(!app_SetWindowTextW(test_app(), edit, L""));
    type_into(edit, "18");

    char* text = control_text(edit);
    expect(strcmp(text, "18") == 0, "the number edit lost the typed digits: '%s'", text);
    free(text);

    char* staged = test_settings_stage_text(s, "font-size");
    expect(staged && strcmp(staged, "18") == 0,
           "typing '18' into font-size staged '%s'", staged ? staged : "");
    free(staged);

    /* A value above the key's maximum is clamped to it; the edit still reads
       what was typed. */
    gle_warnif(!app_SetWindowTextW(test_app(), edit, L""));
    type_into(edit, "99999");

    expect(test_settings_warning_count(s) > 0, "the out-of-range size produced no warning");
    staged = test_settings_stage_text(s, "font-size");
    expect(staged && strcmp(staged, "9999") == 0,
           "font-size outside its range staged '%s' instead of the maximum 9999",
           staged ? staged : "");
    free(staged);
    staged = control_text(edit);
    expect(strcmp(staged, "99999") == 0,
           "the edit reads '%s' although the value was clamped", staged);
    free(staged);
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.24 */

/* Float edits accept decimal text and reject garbage. */
static void t15_24_float_edits_stage_decimal_values(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "zoom");

    HWND edit = test_settings_control(s, "zoom-step");
    expect(edit != NULL, "zoom-step has no edit");
    if (!edit) { settings_window_close(s); return; }

    gle_warnif(!app_SetWindowTextW(test_app(), edit, L""));
    type_into(edit, "0.25");

    char* staged = test_settings_stage_text(s, "zoom-step");
    expect(staged && strcmp(staged, "0.25") == 0,
           "typing '0.25' into zoom-step staged '%s'", staged ? staged : "");
    free(staged);

    gle_warnif(!app_SetWindowTextW(test_app(), edit, L"banana"));
    app_SendMessageW(test_app(), s->_panel, WM_COMMAND,
                 MAKELONG(SET_ID_CONTROL + (int)(config_find_key("zoom-step") -
                                                config_key_table()), EN_CHANGE),
                 (LPARAM)edit);

    expect(test_settings_warning_count(s) > 0, "the bad float produced no warning");
    staged = test_settings_stage_text(s, "zoom-step");
    expect(staged && strcmp(staged, "0.25") == 0,
           "the rejected float overwrote the stage with '%s'", staged ? staged : "");
    free(staged);
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.25 */

/* Typing a colour into the edit stages it, and the swatch beside the row paints
    the same colour. */
static void t15_25_colour_edits_drive_the_swatch(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "colors");

    HWND edit = test_settings_control(s, "text-selection-color");
    expect(edit != NULL, "text-selection-color has no edit");
    if (!edit) { settings_window_close(s); return; }

    gle_warnif(!app_SetWindowTextW(test_app(), edit, L""));
    type_into(edit, "#123456");

    color_bgr want;
    expect(test_settings_swatch(s, "text-selection-color", &want),
           "no swatch for text-selection-color");
    expect(want == color_bgr_of(0x56, 0x34, 0x12),
           "the swatch reads %d,%d,%d instead of 18,52,86",
           color_bgr_getr(want), color_bgr_getg(want), color_bgr_getb(want));

    int x, y, w, h;
    expect(test_settings_swatch_rect(s, "text-selection-color", &x, &y, &w, &h),
           "the swatch has no rectangle");

    Frame* f = test_window_capture(s->_hwnd);
    if (f) {
        pixel_bgra p = test_frame_px(f, x + w / 2, y + h / 2);
        expect(p != 0, "the swatch is outside the capture");
        expect(pixel_bgra_getr(p) == 0x12 && pixel_bgra_getg(p) == 0x34 &&
               pixel_bgra_getb(p) == 0x56,
               "the painted swatch is %d,%d,%d, expected 18,52,86",
               pixel_bgra_getr(p), pixel_bgra_getg(p), pixel_bgra_getb(p));
        test_frame_free(f);
    }

    gle_warnif(!app_SetWindowTextW(test_app(), edit, L"#12z456"));
    app_SendMessageW(test_app(), s->_panel, WM_COMMAND,
                 MAKELONG(SET_ID_CONTROL + (int)(config_find_key("text-selection-color") -
                                                config_key_table()), EN_CHANGE),
                 (LPARAM)edit);

    expect(test_settings_warning_count(s) > 0, "the malformed colour produced no warning");
    char* staged = test_settings_stage_text(s, "text-selection-color");
    expect(staged && strcmp(staged, "#123456") == 0,
           "the malformed colour reached the stage as '%s'", staged ? staged : "");
    free(staged);
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.69 */

/* The preview of a colour key repaints on the change itself: its pixels carry
   the new value without the page being rebuilt. A swatch is owner-drawn, so it
   has no pixels of its own: they come from the page capture. */
static void t15_69_the_preview_repaints_on_a_change(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "colors");

    const char* key = "text-selection-color";
    HWND swatch = test_settings_swatch_button(s, key);
    expect(swatch != NULL, "text-selection-color has no colour preview");
    if (!swatch) { settings_window_close(s); return; }

    const ConfigKey* found = config_find_key(key);
    expect(found != NULL, "'%s' is not a config key", key);

    settings_accept(s, found, "#0a1b2c");

    int x, y, w, h;
    expect(test_settings_swatch_rect(s, key, &x, &y, &w, &h),
           "the preview has no rectangle");

    Frame* f = test_window_capture(s->_hwnd);
    if (!f) { settings_window_close(s); return; }

    pixel_bgra p = test_frame_px(f, x + w / 2, y + h / 2);
    test_frame_free(f);

    expect(p != 0, "the preview has no pixels");
    expect(pixel_bgra_getr(p) == 0x0a && pixel_bgra_getg(p) == 0x1b &&
           pixel_bgra_getb(p) == 0x2c,
           "the preview shows %d,%d,%d instead of 10,27,44",
           pixel_bgra_getr(p), pixel_bgra_getg(p), pixel_bgra_getb(p));

    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.73 */

/* The view-order filter is a multiline field like the menu layout: it wraps at
   its own width and its row is as tall as a multiline row. */
static void t15_73_the_view_order_filter_is_a_tall_field(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    UINT dpi = app_GetDpiForWindow(test_app(), s->_hwnd);
    test_settings_tab(s, "list");

    HWND edit = test_settings_control(s, "view-order-pattern");
    expect(edit != NULL, "view-order-pattern has no edit");
    if (!edit) { settings_window_close(s); return; }

    expect((style_of(edit) & ES_MULTILINE) != 0, "the view-order filter edit is not multiline");

    RECT rc;
    expect(app_GetWindowRect(test_app(), edit, &rc), "the view-order filter edit has no rectangle");
    expect(rc.bottom - rc.top == dpi_scale(SET_TALL_H, dpi),
           "the view-order filter edit is %d px tall, a multiline row is %d px",
           rc.bottom - rc.top, dpi_scale(SET_TALL_H, dpi));

    char* text = control_text(edit);
    expect(text && strchr(text, ';') != NULL,
           "the view-order filter edit reads '%s'", text ? text : "");
    free(text);

    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.27 */

/* A binding row shows one chip per trigger: typing triggers adds chips, clicking
    a chip removes that trigger from the stage and from the edit. */
static void t15_27_binding_chips_follow_the_triggers(void)
{
    Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "bindings");

    HWND edit = test_settings_control(s, "bind-zoom-cycle");
    expect(edit != NULL, "bind-zoom-cycle has no edit");
    if (!edit) { settings_window_close(s); return; }

    int chips = test_settings_chip_count(s, "bind-zoom-cycle");
    int triggers = test_config_binding_count(cfg, CMD_ZOOM_CYCLE);
    expect(chips == triggers,
           "the bind-zoom-cycle row shows %d chips for %d triggers", chips, triggers);

    gle_warnif(!app_SetWindowTextW(test_app(), edit, L""));
    type_into(edit, "q, w, e");

    chips = test_settings_chip_count(s, "bind-zoom-cycle");
    expect(chips == 3, "typing three triggers produced %d chips", chips);

    HWND chip = test_settings_chip(s, "bind-zoom-cycle", 1);
    expect(chip != NULL, "there is no second chip");
    if (chip) {
        app_SendMessageW(test_app(), chip, BM_CLICK, 0, 0);

        chips = test_settings_chip_count(s, "bind-zoom-cycle");
        expect(chips == 2, "clicking a chip left %d chips", chips);

        char* text = control_text(edit);
        expect(strcmp(text, "q, e") == 0,
               "removing a trigger left the edit reading '%s'", text);
        free(text);

        char* staged = test_settings_stage_text(s, "bind-zoom-cycle");
        expect(staged && strcmp(staged, "q, e") == 0,
               "the stage reads '%s' after a chip was clicked", staged ? staged : "");
        free(staged);
    }
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.28 */

/* The All settings page carries a revert and a reset button per row. */
static void t15_28_revert_and_reset_buttons(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");

    HWND revert = test_settings_revert(s, "zoom-step");
    HWND reset  = test_settings_reset(s, "zoom-step");
    expect(revert != NULL && reset != NULL, "the zoom-step row has no revert/reset button");
    if (!revert || !reset) { settings_window_close(s); return; }

    expect(!app_IsWindowEnabled(test_app(), revert), "revert is enabled although nothing changed");

    expect(test_settings_set_text(s, "zoom-step", "0.5"), "zoom-step rejected");
    expect(app_IsWindowEnabled(test_app(), revert), "revert is disabled although the key changed");

    app_SendMessageW(test_app(), reset, BM_CLICK, 0, 0);
    char* staged = test_settings_stage_text(s, "zoom-step");
    expect(staged && strcmp(staged, "0.1") == 0,
           "reset staged '%s' instead of the default 0.1", staged ? staged : "");
    free(staged);

    expect(test_settings_set_text(s, "zoom-step", "0.5"), "zoom-step rejected");
    app_SendMessageW(test_app(), revert, BM_CLICK, 0, 0);
    staged = test_settings_stage_text(s, "zoom-step");
    expect(staged && strcmp(staged, "0.1") == 0,
           "revert staged '%s' instead of the applied value",
           staged ? staged : "");
    free(staged);
    expect(test_settings_pending(s) == 0, "revert left %d pending changes",
           test_settings_pending(s));

    char* shown = control_text(test_settings_control(s, "zoom-step"));
    expect(strcmp(shown, "0.1") == 0, "the edit still reads '%s' after revert", shown);
    free(shown);
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.29 */

/* Apply, Save and Cancel are disabled while nothing is pending and enabled
    once a change is staged. */
static void t15_29_footer_buttons_track_the_pending_count(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    static const char* names[] = { "apply", "save", "cancel" };
    for (int i = 0; i < 3; ++i) {
        HWND btn = test_settings_button(s, names[i]);
        expect(btn != NULL, "there is no '%s' button", names[i]);
        expect(!app_IsWindowEnabled(test_app(), btn), "the %s button is enabled with nothing pending", names[i]);
    }

    app_SendMessageW(test_app(), test_settings_button(s, "apply"), BM_CLICK, 0, 0);
    expect(test_settings_pending(s) == 0, "clicking a disabled Apply changed the stage");

    test_settings_tab(s, "zoom");
    HWND edit = test_settings_control(s, "zoom-step");
    expect(edit != NULL, "zoom-step has no edit");
    gle_warnif(!app_SetWindowTextW(test_app(), edit, L""));
    type_into(edit, "0.3");

    for (int i = 0; i < 3; ++i)
        expect(app_IsWindowEnabled(test_app(), test_settings_button(s, names[i])),
               "the %s button is still disabled with a change staged", names[i]);
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.30 */

/* The filter edit is visible only on the All settings page, and typing into it
    narrows the list. */
/* The settings window is never shown by the harness, so IsWindowVisible on a
    child is always false: the WS_VISIBLE style bit is what the dialog sets. */
static bool control_shown(HWND h)
{
    return h != NULL && (app_GetWindowLongPtrW(test_app(), h, GWL_STYLE) & WS_VISIBLE) != 0;
}

static void t15_30_the_filter_box_only_shows_on_all_settings(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    HWND filter = test_settings_filter(s);
    expect(filter != NULL, "there is no filter box");

    expect(!control_shown(filter), "the filter box is shown on the general tab");

    test_settings_tab(s, "all");
    expect(control_shown(filter), "the filter box is hidden on the All settings page");

    type_into(filter, "caret");

    const ConfigKey* table = config_key_table();
    int want = 0;
    for (int i = 0; i < config_key_count(); ++i)
        if (contains_ci(table[i].name, "caret")) ++want;

    expect(want > 0, "no config key contains 'caret'");
    expect(test_settings_control_count(s) == want,
           "the filter 'caret' lists %d keys, expected %d",
           test_settings_control_count(s), want);
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.35 */

/* Pixels of a control's face that differ from a reference colour: the glyph of
   a checkbox, the label of a button. */
static long ink_against(const Frame* f, int x, int y, int w, int h,
                        color_bgr want)
{
    long n = 0;
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx) {
            pixel_bgra p = test_frame_px(f, xx, yy);
            if (!colours_close(pixel_bgra_ascolor(p), want, 8)) ++n;
        }
    return n;
}

/* The checkbox is the system control: an auto-checkbox whose face is the page's
   own - painted, not blank - and whose picture changes when its state does. */
static void t15_35_checkbox_is_the_system_control(void)
{
    const Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "general");

    /* A row below the page bottom is clipped by the page window: the page is
       scrolled to it before its control is measured. */
    expect(test_settings_reveal_row(s, "autoplay"), "the 'autoplay' row is not on the page");

    HWND box = test_settings_control(s, "autoplay");
    expect(box != NULL, "autoplay has no checkbox");
    if (!box) { settings_window_close(s); return; }

    LONG_PTR style = app_GetWindowLongPtrW(test_app(), box, GWL_STYLE);
    expect((style & BS_AUTOCHECKBOX) == BS_AUTOCHECKBOX,
           "the 'autoplay' checkbox is not a system auto-checkbox (style 0x%llx)",
           (unsigned long long)style);

    RECT rc;
    expect(app_GetWindowRect(test_app(), box, &rc), "the checkbox has no rectangle");
    POINT tl = { rc.left, rc.top };
    expect(app_ScreenToClient(test_app(), s->_hwnd, &tl), "the checkbox is off screen");
    int bw = rc.right - rc.left, bh = rc.bottom - rc.top;

    Frame* f = test_window_capture(s->_hwnd);
    if (!f) { settings_window_close(s); return; }

    color_bgr want = cfg->display_bg;

    long ink_off = ink_against(f, tl.x, tl.y, bw, bh, want);
    expect(ink_off > 0, "the checkbox paints nothing: its whole face is the page colour");

    app_SendMessageW(test_app(), box, BM_SETCHECK,
                 (app_SendMessageW(test_app(), box, BM_GETCHECK, 0, 0) == BST_CHECKED) ? BST_UNCHECKED : BST_CHECKED,
                 0);
    Frame* g = test_window_capture(s->_hwnd);
    if (!g) { settings_window_close(s); return; }

    long ink_on = ink_against(g, tl.x, tl.y, bw, bh, want);
    test_frame_free(f);
    test_frame_free(g);

    expect(ink_on != ink_off, "the checkbox looks the same checked (%ld ink px) and unchecked (%ld)",
           ink_on, ink_off);
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.36 */

/* A dropdown's list holds every option and is tall enough to show them all,
    and picking one sends the selection notification the parent needs to stage
    the value. The list is measured, never dropped: the harness keeps every
    window off screen, so an opened list would paint a popup on the desktop. */
static void t15_36_a_dropdown_shows_and_picks_its_options(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "zoom");

    static const char* keys[] = { "upscale-image", "default-zoom-image" };
    for (int i = 0; i < (int)countof(keys); ++i) {
        const ConfigKey* key = config_find_key(keys[i]);
        HWND combo = test_settings_control(s, keys[i]);
        expect(combo != NULL, "'%s' has no dropdown", keys[i]);
        if (!combo || !key) continue;

        int count = (int)app_SendMessageW(test_app(), combo, CB_GETCOUNT, 0, 0);
        expect(count == key->enum_count, "the '%s' dropdown holds %d items, expected %d",
              keys[i], count, key->enum_count);

        wchar_t text[64] = L"";
        app_SendMessageW(test_app(), combo, CB_GETLBTEXT, count - 1, (LPARAM)text);
        wchar_t* want = wide_from_utf8(key->enums[count - 1]);
        expect(want != NULL, "no text for '%s'", key->enums[count - 1]);
        if (want) {
            expect(lstrcmpiW(text, want) == 0, "the last option of '%s' reads '%ls', expected '%s'",
                   keys[i], text, key->enums[count - 1]);
            free(want);
        }

        expect((int)app_SendMessageW(test_app(), combo, CB_GETDROPPEDSTATE, 0, 0) == 0,
               "the '%s' dropdown list is on screen", keys[i]);

        RECT dr;
        expect((int)app_SendMessageW(test_app(), combo, CB_GETDROPPEDCONTROLRECT, 0, (LPARAM)&dr) != CB_ERR,
               "the '%s' dropdown has no dropped rectangle", keys[i]);

        int item_h = (int)app_SendMessageW(test_app(), combo, CB_GETITEMHEIGHT, 0, 0);
        expect(item_h > 0, "the '%s' dropdown has no item height", keys[i]);
        expect(dr.bottom - dr.top >= (count + 1) * item_h,
               "the '%s' dropdown opens %d px of list for %d options of %d px",
               keys[i], dr.bottom - dr.top, count, item_h);

        wchar_t* want_pick = wide_from_utf8(key->enums[count - 1]);
        int pick = (int)app_SendMessageW(test_app(), combo, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)want_pick);
        free(want_pick);
        expect(pick == count - 1, "the '%s' dropdown does not offer '%s'",
               keys[i], key->enums[count - 1]);

        int ki = (int)(key - config_key_table());
        app_SendMessageW(test_app(), s->_panel, WM_COMMAND,
                     MAKELONG(SET_ID_CONTROL + ki, CBN_SELCHANGE), (LPARAM)combo);

        char* staged = test_settings_stage_text(s, keys[i]);
        expect(staged && _stricmp(staged, key->enums[count - 1]) == 0,
              "picking '%s' from the '%s' dropdown staged '%s'",
              key->enums[count - 1], keys[i], staged ? staged : "");
        free(staged);
    }
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.38 */

/* Applying a font change remakes the dialog's fonts: the controls keep using
    them instead of falling back to the system default. */
static void t15_38_controls_keep_their_font_after_apply(void)
{
    const Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    test_settings_set_text(s, "ui-font-size", "11");
    expect(test_settings_set_text(s, "ui-font", "Arial"), "the font edit refused 'Arial'");
    test_settings_click(s, "apply");

    expect(cfg->ui_font_size == 11, "Apply did not commit the font size");
    expect(_stricmp(cfg->ui_font_name, "Arial") == 0, "Apply did not commit the font name");

    int combos = 0, edits = 0;
    for (int i = 0; i < test_settings_control_count(s); ++i) {
        const char* name = test_settings_control_name(s, i);
        HWND h = test_settings_control(s, name);
        if (!h) continue;
        const ConfigKey* key = config_find_key(name);
        if (!key) continue;
        HFONT used = (HFONT)app_SendMessageW(test_app(), h, WM_GETFONT, 0, 0);
        expect(used != NULL, "the control for '%s' has no font after Apply", name);

        if (key->kind == CFG_ENUM) {
            expect(used == s->_label_font, "the dropdown for '%s' uses the wrong font", name);
            ++combos;
        } else {
            expect(used == s->_mono_font, "the edit for '%s' uses the wrong font", name);
            ++edits;
        }
    }
    expect(edits > 0 && combos > 0, "the font check saw nothing to check (%d combos, %d edits)",
           combos, edits);

    HWND strip = test_settings_tab_control(s);
    expect((HFONT)app_SendMessageW(test_app(), strip, WM_GETFONT, 0, 0) == s->_label_font,
           "the tab strip keeps the old font after Apply");
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.68 */

/* The font is applied while the dialog is built: every control carries it
    before any Apply. */
static void t15_68_controls_have_their_font_from_the_start(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");

    int combos = 0, edits = 0;
    for (int i = 0; i < test_settings_control_count(s); ++i) {
        const char* name = test_settings_control_name(s, i);
        HWND h = test_settings_control(s, name);
        if (!h) continue;
        const ConfigKey* key = config_find_key(name);
        if (!key) continue;

        HFONT used = (HFONT)app_SendMessageW(test_app(), h, WM_GETFONT, 0, 0);
        expect(used != NULL, "the control for '%s' has no font before Apply", name);
        if (key->kind == CFG_ENUM) {
            expect(used == s->_label_font, "the dropdown for '%s' uses the wrong font", name);
            ++combos;
        } else {
            expect(used == s->_mono_font, "the edit for '%s' uses the wrong font", name);
            ++edits;
        }
    }
    expect(edits > 0 && combos > 0, "the creation font check saw nothing to check (%d combos, %d edits)",
           combos, edits);

    HWND strip = test_settings_tab_control(s);
    expect((HFONT)app_SendMessageW(test_app(), strip, WM_GETFONT, 0, 0) == s->_label_font,
           "the tab strip has no font before Apply");
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.41 */

/* Every checkbox shows the state its key is staged in - no click needed - and the
   system control's picture changes when that state is set. */
static void t15_41_checkbox_state_shows_without_a_click(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "general");
    HWND hwnd = s->_hwnd;

    static const char* keys[] = { "autoplay", "watch-changes", "remember-video-position",
                                  "reopen-after-restart" };
    for (int i = 0; i < (int)countof(keys); ++i) {
        HWND box = test_settings_control(s, keys[i]);
        expect(box != NULL, "'%s' has no checkbox", keys[i]);
        if (!box) continue;

        expect((app_GetWindowLongPtrW(test_app(), box, GWL_STYLE) & BS_AUTOCHECKBOX) == BS_AUTOCHECKBOX,
               "the '%s' checkbox is not a system auto-checkbox", keys[i]);

        char* staged = test_settings_stage_text(s, keys[i]);
        int want = (staged && strcmp(staged, "true") == 0) ? BST_CHECKED : BST_UNCHECKED;
        free(staged);
        expect((int)app_SendMessageW(test_app(), box, BM_GETCHECK, 0, 0) == want,
               "the '%s' checkbox reads %d, the stage says %d",
               keys[i], (int)app_SendMessageW(test_app(), box, BM_GETCHECK, 0, 0), want);

        test_settings_reveal_row(s, keys[i]);

        RECT rc;
        expect(app_GetWindowRect(test_app(), box, &rc), "the '%s' checkbox has no rectangle", keys[i]);
        POINT tl = { rc.left, rc.top };
        expect(app_ScreenToClient(test_app(), hwnd, &tl), "the '%s' checkbox is off screen", keys[i]);
        int cw = rc.right - rc.left, ch = rc.bottom - rc.top;

        Frame* a = test_window_capture(hwnd);
        if (!a) { settings_window_close(s); return; }
        long shot_a = 0;
        for (int y = tl.y; y < tl.y + ch; ++y)
            for (int x = tl.x; x < tl.x + cw; ++x) {
                pixel_bgra p = test_frame_px(a, x, y);
                shot_a += (long)pixel_bgra_getr(p) * 1000 +
                          pixel_bgra_getg(p) * 100 + pixel_bgra_getb(p);
            }
        test_frame_free(a);

        app_SendMessageW(test_app(), box, BM_SETCHECK, (want == BST_CHECKED) ? BST_UNCHECKED : BST_CHECKED, 0);
        Frame* b = test_window_capture(hwnd);
        if (!b) { settings_window_close(s); return; }
        long shot_b = 0;
        for (int y = tl.y; y < tl.y + ch; ++y)
            for (int x = tl.x; x < tl.x + cw; ++x) {
                pixel_bgra p = test_frame_px(b, x, y);
                shot_b += (long)pixel_bgra_getr(p) * 1000 +
                          pixel_bgra_getg(p) * 100 + pixel_bgra_getb(p);
            }
        test_frame_free(b);

        expect(shot_a != shot_b, "the '%s' checkbox looks identical checked and unchecked",
               keys[i]);

        app_SendMessageW(test_app(), box, BM_SETCHECK, want, 0);
    }
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.46 */

/* Client-area rectangle of a control, or false when it is parked off the band. */
static bool control_client_rect(const SettingsWindow* s, HWND h, int* x, int* y, int* w, int* hh)
{
    RECT rc;
    if (!h || !app_GetWindowRect(test_app(), h, &rc)) return false;
    POINT tl = { rc.left, rc.top };
    if (!app_ScreenToClient(test_app(), s->_hwnd, &tl)) return false;

    RECT client;
    if (!app_GetClientRect(test_app(), s->_hwnd, &client)) return false;
    int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
    if (tl.x < 0 || tl.y < 0 || tl.x + cw > client.right || tl.y + ch > client.bottom)
        return false;

    if (x) *x = tl.x;
    if (y) *y = tl.y;
    if (w) *w = cw;
    if (hh) *hh = ch;
    return true;
}

/* The corner of a glyph button: the face, away from the centred glyph. */
static pixel_bgra glyph_face(const SettingsWindow* s, HWND h, const Frame* f)
{
    int x, y, w, hh;
    if (!control_client_rect(s, h, &x, &y, &w, &hh)) return 0;
    return test_frame_px(f, x + 2, y + 2);
}

/* One capture, both glyph faces. */
static void expect_glyph_faces(const SettingsWindow* s, HWND revert, HWND reset,
                               color_bgr want, const char* state)
{
    Frame* f = test_window_capture(s->_hwnd);
    if (!f) return;

    pixel_bgra glyph = glyph_face(s, revert, f);
    expect(glyph != 0, "the revert glyph is outside the capture");
    expect(colours_close(pixel_bgra_ascolor(glyph), want, 8),
           "a %s revert glyph is %d,%d,%d, expected %d,%d,%d", state,
           pixel_bgra_getr(glyph), pixel_bgra_getg(glyph), pixel_bgra_getb(glyph),
           color_bgr_getr(want), color_bgr_getg(want), color_bgr_getb(want));

    glyph = glyph_face(s, reset, f);
    expect(glyph != 0, "the reset glyph is outside the capture");
    expect(colours_close(pixel_bgra_ascolor(glyph), want, 8),
           "a %s reset glyph is %d,%d,%d, expected %d,%d,%d", state,
           pixel_bgra_getr(glyph), pixel_bgra_getg(glyph), pixel_bgra_getb(glyph),
           color_bgr_getr(want), color_bgr_getg(want), color_bgr_getb(want));

    test_frame_free(f);
}

/* A revert or reset glyph is drawn in the lifted face while it can be used and
   in the band face when it cannot. */
static void t15_46_revert_and_reset_show_their_state(void)
{
    const Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");

    /* Filter to one key so its row sits inside the panel band. */
    HWND filter = test_settings_filter(s);
    expect(filter != NULL, "the All settings page has no filter box");
    if (!filter) { settings_window_close(s); return; }
    gle_warnif(!app_SetWindowTextW(test_app(), filter, L"zoom-step"));
    app_SendMessageW(test_app(), s->_panel, WM_COMMAND,
                 MAKELONG(SET_ID_FILTER, EN_CHANGE), (LPARAM)filter);

    HWND revert = test_settings_revert(s, "zoom-step");
    HWND reset  = test_settings_reset(s, "zoom-step");
    expect(revert && reset, "zoom-step has no revert or reset button");
    if (!revert || !reset) { settings_window_close(s); return; }
    expect(control_client_rect(s, revert, NULL, NULL, NULL, NULL),
           "the zoom-step revert button is parked off the band");

    color_bgr band = cfg->bar_bg;
    color_bgr lit  = color_bgr_of(settings_smaller(255, color_bgr_getb(band) + 40),
                                  settings_smaller(255, color_bgr_getg(band) + 40),
                                  settings_smaller(255, color_bgr_getr(band) + 40));

    expect_glyph_faces(s, revert, reset, band, "unusable");

    expect(test_settings_set_text(s, "zoom-step", "0.2"), "staging zoom-step failed");
    expect(test_settings_pending(s) > 0, "staging zoom-step left nothing pending");

    expect_glyph_faces(s, revert, reset, lit, "usable");
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.47 */

/* A key's warnings are replaced by each attempt at its value: fixing a rejected
   value clears the warning it produced. */
static void t15_47_a_fixed_value_clears_its_warning(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "colors");

    HWND edit = test_settings_control(s, "text-selection-color");
    expect(edit != NULL, "text-selection-color has no edit");
    if (!edit) { settings_window_close(s); return; }

    HWND dialog = s->_panel;
    int id = SET_ID_CONTROL + (int)(config_find_key("text-selection-color") -
                                    config_key_table());

    gle_warnif(!app_SetWindowTextW(test_app(), edit, L"#12z456"));
    app_SendMessageW(test_app(), dialog, WM_COMMAND, MAKELONG(id, EN_CHANGE), (LPARAM)edit);
    expect(test_settings_warning_count(s) == 1,
           "the malformed colour produced %d warnings, expected 1",
           test_settings_warning_count(s));

    gle_warnif(!app_SetWindowTextW(test_app(), edit, L"#00ff0g"));
    app_SendMessageW(test_app(), dialog, WM_COMMAND, MAKELONG(id, EN_CHANGE), (LPARAM)edit);
    expect(test_settings_warning_count(s) == 1,
           "a second malformed colour produced %d warnings, expected 1",
           test_settings_warning_count(s));

    gle_warnif(!app_SetWindowTextW(test_app(), edit, L"#123456"));
    app_SendMessageW(test_app(), dialog, WM_COMMAND, MAKELONG(id, EN_CHANGE), (LPARAM)edit);
    expect(test_settings_warning_count(s) == 0,
           "the fixed colour left %d warning(s) behind", test_settings_warning_count(s));

    color_bgr want;
    expect(test_settings_swatch(s, "text-selection-color", &want),
           "no swatch for text-selection-color");
    expect(want == color_bgr_of(0x56, 0x34, 0x12),
           "the swatch reads %d,%d,%d after the fix",
           color_bgr_getr(want), color_bgr_getg(want), color_bgr_getb(want));
    settings_window_close(s);
}


/* -------------------------------------------------------------- T15.64 */

/* Every edit scrolls: a single-line one with ES_AUTOHSCROLL, a multiline one with
   ES_AUTOVSCROLL. Text typed past the width of a box is kept whole instead of
   being dropped at the edge. */
static void t15_64_every_edit_scrolls(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    const ConfigKey* table = config_key_table();

    for (int i = 0; i < config_key_count(); ++i) {
        HWND h = test_settings_control(s, table[i].name);
        if (!h || lstrcmpiW(class_of(h), L"EDIT") != 0) continue;

        long long style = style_of(h);
        if (style & ES_MULTILINE)
            expect((style & ES_AUTOVSCROLL) != 0,
                   "the multiline '%s' edit has no vertical auto-scroll", table[i].name);
        else
            expect((style & ES_AUTOHSCROLL) != 0,
                   "the '%s' edit has no horizontal auto-scroll", table[i].name);
    }

    HWND filter = test_settings_filter(s);
    expect(filter != NULL, "the All settings page has no filter box");
    if (!filter) { settings_window_close(s); return; }
    expect((style_of(filter) & ES_AUTOHSCROLL) != 0, "the filter box has no auto-scroll");

    gle_warnif(!app_SetWindowTextW(test_app(), filter, L""));
    type_into(filter, "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz");
    expect(app_GetWindowTextLengthW(test_app(), filter) == 52,
           "the filter box kept only %d of the 52 characters typed",
           app_GetWindowTextLengthW(test_app(), filter));
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.63 */

/* The per-key reset button is enabled only for the key whose staged value differs
   from its default: staging one key does not light up the reset of the others. */
static void t15_63_reset_state_is_per_key(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");

    const ConfigKey* table = config_key_table();
    int a = -1, b = -1;
    for (int i = 0; i < config_key_count(); ++i) {
        const ConfigKey* key = &table[i];
        if (!key->tab || key->kind != CFG_BOOL) continue;

        char* text = config_value_text(&s->_stage, key);
        bool on_default = text && key->def && strcmp(text, key->def) == 0;
        free(text);
        if (!on_default) continue;

        if (a < 0) a = i;
        else if (b < 0) b = i;
        else break;
    }

    expect(a >= 0 && b >= 0, "fewer than two keys sit on their default value");
    if (a < 0 || b < 0) { settings_window_close(s); return; }

    HWND reset_a = test_settings_reset(s, table[a].name);
    HWND reset_b = test_settings_reset(s, table[b].name);
    expect(reset_a && reset_b, "'%s' or '%s' has no reset button",
           table[a].name, table[b].name);
    if (!reset_a || !reset_b) { settings_window_close(s); return; }

    expect(!app_IsWindowEnabled(test_app(), reset_a), "the reset of '%s' is enabled on its default value",
           table[a].name);
    expect(!app_IsWindowEnabled(test_app(), reset_b), "the reset of '%s' is enabled on its default value",
           table[b].name);

    char* text = config_value_text(&s->_stage, &table[a]);
    bool flip = text && strcmp(text, "true") == 0;
    free(text);
    expect(test_settings_set_bool(s, table[a].name, !flip),
           "staging '%s' failed", table[a].name);
    expect(test_settings_pending(s) > 0, "staging '%s' left nothing pending", table[a].name);

    expect(app_IsWindowEnabled(test_app(), reset_a), "the reset of '%s' stayed disabled", table[a].name);
    expect(!app_IsWindowEnabled(test_app(), reset_b), "staging '%s' enabled the reset of '%s'",
           table[a].name, table[b].name);
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.62 */

/* Every control spans the row from its label to the glyph band. A colour swatch
   or the chips of a binding share the column, so the last of them is the one that
   reaches the band; the band itself is revert, a gap, reset, flush with the page
   edge. */
static void t15_62_every_control_fills_its_row(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    const ConfigKey* table = config_key_table();
    UINT dpi = app_GetDpiForWindow(test_app(), s->_hwnd);
    int icon = dpi_scale(SET_ICON_W, dpi);
    int gap  = dpi_scale(8, dpi);
    int band = 2 * icon + gap;
    int total = 0, checked = 0;

    for (int i = 0; i < config_key_count(); ++i) {
        const ConfigKey* key = &table[i];
        if (!key->tab) continue;
        ++total;

        test_settings_tab(s, key->tab);

        HWND edge = test_settings_control(s, key->name);
        if (key->kind == CFG_COLOUR)
            edge = test_settings_swatch_button(s, key->name);
        else if (key->kind == CFG_INT)
            edge = test_settings_spin(s, key->name);
        else if (key->kind == CFG_BINDING) {
            int chips = test_settings_chip_count(s, key->name);
            if (chips > 0) edge = test_settings_chip(s, key->name, chips - 1);
        }
        expect(edge != NULL, "'%s' has no control", key->name);
        if (!edge) continue;

        RECT rc;
        expect(app_GetWindowRect(test_app(), edge, &rc), "the '%s' control has no rectangle", key->name);
        POINT tl = { rc.left, rc.top };
        POINT tr = { rc.right, rc.top };
        expect(app_ScreenToClient(test_app(), s->_hwnd, &tl),
               "the '%s' control is off screen", key->name);
        expect(app_ScreenToClient(test_app(), s->_hwnd, &tr),
               "the '%s' control is off screen", key->name);

        int right = s->_pad + s->_panel_w - band;
        expect(tr.x == right, "the '%s' control stops %d px short of the glyph band",
              key->name, right - tr.x);
        expect(tl.x > s->_pad, "the '%s' control has no label beside it", key->name);

        HWND revert = test_settings_revert(s, key->name);
        HWND reset  = test_settings_reset(s, key->name);
        expect(revert && reset, "the '%s' row has no revert or reset button", key->name);
        if (!revert || !reset) continue;

        RECT gr;
        expect(app_GetWindowRect(test_app(), revert, &gr), "the '%s' revert button has no rectangle", key->name);
        POINT gt = { gr.left, gr.top };
        POINT gb = { gr.right, gr.bottom };
        expect(app_ScreenToClient(test_app(), s->_hwnd, &gt) && app_ScreenToClient(test_app(), s->_hwnd, &gb),
               "the '%s' revert button is off screen", key->name);
        expect(gt.x == s->_pad + s->_panel_w - band + gap / 2,
               "the revert of '%s' starts %d px from the band edge instead of %d",
               key->name, gt.x - (s->_pad + s->_panel_w - band), gap / 2);
        expect(gr.right - gr.left == icon && gr.bottom - gr.top == icon,
               "the revert of '%s' is %dx%d instead of %d px", key->name,
               gr.right - gr.left, gr.bottom - gr.top, icon);
        expect(gt.y == tl.y, "the revert of '%s' is not level with its row", key->name);

        expect(app_GetWindowRect(test_app(), reset, &gr), "the '%s' reset button has no rectangle", key->name);
        POINT rt = { gr.right, gr.top };
        expect(app_ScreenToClient(test_app(), s->_hwnd, &rt), "the '%s' reset button is off screen", key->name);
        expect(rt.x == s->_pad + s->_panel_w,
               "the reset of '%s' stops %d px short of the page edge",
               key->name, s->_pad + s->_panel_w - rt.x);
        ++checked;
    }

    expect(checked == total, "only %d of %d keys with a tab were measured",
           checked, total);
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.61 */

/* A font key is a button labelled with the face it uses. Clicking it opens the
   standard font dialog - recorded by the self-test instead of shown - and the
   picked face replaces the label and the staged value; a cancelled dialog leaves
   both alone. */
static void t15_61_a_font_button_opens_the_font_picker(void)
{
    const Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "layout");

    static const char* keys[] = { "font", "ui-font" };
    for (int i = 0; i < (int)countof(keys); ++i) {
        HWND btn = test_settings_control(s, keys[i]);
        expect(btn != NULL, "'%s' has no control", keys[i]);
        if (!btn) continue;

        char* staged = test_settings_stage_text(s, keys[i]);
        wchar_t label[64] = L"";
        gle_warnif(!app_GetWindowTextW(test_app(), btn, label, (int)countof(label)));
        wchar_t* want = wide_from_utf8(staged);
        expect(want != NULL && lstrcmpiW(label, want) == 0,
               "the '%s' button reads '%ls', expected the current face '%s'",
               keys[i], label, staged ? staged : "");
        free(want);

        int asked = test_dialog_font_count();

        /* Cancelled: nothing moves. */
        test_dialog_answer_font(NULL);
        app_SendMessageW(test_app(), btn, BM_CLICK, 0, 0);
        expect(test_dialog_font_count() == asked + 1,
               "clicking the '%s' button opened no font dialog", keys[i]);
        expect(test_dialog_font_owner() == s->_hwnd,
               "the '%s' font dialog has no owner window", keys[i]);
        char* opened_with = test_dialog_font_current();
        expect(staged && opened_with && strcmp(staged, opened_with) == 0,
               "the '%s' font dialog opened with '%s', the key holds '%s'",
               keys[i], opened_with, staged);
        free(opened_with);
        char* kept = test_settings_stage_text(s, keys[i]);
        expect(kept && staged && strcmp(kept, staged) == 0,
               "a cancelled font dialog staged '%s'", kept ? kept : "");
        free(kept);

        /* Picked: the stage and the label follow it. */
        test_dialog_answer_font("Georgia");
        app_SendMessageW(test_app(), btn, BM_CLICK, 0, 0);
        char* picked = test_settings_stage_text(s, keys[i]);
        expect(picked && strcmp(picked, "Georgia") == 0,
               "picking 'Georgia' with the '%s' dialog staged '%s'",
               keys[i], picked ? picked : "");
        free(picked);

        gle_warnif(!app_GetWindowTextW(test_app(), btn, label, (int)countof(label)));
        expect(lstrcmpiW(label, L"Georgia") == 0,
               "the '%s' button still reads '%ls' after the pick", keys[i], label);

        free(staged);

        /* The button paints its own face: the band colour, not the page. */
        RECT rc;
        if (app_GetWindowRect(test_app(), btn, &rc)) {
            POINT tl = { rc.left, rc.top };
            if (app_ScreenToClient(test_app(), s->_hwnd, &tl)) {
                Frame* f = test_window_capture(s->_hwnd);
                if (f) {
                    pixel_bgra face = test_frame_px(f, tl.x + 4, tl.y + (rc.bottom - rc.top) / 2);
                    expect(face != 0, "the '%s' button is outside the capture", keys[i]);
                    color_bgr want = color_bgr_of(settings_smaller(255, color_bgr_getb(cfg->bar_bg) + 40),
                                                  settings_smaller(255, color_bgr_getg(cfg->bar_bg) + 40),
                                                  settings_smaller(255, color_bgr_getr(cfg->bar_bg) + 40));
                    expect(colours_close(pixel_bgra_ascolor(face), want, 6),
                           "the '%s' button face is %d,%d,%d, expected the band colour %d,%d,%d",
                           keys[i], pixel_bgra_getr(face), pixel_bgra_getg(face), pixel_bgra_getb(face),
                           color_bgr_getr(want), color_bgr_getg(want), color_bgr_getb(want));
                    test_frame_free(f);
                }
            }
        }
    }

    expect(test_settings_pending(s) == 2, "the two font picks left %d pending changes",
           test_settings_pending(s));
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.59 */

/* The colour preview is a button: clicking it opens the standard color dialog -
   recorded by the self-test instead of shown - and the picked colour lands in the
   staged value, the edit and the swatch. */
static void t15_59_the_swatch_opens_the_color_picker(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "general");

    HWND swatch = test_settings_swatch_button(s, "display-background");
    expect(swatch != NULL, "display-background has no colour preview");
    if (!swatch) { settings_window_close(s); return; }

    LONG_PTR style = app_GetWindowLongPtrW(test_app(), swatch, GWL_STYLE);
    expect((style & BS_OWNERDRAW) == BS_OWNERDRAW, "the preview is not a button");

    RECT rc;
    int sx, sy, sw, sh;
    expect(app_GetWindowRect(test_app(), swatch, &rc), "the preview has no rectangle");
    expect(test_settings_swatch_rect(s, "display-background", &sx, &sy, &sw, &sh),
           "the preview has no row rectangle");
    POINT tl = { rc.left, rc.top };
    expect(app_ScreenToClient(test_app(), s->_hwnd, &tl), "the preview is off screen");
    expect(tl.x == sx && tl.y == sy, "the preview sits at %d,%d, its row says %d,%d",
          tl.x, tl.y, sx, sy);

    /* A cancelled picker changes nothing. */
    test_dialog_answer_color(0);
    int asked = test_dialog_color_count();
    char* before = test_settings_stage_text(s, "display-background");
    app_SendMessageW(test_app(), swatch, BM_CLICK, 0, 0);
    expect(test_dialog_color_count() == asked + 1,
           "clicking the preview opened no color dialog");
    char* after = test_settings_stage_text(s, "display-background");
    expect(before && after && strcmp(before, after) == 0,
           "a cancelled picker staged a value");
    free(before);
    free(after);

    /* A picked colour reaches the stage, the edit and the swatch. */
    test_dialog_answer_color(RGB(0x23, 0x45, 0x67));
    color_bgr current;
    expect(test_settings_swatch(s, "display-background", &current),
           "the preview has no colour to start the dialog with");
    expect(test_dialog_color_current() == RGB(color_bgr_getr(current),
                                              color_bgr_getg(current),
                                              color_bgr_getb(current)),
           "the dialog was opened with %02x%02x%02x, the preview shows %02x%02x%02x",
           GetRValue(test_dialog_color_current()), GetGValue(test_dialog_color_current()),
           GetBValue(test_dialog_color_current()),
           color_bgr_getr(current), color_bgr_getg(current), color_bgr_getb(current));
    expect(test_dialog_color_owner() == s->_hwnd,
           "the color dialog has no owner window");

    app_SendMessageW(test_app(), swatch, BM_CLICK, 0, 0);

    char* staged = test_settings_stage_text(s, "display-background");
    expect(staged != NULL && strcmp(staged, "#234567") == 0,
           "the picked colour staged as '%s'", staged ? staged : "");
    free(staged);

    HWND edit = test_settings_control(s, "display-background");
    if (edit) {
        wchar_t text[32];
        gle_warnif(!app_GetWindowTextW(test_app(), edit, text, (int)countof(text)));
        expect(lstrcmpiW(text, L"#234567") == 0, "the colour edit reads '%S'", text);
    }

    Frame* f = test_window_capture(s->_hwnd);
    if (f) {
        pixel_bgra p = test_frame_px(f, sx + sw / 2, sy + sh / 2);
        expect(p != 0, "the preview is outside the capture");
        expect(abs(pixel_bgra_getr(p) - 0x23) <= 4 &&
               abs(pixel_bgra_getg(p) - 0x45) <= 4 &&
               abs(pixel_bgra_getb(p) - 0x67) <= 4,
               "the preview paints %d,%d,%d instead of the picked colour",
               pixel_bgra_getr(p), pixel_bgra_getg(p), pixel_bgra_getb(p));
        test_frame_free(f);
    }

    expect(test_settings_pending(s) == 1, "the picked colour left %d pending changes",
           test_settings_pending(s));
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.65 */

/* A dropdown's dropped list needs a row for the selection field on top of one
    row per option; without it the list scrolls and an option is out of view. */
static void t15_65_every_dropdown_has_a_row_per_option(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    const ConfigKey* table = config_key_table();

    int checked = 0;
    for (int i = 0; i < config_key_count(); ++i) {
        const ConfigKey* key = &table[i];
        if (key->kind != CFG_ENUM) continue;

        HWND combo = test_settings_control(s, key->name);
        expect(combo != NULL, "'%s' has no dropdown", key->name);
        if (!combo) continue;

        int count = (int)app_SendMessageW(test_app(), combo, CB_GETCOUNT, 0, 0);
        int item  = (int)app_SendMessageW(test_app(), combo, CB_GETITEMHEIGHT, 0, 0);
        expect(item > 0, "the '%s' dropdown has no item height", key->name);

        RECT dropped;
        expect((int)app_SendMessageW(test_app(), combo, CB_GETDROPPEDCONTROLRECT, 0, (LPARAM)&dropped) != CB_ERR,
               "the '%s' dropdown has no dropped rectangle", key->name);

        int room = dropped.bottom - dropped.top;
        expect(room >= (count + 2) * item,
               "the '%s' dropdown drops %d px of list for %d options of %d px",
               key->name, room, count, item);
        ++checked;
    }

    expect(checked > 0, "no dropdown was measured");
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.70 */

/* Every page carries a revert and reset button per listed row; switching tabs
   shows the buttons of the keys of that page and hides those of the rest. */
static void t15_70_revert_and_reset_show_on_every_tab(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    const ConfigKey* table = config_key_table();

    for (int i = 0; i < test_settings_tab_count(s); ++i) {
        const char* tab = test_settings_tab_id(s, i);
        if (tab == NULL) continue;

        test_settings_tab(s, tab);
        int listed = 0;
        for (int k = 0; k < config_key_count(); ++k) {
            const SettingsControl* ctl = &s->_ctl[k];
            if (ctl->on_page) {
                ++listed;
                expect(control_shown(ctl->revert),
                       "the revert of '%s' is hidden on the '%s' tab", table[k].name, tab);
                expect(control_shown(ctl->reset),
                       "the reset of '%s' is hidden on the '%s' tab", table[k].name, tab);
            } else {
                expect(!control_shown(ctl->revert),
                       "the revert of '%s' stays visible although it is not on the '%s' tab",
                       table[k].name, tab);
                expect(!control_shown(ctl->reset),
                       "the reset of '%s' stays visible although it is not on the '%s' tab",
                       table[k].name, tab);
            }
        }
        expect(listed > 0, "the '%s' tab lists no keys", tab);
    }

    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.71 */

/* A chip is as wide as the text it carries: retyping a trigger with the same
   number of triggers but different names resizes the chips and the control
   beside them. */
static void t15_71_chips_resize_with_the_trigger_text(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "bindings");

    HWND edit = test_settings_control(s, "bind-zoom-cycle");
    expect(edit != NULL, "bind-zoom-cycle has no edit");
    if (!edit) { settings_window_close(s); return; }

    gle_warnif(!app_SetWindowTextW(test_app(), edit, L"q, w"));
    expect(test_settings_chip_count(s, "bind-zoom-cycle") == 2,
           "two triggers produced %d chips", test_settings_chip_count(s, "bind-zoom-cycle"));

    int before[2] = { 0, 0 };
    for (int i = 0; i < 2; ++i) {
        HWND chip = test_settings_chip(s, "bind-zoom-cycle", i);
        expect(chip != NULL, "there is no chip %d", i);
        if (!chip) { settings_window_close(s); return; }
        RECT rc;
        expect(app_GetWindowRect(test_app(), chip, &rc), "chip %d has no rectangle", i);
        before[i] = rc.right - rc.left;
    }

    gle_warnif(!app_SetWindowTextW(test_app(), edit, L"ctrl+shift+z, alt+w"));
    expect(test_settings_chip_count(s, "bind-zoom-cycle") == 2,
           "the same number of triggers produced %d chips",
           test_settings_chip_count(s, "bind-zoom-cycle"));

    for (int i = 0; i < 2; ++i) {
        HWND chip = test_settings_chip(s, "bind-zoom-cycle", i);
        RECT rc;
        expect(app_GetWindowRect(test_app(), chip, &rc), "chip %d has no rectangle", i);
        expect(rc.right - rc.left > before[i],
               "chip %d stayed %d px wide after its trigger was renamed",
               i, before[i]);
    }

    HWND last = test_settings_chip(s, "bind-zoom-cycle", 1);
    RECT rc;
    expect(app_GetWindowRect(test_app(), last, &rc), "the last chip has no rectangle");
    POINT tr = { rc.right, rc.top };
    expect(app_ScreenToClient(test_app(), s->_hwnd, &tr), "the last chip is off screen");
    UINT dpi = app_GetDpiForWindow(test_app(), s->_hwnd);
    int band = 2 * dpi_scale(SET_ICON_W, dpi) + dpi_scale(8, dpi);
    expect(tr.x == s->_pad + s->_panel_w - band,
          "the last chip stops %d px short of the glyph band",
          s->_pad + s->_panel_w - band - tr.x);

    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.72 */

/* Undoing a bad colour by typing back the value that is already staged clears
   the complaint: the upper-case spelling and the exact staged text alike. */
static void t15_72_typing_back_the_staged_value_clears_the_warning(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "colors");

    HWND edit = test_settings_control(s, "text-selection-color");
    expect(edit != NULL, "text-selection-color has no edit");
    if (!edit) { settings_window_close(s); return; }

    HWND dialog = s->_panel;
    int id = SET_ID_CONTROL + (int)(config_find_key("text-selection-color") -
                                    config_key_table());

    const char* spellings[2] = { "#AABBCC", "#aabbcc" };
    for (int i = 0; i < 2; ++i) {
        wchar_t wide[16];
        MultiByteToWideChar(CP_UTF8, 0, spellings[i], -1, wide, (int)countof(wide));

        gle_warnif(!app_SetWindowTextW(test_app(), edit, wide));
        app_SendMessageW(test_app(), dialog, WM_COMMAND, MAKELONG(id, EN_CHANGE), (LPARAM)edit);
        expect(test_settings_warning_count(s) == 0,
               "'%s' produced %d warnings", spellings[i], test_settings_warning_count(s));

        gle_warnif(!app_SetWindowTextW(test_app(), edit, L"#AABBC"));
        app_SendMessageW(test_app(), dialog, WM_COMMAND, MAKELONG(id, EN_CHANGE), (LPARAM)edit);
        expect(test_settings_warning_count(s) == 1,
               "the truncated colour produced %d warnings, expected 1",
               test_settings_warning_count(s));

        gle_warnif(!app_SetWindowTextW(test_app(), edit, wide));
        app_SendMessageW(test_app(), dialog, WM_COMMAND, MAKELONG(id, EN_CHANGE), (LPARAM)edit);
        expect(test_settings_warning_count(s) == 0,
               "restoring '%s' left %d warning(s) behind: '%s'", spellings[i],
               test_settings_warning_count(s), test_settings_warning(s, 0));
    }

    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.74 */

/* Every int key has up-down arrows beside its edit and no other kind has them;
    the arrows are buddies of the edit and span the key's range. */
static void t15_74_int_keys_get_updown_arrows(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    const ConfigKey* table = config_key_table();
    int ints = 0;

    for (int i = 0; i < config_key_count(); ++i) {
        const ConfigKey* key = &table[i];
        if (!key->tab) continue;

        test_settings_tab(s, key->tab);
        HWND spin = test_settings_spin(s, key->name);

        if (key->kind != CFG_INT) {
            expect(spin == NULL, "'%s' is not an int key but has up-down arrows", key->name);
            continue;
        }

        ++ints;
        expect(spin != NULL, "'%s' has no up-down control", key->name);
        if (!spin) continue;

        expect(lstrcmpiW(class_of(spin), L"msctls_updown32") == 0,
               "the '%s' spinner is a %ls, expected an up-down control", key->name, class_of(spin));
        expect(control_shown(spin), "the arrows of '%s' are hidden on the '%s' tab",
               key->name, key->tab);
        expect((LONG_PTR)app_SendMessageW(test_app(), spin, UDM_GETBUDDY, 0, 0) ==
               (LONG_PTR)test_settings_control(s, key->name),
               "the arrows of '%s' are not buddies of its edit");

        int lo = 0, hi = 0;
        app_SendMessageW(test_app(), spin, UDM_GETRANGE32, (WPARAM)&lo, (LPARAM)&hi);
        if (key->has_range) {
            expect(lo == (int)key->min && hi == (int)key->max,
                   "the arrows of '%s' span [%d, %d] instead of [%g, %g]",
                   key->name, lo, hi, key->min, key->max);
        }
    }

    expect(ints > 0, "no int key was checked");
    settings_window_close(s);
}

/* Press one of the arrows of an up-down control: the top half of its window is
    the up button, the bottom half the down one. */
static void click_spin_arrow(HWND spin, bool up)
{
    RECT rc;
    if (!app_GetWindowRect(test_app(), spin, &rc)) return;
    int x = (rc.right - rc.left) / 2;
    int y = up ? 2 : (rc.bottom - rc.top) - 2;

    app_SendMessageW(test_app(), spin, WM_LBUTTONDOWN, 0, MAKELONG(x, y));
    app_SendMessageW(test_app(), spin, WM_LBUTTONUP,   0, MAKELONG(x, y));
}

/* -------------------------------------------------------------- T15.75 */

/* The arrows start at the staged value; clicking one steps it, writes it into
    the edit and stages it; past the upper limit the position stays put. */
static void t15_75_the_arrows_step_the_value(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "layout");

    const char* key = "bar-pad";
    const ConfigKey* found = config_find_key(key);
    HWND edit = test_settings_control(s, key);
    HWND spin = test_settings_spin(s, key);
    expect(edit && spin, "%s has no edit or no arrows", key);
    if (!edit || !spin) { settings_window_close(s); return; }

    char want[16];
    int pos = (int)app_SendMessageW(test_app(), spin, UDM_GETPOS32, 0, 0);
    sprintf(want, "%d", pos);
    char* shown = control_text(edit);
    expect(strcmp(shown, want) == 0, "the '%s' edit reads '%s' while the arrows are at %d",
           key, shown, pos);
    free(shown);

    click_spin_arrow(spin, true);

    int up = (int)app_SendMessageW(test_app(), spin, UDM_GETPOS32, 0, 0);
    expect(up == pos + 1, "the up arrow moved %d to %d", pos, up);

    sprintf(want, "%d", up);
    shown = control_text(edit);
    expect(strcmp(shown, want) == 0, "the edit reads '%s' although the arrows are at %d",
           shown, up);
    free(shown);

    char* staged = test_settings_stage_text(s, key);
    expect(staged && strcmp(staged, want) == 0, "the up arrow staged '%s'", staged ? staged : "");
    free(staged);
    expect(test_settings_pending(s) > 0, "the arrow left nothing pending");

    click_spin_arrow(spin, false);
    int back = (int)app_SendMessageW(test_app(), spin, UDM_GETPOS32, 0, 0);
    expect(back == pos, "the down arrow moved %d to %d", up, back);

    /* At the upper limit the position does not wrap. */
    app_SendMessageW(test_app(), spin, UDM_SETPOS32, 0, (LPARAM)(int)found->max);
    click_spin_arrow(spin, true);
    int top = (int)app_SendMessageW(test_app(), spin, UDM_GETPOS32, 0, 0);
    expect(top == (int)found->max, "past the limit the arrows went to %d", top);

    settings_window_close(s);
}

const Test phase15_input_tests[] = {
    UNIT_TEST("T15.19", "every key gets the widget its kind calls for",              t15_19_each_kind_uses_its_widget),
    UNIT_TEST("T15.20", "clicking a checkbox stages its new value",                  t15_20_clicking_a_checkbox_stages_its_value),
    UNIT_TEST("T15.21", "a checkbox keeps showing the staged value",                 t15_21_checkbox_shows_the_staged_value),
    UNIT_TEST("T15.22", "a dropdown offers every enum value and stages one",         t15_22_selecting_in_a_dropdown_stages_the_value),
    UNIT_TEST("T15.23", "number edits stage typed digits and clamp out of range",    t15_23_number_edits_stage_digits_and_clamp),
    UNIT_TEST("T15.24", "float edits stage decimal values and reject garbage",       t15_24_float_edits_stage_decimal_values),
    UNIT_TEST("T15.25", "colour edits stage the hex value and paint the swatch",     t15_25_colour_edits_drive_the_swatch),
    UNIT_TEST("T15.69", "a colour change repaints its preview straight away",        t15_69_the_preview_repaints_on_a_change),
    UNIT_TEST("T15.73", "the view-order filter is a tall wrapping field",            t15_73_the_view_order_filter_is_a_tall_field),
    UNIT_TEST("T15.27", "binding chips follow the triggers and can be removed",      t15_27_binding_chips_follow_the_triggers),
    UNIT_TEST("T15.28", "revert and reset restore the opened value and the default", t15_28_revert_and_reset_buttons),
    UNIT_TEST("T15.29", "Apply/Save/Cancel are enabled only with pending changes",   t15_29_footer_buttons_track_the_pending_count),
    UNIT_TEST("T15.30", "the filter box appears only on All settings",               t15_30_the_filter_box_only_shows_on_all_settings),
    UNIT_TEST("T15.35", "a checkbox is the system auto-checkbox",                    t15_35_checkbox_is_the_system_control),
    UNIT_TEST("T15.36", "a dropdown shows every option and picking one stages it",   t15_36_a_dropdown_shows_and_picks_its_options),
    UNIT_TEST("T15.38", "controls keep the dialog's fonts after Apply",              t15_38_controls_keep_their_font_after_apply),
    UNIT_TEST("T15.41", "a checkbox shows its state without a click",                t15_41_checkbox_state_shows_without_a_click),
    UNIT_TEST("T15.68", "controls carry the dialog's fonts from creation",           t15_68_controls_have_their_font_from_the_start),
    UNIT_TEST("T15.46", "revert and reset glyphs show whether they can be used",     t15_46_revert_and_reset_show_their_state),
    UNIT_TEST("T15.47", "a fixed value clears the warning it produced",              t15_47_a_fixed_value_clears_its_warning),
    UNIT_TEST("T15.72", "typing back the staged value clears its warning",           t15_72_typing_back_the_staged_value_clears_the_warning),
    UNIT_TEST("T15.59", "a colour preview opens the system color picker",            t15_59_the_swatch_opens_the_color_picker),
    UNIT_TEST("T15.61", "a font button opens the system font picker",                t15_61_a_font_button_opens_the_font_picker),
    UNIT_TEST("T15.62", "every control fills its row to the page edge",              t15_62_every_control_fills_its_row),
    UNIT_TEST("T15.63", "a reset button is enabled only for its own key",            t15_63_reset_state_is_per_key),
    UNIT_TEST("T15.64", "every edit scrolls instead of dropping characters",         t15_64_every_edit_scrolls),
    UNIT_TEST("T15.65", "every dropdown has a list row per option",                  t15_65_every_dropdown_has_a_row_per_option),
    UNIT_TEST("T15.70", "revert and reset appear on every tab",                      t15_70_revert_and_reset_show_on_every_tab),
    UNIT_TEST("T15.71", "chips resize when a trigger is renamed",                    t15_71_chips_resize_with_the_trigger_text),
    UNIT_TEST("T15.74", "int keys get up-down arrows beside their edit",             t15_74_int_keys_get_updown_arrows),
    UNIT_TEST("T15.75", "the arrows step the value into the edit and the stage",     t15_75_the_arrows_step_the_value),
    TEST_TABLE_END
};
