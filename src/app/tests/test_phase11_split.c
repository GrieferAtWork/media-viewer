#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase11_split.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../input.h"
#include "../config.h"
#include "../vieworder.h"
#include "../loaderthread.h"
#include "../textview.h"
#include "../split.h"
#include "../transform.h"
#include "../ui_bar.h"
#include "../util.h"

#include <stdio.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * Phase 11, part 2: the split-screen unit.

 * A media file and the .txt of the same name directly beside it in the view
 * order is one unit: the media in one pane of the display area, the description
 * in the other. The pane is a child window, so its pixels are not in the
 * composite - its geometry comes from its HWND, the media half from pixels.
 * -------------------------------------------------------------------------- */

static void display_area(Window* win, BarAreas* areas, int* w, int* bottom)
{
    test_client_areas(win, areas);
    *w = areas->display.right - areas->display.left;
    *bottom = areas->display.bottom;
}

/* The text pane's rect in client coordinates. false when there is no pane. */
static bool pane_rect(Window* win, int* x, int* y, int* w, int* h)
{
    HWND pane = test_textview_handle(render_textview(window_render(win)));
    HWND main = window_handle(win);
    if (!pane || !main) return false;

    RECT r;
    if (!app_GetWindowRect(test_app(), pane, &r)) return false;

    POINT origin = { 0, 0 };
    gle_warnif(!app_ClientToScreen(test_app(), main, &origin));

    *x = r.left - origin.x;
    *y = r.top - origin.y;
    *w = r.right - r.left;
    *h = r.bottom - r.top;
    return true;
}

/* Queue an item through the loader and let every stage land: one composite
 * pass harvests one stage. Returns the captured screen. */
static Frame* load_unit(Window* win, const char* media_name, const char* text_name)
{
    char* media = fixture_path(media_name);
    char* text  = fixture_path(text_name);
    const char* order[2] = { media, text };
    if (render_media(window_render(win))) test_reset_view_zoom(render_media(window_render(win)));   /* the view starts at the pinned zoom */
    vo_seed(window_view_order(win), order, 2, media);
    render_show(window_render(win), media);
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));

    free(media);
    free(text);
    return test_frame_capture(win, window_render(win));
}

/* The four corners of the media's screen rect hold the fixture's corner pixels. */
static void expect_media_corners(Window* win, const Frame* f, unsigned int seed)
{
    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0, "the media occupies no screen rect");

    int w = x1 - x0, h = y1 - y0;
    pixel_bgra want;

    want = fixture_expected_pixel(seed, 0, 0);
    expect_region_is(f, x0, y0, x0, y0, want,
                    "the media's top-left corner");

    want = fixture_expected_pixel(seed, w - 1, 0);
    expect_region_is(f, x1 - 1, y0, x1 - 1, y0, want,
                    "the media's top-right corner");

    want = fixture_expected_pixel(seed, 0, h - 1);
    expect_region_is(f, x0, y1 - 1, x0, y1 - 1, want,
                    "the media's bottom-left corner");

    want = fixture_expected_pixel(seed, w - 1, h - 1);
    expect_region_is(f, x1 - 1, y1 - 1, x1 - 1, y1 - 1, want,
                    "the media's bottom-right corner");
}

/* -------------------------------------------------------------- T11.13 */

/* Adjacent files of the same name: the media in the left half, the description
 * pane filling the right one. */
static void t11_13_a_pair_is_one_unit(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    require_fixture_seed8_bmp();
    const Config* cfg = window_config(win);
    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");
    char* other = fixture_path("seed8.bmp");
    const char* order[3] = { media, text, other };

    window_set_size(win, 800, 600);
    vo_seed(window_view_order(win), order, 3, media);
    render_show(window_render(win), media);
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    expect(split_active(render_split(window_render(win))), "pair.png and pair.txt are not a unit: %s",
           test_split_side_b_error(render_split(window_render(win))));
    expect(strcmp(split_side_a_path(render_split(window_render(win))), media) == 0, "the media side is \"%s\"",
           split_side_a_path(render_split(window_render(win))) ? split_side_a_path(render_split(window_render(win))) : "(none)");
    expect(strcmp(split_side_b_path(render_split(window_render(win))), text) == 0, "the text side is \"%s\"",
           split_side_b_path(render_split(window_render(win))) ? split_side_b_path(render_split(window_render(win))) : "(none)");
    expect(split_item_in_unit(render_split(window_render(win)), media) && split_item_in_unit(render_split(window_render(win)), other) == false,
           "the unit holds the wrong files");

    int w, bottom;
    BarAreas areas;
    display_area(win, &areas, &w, &bottom);
    int half = w / 2;

    PaneRect pane, tp;
    expect(split_rects(render_split(window_render(win)), &areas, &pane, &tp), "the unit produced no panes");
    expect(pane.x == 0 && pane.y == 0 && pane.w == half && pane.h == bottom,
           "the media pane is (%d,%d) %dx%d, not (0,0) %dx%d",
           pane.x, pane.y, pane.w, pane.h, half, bottom);

    int px, py, pw, ph;
    expect(pane_rect(win, &px, &py, &pw, &ph), "the pane's geometry cannot be read");
    expect(px == half && py == 0 && pw == w - half && ph == bottom,
          "the text pane is (%d,%d) %dx%d, not (%d,0) %dx%d",
          px, py, pw, ph, half, w - half, bottom);

    expect_region_is(f, half, 0, w - 1, bottom - 1,
                     color_bgr_aspixel(cfg->display_bg, 255),
                     "the area the text pane covers");
    expect_media_corners(win, f, 31);

    test_frame_free(f);
    free(media); free(text); free(other);
}

/* -------------------------------------------------------------- T11.14 */

/* Only adjacent files of the same stem pair. A .txt further away, a different
 * name, or a layout of none leaves the media alone. */
