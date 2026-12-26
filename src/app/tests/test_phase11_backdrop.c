#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "fixtures_video.h"
#include "test_phase11_split.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../video.h"
#include "../config.h"
#include "../vieworder.h"
#include "../loaderthread.h"
#include "../split.h"
#include "../transform.h"
#include "../textview.h"
#include "../ui_bar.h"
#include "../util.h"

#include <string.h>

/* --------------------------------------------------------------------------
   Phase 11, part 3: the panes of a unit and the media objects that hold them
   while a side of the new unit is still decoding.
   -------------------------------------------------------------------------- */

/* The display area: the client area beside the control bar. */
static void display_area(Window* win, BarAreas* areas, int* w, int* bottom)
{
    test_client_areas(win, areas);
    *w = areas->display.right - areas->display.left;
    *bottom = areas->display.bottom;
}

/* Pixels in the rectangle (x0,y0)-(x1,y1) that are not the display background:
   how many, and their bounding box. */
static bool ink_box(const Frame* f, int x0, int y0, int x1, int y1,
                    int* left, int* top, int* right, int* bottom, int* count)
{
    const Config* cfg = app_config(test_app());
    int n = 0;

    *left = x1; *top = y1; *right = x0 - 1; *bottom = y0 - 1;
    if (!f || x0 < 0 || y0 < 0 || x1 > f->w || y1 > f->h || x0 >= x1 || y0 >= y1)
        return false;

    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            pixel_bgra px = f->bgra[(size_t)y * (size_t)f->w + (size_t)x];
            if (pixel_bgra_ascolor(px) == cfg->display_bg)
                continue;
            ++n;
            if (x < *left)   *left = x;
            if (x > *right)  *right = x;
            if (y < *top)    *top = y;
            if (y > *bottom) *bottom = y;
        }
    *count = n;
    return true;
}

/* Pixels of the text colour inside a rectangle: the "Loading..." glyphs. */
static int text_ink(const Frame* f, int x0, int y0, int x1, int y1)
{
    const Config* cfg = app_config(test_app());
    int n = 0;

    if (!f || x0 < 0 || y0 < 0 || x1 > f->w || y1 > f->h) return 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            pixel_bgra px = f->bgra[(size_t)y * (size_t)f->w + (size_t)x];
            if (pixel_bgra_ascolor(px) == cfg->text_fg) ++n;
        }
    return n;
}

/* The glyph box "Loading..." occupies when centred in a pane. */
static bool loading_box(Window* win, int pane_w, int pane_h, int* x, int* y, int* w, int* h)
{
    static const wchar_t text[] = L"Loading...";
    SIZE ext;
    HDC dc = CreateCompatibleDC(NULL);

    *x = 0; *y = 0; *w = 0; *h = 0;
    if (!dc) return false;
    gle_warnif(SelectObject(dc, render_text_font(window_render(win))) == HGDI_ERROR);
    if (!GetTextExtentPoint32W(dc, text, (int)wcslen(text), &ext)) { gle_warnif(!DeleteDC(dc)); return false; }
    gle_warnif(!DeleteDC(dc));

    *w = ext.cx;
    *h = ext.cy;
    *x = (pane_w - ext.cx) / 2;
    *y = (pane_h - ext.cy) / 2;
    return true;
}

/* -------------------------------------------------------------- T11.33 */

/* Navigating to a unit whose media is still decoding: the description of the new
   unit is already on screen, the media pane still holds the media of the unit
   before it and carries the loading text of the decoding one. */
