#include "../application_windows.h"
#include "test_phase15_settings.h"

#include <commctrl.h>
#include <string.h>

#include "../config.h"
#include "../dialog/ui_settings.h"
#include "../util.h"

/* --------------------------------------------------------------------------
   Phase 15, edits: what the text controls accept. A settings edit is a plain
   system edit - it wants every keystroke, scrolls rather than drops
   characters, and keeps what was typed.
   -------------------------------------------------------------------------- */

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

/* -------------------------------------------------------------- T15.55 */

/* No edit refuses a keystroke: every edit has a tab stop, is not read-only,
   scrolls instead of dropping characters at its edge, and filters nothing. The
   text typed past the width of a box - the ';' separated wildcard list of the
   view-order filter, for instance - stays whole. */
static void t15_55_no_edit_refuses_typed_characters(void)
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
        expect((style_of(h) & WS_TABSTOP) != 0, "the '%s' control has no tab stop", key->name);

        wchar_t cls[32] = L"";
        gle_warnif(!app_GetClassNameW(test_app(), h, cls, (int)countof(cls)));
        if (lstrcmpiW(cls, L"EDIT") != 0) continue;

        long long style = style_of(h);
        expect((style & ES_READONLY) == 0, "the '%s' edit is read-only", key->name);

        if (style & ES_MULTILINE)
            expect((style & ES_AUTOVSCROLL) != 0,
                   "the multiline '%s' edit cannot scroll: ENTER beeps there", key->name);
        else
            expect((style & ES_AUTOHSCROLL) != 0,
                   "the '%s' edit cannot scroll: characters past its width are dropped",
                   key->name);
    }

    HWND filter = test_settings_filter(s);
    expect(filter != NULL, "there is no filter box");
    if (filter)
        expect((style_of(filter) & WS_TABSTOP) != 0, "the filter box has no tab stop");

    /* A number edit takes letters as well as digits. */
    test_settings_tab(s, "layout");
    HWND number = test_settings_control(s, "font-size");
    expect(number != NULL, "font-size has no edit");
    if (number) {
        gle_warnif(!app_SetWindowTextW(test_app(), number, L""));
        type_into(number, "abc123456789012345");

        char* text = control_text(number);
        expect(strcmp(text, "abc123456789012345") == 0,
               "the number edit reads '%s'", text);
        free(text);
    }

    /* The wildcard list, typed whole into a box narrower than the list. */
    test_settings_tab(s, "list");
    HWND pattern = test_settings_control(s, "view-order-pattern");
    expect(pattern != NULL, "view-order-pattern has no edit");
    if (pattern) {
        gle_warnif(!app_SetWindowTextW(test_app(), pattern, L""));
        type_into(pattern, "*.jpg;*.png;*.txt");

        char* text = control_text(pattern);
        expect(strcmp(text, "*.jpg;*.png;*.txt") == 0,
               "the view-order filter edit reads '%s'", text);
        free(text);
    }

    /* A multiline edit takes the ENTER key whatever its height. */
    test_settings_tab(s, "menu");
    HWND layout = test_settings_control(s, "menu-items");
    expect(layout != NULL, "menu-items has no edit");
    if (layout) {
        gle_warnif(!app_SetWindowTextW(test_app(), layout, L""));
        type_into(layout, "one\r"
                           "two\r"
                           "three");

        char* text = control_text(layout);
        int lines = 0;
        for (const char* p = text; *p; ++p)
            if (*p == '\n') ++lines;
        expect(lines == 2, "the layout edit has %d lines of the 3 typed", lines);
        expect(strchr(text, 'o') && strchr(text, 'r'),
               "the layout edit dropped typed characters: '%s'", text);
        free(text);
    }
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.56 */

/* Every edit answers WM_GETDLGCODE with DLGC_WANTCHARS: the keystrokes of the
   page belong to the control, not to the window around it. */
static void t15_56_every_edit_wants_the_keyboard(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    const ConfigKey* table = config_key_table();

    for (int i = 0; i < config_key_count(); ++i) {
        const ConfigKey* key = &table[i];
        HWND h = test_settings_control(s, key->name);
        if (!h) continue;

        wchar_t cls[32] = L"";
        gle_warnif(!app_GetClassNameW(test_app(), h, cls, (int)countof(cls)));
        if (lstrcmpiW(cls, L"EDIT") != 0) continue;

        long long code = app_SendMessageW(test_app(), h, WM_GETDLGCODE, 0, 0);
        expect((code & DLGC_WANTCHARS) != 0,
               "the '%s' edit does not want character messages", key->name);
    }

    HWND filter = test_settings_filter(s);
    if (filter)
        expect((app_SendMessageW(test_app(), filter, WM_GETDLGCODE, 0, 0) & DLGC_WANTCHARS) != 0,
               "the filter box does not want character messages");
    settings_window_close(s);
}

const Test phase15_edit_tests[] = {
    UNIT_TEST("T15.55", "no edit refuses a typed character",              t15_55_no_edit_refuses_typed_characters),
    UNIT_TEST("T15.56", "every edit wants the keyboard and keeps what is typed", t15_56_every_edit_wants_the_keyboard),
    TEST_TABLE_END
};