static void t11_14_names_that_do_not_pair(Window* win)
{
    require_fixture_lonely_png();
    require_fixture_other_txt();
    require_fixture_pair_png();
    require_fixture_pair_txt();
    require_fixture_paircaps_png();
    require_fixture_paircaps_txt();
    require_fixture_seed8_bmp();
    Config* cfg = window_config(win);
    /* The .txt is beside the media but has a different name. */
    Frame* f = load_unit(win, "lonely.png", "other.txt");
    expect(!split_active(render_split(window_render(win))), "lonely.png and other.txt were paired");
    expect(split_side_b_path(render_split(window_render(win))) == NULL, "a non-pair still has a description side");
    test_frame_free(f);
    /* Same name, one entry in between. */
    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");
    char* extra = fixture_path("seed8.bmp");
    const char* order[3] = { media, extra, text };
    window_set_size(win, 800, 600);
    vo_seed(window_view_order(win), order, 3, media);
    render_show(window_render(win), media);
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));

    expect(!split_active(render_split(window_render(win))), "a .txt two entries away was paired");
    TextView* pane = render_textview(window_render(win));
    expect(!pane || !test_textview_is_showing(pane), "a pane appeared for an unpaired .txt");
    test_frame_free(f);

    /* A real pair with the layout switched off. */
    config_set(cfg, "split-layout", "none");
    f = load_unit(win, "pair.png", "pair.txt");
    expect(!split_active(render_split(window_render(win))), "a pair split with the layout none");
    pane = render_textview(window_render(win));
    expect(!pane || !test_textview_is_showing(pane), "the pane survived a layout of none");
    test_frame_free(f);
    test_config_reset(cfg);
    test_config_gpu_off(cfg); /* the video pane is d3d11 by default */

    /* The stem match is case-insensitive. */
    f = load_unit(win, "PairCaps.PNG", "paircaps.txt");
    expect(split_active(render_split(window_render(win))), "PairCaps.PNG and paircaps.txt are not a unit");
    test_frame_free(f);

    free(media); free(text); free(extra);
}

/* -------------------------------------------------------------- T11.15 */

/* The order fills in lazily: the pair splits only once the .txt is in it. */
static void t11_15_split_waits_for_the_neighbour(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");

    window_set_size(win, 800, 600);
    vo_rebuild_start(window_view_order(win));
    expect(vo_append(window_view_order(win), media) == 0, "the media entry was not appended");
    expect(vo_set_index(window_view_order(win), 0), "the cursor could not be placed on the media");

    render_show(window_render(win), media);
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 3; ++i) ui_invalidate(window_render(win));

    expect(!split_active(render_split(window_render(win))), "the pair split before the .txt was in the order");
    expect(vo_count(window_view_order(win)) == 1, "the order holds %d entries", vo_count(window_view_order(win)));

    expect(vo_append(window_view_order(win), text) == 1, "the .txt was not appended");
    test_input_pump(win);
    ui_invalidate(window_render(win));
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));

    expect(split_active(render_split(window_render(win))), "the pair did not split once both entries were known");
    expect(strcmp(split_side_b_path(render_split(window_render(win))), text) == 0, "the text side is \"%s\"",
           split_side_b_path(render_split(window_render(win))) ? split_side_b_path(render_split(window_render(win))) : "(none)");
    expect(test_textview_is_showing(render_textview(window_render(win))), "the late neighbour produced no pane");

    test_frame_free(test_frame_capture(win, window_render(win)));
    free(media);
    free(text);
}

/* -------------------------------------------------------------- T11.16 */

/* Each layout puts the two panes where the table says, and the media's corner
 * pixels stay inside the media pane. */
static void t11_16_the_five_layouts(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    Config* cfg = window_config(win);
    static const char* layouts[] = { "left-right", "right-left", "top-bottom",
                                     "bottom-top", "none" };

    for (int i = 0; i < (int)countof(layouts); ++i) {
        window_set_size(win, 800, 600);
        config_set(cfg, "split-layout", layouts[i]);
        Frame* f = load_unit(win, "pair.png", "pair.txt");

        int w, bottom;
        BarAreas areas;
        display_area(win, &areas, &w, &bottom);
        PaneRect pane, tp;
        bool split = split_rects(render_split(window_render(win)), &areas, &pane, &tp);

        if (strcmp(layouts[i], "none") == 0) {
            expect(!split, "%s produced panes anyway", layouts[i]);
            expect(pane.w == w && pane.h == bottom, "%s leaves the media pane %dx%d",
                   layouts[i], pane.w, pane.h);
            TextView* tv = render_textview(window_render(win));
            expect(!tv || !test_textview_is_showing(tv), "%s shows a text pane", layouts[i]);
        } else {
            expect(split, "%s produced no panes", layouts[i]);
            int half = w / 2, halfh = bottom / 2;
            bool horizontal = layouts[i][0] == 'l' || layouts[i][0] == 'r';
            int mw = horizontal ? half : w;
            int mh = horizontal ? bottom : halfh;
            int tw = horizontal ? w - half : w;
            int th = horizontal ? bottom : bottom - halfh;

            expect(pane.w == mw && pane.h == mh, "%s makes the media pane %dx%d, not %dx%d",
                   layouts[i], pane.w, pane.h, mw, mh);
            expect(tp.w == tw && tp.h == th, "%s makes the text pane %dx%d, not %dx%d",
                  layouts[i], tp.w, tp.h, tw, th);

            int px, py, pw, ph;
            expect(pane_rect(win, &px, &py, &pw, &ph), "%s: the pane's geometry cannot be read",
                   layouts[i]);
            expect(px == tp.x && py == tp.y && pw == tp.w && ph == tp.h,
                  "%s: the pane is at (%d,%d) %dx%d, the layout says (%d,%d) %dx%d",
                  layouts[i], px, py, pw, ph, tp.x, tp.y, tp.w, tp.h);

            int x0, y0, x1, y1;
            test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
            expect(x0 >= pane.x && x1 <= pane.x + pane.w &&
                   y0 >= pane.y && y1 <= pane.y + pane.h,
                   "%s: the media at (%d,%d)-(%d,%d) crosses the separator",
                   layouts[i], x0, y0, x1, y1);

            expect_region_is(f, tp.x, tp.y, tp.x + tp.w - 1, tp.y + tp.h - 1,
                             color_bgr_aspixel(cfg->display_bg, 255),
                             "the area the text pane covers");
            expect_media_corners(win, f, 31);
        }

        test_frame_free(f);
    }
}

/* -------------------------------------------------------------- T11.17 */

/* A press on the separator drags it: the ratio lands in the config and the
 * panes move with it. A press that is not on the separator pans instead. */