static void t11_33_a_decoding_side_keeps_the_media_pane(Window* win)
{
    require_fixture_media1200x600_ppm();
    require_fixture_media1200x600_txt();
    require_fixture_pair_png();
    require_fixture_pair_txt();
    char* fast_media = fixture_path("pair.png");
    char* fast_text  = fixture_path("pair.txt");
    char* slow_media = fixture_path("media1200x600.ppm");
    char* slow_text  = fixture_path("media1200x600.txt");
    const char* order[4] = { fast_media, fast_text, slow_media, slow_text };

    window_set_size(win, 800, 600);
    vo_seed(window_view_order(win), order, 4, fast_media);
    render_show(window_render(win), fast_media);
    expect(test_render_wait_idle(window_render(win), 2000), "the first unit never came up");
    ui_invalidate(window_render(win));
    Frame* before = test_frame_capture(win, window_render(win));

    test_loader_hold_upcoming(true);
    render_show(window_render(win), slow_media);
    LoaderThread* slow = media_loader(split_side_a(render_split(window_render(win))));
    expect(slow != NULL, "the new media side has no loader: %s", util_last_error());
    expect(test_loader_wait_overlay(slow, 2000), "the held decode never armed the overlay");

    LoaderThread* new_text = media_loader(split_side_b(render_split(window_render(win))));
    test_loader_release(new_text);
    expect(test_media_wait_loaded(split_side_b(render_split(window_render(win))), 2000),
           "the new description never came up");
    ui_invalidate(window_render(win));

    expect(split_active(render_split(window_render(win))), "the new unit is not a pair: %s",
           test_split_side_b_error(render_split(window_render(win))));

    /* The media pane belongs to the decoding side but is painted by the unit
       the cursor left. */
    Media* held = split_shown_a(render_split(window_render(win)));
    expect(held != NULL && held != split_side_a(render_split(window_render(win))),
           "the media pane holds nothing while its own side is decoding");
    expect(strcmp(media_current_path(held), fast_media) == 0,
           "the media pane shows \"%s\", not the media it replaced", media_current_path(held));

    /* The new description is on screen next to it. */
    expect(split_shown_b(render_split(window_render(win))) == split_side_b(render_split(window_render(win))),
           "the text pane did not take the new description");
    expect(render_textview(window_render(win)) == media_textview(split_side_b(render_split(window_render(win)))),
           "the pane on screen is not the new description");

    BarAreas areas;
    int w, bottom;
    display_area(win, &areas, &w, &bottom);
    PaneRect pane, text;
    expect(split_rects(render_split(window_render(win)), &areas, &pane, &text), "the unit produced no panes");

    int tx, ty, tw, th;
    expect(loading_box(win, pane.w, pane.h, &tx, &ty, &tw, &th), "the loading text cannot be measured");

    ui_invalidate(window_render(win));
    Frame* after = test_frame_capture(win, window_render(win));
    int box_x = pane.x + tx, box_y = pane.y + ty;
    int now = text_ink(after, box_x, box_y, box_x + tw, box_y + th);
    int was = text_ink(before, box_x, box_y, box_x + tw, box_y + th);
    expect(now > was, "no loading text was drawn over the media the pane still holds");
    if (test_failure_count())
        test_failure_image(after, box_x, box_y, box_x + tw - 1, box_y + th - 1, -1, -1);

    int rx0, ry0, rx1, ry1;
    test_media_display_rect(held, &rx0, &ry0, &rx1, &ry1);
    expect(rx1 > rx0 && ry1 > ry0, "the media the pane holds covers nothing on screen");
    expect(rx0 >= pane.x && rx1 <= pane.x + pane.w &&
           ry0 >= pane.y && ry1 <= pane.y + pane.h,
           "the picture in the media pane lies outside the pane");

    test_frame_free(before);
    test_frame_free(after);
    test_loader_release(slow);
    free(fast_media); free(fast_text); free(slow_media); free(slow_text);
}

/* -------------------------------------------------------------- T11.34 */

/* The loading text of a decoding side stays in the pane its media has not
   reached, through a pan, and goes as soon as that media is on screen. */
