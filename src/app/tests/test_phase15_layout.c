#include "test_phase15.h"

#include <commctrl.h>
#include <string.h>

#include "../config.h"
#include "../render.h"
#include "../dialog/ui_settings.h"
#include "../dialog/ui_settings_priv.h"
#include "../util.h"
#include "test_frame.h"

/* --------------------------------------------------------------------------
   Phase 15, layout of the settings page: the tab band, the placement of the
   controls, and what a resize or a tab change does to it.
   -------------------------------------------------------------------------- */

static void resize_settings(const SettingsWindow* s, int logical_w, int logical_h)
{
    HWND h = s->_hwnd;
    UINT dpi = GetDpiForWindow(h);
    gle_warnif(!MoveWindow(h, 20, 20, MulDiv(logical_w, (int)dpi, 96), MulDiv(logical_h, (int)dpi, 96), TRUE));
}

static int client_width(HWND h)
{
    RECT rc;
    gle_warnif(!GetClientRect(h, &rc));
    return rc.right - rc.left;
}

static int client_height(HWND h)
{
    RECT rc;
    gle_warnif(!GetClientRect(h, &rc));
    return rc.bottom - rc.top;
}

static int scroll_max(const SettingsWindow* s)
{
    int max, pos;
    test_settings_scroll(s, &max, &pos);
    return max;
}

static void scroll_to(const SettingsWindow* s, int request, int thumb_pos)
{
    SendMessageW(test_settings_scrollbar(s), WM_VSCROLL,
                 MAKELONG(request, thumb_pos), 0);
}

/* -------------------------------------------------------------- T15.34 */

/* The tab band is exactly as tall as the rows the strip used: the system tab
   control draws its underline at the bottom of its own window, so a band taller
   than the tab rows shows up as a line floating below the tabs. */
static void t15_34_no_line_between_the_tab_strip_and_the_page(void)
{
    const Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    HWND h = s->_hwnd;

    for (int pass = 0; pass < 2; ++pass) {
        int logical_w = (pass == 0) ? 1400 : 560;
        resize_settings(s, logical_w, 620);

        int rows = test_settings_strip_rows(s);
        int band  = test_settings_strip_height(s);

        int tab_bottom = 0;
        for (int i = 0; i < test_settings_tab_count(s); ++i) {
            int x, y, w, hh;
            if (!test_settings_tab_rect(s, i, &x, &y, &w, &hh)) continue;
            if (y + hh > tab_bottom) tab_bottom = y + hh;
        }

        expect(rows == (pass == 0 ? 1 : 2),
               "a %d px wide strip uses %d rows, expected %d",
               logical_w, rows, pass == 0 ? 1 : 2);
        expect(band == tab_bottom,
               "the tab band is %d px tall while the tabs end at %d px: %d px of dead space "
               "below the tabs", band, tab_bottom, band - tab_bottom);

        Frame* f = test_window_capture(h);
        if (f) {
            int bg_r = cfg->display_bg[0], bg_g = cfg->display_bg[1], bg_b = cfg->display_bg[2];
            int cw = client_width(h);
            for (int y = tab_bottom; y < band; ++y) {
                pixel_bgra px = test_frame_px(f, cw / 2, y);
                expect(pixel_bgra_getr(px) == bg_r && pixel_bgra_getg(px) == bg_g &&
                       pixel_bgra_getb(px) == bg_b,
                       "row %d inside the tab band is %d,%d,%d instead of the panel background",
                       y, pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));
            }
            test_frame_free(f);
        }
    }
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.37 */

/* A change of height alone keeps the strip band tight around the tabs: the
    strip is only measured when its width changes, so a vertical resize must
    not leave a band below the tab rows. */
static void t15_37_a_vertical_resize_keeps_the_strip_tight(void)
{
    const Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    HWND h = s->_hwnd;
    resize_settings(s, 780, 620);

    for (int pass = 0; pass < 3; ++pass) {
        int logical_h = (pass == 0) ? 620 : (pass == 1) ? 460 : 700;
        resize_settings(s, 780, logical_h);

        int band  = test_settings_strip_height(s);
        int tabs  = 0;
        for (int i = 0; i < test_settings_tab_count(s); ++i) {
            int x, y, w, hh;
            if (!test_settings_tab_rect(s, i, &x, &y, &w, &hh)) continue;
            if (y + hh > tabs) tabs = y + hh;
        }

        RECT tc;
        gle_warnif(!GetWindowRect(test_settings_tab_control(s), &tc));
        int strip_h = tc.bottom - tc.top;

        expect(band == tabs, "after a height change to %d the band is %d px while the tabs end at %d px",
               logical_h, band, tabs);
        expect(strip_h == band, "the tab control is %d px tall, the band %d px", strip_h, band);

        Frame* f = test_window_capture(h);
        if (f) {
            int cw = client_width(h);
            int bg_r = cfg->display_bg[0], bg_g = cfg->display_bg[1], bg_b = cfg->display_bg[2];
            for (int y = tabs; y < band; ++y) {
                pixel_bgra px = test_frame_px(f, cw / 2, y);
                expect(pixel_bgra_getr(px) == bg_r && pixel_bgra_getg(px) == bg_g &&
                       pixel_bgra_getb(px) == bg_b,
                       "row %d of the strip band is %d,%d,%d instead of the panel background",
                       y, pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));
            }
            test_frame_free(f);
        }
    }
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.39 */
/* -------------------------------------------------------------- T15.50 */

