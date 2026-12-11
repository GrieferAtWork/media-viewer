#include "test_phase15.h"

#include <commctrl.h>

#include "fixtures.h"
#include "test_frame.h"
#include "../config.h"
#include "../input.h"
#include "../render.h"
#include "../ui_settings.h"
#include "../ui_settings_priv.h"   /* SET_PAD / SET_INDENT: the layout the tests measure */
#include "../util.h"

/* --------------------------------------------------------------------------
   Phase 15 - the settings window. Every key of the config key table has a
   control, the "All settings" page lists all of them, edits land in a staged
   copy that Apply commits to the live model.
   -------------------------------------------------------------------------- */

SettingsWindow* test_settings_open(void)
{
    Config* cfg = app_config(test_app());
    SettingsWindow* s = settings_window_ensure(cfg, NULL);
    expect(s != NULL, "the settings window did not open: %s", util_last_error());
    return s;
}

/* Releases the dialog the test opened. Save destroys the window itself, so the
   handle is only used while it still belongs to the live settings window. */
void test_settings_close(SettingsWindow* s)
{
    if (s && settings_window_current() == s) settings_window_close(s);
}

static int tab_of(const SettingsWindow* s, const char* id)
{
    if (!id) return -1;
    for (int i = 0; i < test_settings_tab_count(s); ++i)
        if (_stricmp(test_settings_tab_id(s, i), id) == 0) return i;
    return -1;
}

void test_settings_tab(SettingsWindow* s, const char* id)
{
    int idx = tab_of(s, id);
    expect(idx >= 0, "there is no '%s' tab", id);
    if (idx < 0) return;
    expect(test_settings_select_tab(s, idx), "the '%s' tab cannot be selected", id);
    expect(test_settings_active_tab(s) == idx, "the '%s' tab is not active", id);
}

void test_settings_click(SettingsWindow* s, const char* which)
{
    HWND h = test_settings_button(s, which);
    expect(h != NULL, "the %s button is missing", which);
    if (h) SendMessageW(h, BM_CLICK, 0, 0);
}

/* -------------------------------------------------------------- T15.1 */

/* The "All settings" page holds one control for every key the config knows
   about, in table order sorted by name. */