static void t11_34_the_loading_text_survives_a_pan(Window* win)
{
    require_fixture_media1200x600_ppm();
    require_fixture_media1200x600_txt();
    require_fixture_pair_png();
    require_fixture_pair_txt();
    char* fast_media = fixture_path("pair.png");
    char* fast_text  = fixture_path("pair.txt");
    char* slow_media = fixture_path("media1200x600.ppm");
    char* slow_text  = fixture_path("media1200x600.txt");
    const char* order[4] = { fast_media, fast_text, slow_media, slow_text };

    window_set_size(win, 800, 600);
    vo_seed(window_view_order(win), order, 4, fast_media);
    render_show(window_render(win), fast_media);
    expect(test_render_wait_idle(window_render(win), 2000), "the first unit never came up");

    test_loader_hold_upcoming(true);
    render_show(window_render(win), slow_media);
    LoaderThread* slow = media_loader(split_side_a(render_split(window_render(win))));
    expect(test_loader_wait_overlay(slow, 2000), "the held decode never armed the overlay");
    test_loader_release(media_loader(split_side_b(render_split(window_render(win)))));

    BarAreas areas;
    int w, bottom;
    display_area(win, &areas, &w, &bottom);
    PaneRect pane, text;
    split_rects(render_split(window_render(win)), &areas, &pane, &text);

    int tx, ty, tw, th;
    expect(loading_box(win, pane.w, pane.h, &tx, &ty, &tw, &th), "the loading text cannot be measured");

    /* Pan the picture the pane holds: the loading text stays. */
    transform_pan(media_view(render_media(window_render(win))), pane.w / 3, pane.h / 3);
    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    int box_x = pane.x + tx, box_y = pane.y + ty;
    expect_region_colour_count(f, box_x, box_y, box_x + tw - 1, box_y + th - 1,
                               color_bgr_aspixel(app_config(test_app())->text_fg, 255),
                               0, 1, 1000000,
                               "the loading text vanished when the pane was panned");

    /* The media arrives: its own pixels replace the backdrop and the text. */
    test_loader_release(slow);
    expect(test_loader_wait_terminal(slow, 4000), "the held decode never finished");
    while (test_loader_pending_stages(slow) > 0) media_poll(split_side_a(render_split(window_render(win))));
    expect(!media_overlay_wanted(split_side_a(render_split(window_render(win)))),
           "the media still asks for the loading text once it is on screen");

    ui_invalidate(window_render(win));
    Frame* g = test_frame_capture(win, window_render(win));
    int left, top, right, lower, count;
    expect(ink_box(g, pane.x, pane.y, pane.x + pane.w, pane.y + pane.h,
                   &left, &top, &right, &lower, &count), "the media pane is off screen");
    expect(right - left + 1 >= pane.w, "the media spans columns %d..%d, less than its pane",
           left, right);
    if (test_failure_count())
        test_failure_image(g, pane.x, pane.y, pane.x + pane.w - 1, pane.y + pane.h - 1,
                           left, top);

    test_frame_free(f);
    test_frame_free(g);
    free(fast_media); free(fast_text); free(slow_media); free(slow_text);
}

/* -------------------------------------------------------------- T11.35 */

/* A unit with no side B has no text pane: the description of the unit before it
   is released with its pane, while the media pane keeps the picture the cursor
   left behind until the new one is ready. */
static void t11_35_a_unit_without_side_b_has_no_text_pane(Window* win)
{
    require_fixture_media1200x600_ppm();
    require_fixture_pair_png();
    require_fixture_pair_txt();
    char* fast_media = fixture_path("pair.png");
    char* fast_text  = fixture_path("pair.txt");
    char* slow_media = fixture_path("media1200x600.ppm");
    const char* order[3] = { fast_media, fast_text, slow_media };

    window_set_size(win, 800, 600);
    vo_seed(window_view_order(win), order, 3, fast_media);
    render_show(window_render(win), fast_media);
    expect(test_render_wait_idle(window_render(win), 2000), "the first unit never came up");
    expect(split_active(render_split(window_render(win))), "the first unit is not a pair");

    test_loader_hold_upcoming(true);
    render_show(window_render(win), slow_media);
    LoaderThread* slow = media_loader(split_side_a(render_split(window_render(win))));
    expect(test_loader_wait_overlay(slow, 2000), "the held decode never armed the overlay");

    expect(split_side_b(render_split(window_render(win))) == NULL, "a unit with no partner has a side B");
    expect(split_shown_b(render_split(window_render(win))) == NULL, "the text pane still holds the previous description");
    expect(render_textview(window_render(win)) == NULL, "the pane of the released side is still open");

    Media* held = split_shown_a(render_split(window_render(win)));
    expect(held != NULL && held != split_side_a(render_split(window_render(win))),
           "the media pane does not hold the picture the cursor left");
    expect(strcmp(media_current_path(held), fast_media) == 0,
           "the media pane shows \"%s\"", media_current_path(held));

    BarAreas areas;
    int w, bottom;
    display_area(win, &areas, &w, &bottom);
    PaneRect pane, text;
    split_rects(render_split(window_render(win)), &areas, &pane, &text);
    expect(pane.w == w && pane.h == bottom, "the media pane is (%d,%d) %dx%d, not the whole area",
           pane.x, pane.y, pane.w, pane.h);

    /* The decode finishes: its backdrop goes with it. */
    test_loader_release(slow);
    expect(test_loader_wait_terminal(slow, 4000), "the held decode never finished");
    while (test_loader_pending_stages(slow) > 0) media_poll(split_side_a(render_split(window_render(win))));
    ui_invalidate(window_render(win));
    expect(render_media(window_render(win)) == split_side_a(render_split(window_render(win))),
           "the pane still belongs to the unit before it");
    expect(test_split_has_no_backdrop(render_split(window_render(win))),
           "a backdrop outlived the pane it was holding");

    free(fast_media); free(fast_text); free(slow_media);
}