/* A layout that has nothing to change leaves every control exactly where it is. */
static void t15_50_a_layout_with_nothing_changed_moves_nothing(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    resize_settings(s, 780, 620);
    scroll_to(s, SB_PAGEDOWN, 0);

    static const char* keys[] = { "zoom-step", "autoplay", "display-background", "pan-invert" };
    RECT before[countof(keys)];
    for (int i = 0; i < (int)countof(keys); ++i) {
        HWND h = test_settings_control(s, keys[i]);
        expect(h != NULL, "'%s' has no control", keys[i]);
        if (!h) { settings_window_close(s); return; }
        expect(GetWindowRect(h, &before[i]), "the '%s' control has no rectangle", keys[i]);
    }

    /* The same text, the same scroll position, the same window size. */
    HWND filter = test_settings_filter(s);
    if (filter)
        SendMessageW(s->_panel, WM_COMMAND,
                     MAKELONG(SET_ID_FILTER, EN_CHANGE), (LPARAM)filter);
    scroll_to(s, SB_THUMBPOSITION, s->_scroll_pos);
    settings_layout(s);

    for (int i = 0; i < (int)countof(keys); ++i) {
        RECT now;
        HWND h = test_settings_control(s, keys[i]);
        if (!h || !GetWindowRect(h, &now)) continue;
        expect(now.left == before[i].left && now.top == before[i].top &&
               now.right == before[i].right && now.bottom == before[i].bottom,
               "the '%s' control moved although nothing changed", keys[i]);
    }

    expect(s->_dirty == false, "a layout with no changes left the page marked dirty");
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.51 */

/* Dragging the window's size on the busiest page re-lays out quickly: every
   resize of the All settings page finishes well inside the test budget. */
static void t15_51_resizing_the_all_page_is_fast(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    resize_settings(s, 780, 620);

    unsigned long long total = 0;
    for (int step = 0; step < 8; ++step) {
        int logical = 420 + step * 60;
        unsigned long long start = GetTickCount64();
        resize_settings(s, 780, logical);
        total += GetTickCount64() - start;
    }

    expect(total < 400, "eight resizes of the All settings page took %llu ms", total);
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.52 */

/* Changing only the height changes the bands, not the page: every control keeps
   the rectangle it had, and a control keeps its own height instead of being
   clamped to the bottom of the page. */
static void t15_52_a_height_change_leaves_the_page_alone(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    resize_settings(s, 780, 620);

    static const char* keys[] = { "autoplay", "zoom-step", "upscale-image", "bind-zoom-cycle" };
    RECT before[countof(keys)];
    for (int i = 0; i < (int)countof(keys); ++i) {
        HWND h = test_settings_control(s, keys[i]);
        expect(h != NULL, "'%s' has no control", keys[i]);
        if (!h) { settings_window_close(s); return; }
        expect(GetWindowRect(h, &before[i]), "the '%s' control has no rectangle", keys[i]);
    }

    UINT dpi = GetDpiForWindow(s->_hwnd);
    int box_h = dpi_scale(SET_EDIT_H, dpi);

    for (int step = 0; step < 4; ++step) {
        resize_settings(s, 780, 460 + step * 80);

        for (int i = 0; i < (int)countof(keys); ++i) {
            HWND h = test_settings_control(s, keys[i]);
            RECT now;
            if (!h || !GetWindowRect(h, &now)) continue;
            expect(now.left == before[i].left && now.right == before[i].right &&
                   now.top == before[i].top && now.bottom == before[i].bottom,
                   "the '%s' control moved when only the height changed: %d,%d -> %d,%d",
                   keys[i], before[i].top, before[i].bottom, now.top, now.bottom);

            int hh = now.bottom - now.top;
            const ConfigKey* key = config_find_key(keys[i]);
            if (key && (key->kind == CFG_BOOL || key->kind == CFG_FLOAT))
                expect(hh == box_h, "the '%s' control is %d px tall, its height is %d px",
                       keys[i], hh, box_h);
        }

        int max, pos;
        expect(test_settings_scroll(s, &max, &pos), "the page has no scroll range");
        expect(pos == 0, "the height change scrolled the page to %d", pos);

        int bx, by, bw, bh;
        expect(test_settings_panel_rect(s, &bx, &by, &bw, &bh), "the page has no rectangle");
        expect(by + bh <= client_height(s->_hwnd),
              "the page extends %d px past the window's client area",
              by + bh - client_height(s->_hwnd));
    }
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.53 */

/* A control positioned outside the page window's client area is not drawn: the
   system clips children to their parent's client area. */
static void t15_53_a_control_outside_the_page_is_clipped(void)
{
    const Config* cfg = app_config(test_app());
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "general");
    resize_settings(s, 780, 620);

    HWND h = s->_hwnd;
    HWND box = test_settings_control(s, "autoplay");
    expect(box != NULL, "'autoplay' has no control");
    if (!box) { settings_window_close(s); return; }

    int px, py, pw, ph;
    if (!test_settings_panel_rect(s, &px, &py, &pw, &ph)) { settings_window_close(s); return; }

    gle_warnif(!MoveWindow(box, 30, ph + 10, 30, 30, TRUE));

    Frame* f = test_window_capture(h);
    if (!f) { settings_window_close(s); return; }

    pixel_bgra col = test_frame_px(f, px + 45, py + ph + 25);
    expect(col != 0, "nothing was captured over the footer band");
    expect(abs(pixel_bgra_getr(col) - cfg->bar_bg[0]) <= 24 &&
           abs(pixel_bgra_getg(col) - cfg->bar_bg[1]) <= 24 &&
           abs(pixel_bgra_getb(col) - cfg->bar_bg[2]) <= 24,
           "the control outside the page is drawn at (%d,%d) as %d,%d,%d",
           px + 45, py + ph + 25,
           pixel_bgra_getr(col), pixel_bgra_getg(col), pixel_bgra_getb(col));

    test_frame_free(f);
    settings_window_close(s);
}

/* -------------------------------------------------------------- T15.54 */

/* Pixels of ink in a rectangle of the page: text drawn over the page
   background. */
static int page_ink(const Frame* f, int x0, int y0, int x1, int y1)
{
    const Config* cfg = app_config(test_app());
    int ink = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            pixel_bgra p = test_frame_px(f, x, y);
            if (abs(pixel_bgra_getr(p) - cfg->display_bg[0]) > 16 ||
                abs(pixel_bgra_getg(p) - cfg->display_bg[1]) > 16 ||
                abs(pixel_bgra_getb(p) - cfg->display_bg[2]) > 16)
                ++ink;
        }
    }
    return ink;
}