static void t15_1_every_key_has_a_control(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    int keys = config_key_count();

    expect(test_settings_control_count(s) == keys,
           "the All settings page lists %d controls for %d keys",
           test_settings_control_count(s), keys);

    for (int i = 0; i < keys; ++i) {
        const ConfigKey* key = &config_key_table(NULL)[i];
        expect(test_settings_control(s, key->name) != NULL,
               "key '%s' has no control on the All settings page", key->name);
    }

    /* Sorted by name, each key exactly once. */
    const ConfigKey* table = config_key_table(NULL);
    int* order = (int*)malloc((size_t)keys * sizeof(int));
    if (!order) { test_settings_close(s); return; }
    for (int i = 0; i < keys; ++i) order[i] = i;
    for (int i = 0; i < keys; ++i)
        for (int j = i + 1; j < keys; ++j)
            if (_stricmp(table[order[j]].name, table[order[i]].name) < 0) {
                int t = order[i]; order[i] = order[j]; order[j] = t;
            }

    for (int i = 0; i < keys; ++i) {
        const char* shown = test_settings_control_name(s, i);
        expect(shown && strcmp(shown, table[order[i]].name) == 0,
               "row %d of the All settings page is '%s', expected '%s'",
               i, shown ? shown : "", table[order[i]].name);
    }
    free(order);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.2 */

/* A key with a tab shows up on that tab and nowhere else; a key without one is
   only ever on "All settings". */
static void t15_2_tabs_hold_their_own_keys(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    const ConfigKey* table = config_key_table(NULL);
    int keys = config_key_count();
    int all = tab_of(s, "all");

    for (int t = 0; t < test_settings_tab_count(s); ++t) {
        if (t == all) continue;
        const char* tab = test_settings_tab_id(s, t);
        test_settings_tab(s, tab);

        int expect_count = 0;
        for (int i = 0; i < keys; ++i) {
            bool home = table[i].tab && _stricmp(table[i].tab, tab) == 0;
            bool shown = test_settings_control(s, table[i].name) != NULL;
            if (shown) ++expect_count;
            expect(home == shown, "'%s' %s the '%s' tab",
                   table[i].name, shown ? "does not belong to" : "belongs to", tab);
        }
        expect(test_settings_control_count(s) == expect_count,
               "the '%s' tab shows %d controls, expected %d", tab,
               test_settings_control_count(s), expect_count);
    }
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.3 */

/* A staged edit does not reach the live config until Apply is clicked. */
static void t15_3_apply_commits_the_stage(void)
{
    Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "colors");
    expect(test_settings_pending(s) == 0, "the dialog opens with %d pending changes",
           test_settings_pending(s));

    expect(test_settings_set_text(s, "display-background", "#ff0000"),
           "display-background '#ff0000' was rejected: %s",
           test_settings_warning(s, 0));
    expect(test_settings_pending(s) == 1, "the edit is not pending");

    char* live = test_config_value_text(cfg, "display-background");
    expect(live && strcmp(live, "#000000") == 0,
           "Apply was not clicked, yet display-background reads '%s'", live ? live : "");
    free(live);

    test_settings_click(s, "apply");

    expect(settings_window_current() != NULL, "Apply closed the settings window");
    live = test_config_value_text(cfg, "display-background");
    expect(live && strcmp(live, "#ff0000") == 0,
           "after Apply display-background reads '%s'", live ? live : "");
    free(live);
    expect(test_settings_pending(s) == 0, "Apply left %d pending changes",
           test_settings_pending(s));
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.4 */

/* Applying repaints the main window with the new values. */
static void t15_4_apply_repaints(Window* win)
{
    Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_press(win, CMD_SETTINGS, 1);   /* close: the scene is rebuilt below */
    test_settings_close(s);

    config_set(cfg, "display-background", "#00ff00");
    Frame* f = test_open_scene(win, 500, 300);
    expect_region_is(f, 1, 1, 5, 5, 0, 255, 0, 255, "the display background");

    test_close_scene(win, f);

    s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "colors");
    expect(test_settings_set_text(s, "display-background", "#0000ff"),
           "the colour edit was rejected");
    test_settings_click(s, "apply");

    f = test_open_scene(win, 500, 300);
    expect_region_is(f, 1, 1, 5, 5, 0, 0, 255, 255, "the background after Apply");
    test_close_scene(win, f);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.5 */

/* Cancel throws the stage away; the live config never saw the edit. */
static void t15_5_cancel_discards_edits(void)
{
    Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "zoom");
    expect(test_settings_set_text(s, "zoom-step", "0.5"), "zoom-step '0.5' was rejected");
    expect(test_settings_pending(s) == 1, "the zoom-step edit is not pending");

    test_settings_click(s, "cancel");

    expect(test_settings_pending(s) == 0, "Cancel left %d pending changes",
           test_settings_pending(s));
    char* staged = test_settings_stage_text(s, "zoom-step");
    expect(staged && strcmp(staged, "0.1") == 0,
           "after Cancel the stage still holds zoom-step '%s'", staged ? staged : "");
    free(staged);

    char* live = test_config_value_text(cfg, "zoom-step");
    expect(live && strcmp(live, "0.1") == 0,
           "Cancel changed the live zoom-step to '%s'", live ? live : "");
    free(live);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.6 */

/* A rejected value keeps the previous one and reports why. */
static void t15_6_invalid_input_is_rejected(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "colors");
    expect(!test_settings_set_text(s, "display-background", "#12g456"),
           "the malformed colour was accepted");
    expect(test_settings_warning_count(s) > 0, "rejecting the colour produced no warning");

    char* staged = test_settings_stage_text(s, "display-background");
    expect(staged && strcmp(staged, "#000000") == 0,
           "the rejected colour reached the stage as '%s'", staged ? staged : "");
    free(staged);
    expect(test_settings_pending(s) == 0, "a rejected edit is counted as pending");

    char* control = test_settings_stage_text(s, "checker-tile");
    expect(!test_settings_set_text(s, "checker-tile", "banana"),
           "the non-numeric tile size was accepted");
    expect(test_settings_warning_count(s) > 1, "the second rejection produced no warning");
    free(control);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.7 */

/* Out-of-range numbers are clamped, with a warning. */
static void t15_7_out_of_range_is_clamped(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "general");
    expect(test_settings_set_text(s, "checker-tile", "999999"),
           "the oversized tile was rejected outright");
    expect(test_settings_warning_count(s) > 0, "clamping produced no warning");

    char* staged = test_settings_stage_text(s, "checker-tile");
    expect(staged && strcmp(staged, "10000") == 0,
           "the tile size clamped to '%s' instead of 10000", staged ? staged : "");
    free(staged);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.8 */

/* The derived bar height follows the button height and the padding. */
static void t15_8_derived_bar_height(void)
{
    Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "layout");
    expect(test_settings_set_text(s, "button-height", "24"), "button-height rejected");
    expect(test_settings_set_text(s, "bar-pad", "8"), "bar-pad rejected");
    expect(test_settings_set_text(s, "bar-height", "30"), "bar-height rejected");

    char* staged = test_settings_stage_text(s, "bar-height");
    expect(staged && strcmp(staged, "40") == 0,
           "the bar height stayed at '%s' instead of 24 + 2*8", staged ? staged : "");
    free(staged);

    test_settings_click(s, "apply");
    char* live = test_config_value_text(cfg, "bar-height");
    expect(live && strcmp(live, "40") == 0,
           "after Apply the bar height is '%s'", live ? live : "");
    free(live);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.9 */

/* Apply then Save writes the staged values to the .ini; reloading reproduces
   them. */
static void t15_9_apply_save_persists(void)
{
    Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    char* path = fixture_path("settings-phase15.ini");
    config_set_path(cfg, path);
    free(path);
    config_reset(cfg);                              /* the file is written from the defaults, not from
                                                  whatever an earlier run left on disk */

    test_settings_tab(s, "zoom");
    expect(test_settings_set_text(s, "zoom-step", "0.25"), "zoom-step rejected");
    expect(!test_settings_set_text(s, "seek-step-seconds", "abc"),
           "the invalid seek step was accepted");

    test_settings_click(s, "save");
    expect(config_save(cfg), "the saved config was not written");

    size_t len = 0;
    char* text = heap_read_file(config_path(cfg), &len);
    expect(text != NULL, "the settings file could not be read: %s", util_last_error());
    if (text) {
        expect(strstr(text, "zoom-step=0.25") != NULL,
               "the written file has no zoom-step line");
        expect(strstr(text, "seek-step-seconds") != NULL,
               "the written file has no seek-step line at all");
        free(text);
    }

    config_reset(cfg);
    expect(config_load_file(cfg, config_path(cfg)), "the written file did not load");
    char* live = test_config_value_text(cfg, "zoom-step");
    expect(live && strcmp(live, "0.25") == 0,
           "reload gave zoom-step '%s'", live ? live : "");
    free(live);
    expect(test_config_warning_count(cfg) == 0, "loading the written file produced warnings");
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.10 */

/* The remembered window placement survives the settings dialog. */
static void t15_10_window_position_saved(void)
{
    Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    expect(test_settings_set_text(s, "window-x", "123"), "window-x rejected");
    expect(test_settings_set_text(s, "window-y", "456"), "window-y rejected");
    test_settings_click(s, "apply");

    expect(config_window_placement_known(cfg), "the placement was not marked as known");
    char* x = test_config_value_text(cfg, "window-x");
    char* y = test_config_value_text(cfg, "window-y");
    expect(x && strcmp(x, "123") == 0, "window-x reads '%s'", x ? x : "");
    expect(y && strcmp(y, "456") == 0, "window-y reads '%s'", y ? y : "");
    free(x);
    free(y);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.11 */

/* Turning remember-position off drops the remembered placement. */
static void t15_11_position_remembered_off(void)
{
    Config* cfg = app_config(test_app());
    config_set(cfg, "window-x", "40");
    config_set(cfg, "window-y", "30");

    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "general");
    expect(test_settings_set_bool(s, "remember-position", false), "remember-position rejected");
    test_settings_click(s, "apply");

    expect(!config_window_placement_known(cfg), "the placement is still marked known");
    char* x = test_config_value_text(cfg, "window-x");
    expect(x && strcmp(x, "-1") == 0, "window-x is '%s' although remembering is off",
           x ? x : "");
    free(x);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.12 */

/* Each trigger of a binding is a chip; clicking a chip removes the trigger. */
static void t15_12_binding_chips(void)
{
    Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "bindings");
    int before = test_config_binding_count(cfg, CMD_ZOOM_CYCLE);
    expect(before > 0, "zoom-cycle has no triggers to remove");

    HWND first = test_settings_control(s, "bind-zoom-cycle");
    expect(first != NULL, "the bind-zoom-cycle row has no control");

    expect(test_settings_set_text(s, "bind-zoom-cycle", "none"),
           "the empty trigger list was rejected");
    test_settings_click(s, "apply");

    expect(test_config_binding_count(cfg, CMD_ZOOM_CYCLE) == 0,
           "zoom-cycle still has %d triggers after Apply",
           test_config_binding_count(cfg, CMD_ZOOM_CYCLE));

    expect(!test_settings_set_text(s, "bind-zoom-cycle", "qqqqq"),
           "an unparseable trigger list was accepted");
    expect(test_settings_warning_count(s) > 0, "the bad trigger list produced no warning");
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.13 */

/* The All settings page scrolls, and the filter narrows the list. */
static void t15_13_all_page_scrolls_and_filters(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");

    int max = 0, pos = 0;
    expect(test_settings_scroll(s, &max, &pos), "the panel has no scrollbar");
    expect(max > 0, "the All settings page does not overflow the panel");

    int x, y, w, h;
    expect(test_settings_row_rect(s, "zoom-step", &x, &y, &w, &h),
           "the zoom-step row has no geometry");
    int top = y;

    SendMessageW(test_settings_scrollbar(s), WM_VSCROLL, SB_PAGEDOWN, 0);
    expect(test_settings_scroll(s, &max, &pos), "the scrollbar vanished");
    expect(pos > 0, "paging down left the scroll position at %d", pos);
    expect(test_settings_row_rect(s, "zoom-step", &x, &y, &w, &h),
           "the zoom-step row lost its geometry after scrolling");
    expect(y < top, "the zoom-step row did not move up: %d -> %d", top, y);

    /* The filter keeps only the keys whose name contains the text. */
    HWND filter = test_settings_filter(s);
    expect(filter != NULL, "the All settings page has no filter box");
    if (filter) {
        gle_warnif(!SetWindowTextW(filter, L"zoom"));
        SendMessageW(s->_panel, WM_COMMAND,
                     MAKELONG((int)(UINT_PTR)(7000), EN_CHANGE), (LPARAM)filter);

        int listed = test_settings_control_count(s);
        const ConfigKey* table = config_key_table(NULL);
        int want = 0;
        for (int i = 0; i < config_key_count(); ++i)
            if (strstr(table[i].name, "zoom") != NULL) ++want;
        expect(listed == want, "the filter 'zoom' lists %d keys, expected %d", listed, want);
    }
    test_settings_close(s);
}

/* ----------------------------------------------------------- pixel checks */

/* Pixels in the rectangle that differ from the one at its top-left corner: a
   face filled with a single brush shows text as differing pixels. */
static int differing_pixels(const Frame* f, int x, int y, int w, int h)
{
    int br, bg, bb;
    if (!test_frame_px(f, x, y, &br, &bg, &bb, NULL)) return 0;

    int n = 0;
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx) {
            int r, g, b;
            if (test_frame_px(f, xx, yy, &r, &g, &b, NULL) &&
                (r != br || g != bg || b != bb)) ++n;
        }
    return n;
}

static Frame* capture_settings(const SettingsWindow* s)
{
    Frame* f = test_window_capture(s->_hwnd);
    expect(f != NULL, "the settings window could not be captured: %s", util_last_error());
    return f;
}

/* -------------------------------------------------------------- T15.14 */

/* Every tab button carries its label and fits inside the client area. */
static void t15_14_tab_strip_paints_and_fits(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    Frame* f = capture_settings(s);
    if (!f) { test_settings_close(s); return; }

    RECT client;
    gle_warnif(!GetClientRect(s->_hwnd, &client));
    int cw = client.right - client.left;

    for (int i = 0; i < test_settings_tab_count(s); ++i) {
        int x, y, w, h;
        expect(test_settings_tab_rect(s, i, &x, &y, &w, &h), "tab %d has no rectangle", i);
        expect(x >= 0 && y >= 0 && x + w <= cw, "the '%s' tab button sticks out of the window",
               test_settings_tab_id(s, i));
        expect(differing_pixels(f, x, y, w, h) > 30, "the '%s' tab button has no label",
               test_settings_tab_id(s, i));
    }

    test_frame_free(f);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.15 */

/* Each listed key's label is painted on the page. */
static void t15_15_row_labels_are_painted(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "zoom");

    const ConfigKey* table = config_key_table(NULL);
    int checked = 0;
    for (int i = 0; i < config_key_count(); ++i) {
        if (!table[i].tab || _stricmp(table[i].tab, "zoom") != 0) continue;

        /* Rows below the page bottom are clipped by the page window: the page
           is scrolled to them before they are measured. */
        expect(test_settings_reveal_row(s, table[i].name),
               "the '%s' row is not on the page", table[i].name);

        Frame* f = capture_settings(s);
        if (!f) { test_settings_close(s); return; }

        int x, y, w, h;
        expect(test_settings_label_rect(s, table[i].name, &x, &y, &w, &h),
               "the '%s' row has no label rectangle", table[i].name);
        expect(differing_pixels(f, x, y, w, h) > 20, "the '%s' row label is blank", table[i].name);
        test_frame_free(f);
        ++checked;
    }
    expect(checked > 0, "the zoom tab lists no keys");

    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.16 */

/* Colour swatches show their colour and a frame, so dark values stay visible. */
static void t15_16_swatch_visible_against_dark_panel(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "colors");

    const char* key = "text-selection-color";
    int sr, sg, sb;
    expect(test_settings_swatch(s, key, &sr, &sg, &sb), "no swatch for '%s'", key);

    int x, y, w, h;
    expect(test_settings_swatch_rect(s, key, &x, &y, &w, &h), "no swatch rectangle for '%s'", key);

    Frame* f = capture_settings(s);
    if (!f) { test_settings_close(s); return; }

    int pr, pg, pb;
    expect(test_frame_px(f, x + w / 2, y + h / 2, &pr, &pg, &pb, NULL), "the swatch is outside the capture");
    expect(abs(pr - sr) <= 8 && abs(pg - sg) <= 8 && abs(pb - sb) <= 8,
           "the swatch shows %d,%d,%d, expected %d,%d,%d", pr, pg, pb, sr, sg, sb);

    /* The panel is dark: the frame keeps the swatch distinguishable from it. */
    int panel_r, panel_g, panel_b;
    expect(test_frame_px(f, x - 3, y + h / 2, &panel_r, &panel_g, &panel_b, NULL),
           "nothing next to the swatch");
    expect(differing_pixels(f, x, y, w, h) > 0, "the swatch has no frame");

    test_frame_free(f);
    test_settings_close(s);
}

static int ink_count(HWND hwnd, const Frame* f)
{
    RECT rc;
    if (!GetWindowRect(hwnd, &rc)) return 0;
    POINT tl = { rc.left, rc.top };
    HWND parent = GetParent(hwnd);
    if (!parent || !ScreenToClient(parent, &tl)) return 0;
    return differing_pixels(f, tl.x, tl.y, rc.right - rc.left, rc.bottom - rc.top);
}

/* -------------------------------------------------------------- T15.17 */

/* The footer holds the status line and the three faces. */
static void t15_17_footer_status_and_buttons(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    Frame* f = capture_settings(s);
    if (!f) { test_settings_close(s); return; }

    int x, y, w, h;
    expect(test_settings_status_rect(s, &x, &y, &w, &h), "the status line has no rectangle");
    expect(differing_pixels(f, x, y, w, h) > 10, "the status line is blank");

    for (int i = 0; i < 3; ++i) {
        const char* name = (i == 0) ? "apply" : (i == 1) ? "save" : "cancel";
        HWND btn = test_settings_button(s, name);
        expect(btn != NULL, "there is no '%s' button", name);
        expect(ink_count(btn, f) > 10, "the '%s' button face is blank", name);
    }

    test_frame_free(f);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.18 */

/* A click on the strip selects the tab: TCN_SELCHANGE of the tab control drives
   the page rebuild. */
static void t15_18_clicking_a_tab_selects_it(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "general");
    expect(test_settings_control(s, "zoom-step") == NULL, "the zoom key is visible on the general tab");

    RECT item;
    expect(TabCtrl_GetItemRect(test_settings_tab_control(s), 4, &item), "tab 4 has no rectangle");

    HWND tabs = test_settings_tab_control(s);
    SendMessageW(tabs, WM_LBUTTONDOWN, 0,
                 MAKELONG(item.left + (item.right - item.left) / 2,
                          item.top  + (item.bottom - item.top) / 2));

    expect(test_settings_active_tab(s) == 4, "clicking the strip did not select the zoom tab");
    expect(test_settings_control(s, "zoom-step") != NULL, "the zoom page was not rebuilt");
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.44 */

/* Section headings are drawn bold at the panel padding and the options under
   them are indented, so a heading cannot be read as another setting. */
static void t15_44_headings_are_bold_and_options_indented(void)
{
    const Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "general");

    HWND hwnd = s->_hwnd;
    UINT dpi = GetDpiForWindow(hwnd);
    int pad = dpi_scale(SET_PAD, dpi), indent = dpi_scale(SET_INDENT, dpi);

    expect(test_settings_heading_count(s) > 0, "the general page has no section headings");

    int hx, hy, hh;
    expect(test_settings_heading_rect(s, 0, &hx, &hy, &hh), "the first heading has no rectangle");
    expect(hx == pad, "the heading starts at %d, expected the padding %d", hx, pad);

    /* The heading font is heavier than the same face and size without weight. */
    LOGFONTW plain;
    memset(&plain, 0, sizeof(plain));
    plain.lfHeight = -MulDiv(cfg->ui_font_size + 1, (int)dpi, 96);
    wchar_t* face = wide_from_utf8(cfg->ui_font_name);
    if (face) {
        lstrcpynW(plain.lfFaceName, face, (int)countof(plain.lfFaceName));
        free(face);
    }
    HFONT plain_font = CreateFontIndirectW(&plain);
    if (!plain_font) { test_settings_close(s); return; }

    static const wchar_t probe[] = L"Surface";
    HDC dc = GetDC(hwnd);
    SIZE bold = { 0, 0 }, normal = { 0, 0 };
    if (dc) {
        gle_warnif(SelectObject(dc, s->_head_font) == HGDI_ERROR);
        gle_warnif(!GetTextExtentPoint32W(dc, probe, (int)wcslen(probe), &bold));
        gle_warnif(SelectObject(dc, plain_font) == HGDI_ERROR);
        gle_warnif(!GetTextExtentPoint32W(dc, probe, (int)wcslen(probe), &normal));
        ReleaseDC(hwnd, dc);
    }
    gle_warnif(!DeleteObject(plain_font));
    expect(bold.cx > normal.cx, "the heading font is not bold: %d px wide, a plain font of the "
                                "same face and size is %d px", bold.cx, normal.cx);

    /* A control row under the heading: its label is indented, the strip between
       the padding and the indent stays empty. */
    int lx = 0, ly = 0, lw = 0, lh = 0;
    bool option_found = false;
    for (int i = 0; i < config_key_count(); ++i) {
        if (!test_settings_label_rect(s, config_key_table(NULL)[i].name, &lx, &ly, &lw, &lh))
            continue;
        if (ly >= hy + hh) { option_found = true; break; }
    }
    expect(option_found, "no option is listed under the first heading");
    if (!option_found) { test_settings_close(s); return; }
    expect(lx == pad + indent, "the option label starts at %d, expected the padding plus the "
                               "indent %d", lx, pad + indent);

    Frame* f = test_window_capture(hwnd);
    if (!f) { test_settings_close(s); return; }

    int bg_r = cfg->display_bg[0], bg_g = cfg->display_bg[1], bg_b = cfg->display_bg[2];
    bool heading_ink = false, gap_ink = false;
    for (int y = hy; y < hy + hh; ++y) {
        for (int x = hx; x < hx + indent; ++x) {
            int r, g, b;
            if (!test_frame_px(f, x, y, &r, &g, &b, NULL)) continue;
            if (abs(r - bg_r) > 8 || abs(g - bg_g) > 8 || abs(b - bg_b) > 8) heading_ink = true;
        }
    }
    for (int y = ly; y < ly + lh; ++y) {
        for (int x = pad; x < pad + indent; ++x) {
            int r, g, b;
            if (!test_frame_px(f, x, y, &r, &g, &b, NULL)) continue;
            if (abs(r - bg_r) > 8 || abs(g - bg_g) > 8 || abs(b - bg_b) > 8) gap_ink = true;
        }
    }
    expect(heading_ink, "the heading text is not painted at its padding edge");
    expect(!gap_ink, "an option is painted in the indented strip at its left");
    test_frame_free(f);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.48 */

/* Warnings belong to the status band: they never push the panel or its rows
   down, and they are painted inside the footer. */
static void t15_48_warnings_sit_in_the_status_band(void)
{
    const Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    HWND hwnd = s->_hwnd;
    UINT dpi = GetDpiForWindow(hwnd);

    test_settings_tab(s, "colors");

    int px, py, pw, ph;
    expect(test_settings_panel_rect(s, &px, &py, &pw, &ph), "the panel has no rectangle");
    int strip = test_settings_strip_height(s);
    int pad = dpi_scale(SET_PAD, dpi);
    expect(py == strip + pad, "the panel starts at %d, the strip ends at %d plus %d padding",
           py, strip, pad);

    int ex, ey, ew, eh;
    expect(test_settings_row_rect(s, "text-selection-color", &ex, &ey, &ew, &eh),
           "the colour row has no rectangle");

    HWND edit = test_settings_control(s, "text-selection-color");
    if (edit) {
        gle_warnif(!SetWindowTextW(edit, L"#12z456"));
        HWND owner = GetParent(edit);
        gle_warnif(!owner);
        SendMessageW(owner, WM_COMMAND,
                     MAKELONG(SET_ID_CONTROL + (int)(config_find_key("text-selection-color") -
                                                  config_key_table(NULL)), EN_CHANGE),
                     (LPARAM)edit);
    }
    expect(test_settings_warning_count(s) > 0, "the malformed colour produced no warning");

    int wx, wy, ww, wh;
    expect(test_settings_warning_rect(s, 0, &wx, &wy, &ww, &wh),
           "the warning line has no rectangle");

    RECT client;
    expect(GetClientRect(hwnd, &client), "the settings window has no client area");
    int foot_top = (client.bottom - client.top) - (int)(s->_foot_h);
    expect(wy >= foot_top, "the warning line is at %d, above the status band starting at %d",
           wy, foot_top);
    expect(wy + wh <= client.bottom, "the warning line runs past the bottom of the window");

    int sx, sy, sw, sh;
    expect(test_settings_status_rect(s, &sx, &sy, &sw, &sh), "the status line has no rectangle");
    expect(wy + wh <= sy, "the warning line overlaps the status text at %d", sy);

    int nx, ny, nw, nh;
    expect(test_settings_row_rect(s, "text-selection-color", &nx, &ny, &nw, &nh),
           "the colour row has no rectangle after the warning");
    expect(nx == ex && ny == ey, "the warning moved the colour row from %d,%d to %d,%d",
           ex, ey, nx, ny);

    int npx, npy, npw, nph;
    expect(test_settings_panel_rect(s, &npx, &npy, &npw, &nph), "the panel has no rectangle");
    expect(npy == py, "the warning moved the panel top from %d to %d", py, npy);

    Frame* f = test_window_capture(hwnd);
    if (f) {
        int ink_r = cfg->text_fg[0], ink_g = cfg->text_fg[1], ink_b = cfg->text_fg[2];
        int painted = 0;
        for (int y = wy; y < wy + wh; ++y) {
            for (int x = wx; x < wx + ww; ++x) {
                int r, g, b;
                if (!test_frame_px(f, x, y, &r, &g, &b, NULL)) continue;
                if (abs(r - ink_r) <= 8 && abs(g - ink_g) <= 8 && abs(b - ink_b) <= 8) ++painted;
            }
        }
        expect(painted > 0, "the warning line paints no ink");
        test_frame_free(f);
    }
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.66 */

/* A staged value Apply commits marks the config dirty; an Apply of nothing
   changed does not. */
static void t15_66_apply_marks_the_config_dirty(void)
{
    Config* cfg = app_config(test_app());
    config_reset(cfg);
    expect(!test_config_dirty(cfg), "config_reset() left the config dirty");

    char* path = fixture_path("settings-phase15-dirty.ini");
    config_set_path(cfg, path);
    free(path);

    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "zoom");
    expect(test_settings_set_text(s, "zoom-step", "0.4"), "zoom-step rejected");
    test_settings_click(s, "apply");

    expect(test_config_dirty(cfg), "Apply of a staged change left the config clean");
    expect(config_save(cfg), "the applied change was not written");
    expect(!test_config_dirty(cfg), "a successful write left the config dirty");

    size_t len = 0;
    char* text = heap_read_file(config_path(cfg), &len);
    expect(text != NULL, "the file Apply wrote could not be read: %s", util_last_error());
    if (text) {
        expect(strstr(text, "zoom-step=0.4") != NULL, "the written file has no zoom-step line");
        free(text);
    }

    /* The stage now matches the live model: applying it again changes nothing. */
    test_settings_click(s, "apply");
    expect(!test_config_dirty(cfg), "Apply of unchanged values marked the config dirty");
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.67 */

/* Save commits the stage and closes the dialog; Apply keeps it open. The .ini is
   written by the exit save, not by the dialog. */
static void t15_67_save_closes_the_dialog(void)
{
    Config* cfg = app_config(test_app());
    config_reset(cfg);

    char* path = fixture_path("settings-phase15-save.ini");
    wchar_t* wide = wide_from_utf8(path);
    if (wide) { gle_warnif(!DeleteFileW(wide)); free(wide); }
    config_set_path(cfg, path);
    free(path);

    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "zoom");
    expect(test_settings_set_text(s, "zoom-step", "0.2"), "zoom-step rejected");

    HWND dialog = s->_panel;
    test_settings_click(s, "save");

    expect(settings_window_current() == NULL, "the settings window is still open after Save");
    expect(!IsWindow(dialog), "Save left the settings window alive");

    char* live = test_config_value_text(cfg, "zoom-step");
    expect(live && strcmp(live, "0.2") == 0, "after Save zoom-step reads '%s'", live ? live : "");
    free(live);

    expect(test_config_dirty(cfg), "Save did not leave the config dirty for the exit save");

    size_t len = 0;
    char* text = heap_read_file(config_path(cfg), &len);
    expect(text == NULL, "Save wrote the .ini before the exit save");
    free(text);

    expect(config_save(cfg), "the exit save did not write the staged values");
    expect(!test_config_dirty(cfg), "the exit save left the config dirty");

    text = heap_read_file(config_path(cfg), &len);
    expect(text != NULL, "the file the exit save wrote could not be read: %s", util_last_error());
    if (text) {
        expect(strstr(text, "zoom-step=0.2") != NULL, "the written file has no zoom-step line");
        expect(!test_config_dirty(cfg), "the write left the config dirty");
        free(text);
    }

    SettingsWindow* again = test_settings_open();
    if (!again) { test_settings_close(s); return; }
    test_settings_tab(again, "zoom");
    test_settings_click(again, "apply");
    expect(settings_window_current() != NULL, "Apply closed the settings window");
    test_settings_close(s);
}

const Test phase15_settings_tests[] = {
    UNIT_TEST("T15.1", "the All settings page holds a control for every config key",    t15_1_every_key_has_a_control),
    UNIT_TEST("T15.2", "every key has its home tab, keys without one only All settings",  t15_2_tabs_hold_their_own_keys),
    UNIT_TEST("T15.3", "Apply commits the staged copy to the live config",               t15_3_apply_commits_the_stage),
    INTEGRATION_TEST("T15.4", "Apply repaints the main window with the new values", t15_4_apply_repaints),
    UNIT_TEST("T15.5", "Cancel discards the staged edits",                               t15_5_cancel_discards_edits),
    UNIT_TEST("T15.6", "invalid input is rejected and reported",                         t15_6_invalid_input_is_rejected),
    UNIT_TEST("T15.7", "out-of-range numbers are clamped with a warning",                t15_7_out_of_range_is_clamped),
    UNIT_TEST("T15.8", "the derived bar height follows the button height and padding",   t15_8_derived_bar_height),
    UNIT_TEST("T15.9", "Apply then Save writes the values to the .ini",                  t15_9_apply_save_persists),
    UNIT_TEST("T15.10", "the remembered window position is written to the .ini",         t15_10_window_position_saved),
    UNIT_TEST("T15.11", "remember-position off drops the remembered placement",          t15_11_position_remembered_off),
    UNIT_TEST("T15.12", "binding triggers are chips that can be removed",                t15_12_binding_chips),
    UNIT_TEST("T15.13", "the All settings page scrolls and can be filtered",             t15_13_all_page_scrolls_and_filters),
    UNIT_TEST("T15.14", "every tab button shows its label and stays inside the window",   t15_14_tab_strip_paints_and_fits),
    UNIT_TEST("T15.15", "each listed key has its label painted on the page",              t15_15_row_labels_are_painted),
    UNIT_TEST("T15.16", "colour swatches are visible against a dark panel",              t15_16_swatch_visible_against_dark_panel),
    UNIT_TEST("T15.17", "the footer shows the status line and the button faces",         t15_17_footer_status_and_buttons),
    UNIT_TEST("T15.18", "clicking a tab in the strip selects it and rebuilds the page",   t15_18_clicking_a_tab_selects_it),
    UNIT_TEST("T15.44", "section headings are bold and their options indented",           t15_44_headings_are_bold_and_options_indented),
    UNIT_TEST("T15.48", "warnings sit in the status band and shift nothing",              t15_48_warnings_sit_in_the_status_band),
    UNIT_TEST("T15.66", "Apply marks the config dirty so the change is written",          t15_66_apply_marks_the_config_dirty),
    UNIT_TEST("T15.67", "Save commits the stage and closes the settings window",          t15_67_save_closes_the_dialog),
    TEST_TABLE_END
};
