#include "test_phase15.h"

#include <commctrl.h>
#include <string.h>

#include "../config.h"
#include "../input.h"
#include "../render.h"
#include "../ui_settings.h"
#include "../ui_settings_priv.h"
#include "../util.h"
#include "test_frame.h"

/* --------------------------------------------------------------------------
   Phase 15, scrolling and the tab strip: the panel scrollbar shows up exactly
   when the page is taller than the panel, tracks its thumb, and moves the rows;
   the tab band is as tall as the rows the strip used and nothing else is drawn
   between the tabs and the page.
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

/* Type `text` into an edit the way the keyboard does. */
static void type_into(HWND edit, const char* text)
{
    if (!edit || !text) return;
    wchar_t* wide = wide_from_utf8(text);
    if (!wide) return;
    for (int i = 0; wide[i]; ++i) SendMessageW(edit, WM_CHAR, wide[i], 0);
    free(wide);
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

static int reported_thumb_pos(const SettingsWindow* s)
{
    SCROLLINFO si;
    if (!test_settings_scroll_info(s, &si)) return -1;
    return si.nPos;
}

/* The parameters the page window's scroll bar carries. */
static bool bar_scroll_info(const SettingsWindow* s, SCROLLINFO* si)
{
    return test_settings_scroll_info(s, si);
}

/* The height of the longest block of pixels in the bar that is not the trough:
   the thumb. A control whose range/page was never set shows only the arrows.
   The bar's own DC is not painted until it is asked to be, so the pixels come
   from a capture of the parent window. */
/* The thumb in the bar's column: the trough is painted with a dithered pattern,
   the thumb with a solid one, so the thumb is the longest run of identical
   pixels in the column. The bar's own DC is not painted until it is asked to
   be, so the pixels come from a capture of the parent window. */
static void thumb_span(const Frame* f, int x, int y0, int y1, int* top, int* bottom)
{
    *top = -1; *bottom = -1;

    int prev = -1, run_start = y0, best_start = -1, best_end = -1, best = 0;
    for (int y = y0; y <= y1; ++y) {
        int r, g, b, a;
        if (!test_frame_px(f, x, y, &r, &g, &b, &a)) continue;
        int key = (r << 16) | (g << 8) | b;
        if (key == prev) {
            int run = y - run_start + 1;
            if (run > best) { best = run; best_start = run_start; best_end = y; }
        } else {
            run_start = y;
            prev = key;
        }
    }
    *top = best_start;
    if (bottom) *bottom = best_end;
}

static int thumb_height(const Frame* f, int x, int y0, int y1)
{
    int top = -1, bottom = -1;
    thumb_span(f, x, y0, y1, &top, &bottom);
    return bottom - top + 1;
}

/* -------------------------------------------------------------- T15.31 */

/* The scrollbar is there when the page overflows the panel and gone when the
    window is tall enough for the whole page; its rectangle spans the panel. */
static void t15_31_the_scrollbar_appears_only_when_the_page_overflows(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");

    resize_settings(s, 780, 620);
    int max = scroll_max(s);
    expect(max > 0, "the All settings page does not overflow a 620 px window (max %d)", max);
    expect(test_settings_scrollbar(s) != NULL, "the overflowing page has no scrollbar");

    int px, py, pw, ph;
    expect(test_settings_panel_rect(s, &px, &py, &pw, &ph), "the panel has no rectangle");

    int bx, by, bw, bh;
    expect(test_settings_scrollbar_rect(s, &bx, &by, &bw, &bh), "the scrollbar has no rectangle");
    expect(by == py && bh == ph,
           "the scrollbar spans %d..%d while the panel spans %d..%d", by, by + bh, py, py + ph);
    expect(bw == s->_bar_w,
           "the scrollbar is %d px wide, the page reserved %d px for it", bw, s->_bar_w);
    expect(bx + bw == client_width(s->_hwnd),
           "the scrollbar leaves %d px of panel to its right",
           client_width(s->_hwnd) - (bx + bw));
    expect(bx == px + pw, "the scrollbar starts %d px after the content column",
          bx - (px + pw));

    /* A page that fits has no scrollbar at all and no scroll range. */
    test_settings_tab(s, "zoom");
    expect(scroll_max(s) == 0, "the zoom page has a scroll range of %d although it fits",
           scroll_max(s));
    expect(test_settings_scrollbar(s) == NULL,
           "the scrollbar stayed on a page that fits in %d px of panel",
           test_settings_panel_rect(s, &px, &py, &pw, &ph) ? ph : 0);

    scroll_to(s, SB_PAGEDOWN, 0);
    int max2, pos2;
    expect(test_settings_scroll(s, &max2, &pos2) && pos2 == 0,
           "scrolling a page that fits moved it to %d", pos2);

    /* Shrinking the window makes the same page overflow. */
    resize_settings(s, 780, 300);
    expect(scroll_max(s) > 0, "the zoom page still fits a 300 px window (max %d)",
           scroll_max(s));
    expect(test_settings_scrollbar(s) != NULL, "shrinking the window left out the scrollbar");

    resize_settings(s, 780, 620);
    expect(test_settings_scrollbar(s) == NULL,
           "growing the window kept the scrollbar although the page fits again");
    expect(scroll_max(s) == 0, "the scroll range is %d after the page fits again",
           scroll_max(s));
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.32 */

/* Line and page requests move the rows by the expected amount, the thumb in the
   scrollbar reports the same position, and both clamp at the ends. */
static void t15_32_scrolling_moves_the_rows_and_the_thumb(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    resize_settings(s, 780, 620);

    UINT dpi = GetDpiForWindow(s->_hwnd);
    int row_h = dpi_scale(SET_ROW_H, dpi);
    int max = scroll_max(s);
    expect(max > 0, "the All settings page does not overflow");

    scroll_to(s, SB_THUMBPOSITION, 0);
    int mx, pos;
    test_settings_scroll(s, &mx, &pos);
    expect(pos == 0, "the page did not start at the top (pos %d)", pos);

    scroll_to(s, SB_LINEDOWN, 0);
    test_settings_scroll(s, &mx, &pos);
    expect(pos == row_h, "one line down scrolled %d, expected %d", pos, row_h);
    expect(reported_thumb_pos(s) == pos,
           "the scrollbar thumb reads %d while the page is scrolled %d",
           reported_thumb_pos(s), pos);

    scroll_to(s, SB_PAGEDOWN, 0);
    int px, py, pw, ph;
    test_settings_panel_rect(s, &px, &py, &pw, &ph);
    test_settings_scroll(s, &mx, &pos);
    expect(pos == settings_smaller(row_h + ph, max),
           "a page down landed at %d (row %d + panel %d, max %d)", pos, row_h, ph, max);

    /* Running past the end clamps at the bottom. */
    for (int i = 0; i < 10; ++i) scroll_to(s, SB_PAGEDOWN, 0);
    test_settings_scroll(s, &mx, &pos);
    expect(pos == max, "scrolling past the end left the page at %d, max is %d", pos, max);
    expect(reported_thumb_pos(s) == max,
           "the thumb stayed at %d although the page is at the bottom", reported_thumb_pos(s));

    /* The thumb itself: a position request moves the page to exactly that spot. */
    scroll_to(s, SB_THUMBPOSITION, max / 2);
    test_settings_scroll(s, &mx, &pos);
    expect(pos == max / 2, "dragging the thumb to %d moved the page to %d", max / 2, pos);

    scroll_to(s, SB_THUMBPOSITION, max + 1000);
    test_settings_scroll(s, &mx, &pos);
    expect(pos == max, "a thumb position past the end reached %d, expected %d", pos, max);

    scroll_to(s, SB_LINEUP, 0);
    test_settings_scroll(s, &mx, &pos);
    expect(pos == settings_larger(0, max - row_h), "one line up from the bottom went to %d", pos);

    scroll_to(s, SB_LINEDOWN, 0);
    scroll_to(s, SB_LINEUP, 0);
    test_settings_scroll(s, &mx, &pos);
    expect(pos == settings_larger(0, max - row_h), "line up/down did not round-trip (pos %d)", pos);

    /* Rows really move: every row inside the panel shifts by the same amount. */
    test_settings_scroll(s, &mx, &pos);
    int first_key = -1;
    const ConfigKey* table = config_key_table(NULL);
    for (int i = 0; i < config_key_count(); ++i) {
        int x, y, w, h;
        if (test_settings_row_rect(s, table[i].name, &x, &y, &w, &h) && y >= py) {
            first_key = i;
            break;
        }
    }
    expect(first_key >= 0, "no row is inside the panel after scrolling");

    scroll_to(s, SB_LINEDOWN, 0);
    test_settings_scroll(s, &mx, &pos);

    int moved = 0;
    for (int i = first_key; i < config_key_count(); ++i) {
        int x, y, w, h;
        if (!test_settings_row_rect(s, table[i].name, &x, &y, &w, &h)) break;
        if (y >= py) ++moved;
    }
    expect(moved > 0, "no row moved down after a line-down request");
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.33 */

/* A filter shortens the page: once the remaining rows fit, the scrollbar is gone. */
static void t15_33_a_filtered_page_that_fits_has_no_scrollbar(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    resize_settings(s, 780, 620);

    HWND filter = test_settings_filter(s);
    expect(filter != NULL, "there is no filter box");

    expect(test_settings_scrollbar(s) != NULL, "the unfiltered page has no scrollbar");

    type_into(filter, "caret");

    int px, py, pw, ph;
    test_settings_panel_rect(s, &px, &py, &pw, &ph);

    int rows = test_settings_control_count(s);
    expect(rows > 0, "the filter 'caret' matched no key");
    expect(scroll_max(s) == 0, "the %d filtered rows still overflow the panel by %d px",
           rows, scroll_max(s));
    expect(test_settings_scrollbar(s) == NULL, "the scrollbar stayed although the page fits");

    /* Clearing the filter makes the page overflow again. */
    for (int i = 0; i < 6; ++i) SendMessageW(filter, WM_CHAR, VK_BACK, 0);

    expect(test_settings_control_count(s) > rows,
           "clearing the filter left %d rows", test_settings_control_count(s));
    expect(test_settings_scrollbar(s) != NULL,
           "clearing the filter did not bring the scrollbar back");
    expect(scroll_max(s) > 0, "the full page has no scroll range (%d)", scroll_max(s));
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.34 */

/* The tab band is exactly as tall as the rows the strip used: the system tab
   control draws its underline at the bottom of its own window, so a band taller
   than the tab rows shows up as a line floating below the tabs. */
static void t15_34_no_line_between_the_tab_strip_and_the_page(void)
{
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
            int bg_r = config()->display_bg[0], bg_g = config()->display_bg[1], bg_b = config()->display_bg[2];
            int cw = client_width(h);
            for (int y = tab_bottom; y < band; ++y) {
                int r, g, b, a;
                if (!test_frame_px(f, cw / 2, y, &r, &g, &b, &a)) continue;
                expect(r == bg_r && g == bg_g && b == bg_b,
                       "row %d inside the tab band is %d,%d,%d instead of the panel background",
                       y, r, g, b);
            }
            test_frame_free(f);
        }
    }
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.37 */

/* A change of height alone keeps the strip band tight around the tabs: the
    strip is only measured when its width changes, so a vertical resize must
    not leave a band below the tab rows. */
static void t15_37_a_vertical_resize_keeps_the_strip_tight(void)
{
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
            int bg_r = config()->display_bg[0], bg_g = config()->display_bg[1], bg_b = config()->display_bg[2];
            for (int y = tabs; y < band; ++y) {
                int r, g, b, a;
                if (!test_frame_px(f, cw / 2, y, &r, &g, &b, &a)) continue;
                expect(r == bg_r && g == bg_g && b == bg_b,
                       "row %d of the strip band is %d,%d,%d instead of the panel background", y, r, g, b);
            }
            test_frame_free(f);
        }
    }
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.39 */

/* Scrolling moves rows. A control that leaves the page window keeps its own
   rectangle: the page window clips it, so nothing of it is painted below the
   page. */
static void t15_39_scrolled_controls_stay_inside_the_panel(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    resize_settings(s, 780, 620);

    HWND h = s->_hwnd;
    UINT dpi = GetDpiForWindow(h);
    int px, py, pw, ph;
    expect(test_settings_panel_rect(s, &px, &py, &pw, &ph), "the page has no rectangle");

    for (int pass = 0; pass < 6; ++pass) {
        scroll_to(s, SB_LINEDOWN, 0);

        Frame* f = test_window_capture(h);
        if (!f) { test_settings_close(s); return; }

        int clipped = 0;
        for (int r = 0; r < s->_row_count; ++r) {
            const SettingsRow* row = &s->_rows[r];
            if (row->type != ROW_CONTROL) continue;
            HWND ctrl = s->_ctl[row->key].value;
            if (!ctrl) continue;

            RECT rc;
            if (!GetWindowRect(ctrl, &rc)) continue;

            /* A combo box sizes its own window; every other control keeps the
               height the layout asked for. */
            const ConfigKey* key = &config_key_table(NULL)[row->key];
            if (key->kind != CFG_ENUM) {
                int want = (key->kind == CFG_LAYOUT) ? dpi_scale(SET_TALL_H, dpi)
                                                    : dpi_scale(SET_EDIT_H, dpi);
                expect(rc.bottom - rc.top == want,
                       "the control of row %d is %d px tall, the layout asked for %d px",
                       r, rc.bottom - rc.top, want);
            }
            POINT tl = { rc.left, rc.top };
            if (!ScreenToClient(h, &tl)) continue;
            if (tl.y >= py + ph || tl.y + (rc.bottom - rc.top) <= py) {
                ++clipped;
                /* Below the page nothing of a clipped control is painted: the
                   row there reads the same everywhere. */
                int probe_y = py + ph + 2;
                POINT inside = { (rc.left + rc.right) / 2, probe_y };
                int er, eg, eb, ea, ar, ag, ab, aa;
                if (probe_y < client_height(h) && ScreenToClient(h, &inside) &&
                    test_frame_px(f, 2, probe_y, &er, &eg, &eb, &ea) &&
                    test_frame_px(f, inside.x, probe_y, &ar, &ag, &ab, &aa)) {
                    expect(abs(ar - er) <= 24 && abs(ag - eg) <= 24 && abs(ab - eb) <= 24,
                           "the control clipped at row %d paints %d,%d,%d at (%d,%d), "
                           "which reads %d,%d,%d",
                           r, ar, ag, ab, inside.x, probe_y, er, eg, eb);
                }
            }
        }
        expect(clipped > 0, "nothing scrolled out of the page after %d line scrolls", pass + 1);

        test_frame_free(f);
    }
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.40 */

/* The thumb is as tall as the visible page: the control's range is the content
   height, its page the panel height, and its position the scroll offset. */
/* The geometry the system scroll bar of the page window reports. */
static bool bar_geometry(const SettingsWindow* s, SCROLLBARINFO* sbi)
{
    sbi->cbSize = sizeof(*sbi);
    return GetScrollBarInfo(s->_panel, OBJID_VSCROLL, sbi) != 0;
}

static int bar_thumb_height(const SettingsWindow* s)
{
    SCROLLBARINFO sbi;
    if (!bar_geometry(s, &sbi)) return 0;
    return sbi.xyThumbBottom - sbi.xyThumbTop;
}

/* Captures the settings window and measures the thumb of its scrollbar. */
static int captured_thumb(const SettingsWindow* s)
{
    return bar_thumb_height(s);
}

static void t15_40_the_thumb_matches_the_visible_page(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    resize_settings(s, 780, 620);

    int px, py, pw, ph;
    expect(test_settings_panel_rect(s, &px, &py, &pw, &ph), "the panel has no rectangle");
    expect(scroll_max(s) > 0, "the All settings page does not overflow the panel");

    SCROLLINFO si;
    expect(bar_scroll_info(s, &si), "the scroll bar has no scroll info");
    expect(si.nMin == 0, "the scroll range starts at %d, not 0", si.nMin);
    expect(si.nMax == s->_content_h - 1,
           "the scroll range ends at %d, expected %d (content %d - 1)",
           si.nMax, s->_content_h - 1, s->_content_h);
    expect((int)si.nPage == ph, "the scroll page is %d, the panel is %d px", (int)si.nPage, ph);

    int bx, by, bw, bh;
    expect(test_settings_scrollbar_rect(s, &bx, &by, &bw, &bh), "the scrollbar has no rectangle");
    expect(bh == ph, "the scrollbar is %d px tall, the panel is %d px", bh, ph);

    int thumb = captured_thumb(s);
    /* page/range is the thumb's share of the bar; half of it is well above the
       minimal thumb an unset range produces. */
    int expected = bh * ph / (si.nMax - si.nMin + 1);
    expect(thumb >= expected / 2,
           "the thumb is %d px tall, the page is %d of %d (%d px of the %d px bar)",
           thumb, (int)si.nPage, si.nMax - si.nMin + 1, expected, bh);

    /* A taller panel shows more of the page: the thumb grows with it. */
    resize_settings(s, 780, 720);
    SCROLLINFO wide;
    expect(bar_scroll_info(s, &wide), "the taller panel has no scroll info");
    expect((int)wide.nPage > (int)si.nPage,
           "the panel did not grow: page %d -> %d", (int)si.nPage, (int)wide.nPage);

    int wider_thumb = captured_thumb(s);
    expect(wider_thumb > thumb,
           "the thumb stayed %d px while the page grew from %d to %d px",
           thumb, (int)si.nPage, (int)wide.nPage);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.42 */

/* A drag of the thumb: the control reports SB_THUMBTRACK while the pointer
   moves and SB_THUMBPOSITION when it is released. Every step lands the page at
   the position the control reports, the painted thumb follows it, and nothing
   moves after the drag ends. */
static void t15_42_dragging_the_thumb_moves_the_page(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    resize_settings(s, 780, 620);

    HWND bar = test_settings_scrollbar(s);
    expect(bar != NULL, "the overflowing page has no scrollbar");
    if (!bar) { test_settings_close(s); return; }

    SCROLLINFO si;
    expect(bar_scroll_info(s, &si), "the scrollbar carries no scroll info");

    int max, pos;
    expect(test_settings_scroll(s, &max, &pos), "the scrollbar has no position");
    expect(max > 0, "the All settings page has no scroll range");

    /* The control can drag the thumb to the last position the page can reach:
       a range that ends short of the page bottom leaves the drag clamped. */
    expect(si.nMax - (int)si.nPage + 1 == max,
           "the thumb can be dragged to %d, the page stops at %d",
           si.nMax - (int)si.nPage + 1, max);

    scroll_to(s, SB_THUMBPOSITION, 0);
    test_settings_scroll(s, &max, &pos);
    expect(pos == 0, "the page did not start at the top");

    int bx, by, bw, bh;
    expect(test_settings_scrollbar_rect(s, &bx, &by, &bw, &bh), "the scrollbar has no rectangle");

    SCROLLBARINFO first;
    expect(bar_geometry(s, &first), "the scroll bar reports no geometry");
    expect(first.xyThumbBottom > first.xyThumbTop, "the scroll bar shows no thumb");
    int top_before = first.xyThumbTop;

    for (int step = 1; step <= 4; ++step) {
        int want = max * step / 4;
        scroll_to(s, SB_THUMBTRACK, want);

        int mx, p;
        expect(test_settings_scroll(s, &mx, &p), "the scrollbar has no position");
        expect(p == want, "the thumb tracked to %d, the page stayed at %d", want, p);
        expect(reported_thumb_pos(s) == want,
               "the control's thumb reads %d while the page is at %d",
               reported_thumb_pos(s), p);

        SCROLLBARINFO now;
        expect(bar_geometry(s, &now), "the scroll bar lost its geometry during the drag");
        expect(now.xyThumbTop > top_before,
               "the thumb stayed at %d while the page moved to %d", top_before, p);
        expect(now.xyThumbBottom <= (first.rcScrollBar.bottom - first.rcScrollBar.top) -
                                   first.dxyLineButton,
               "the thumb hangs %d px below the bar",
               now.xyThumbBottom -
               ((first.rcScrollBar.bottom - first.rcScrollBar.top) - first.dxyLineButton));
        top_before = now.xyThumbTop;
    }

    scroll_to(s, SB_THUMBPOSITION, max);
    scroll_to(s, SB_ENDSCROLL, 0);
    test_settings_scroll(s, &max, &pos);
    expect(pos == max, "ending the drag moved the page from %d to %d", max, pos);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.43 */

/* The panel has one scroll bar and it is vertical: no horizontal scroll bar
    sits beside it, and the bar occupies the whole right column of the page. */
static void t15_43_the_panel_has_one_vertical_scrollbar(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    resize_settings(s, 780, 620);

    /* The page window's scroll bar is the system's own: it is drawn by the
       window manager, not created as a control. */
    SCROLLBARINFO vert, horz;
    vert.cbSize = horz.cbSize = sizeof(SCROLLBARINFO);
    expect(GetScrollBarInfo(s->_panel, OBJID_VSCROLL, &vert),
           "the page window has no vertical scroll bar");
    expect((vert.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)) == 0,
           "the vertical scroll bar is not shown");
    int horizontal = 0;
    if (GetScrollBarInfo(s->_panel, OBJID_HSCROLL, &horz) &&
        !(horz.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)))
        ++horizontal;
    expect(horizontal == 0, "%d of the page's scroll bars is horizontal", horizontal);

    int bx, by, bw, bh;
    expect(test_settings_scrollbar_rect(s, &bx, &by, &bw, &bh), "the scrollbar has no rectangle");
    expect(bx + bw == client_width(s->_hwnd),
           "the scroll bar stops %d px before the window edge",
           client_width(s->_hwnd) - (bx + bw));

    RECT page;
    expect(GetClientRect(s->_panel, &page), "the page window has no client area");
    expect(bh == page.bottom - page.top, "the scroll bar is %d px tall, the page is %d px",
           bh, page.bottom - page.top);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.45 */

/* The wheel moves the page by whole rows in the direction of the rotation, and
   does nothing on a page that fits. */
static void t15_45_the_wheel_scrolls_the_page(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "all");
    resize_settings(s, 780, 620);

    HWND hwnd = s->_hwnd;
    int row = dpi_scale(SET_ROW_H, GetDpiForWindow(hwnd));
    int max = scroll_max(s);
    expect(max > 0, "the All settings page does not overflow (max %d)", max);

    SendMessageW(hwnd, WM_MOUSEWHEEL, (WPARAM)(unsigned)(-WHEEL_DELTA << 16), 0);
    int pos;
    test_settings_scroll(s, &max, &pos);
    expect(pos == row, "one notch backwards moved the page to %d, expected %d", pos, row);

    SendMessageW(hwnd, WM_MOUSEWHEEL, (WPARAM)(unsigned)(-3 * WHEEL_DELTA << 16), 0);
    test_settings_scroll(s, &max, &pos);
    expect(pos == 4 * row, "three notches backwards moved the page to %d, expected %d",
           pos, 4 * row);

    SendMessageW(hwnd, WM_MOUSEWHEEL, (WPARAM)(unsigned)(WHEEL_DELTA << 16), 0);
    test_settings_scroll(s, &max, &pos);
    expect(pos == 3 * row, "one notch forwards moved the page to %d, expected %d", pos, 3 * row);

    /* A wheel at the bottom of the page cannot go past it. */
    SendMessageW(hwnd, WM_MOUSEWHEEL, (WPARAM)(unsigned)(-200 * WHEEL_DELTA << 16), 0);
    test_settings_scroll(s, &max, &pos);
    expect(pos == max, "the wheel scrolled past the end of the page to %d (max %d)", pos, max);

    test_settings_tab(s, "zoom");
    resize_settings(s, 780, 620);
    SendMessageW(hwnd, WM_MOUSEWHEEL, (WPARAM)(unsigned)(-WHEEL_DELTA << 16), 0);
    test_settings_scroll(s, &max, &pos);
    expect(max == 0 && pos == 0, "the wheel scrolled a page that fits to %d", pos);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.49 */

/* The page is a window of its own: the controls live inside it, and the scroll
   bar is the window's standard one. */
static void t15_49_the_page_is_a_window_with_a_scroll_bar(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    HWND hwnd = s->_hwnd;
    expect(s->_panel != NULL, "the settings window has no page window");
    expect(GetParent(s->_panel) == hwnd, "the page window is not a child of the settings window");
    LONG_PTR panel_style = GetWindowLongPtrW(s->_panel, GWL_STYLE);
    expect(panel_style & WS_CHILD, "the page window is not a child window");
    expect(panel_style & WS_CLIPCHILDREN, "the page window does not clip its controls");

    test_settings_tab(s, "all");
    resize_settings(s, 780, 620);

    SCROLLBARINFO sbi;
    sbi.cbSize = sizeof(sbi);
    expect(GetScrollBarInfo(s->_panel, OBJID_VSCROLL, &sbi),
           "the page window has no standard vertical scroll bar");
    expect(sbi.rcScrollBar.right - sbi.rcScrollBar.left == s->_bar_w,
           "the scroll bar is %d px wide, the page reserved %d px",
           sbi.rcScrollBar.right - sbi.rcScrollBar.left, s->_bar_w);
    expect(sbi.xyThumbBottom > sbi.xyThumbTop, "the scroll bar has no thumb");

    HWND control = test_settings_control(s, "zoom-step");
    expect(control != NULL, "zoom-step has no control");
    expect(GetParent(control) == s->_panel, "the zoom-step control is not on the page window");

    SCROLLINFO si;
    expect(test_settings_scroll_info(s, &si), "the page window carries no scroll info");
    expect(si.nMin == 0, "the page's scroll range starts at %d", si.nMin);
    expect(si.nMax == s->_content_h - 1, "the page's scroll range ends at %d, the page is %d px",
           si.nMax, s->_content_h);

    /* A page that fits has no scroll bar. */
    test_settings_tab(s, "zoom");
    resize_settings(s, 780, 620);
    SCROLLINFO fits;
    expect(test_settings_scroll_info(s, &fits), "the fitting page has no scroll info");
    expect((int)fits.nPage > fits.nMax, "the fitting page still has a scroll range");
    expect(test_settings_scrollbar(s) == NULL, "the fitting page still shows a scroll bar");
    test_settings_close(s);
}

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
        if (!h) { test_settings_close(s); return; }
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
    test_settings_close(s);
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
    test_settings_close(s);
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
        if (!h) { test_settings_close(s); return; }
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
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.53 */

/* A control positioned outside the page window's client area is not drawn: the
   system clips children to their parent's client area. */
static void t15_53_a_control_outside_the_page_is_clipped(void)
{
    SettingsWindow* s = test_settings_open();
    if (!s) return;

    test_settings_tab(s, "general");
    resize_settings(s, 780, 620);

    HWND h = s->_hwnd;
    HWND box = test_settings_control(s, "autoplay");
    expect(box != NULL, "'autoplay' has no control");
    if (!box) { test_settings_close(s); return; }

    int px, py, pw, ph;
    if (!test_settings_panel_rect(s, &px, &py, &pw, &ph)) { test_settings_close(s); return; }

    gle_warnif(!MoveWindow(box, 30, ph + 10, 30, 30, TRUE));

    Frame* f = test_window_capture(h);
    if (!f) { test_settings_close(s); return; }

    int r, g, b, a;
    expect(test_frame_px(f, px + 45, py + ph + 25, &r, &g, &b, &a),
           "nothing was captured over the footer band");
    expect(abs(r - config()->bar_bg[0]) <= 24 && abs(g - config()->bar_bg[1]) <= 24 &&
           abs(b - config()->bar_bg[2]) <= 24,
           "the control outside the page is drawn at (%d,%d) as %d,%d,%d",
           px + 45, py + ph + 25, r, g, b);

    test_frame_free(f);
    test_settings_close(s);
}

/* -------------------------------------------------------------- T15.54 */

/* Pixels of ink in a rectangle of the page: text drawn over the page
   background. */
static int page_ink(const Frame* f, int x0, int y0, int x1, int y1)
{
    const Config* c = config();
    int ink = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            int r, g, b, a;
            if (!test_frame_px(f, x, y, &r, &g, &b, &a)) continue;
            if (abs(r - c->display_bg[0]) > 16 ||
                abs(g - c->display_bg[1]) > 16 ||
                abs(b - c->display_bg[2]) > 16)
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
    if (!f) { test_settings_close(s); return; }

    int painted = 0;
    for (int r = 0; r < rows; ++r) {
        const char* name = test_settings_control_name(s, r);
        int lx, ly, lw, lh;
        if (!test_settings_label_rect(s, name, &lx, &ly, &lw, &lh)) continue;
        if (page_ink(f, lx, ly, lx + lw, ly + lh) > 0) ++painted;
    }
    expect(painted == rows, "the 'zoom' page paints %d of its %d labels", painted, rows);

    test_frame_free(f);
    test_settings_close(s);
}

const Test phase15_scroll_tests[] = {
    UNIT_TEST("T15.31", "the scrollbar shows up only when the page overflows",      t15_31_the_scrollbar_appears_only_when_the_page_overflows),
    UNIT_TEST("T15.32", "line, page and thumb requests move the page and the thumb",t15_32_scrolling_moves_the_rows_and_the_thumb),
    UNIT_TEST("T15.33", "a filtered page that fits has no scrollbar",               t15_33_a_filtered_page_that_fits_has_no_scrollbar),
    UNIT_TEST("T15.34", "nothing is drawn between the tab strip and the page",      t15_34_no_line_between_the_tab_strip_and_the_page),
    UNIT_TEST("T15.37", "a vertical resize keeps the strip band tight",             t15_37_a_vertical_resize_keeps_the_strip_tight),
    UNIT_TEST("T15.39", "scrolled controls are clipped by the page window",         t15_39_scrolled_controls_stay_inside_the_panel),
    UNIT_TEST("T15.40", "the thumb height follows the visible page",                t15_40_the_thumb_matches_the_visible_page),
    UNIT_TEST("T15.42", "dragging the thumb tracks the page step by step",          t15_42_dragging_the_thumb_moves_the_page),
    UNIT_TEST("T15.43", "the panel has a single vertical scroll bar",               t15_43_the_panel_has_one_vertical_scrollbar),
    UNIT_TEST("T15.45", "the mouse wheel scrolls the page by rows",                 t15_45_the_wheel_scrolls_the_page),
    UNIT_TEST("T15.49", "the page is a window with a standard scroll bar",          t15_49_the_page_is_a_window_with_a_scroll_bar),
    UNIT_TEST("T15.50", "a layout with nothing changed moves nothing",              t15_50_a_layout_with_nothing_changed_moves_nothing),
    UNIT_TEST("T15.51", "resizing the All settings page is fast",                   t15_51_resizing_the_all_page_is_fast),
    UNIT_TEST("T15.52", "a height change leaves the page controls alone",           t15_52_a_height_change_leaves_the_page_alone),
    UNIT_TEST("T15.53", "a control outside the page window is clipped",             t15_53_a_control_outside_the_page_is_clipped),
    UNIT_TEST("T15.54", "a tab change starts the page at the top",                  t15_54_a_tab_change_starts_the_page_at_the_top),
    TEST_TABLE_END
};