/* -------------------------------------------------------------- T11.36 */

/* A media side that is a video with no cached picture: the pane still paints the
   media the cursor left behind, yet the frame boundary belongs to the video. Its
   clock runs behind the backdrop, the frames come off the decoder, and the first
   one takes the pane. */
static void t11_36_a_decoding_video_is_paced_by_its_own_clock(Window* win)
{
    require_fixture_pair_png();
    require_fixture_video_av_mkv();
    Config* cfg = window_config(win);
    Render* r = window_render(win);
    config_set(cfg, "video-decode-ahead", "60000");   /* the whole fixture decodes at once */

    char* held_path = fixture_path("pair.png");
    char* video     = fixture_path("video_av.mkv");
    const char* order[2] = { held_path, video };

    window_set_size(win, 400, 300);
    vo_seed(window_view_order(win), order, 2, held_path);
    expect(test_render_load(r, held_path), "the first media never came up");
    ui_invalidate(r);

    Media* held = render_media(r);
    expect(held != NULL && media_has_pixels(held), "the picture is not on screen");

    render_show(r, video);
    Media* item = split_side_a(render_split(r));
    expect(item != NULL, "the video produced no item: %s", util_last_error());
    if (!item) { free(held_path); free(video); return; }

    expect(test_loader_wait_terminal(media_loader(item), 8000),
           "the video decode never came to rest: %s", media_error_text(item));
    Video* movie = media_video(item);
    expect(movie != NULL, "the video item carries no decoder: %s", media_error_text(item));
    if (!movie) { free(held_path); free(video); return; }

    /* Nothing of the video has reached the screen: the pane keeps the picture. */
    expect(!media_item_present(item), "a video with no picture and no frame counts as shown");
    expect(render_media(r) == held, "the pane dropped the picture the video replaced");

    /* The timing belongs to the video, not to the backdrop holding the pane. */
    expect(media_playing(item), "autoplay did not start the video behind the backdrop");
    expect(render_paced_media(r) == item, "the frame boundary paced the backdrop, not the video");
    expect(!media_playing(held), "the backdrop was paced while the video waited");

    /* One boundary: the hold is armed, the frame the position reached takes the
       pane. The sink opens with that harvest and its clock starts at the first
       sample of the file, so the picture is held to the start of the run. */
    media_tick(item, 100);
    expect(test_video_wait_lookahead(movie, 900), "the decoder fell behind at position %d ms",
           video_position_ms(movie));
    render_poll(r);
    ui_invalidate(r);
    expect(render_paced_media(r) == item, "the video on screen is not the paced item");
    expect(render_media(r) == item, "the pane still shows the picture the video replaced");

    int x0, y0, x1, y1;
    test_media_display_rect(item, &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0, "the frame in the pane has no part on screen");
    int fr, fg, fb;
    fixture_frame_colour(0, &fr, &fg, &fb);
    Frame* f = test_frame_capture(win, r);
    expect_region_is(f, x0, y0, x1 - 1, y1 - 1, pixel_bgra_of(fb, fg, fr, 255), "the video frame in the pane");
    test_frame_free(f);

    config_set(cfg, "video-decode-ahead", "250");
    free(held_path);
    free(video);
}

const Test phase11_backdrop_tests[] = {
    REAL_INTEGRATION_TEST("T11.33", "a decoding side keeps the media pane it replaced",        t11_33_a_decoding_side_keeps_the_media_pane),
    REAL_INTEGRATION_TEST("T11.34", "the loading text survives a pan and ends with the media", t11_34_the_loading_text_survives_a_pan),
    REAL_INTEGRATION_TEST("T11.35", "a unit without side B has no text pane",                  t11_35_a_unit_without_side_b_has_no_text_pane),
    INTEGRATION_TEST("T11.36", "a video behind the backdrop is paced by its own clock",    t11_36_a_decoding_video_is_paced_by_its_own_clock),
    TEST_TABLE_END
};