/* A page change starts at the top: every row of the new page sits inside the
   page window and its label is painted. */
static void t15_54_a_tab_change_starts_the_page_at_the_top(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    HWND h = s->_hwnd;
    test_settings_tab(s, "all");
    resize_settings(s, 780, 620);

    int max = scroll_max(s);
    expect(max > 0, "the All settings page does not overflow a 620 px window (max %d)", max);
    scroll_to(s, SB_THUMBPOSITION, max);

    int px, py, pw, ph;
    expect(test_settings_panel_rect(s, &px, &py, &pw, &ph), "the page has no rectangle");

    test_settings_tab(s, "zoom");
    resize_settings(s, 780, 620);

    int rows = test_settings_control_count(s);
    expect(rows > 0, "the 'zoom' tab lists no keys");

    int mx, pos;
    expect(test_settings_scroll(s, &mx, &pos) && pos == 0,
           "the page of the 'zoom' tab starts at scroll position %d", pos);

    int outside = 0;
    for (int r = 0; r < rows; ++r) {
        const char* name = test_settings_control_name(s, r);
        int x, y, w, hh;
        if (!test_settings_row_rect(s, name, &x, &y, &w, &hh)) continue;
        if (y + hh <= py || y >= py + ph) ++outside;
    }
    expect(outside == 0, "%d of the %d rows of the new page lie outside the page window",
           outside, rows);

    Frame* f = test_window_capture(h);
    if (!f) { settings_window_close(s); return; }

    int painted = 0;
    for (int r = 0; r < rows; ++r) {
        const char* name = test_settings_control_name(s, r);
        int lx, ly, lw, lh;
        if (!test_settings_label_rect(s, name, &lx, &ly, &lw, &lh)) continue;
        if (page_ink(f, lx, ly, lx + lw, ly + lh) > 0) ++painted;
    }
    expect(painted == rows, "the 'zoom' page paints %d of its %d labels", painted, rows);

    test_frame_free(f);
    settings_window_close(s);
}

const Test phase15_layout_tests[] = {
    UNIT_TEST("T15.34", "nothing is drawn between the tab strip and the page",      t15_34_no_line_between_the_tab_strip_and_the_page),
    UNIT_TEST("T15.37", "a vertical resize keeps the strip band tight",             t15_37_a_vertical_resize_keeps_the_strip_tight),
    UNIT_TEST("T15.50", "a layout with nothing changed moves nothing",              t15_50_a_layout_with_nothing_changed_moves_nothing),
    UNIT_TEST("T15.51", "resizing the All settings page is fast",                   t15_51_resizing_the_all_page_is_fast),
    UNIT_TEST("T15.52", "a height change leaves the page controls alone",           t15_52_a_height_change_leaves_the_page_alone),
    UNIT_TEST("T15.53", "a control outside the page window is clipped",             t15_53_a_control_outside_the_page_is_clipped),
    UNIT_TEST("T15.54", "a tab change starts the page at the top",                  t15_54_a_tab_change_starts_the_page_at_the_top),
    TEST_TABLE_END
};