static void t11_17_the_separator_is_draggable(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    const Config* cfg = window_config(win);
    window_set_size(win, 800, 600);
    Frame* f = load_unit(win, "pair.png", "pair.txt");

    int w, bottom;
    BarAreas areas;
    display_area(win, &areas, &w, &bottom);
    int b = w / 2;

    input_handle_mouse_down(win, b + 100, bottom / 2);
    expect(!test_input_separator_drag(win), "a press 100 px away grabbed the separator");
    input_handle_mouse_up(win, b + 100, bottom / 2);

    input_handle_mouse_down(win, b, bottom / 2);
    expect(test_input_separator_drag(win), "the separator was not grabbed at its boundary");

    input_handle_mouse_move(win, b + 200, bottom / 2);
    input_handle_mouse_up(win, b + 200, bottom / 2);
    expect(!test_input_separator_drag(win), "the drag is still active after the release");

    expect(cfg->split_separator == 0.75, "the separator sits at %g, not 0.75",
           cfg->split_separator);

    PaneRect pane, tp;
    split_rects(render_split(window_render(win)), &areas, &pane, &tp);
    expect(tp.x == 600 && tp.w == 200, "the text pane is (%d, %dx%d), not (600, 200x%d)",
           tp.x, tp.w, tp.h, bottom);

    int px, py, pw, ph;
    expect(pane_rect(win, &px, &py, &pw, &ph) && px == 600 && pw == 200,
           "the pane is at (%d,%d) %dx%d, not at (600,0) 200x%d", px, py, pw, ph, bottom);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.18 */

/* Prev/next step over the pair as one item. */
static void t11_18_the_pair_is_one_step(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    require_fixture_seed8_bmp();
    require_fixture_seed8_png();
    char* first  = fixture_path("seed8.png");
    char* media  = fixture_path("pair.png");
    char* text   = fixture_path("pair.txt");
    char* last   = fixture_path("seed8.bmp");
    const char* order[4] = { first, media, text, last };

    window_set_size(win, 800, 600);
    vo_seed(window_view_order(win), order, 4, first);
    render_show(window_render(win), first);
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 3; ++i) ui_invalidate(window_render(win));

    expect(vo_index(window_view_order(win)) == 0, "the cursor starts at entry %d", vo_index(window_view_order(win)));

    render_go_next(window_render(win));
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    expect(vo_index(window_view_order(win)) == 1, "next landed on entry %d, not the media", vo_index(window_view_order(win)));
    expect(strcmp(media_current_path(render_media(window_render(win))), media) == 0, "the media on screen is \"%s\"",
           media_current_path(render_media(window_render(win))));
    expect(split_active(render_split(window_render(win))), "the pair did not split");

    render_go_next(window_render(win));
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    expect(vo_index(window_view_order(win)) == 3, "next landed on entry %d instead of stepping over the pair",
           vo_index(window_view_order(win)));
    expect(strcmp(media_current_path(render_media(window_render(win))), last) == 0, "the media on screen is \"%s\"",
           media_current_path(render_media(window_render(win))));

    render_go_prev(window_render(win));
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    expect(vo_index(window_view_order(win)) == 1 || vo_index(window_view_order(win)) == 2,
           "prev landed on entry %d, outside the pair", vo_index(window_view_order(win)));
    expect(split_active(render_split(window_render(win))), "returning to the pair did not split");
    expect(strcmp(media_current_path(render_media(window_render(win))), media) == 0, "the media side is \"%s\"",
           media_current_path(render_media(window_render(win))));

    test_frame_free(test_frame_capture(win, window_render(win)));
    free(first); free(media); free(text); free(last);
}

/* -------------------------------------------------------------- T11.19 */

/* A line longer than the pane wraps; the wrapped rows are not new logical
 * lines, so the numbers stay 1..N. */
static void t11_19_a_long_line_wraps(Window* win)
{
    require_fixture_wrappair_png();
    require_fixture_wrappair_txt();
    Config* cfg = window_config(win);
    window_set_size(win, 800, 600);
    config_set(cfg, "split-separator", "0.25");
    Frame* f = load_unit(win, "wrappair.png", "wrappair.txt");

    expect(test_textview_wraps_words(render_textview(window_render(win))), "the pane does not wrap words");

    int lines = test_textview_line_count(render_textview(window_render(win)));
    expect(lines == 2, "the long line plus its newline counts %d logical lines", lines);

    int px, py, pw, ph;
    expect(pane_rect(win, &px, &py, &pw, &ph), "the pane's geometry cannot be read");
    test_textview_paint(render_textview(window_render(win)));
    int wide_rows = test_textview_display_lines(render_textview(window_render(win)));
    expect(wide_rows > lines, "a %d px wide pane shows the long line as %d rows",
           pw, wide_rows);

    config_set(cfg, "split-separator", "0.9");
    ui_invalidate(window_render(win));
    expect(pane_rect(win, &px, &py, &pw, &ph), "the pane's geometry cannot be read");
    test_textview_paint(render_textview(window_render(win)));
    int thin_rows = test_textview_display_lines(render_textview(window_render(win)));
    expect(thin_rows > wide_rows, "a %d px wide pane shows %d rows, not more than %d",
           pw, thin_rows, wide_rows);
    expect(test_textview_line_count(render_textview(window_render(win))) == lines, "the numbers still count %d lines",
           test_textview_line_count(render_textview(window_render(win))));

    config_set(cfg, "split-separator", "0.5");
    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.20 */

/* Scrolling works when the document is taller than the pane and does nothing
 * when it is not. */
static void t11_20_scrolling_a_long_document(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    require_fixture_scrollpair_png();
    require_fixture_scrollpair_txt();
    Config* cfg = window_config(win);
    window_set_size(win, 800, 600);
    config_set(cfg, "split-layout", "top-bottom");
    Frame* f = load_unit(win, "scrollpair.png", "scrollpair.txt");

    int px, py, pw, ph;
    expect(pane_rect(win, &px, &py, &pw, &ph), "the pane's geometry cannot be read");
    expect(test_textview_line_count(render_textview(window_render(win))) == 201, "the document has %d lines",
           test_textview_line_count(render_textview(window_render(win))));

    test_textview_scroll_to_line(render_textview(window_render(win)), 80);
    expect(test_textview_first_visible_line(render_textview(window_render(win))) == 80,
           "the pane scrolled to line %d, not 80", test_textview_first_visible_line(render_textview(window_render(win))));

    test_textview_scroll_to_line(render_textview(window_render(win)), 0);
    expect(test_textview_first_visible_line(render_textview(window_render(win))) == 0, "the pane did not return to the top");

    test_frame_free(f);

    /* A document that fits: the scroll request has nowhere to go. */
    f = load_unit(win, "pair.png", "pair.txt");
    test_textview_scroll_to_line(render_textview(window_render(win)), 50);
    expect(test_textview_first_visible_line(render_textview(window_render(win))) == 0,
           "a three-line document scrolled to line %d",
           test_textview_first_visible_line(render_textview(window_render(win))));
    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.21 */

/* The number margin is as wide as the largest line number. */
static void t11_21_the_number_margin_grows(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    require_fixture_scrollpair_png();
    require_fixture_scrollpair_txt();
    Frame* f = load_unit(win, "pair.png", "pair.txt");
    int few = test_textview_number_margin(render_textview(window_render(win)));
    expect(few > 0, "the margin for 2 lines has width %d", few);
    test_frame_free(f);

    f = load_unit(win, "scrollpair.png", "scrollpair.txt");
    int many = test_textview_number_margin(render_textview(window_render(win)));
    expect(many > few, "the margin for 200 lines is %d px, the one for 2 lines is %d px",
           many, few);
    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.22 */

/* The caret line is highlighted in a colour the document itself does not use,
 * and the caret moves through the document. */
static void t11_22_the_current_line_is_highlighted(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    Frame* f = load_unit(win, "pair.png", "pair.txt");

    expect(test_textview_line_highlight_on(render_textview(window_render(win))), "the caret line is not highlighted");
    expect(test_textview_highlight_colour(render_textview(window_render(win))) != test_textview_document_colour(render_textview(window_render(win))),
           "the highlight colour %d equals the document colour %d",
           test_textview_highlight_colour(render_textview(window_render(win))), test_textview_document_colour(render_textview(window_render(win))));

    /* The caret ends up at the end of the document after the text is inserted. */
    expect(test_textview_caret_line(render_textview(window_render(win))) == 2, "the caret starts on line %d",
           test_textview_caret_line(render_textview(window_render(win))));

    test_textview_send_command(render_textview(window_render(win)), SCI_HOME);
    expect(test_textview_caret_column(render_textview(window_render(win))) == 0, "Home left the caret in column %d",
           test_textview_caret_column(render_textview(window_render(win))));
    test_textview_send_command(render_textview(window_render(win)), SCI_LINEUP);
    expect(test_textview_caret_line(render_textview(window_render(win))) == 1, "the caret moved up to line %d",
           test_textview_caret_line(render_textview(window_render(win))));
    test_textview_send_command(render_textview(window_render(win)), SCI_LINEUP);
    expect(test_textview_caret_line(render_textview(window_render(win))) == 0, "the caret moved up to line %d",
           test_textview_caret_line(render_textview(window_render(win))));
    test_textview_send_command(render_textview(window_render(win)), SCI_CHARRIGHT);
    expect(test_textview_caret_column(render_textview(window_render(win))) == 1, "the caret is in column %d, not 1",
           test_textview_caret_column(render_textview(window_render(win))));
    test_textview_send_command(render_textview(window_render(win)), SCI_LINEEND);
    expect(test_textview_caret_column(render_textview(window_render(win))) == 14, "End left the caret in column %d",
           test_textview_caret_column(render_textview(window_render(win))));

    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.24 */

/* Wheel-zoom acts on the media pane: a pointer over the description is clamped
 * to the media pane, and the media never crosses the separator. */
static void t11_24_zoom_stays_in_the_media_pane(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    Config* cfg = window_config(win);
    window_set_size(win, 800, 600);
    config_set(cfg, "split-layout", "left-right");
    config_set(cfg, "split-separator", "0.5");
    Frame* f = load_unit(win, "pair.png", "pair.txt");

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    int before = x1 - x0;
    test_frame_free(f);

    input_handle_mouse_wheel(win, 700, 300, WHEEL_DELTA);

    int w, bottom;
    BarAreas areas;
    display_area(win, &areas, &w, &bottom);
    PaneRect pane, tp;
    split_rects(render_split(window_render(win)), &areas, &pane, &tp);

    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));

    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 > before, "the wheel did not zoom: the media is still %d px wide",
           x1 - x0);
    expect(x0 >= pane.x && x1 <= pane.x + pane.w &&
           y0 >= pane.y && y1 <= pane.y + pane.h,
           "the zoomed media (%d,%d)-(%d,%d) leaves the media pane %dx%d",
           x0, y0, x1, y1, pane.w, pane.h);

    expect_region_is(f, tp.x + tp.w - 1, tp.y + tp.h - 1, tp.x + tp.w - 1, tp.y + tp.h - 1,
                     color_bgr_aspixel(cfg->display_bg, 255),
                     "the far corner of the description pane");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.25 */

/* A press on the media hands the keyboard back to the application: the pane
 * loses focus and the arrows navigate again. */
static void t11_25_a_media_click_clears_the_pane_focus(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    Frame* f = load_unit(win, "pair.png", "pair.txt");

    test_textview_focus(render_textview(window_render(win)));
    expect(textview_is_focused(render_textview(window_render(win))), "the pane could not be given focus");

    int w, bottom;
    BarAreas areas;
    display_area(win, &areas, &w, &bottom);
    PaneRect pane, tp;
    expect(split_rects(render_split(window_render(win)), &areas, &pane, &tp), "the unit produced no panes");

    int cx = pane.x + pane.w / 2, cy = pane.y + pane.h / 2;
    test_ui_mouse_down(win, cx, cy);
    test_ui_mouse_up(win, cx, cy);

    expect(!textview_is_focused(render_textview(window_render(win))), "the press on the media left the focus in the pane");

    int before = test_input_command_exec_count(win, CMD_NEXT);
    test_ui_send_key(win, VK_RIGHT);
    expect(test_input_command_exec_count(win, CMD_NEXT) == before + 1,
           "the arrow key did not reach the application after the press");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.26 */

/* The pointer over the separator is the resize cursor of the split axis; the
 * window's arrow everywhere else. */
static void t11_26_the_separator_shows_the_resize_cursor(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    Config* cfg = window_config(win);
    window_set_size(win, 800, 600);
    config_set(cfg, "split-layout", "left-right");
    config_set(cfg, "split-separator", "0.5");
    Frame* f = load_unit(win, "pair.png", "pair.txt");

    int w, bottom;
    BarAreas areas;
    display_area(win, &areas, &w, &bottom);
    int b = w / 2;

    expect(input_cursor_at(win, b, bottom / 2) == LoadCursor(NULL, IDC_SIZEWE),
           "the pointer on a left-right separator is not the horizontal resize cursor");
    expect(input_cursor_at(win, b - 100, bottom / 2) == LoadCursor(NULL, IDC_ARROW),
           "the pointer over the media is not the arrow");
    expect(input_cursor_at(win, w - 1, bottom / 2) == LoadCursor(NULL, IDC_ARROW),
           "the pointer over the description is not the arrow");

    config_set(cfg, "split-layout", "top-bottom");
    int tb = (int)(cfg->split_separator * bottom + 0.5);
    expect(input_cursor_at(win, w / 2, tb) == LoadCursor(NULL, IDC_SIZENS),
           "the pointer on a top-bottom separator is not the vertical resize cursor");

    /* A grabbed separator keeps the resize shape for the whole drag, wherever
     * the pointer goes while it is held. */
    config_set(cfg, "split-layout", "left-right");
    test_ui_mouse_down(win, b, bottom / 2);
    expect(test_input_separator_drag(win), "the press did not grab the separator");
    expect(input_cursor_at(win, b + 200, bottom / 2) == LoadCursor(NULL, IDC_SIZEWE),
           "a separator drag does not keep the resize cursor off the boundary");
    test_ui_mouse_up(win, b, bottom / 2);
    expect(input_cursor_at(win, b + 200, bottom / 2) == LoadCursor(NULL, IDC_ARROW),
           "the release left the resize cursor in place");

    /* The window procedure answers WM_SETCURSOR with the same shape. */
    HWND hwnd = window_handle(win);
    POINT p;
    if (GetCursorPos(&p)) {
        app_ScreenToClient(test_app(), hwnd, &p);
        HCURSOR want = input_cursor_at(win, p.x, p.y);
        gle_warnif(!app_PostMessageW(test_app(), hwnd, WM_SETCURSOR, (WPARAM)hwnd, MAKELONG(HTCLIENT, WM_MOUSEMOVE)));
        test_input_pump(win);
        expect(GetCursor() == want, "WM_SETCURSOR did not set the cursor for the pointer");
    }

    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.27 */

/* With the layout "none" a pair is two ordinary items: no unit, no pane beside
 * the media, and the arrows step through the files one by one. */
static void t11_27_none_layout_keeps_the_files_apart(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    Config* cfg = window_config(win);
    window_set_size(win, 800, 600);
    expect(config_set(cfg, "split-layout", "none"), "the layout none was rejected");

    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");
    const char* order[2] = { media, text };

    vo_seed(window_view_order(win), order, 2, media);
    render_show(window_render(win), media);
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    expect(!split_active(render_split(window_render(win))), "the pair split with the layout none");
    expect(!split_item_in_unit(render_split(window_render(win)), media), "the media belongs to a unit");
    expect(!split_item_in_unit(render_split(window_render(win)), text), "the .txt belongs to a unit");

    int w, bottom;
    BarAreas areas;
    display_area(win, &areas, &w, &bottom);
    PaneRect pane, tp;
    expect(!split_rects(render_split(window_render(win)), &areas, &pane, &tp), "layout none still divided the area");
    expect(pane.x == 0 && pane.y == 0 && pane.w == w && pane.h == bottom,
           "the media pane is (%d,%d) %dx%d, not the whole area %dx%d",
           pane.x, pane.y, pane.w, pane.h, w, bottom);
    expect_media_corners(win, f, 31);

    render_go_next(window_render(win));
    test_render_wait_idle(window_render(win), 2000);
    ui_invalidate(window_render(win));
    expect(strcmp(media_current_path(render_media(window_render(win))), text) == 0, "the next item is \"%s\"",
           media_current_path(render_media(window_render(win))) ? media_current_path(render_media(window_render(win))) : "(none)");
    expect(test_textview_is_showing(render_textview(window_render(win))), "the .txt item produced no pane");

    int px, py, pw, ph;
    expect(pane_rect(win, &px, &py, &pw, &ph), "the pane's geometry cannot be read");
    expect(px == 0 && py == 0 && pw == w && ph == bottom,
           "the pane is (%d,%d) %dx%d, not the whole display area", px, py, pw, ph);

    test_frame_free(f);
    free(media);
    free(text);
}

/* -------------------------------------------------------------- T11.28 */

/* The description is queued ahead of the media: it is decoded while the media
 * is still being read. */
static void t11_28_the_description_is_read_first(Window* win)
{
    require_fixture_media1200x600_ppm();
    require_fixture_media1200x600_txt();
    window_set_size(win, 800, 600);

    char* media = fixture_path("media1200x600.ppm");
    char* text  = fixture_path("media1200x600.txt");
    const char* order[2] = { media, text };

    test_loader_hold_upcoming(true);   /* every decode starts held */
    vo_seed(window_view_order(win), order, 2, media);
    render_show(window_render(win), media);

    Media* media_item = split_side_a(render_split(window_render(win)));
    Media* text_item  = split_side_b(render_split(window_render(win)));

    expect(media_item != NULL, "the media item was not created: %s", util_last_error());
    expect(text_item  != NULL, "the unit produced no description item");
    if (!media_item || !text_item) { free(media); free(text); return; }

    /* The description is released first: it is read while the media's decode is
     * still held at its first unit of work. */
    test_loader_release(media_loader(text_item));
    expect(test_loader_wait_terminal(media_loader(text_item), 4000), "the description never finished");
    expect(test_loader_status(media_loader(text_item)) == LOADER_LOADED, "the description ended with status %d",
           (int)test_loader_status(media_loader(text_item)));
    expect(test_loader_running(media_loader(media_item)), "the media finished before its description was read");

    test_loader_release(media_loader(media_item));
    expect(test_loader_wait_terminal(media_loader(media_item), 6000), "the media never finished");
    expect(test_loader_status(media_loader(media_item)) == LOADER_LOADED, "the media ended with status %d",
           (int)test_loader_status(media_loader(media_item)));

    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    expect(split_active(render_split(window_render(win))), "the pair did not split");
    expect(test_textview_is_showing(render_textview(window_render(win))), "the description produced no pane");
    test_frame_free(f);

    free(media);
    free(text);
}

/* -------------------------------------------------------------- T11.29 */

/* split-text-pattern decides which neighbour counts as the description. */
static void t11_29_the_pattern_decides_the_description(Window* win)
{
    require_fixture_mdpair_md();
    require_fixture_mdpair_png();
    Config* cfg = window_config(win);
    window_set_size(win, 800, 600);

    /* .md matches the default pattern. */
    Frame* f = load_unit(win, "mdpair.png", "mdpair.md");
    expect(split_active(render_split(window_render(win))), "mdpair.png and mdpair.md are not a unit: %s",
           test_split_side_b_error(render_split(window_render(win))));
    expect(split_side_b_path(render_split(window_render(win))) && strcmp(path_basename(split_side_b_path(render_split(window_render(win)))), "mdpair.md") == 0,
           "the description side is \"%s\"", split_side_b_path(render_split(window_render(win))) ? split_side_b_path(render_split(window_render(win))) : "(none)");
    TextDoc doc = test_textview_text(render_textview(window_render(win)));
    expect(doc.data && doc.len == 15 && memcmp(doc.data, "# heading\nbody\n", 15) == 0,
           "the pane holds \"%s\"", doc.data ? doc.data : "(empty)");
    free(doc.data);
    test_frame_free(f);

    /* A pattern naming only .txt leaves the .md as an ordinary neighbour. */
    config_set(cfg, "split-text-pattern", "*.txt");
    f = load_unit(win, "mdpair.png", "mdpair.md");
    expect(!split_active(render_split(window_render(win))), "the .md paired although the pattern names only .txt");
    test_frame_free(f);

    /* A list of wildcards; the spacing around each entry is ignored. */
    config_set(cfg, "split-text-pattern", " *.md ;  *.text ");
    f = load_unit(win, "mdpair.png", "mdpair.md");
    expect(split_active(render_split(window_render(win))), "the pattern *.md did not match mdpair.md");
    test_frame_free(f);

    /* ? is exactly one character: mdpair.md is longer. */
    config_set(cfg, "split-text-pattern", "?.md");
    f = load_unit(win, "mdpair.png", "mdpair.md");
    expect(!split_active(render_split(window_render(win))), "the pattern ?.md matched the nine-character mdpair.md");
    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.30 */

/* A .md on its own is read by the text loader: the pane covers the display area. */
static void t11_30_a_markdown_file_is_text(Window* win)
{
    require_fixture_mdpair_md();
    Frame* f = test_scene(win, "mdpair.md", 640, 400);

    expect(test_textview_is_showing(render_textview(window_render(win))), "a .md produced no text pane");
    TextDoc doc = test_textview_text(render_textview(window_render(win)));
    expect(doc.data != NULL && doc.len == 15 && memcmp(doc.data, "# heading\nbody\n", 15) == 0,
           "the .md reads as \"%s\"", doc.data ? doc.data : "(empty)");
    free(doc.data);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.37 */

static double dabs(double v) { return v < 0 ? -v : v; }

/* A double-click on the separator puts it where the media pane's shape equals the
 * media's own. The same click is not a double-click on the media: fullscreen stays
 * as it was. */
static void t11_37_a_double_click_on_the_separator_positions_it(Window* win)
{
    require_fixture_tallpair_png();
    require_fixture_tallpair_txt();
    Config* cfg = window_config(win);
    window_set_size(win, 800, 600);
    config_set(cfg, "split-layout", "left-right");
    config_set(cfg, "split-separator", "0.5");

    Frame* f = load_unit(win, "tallpair.png", "tallpair.txt");

    int w, bottom;
    BarAreas areas;
    display_area(win, &areas, &w, &bottom);
    int b = (int)(0.5 * w + 0.5);

    int auto_before = test_input_command_exec_count(win, CMD_AUTO_SEPARATOR);
    int full_before = test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN);

    test_ui_mouse_double_click(win, b, bottom / 2);

    expect(test_input_command_exec_count(win, CMD_AUTO_SEPARATOR) == auto_before + 1,
           "the double click on the separator did not position it");
    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == full_before,
           "the double click on the separator toggled fullscreen");

    /* The pane matching a 900x1200 media is three quarters of the area's height
     * wide. */
    int want = (int)((double)bottom * 900 / 1200 + 0.5);
    PaneRect pane, tp;
    expect(split_rects(render_split(window_render(win)), &areas, &pane, &tp),
           "the unit produced no panes");
    expect(pane.w == want && pane.h == bottom, "the media pane is %dx%d, not %dx%d",
           pane.w, pane.h, want, bottom);
    expect(tp.x == want && tp.w == w - want, "the description pane is at (%d, %dx%d), not (%d, %dx%d)",
           tp.x, tp.w, tp.h, want, w - want, bottom);

    /* The ratio the panes come from is the one the command wrote. */
    expect(dabs(cfg->split_separator - (double)want / w) < 1e-4,
           "the separator reads %g, not %g", cfg->split_separator, (double)want / w);

    /* A double-click away from the separator is an ordinary media click: it
     * toggles fullscreen and leaves the separator where the last one put it. */
    test_ui_mouse_double_click(win, 20, bottom / 2);
    expect(test_input_command_exec_count(win, CMD_AUTO_SEPARATOR) == auto_before + 1,
           "a double click on the media positioned the separator");
    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == full_before + 1,
           "the double click on the media did not toggle fullscreen");
    if (window_is_fullscreen(win)) window_set_fullscreen(win, false);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.38 */

/* Every layout moves the separator to the side the media sits on: the media pane
 * ends up with the media's aspect ratio. */
static void t11_38_auto_positioning_follows_the_layout(Window* win)
{
    require_fixture_tallpair_png();
    require_fixture_tallpair_txt();
    require_fixture_widepair_png();
    require_fixture_widepair_txt();
    Config* cfg = window_config(win);
    window_set_size(win, 800, 600);

    static const struct { const char* layout, *media, *text; double want; } cases[] = {
        { "left-right",  "tallpair.png", "tallpair.txt", 0.5625  },
        { "right-left",  "tallpair.png", "tallpair.txt", 0.4375  },
        { "top-bottom",  "widepair.png", "widepair.txt", 1.0/3.0 },
        { "bottom-top",  "widepair.png", "widepair.txt", 2.0/3.0 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        config_set(cfg, "split-layout", cases[i].layout);
        config_set(cfg, "split-separator", "0.5");
        Frame* f = load_unit(win, cases[i].media, cases[i].text);

        split_separator_auto(render_split(window_render(win)));
        expect(dabs(cfg->split_separator - cases[i].want) < 1e-4,
               "%s put the separator at %g, not %g",
               cases[i].layout, cfg->split_separator, cases[i].want);

        int w, bottom;
        BarAreas areas;
        display_area(win, &areas, &w, &bottom);
        PaneRect pane, tp;
        expect(split_rects(render_split(window_render(win)), &areas, &pane, &tp),
               "%s produced no panes", cases[i].layout);

        int mw, mh;
        test_media_image_size(render_media(window_render(win)), &mw, &mh);
        expect(mw > 0 && mh > 0, "%s: the media has no size", cases[i].layout);
        expect(dabs((double)pane.w / (double)pane.h - (double)mw / (double)mh) < 0.01,
               "%s leaves the media pane %dx%d for a %dx%d media",
               cases[i].layout, pane.w, pane.h, mw, mh);
        expect(tp.w > 0 && tp.h > 0, "%s collapsed the description pane", cases[i].layout);

        test_frame_free(f);
    }
}

/* -------------------------------------------------------------- T11.39 */

/* Both limits hold the separator back: auto-positioning keeps each pane at
 * `split-separator-auto-limit` of the area, and no positioning - auto or drag -
 * ever takes it past `split-separator-limit`. */
static void t11_39_the_limits_hold_the_separator_back(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    Config* cfg = window_config(win);
    window_set_size(win, 800, 600);
    config_set(cfg, "split-layout", "left-right");

    /* pair.png is 4:3 in an area that is 4:3: the ideal ratio is 1.0. */
    Frame* f = load_unit(win, "pair.png", "pair.txt");
    int w, bottom;
    BarAreas areas;
    display_area(win, &areas, &w, &bottom);

    config_set(cfg, "split-separator", "0.5");
    split_separator_auto(render_split(window_render(win)));
    expect(dabs(cfg->split_separator - 0.8) < 1e-4,
           "the auto limit left the separator at %g, not 0.8", cfg->split_separator);

    config_set(cfg, "split-separator-auto-limit", "0.4");
    split_separator_auto(render_split(window_render(win)));
    expect(dabs(cfg->split_separator - 0.6) < 1e-4,
           "an auto limit of 0.4 left the separator at %g, not 0.6", cfg->split_separator);

    /* The auto limit does not outgrow the global one. */
    config_set(cfg, "split-separator-auto-limit", "0.0");
    split_separator_auto(render_split(window_render(win)));
    expect(dabs(cfg->split_separator - 0.9) < 1e-4,
           "the global limit left the separator at %g, not 0.9", cfg->split_separator);

    config_set(cfg, "split-separator-limit", "0.45");
    split_separator_auto(render_split(window_render(win)));
    expect(dabs(cfg->split_separator - 0.55) < 1e-4,
           "a limit of 0.45 left the separator at %g, not 0.55", cfg->split_separator);

    /* A drag obeys the limit as well. */
    config_set(cfg, "split-separator-limit", "0.1");
    config_set(cfg, "split-separator", "0.5");
    input_handle_mouse_down(win, w / 2, bottom / 2);
    expect(test_input_separator_drag(win), "the press did not grab the separator");
    input_handle_mouse_move(win, 10, bottom / 2);
    input_handle_mouse_up(win, 10, bottom / 2);
    expect(dabs(cfg->split_separator - 0.1) < 1e-4,
           "the drag to x=10 left the separator at %g, not 0.1", cfg->split_separator);

    /* With every limit off the boundary still sits at least one pixel inside the
     * area at each end of its range, so the separator stays grabbable. */
    config_set(cfg, "split-separator-limit", "0.0");
    config_set(cfg, "split-separator-auto-limit", "0.0");

    PaneRect pane, tp;
    config_set(cfg, "split-separator", "1.0");
    split_rects(render_split(window_render(win)), &areas, &pane, &tp);
    expect(pane.w == w - 1 && tp.w == 1, "ratio 1.0 gives panes %d and %d px", pane.w, tp.w);
    expect(split_separator_grab(render_split(window_render(win)), w - 1, bottom / 2),
           "the separator cannot be grabbed at the right edge of the area");

    config_set(cfg, "split-separator", "0.0");
    split_rects(render_split(window_render(win)), &areas, &pane, &tp);
    expect(pane.w == 1 && tp.w == w - 1, "ratio 0.0 gives panes %d and %d px", pane.w, tp.w);
    expect(split_separator_grab(render_split(window_render(win)), 0, bottom / 2),
           "the separator cannot be grabbed at the left edge of the area");

    /* Auto positioning reaches the same ends: pair.png is 4:3 in a 4:3 area, so
     * the ideal ratio is 1.0 and the guard leaves one pixel for the description. */
    split_separator_auto(render_split(window_render(win)));
    expect(dabs(cfg->split_separator - (double)(w - 1) / w) < 1e-6,
           "the auto position with no limit is %g, not %g",
           cfg->split_separator, (double)(w - 1) / w);

    config_set(cfg, "split-layout", "top-bottom");
    config_set(cfg, "split-separator", "1.0");
    expect(split_separator_grab(render_split(window_render(win)), w / 2, bottom - 1),
           "the separator cannot be grabbed at the bottom edge of the area");
    config_set(cfg, "split-separator", "0.0");
    expect(split_separator_grab(render_split(window_render(win)), w / 2, 0),
           "the separator cannot be grabbed at the top edge of the area");

    config_set(cfg, "split-layout", "left-right");
    config_set(cfg, "split-separator", "0.5");
    config_set(cfg, "split-separator-limit", "0.1");
    config_set(cfg, "split-separator-auto-limit", "0.2");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.40 */

/* The band's edge moves the display area, and every layout's panes start at that
 * edge: the text pane on screen sits exactly where the layout puts it. */
static void t11_40_panes_follow_the_bar_position(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "always");
    window_set_size(win, 800, 600);

    static const char* positions[] = { "bottom", "top", "left", "right" };
    static const char* layouts[]   = { "left-right", "right-left", "top-bottom", "bottom-top" };

    for (size_t p = 0; p < countof(positions); ++p) {
        config_set(cfg, "bar-position", positions[p]);
        Frame* f = load_unit(win, "pair.png", "pair.txt");

        BarAreas areas;
        test_client_areas(win, &areas);

        for (size_t l = 0; l < countof(layouts); ++l) {
            config_set(cfg, "split-layout", layouts[l]);
            ui_invalidate(window_render(win));
            test_input_pump(win);

            PaneRect media, text;
            expect(split_rects(render_split(window_render(win)), &areas, &media, &text),
                   "%s/%s: no panes", positions[p], layouts[l]);
            expect(media.x >= areas.display.left && media.y >= areas.display.top &&
                   media.x + media.w <= areas.display.right && media.y + media.h <= areas.display.bottom,
                   "%s/%s: the media pane (%d,%d %dx%d) leaves the display area (%d,%d)-(%d,%d)",
                   positions[p], layouts[l], media.x, media.y, media.w, media.h,
                   areas.display.left, areas.display.top, areas.display.right, areas.display.bottom);
            expect(text.x >= areas.display.left && text.y >= areas.display.top &&
                   text.x + text.w <= areas.display.right && text.y + text.h <= areas.display.bottom,
                   "%s/%s: the text pane (%d,%d %dx%d) leaves the display area (%d,%d)-(%d,%d)",
                   positions[p], layouts[l], text.x, text.y, text.w, text.h,
                   areas.display.left, areas.display.top, areas.display.right, areas.display.bottom);

            int px, py, pw, ph;
            expect(pane_rect(win, &px, &py, &pw, &ph), "%s/%s: the pane's geometry cannot be read",
                   positions[p], layouts[l]);
            expect(px == text.x && py == text.y && pw == text.w && ph == text.h,
                   "%s/%s: the pane is at (%d,%d) %dx%d, the layout says (%d,%d) %dx%d",
                   positions[p], layouts[l], px, py, pw, ph, text.x, text.y, text.w, text.h);
        }

        test_frame_free(f);
    }
}

/* -------------------------------------------------------------- T11.41 */

/* The double click's second press grabs the separator; positioning ends that
 * grab, so a pointer move between the press and its release does not drag the
 * separator back to the point the click landed on. */
static void t11_41_positioning_ends_the_grab(Window* win)
{
    require_fixture_tallpair_png();
    require_fixture_tallpair_txt();
    Config* cfg = window_config(win);
    window_set_size(win, 800, 600);
    config_set(cfg, "split-layout", "left-right");
    config_set(cfg, "split-separator", "0.5");

    Frame* f = load_unit(win, "tallpair.png", "tallpair.txt");

    BarAreas areas;
    int w, bottom;
    display_area(win, &areas, &w, &bottom);
    int b = areas.display.left + (int)(0.5 * w + 0.5);
    int cy = bottom / 2;
    HWND hwnd = window_handle(win);

    /* One real double click: the second press arrives as WM_LBUTTONDBLCLK, and
     * the pointer reports a move before the release. */
    gle_warnif(!app_PostMessageW(test_app(), hwnd, WM_LBUTTONDOWN,   MK_LBUTTON, MAKELONG(b, cy)));
    gle_warnif(!app_PostMessageW(test_app(), hwnd, WM_LBUTTONUP,     0,          MAKELONG(b, cy)));
    gle_warnif(!app_PostMessageW(test_app(), hwnd, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELONG(b, cy)));
    gle_warnif(!app_PostMessageW(test_app(), hwnd, WM_MOUSEMOVE,     MK_LBUTTON, MAKELONG(b, cy)));
    gle_warnif(!app_PostMessageW(test_app(), hwnd, WM_LBUTTONUP,     0,          MAKELONG(b, cy)));
    test_input_pump(win);

    int want = (int)((double)bottom * 900 / 1200 + 0.5);
    expect(dabs(cfg->split_separator - (double)want / w) < 1e-4,
           "the move after the double click left the separator at %g, not %g",
           cfg->split_separator, (double)want / w);
    PaneRect pane, tp;
    expect(split_rects(render_split(window_render(win)), &areas, &pane, &tp),
           "the unit produced no panes");
    expect(pane.w == want, "the media pane is %d px wide, not %d", pane.w, want);

    expect(!test_input_separator_drag(win), "the separator is still held after the release");

    test_frame_free(f);
}

const Test phase11_split_tests[] = {
    REAL_INTEGRATION_TEST("T11.13", "a media and its .txt are one unit", t11_13_a_pair_is_one_unit),
    REAL_INTEGRATION_TEST("T11.14", "names that do not pair",            t11_14_names_that_do_not_pair),
    REAL_INTEGRATION_TEST("T11.15", "the split waits for the neighbour", t11_15_split_waits_for_the_neighbour),
    REAL_INTEGRATION_TEST("T11.16", "five layouts, two panes",           t11_16_the_five_layouts),
    REAL_INTEGRATION_TEST("T11.17", "the separator is draggable",        t11_17_the_separator_is_draggable),
    REAL_INTEGRATION_TEST("T11.18", "the pair is one navigation step",   t11_18_the_pair_is_one_step),
    REAL_INTEGRATION_TEST("T11.19", "a long line wraps",                 t11_19_a_long_line_wraps),
    REAL_INTEGRATION_TEST("T11.20", "scrolling a long description",      t11_20_scrolling_a_long_document),
    REAL_INTEGRATION_TEST("T11.21", "the number margin grows",           t11_21_the_number_margin_grows),
    REAL_INTEGRATION_TEST("T11.22", "the caret line is highlighted",     t11_22_the_current_line_is_highlighted),
    REAL_INTEGRATION_TEST("T11.24", "zoom stays inside the media pane",  t11_24_zoom_stays_in_the_media_pane),
    REAL_INTEGRATION_TEST("T11.25", "a press on the media frees the pane", t11_25_a_media_click_clears_the_pane_focus),
    REAL_INTEGRATION_TEST("T11.26", "the separator shows a resize cursor", t11_26_the_separator_shows_the_resize_cursor),
    REAL_INTEGRATION_TEST("T11.27", "the layout none keeps files apart",  t11_27_none_layout_keeps_the_files_apart),
    REAL_INTEGRATION_TEST("T11.28", "the description is read first",      t11_28_the_description_is_read_first),
    REAL_INTEGRATION_TEST("T11.29", "the pattern picks the description",  t11_29_the_pattern_decides_the_description),
    REAL_INTEGRATION_TEST("T11.30", "a .md is read as text",              t11_30_a_markdown_file_is_text),
    REAL_INTEGRATION_TEST("T11.37", "a double click on the separator positions it", t11_37_a_double_click_on_the_separator_positions_it),
    REAL_INTEGRATION_TEST("T11.38", "auto positioning follows the layout",  t11_38_auto_positioning_follows_the_layout),
    REAL_INTEGRATION_TEST("T11.39", "the separator limits hold it back",    t11_39_the_limits_hold_the_separator_back),
    REAL_INTEGRATION_TEST("T11.40", "the panes follow the bar's edge",       t11_40_panes_follow_the_bar_position),
    REAL_INTEGRATION_TEST("T11.41", "positioning ends the separator grab",   t11_41_positioning_ends_the_grab),
    TEST_TABLE_END
};
