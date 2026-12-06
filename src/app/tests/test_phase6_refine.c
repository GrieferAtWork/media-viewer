#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"

#include "../media.h"
#include "../media_refine.h"
#include "../config.h"
#include "../input.h"
#include "../transform.h"
#include "../scale.h"
#include "../window.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../image.h"
#include "../util.h"

#include <stdlib.h>

/* --------------------------------------------------------------------------
   Phase 6, the refinement passes: a linear downsample is painted with nearest
   samples and finished row by row, destination cells are cached so a pan
   samples only the cells that were off screen, and the outstanding work is
   clipped or cancelled when the view changes.
   -------------------------------------------------------------------------- */

/* A 100x50 media at 4/5 zoom is an 80x40 downsample in a 640x480 area. */
static Frame* downsample_scene(Window* win)
{
    Frame* f = test_scene(win, "media100x50.ppm", 640, 480);
    config_set("zoom-step", "1");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);          /* 32/5 */
    test_press(win, CMD_ZOOM_OUT, 3);                /* 32/5 -> 16/5 -> 8/5 -> 4/5 */
    ui_invalidate(window_render(win));
    return f;
}

/* --------------------------------- T6.20 nearest first, then the exact average */

static void t6_20_refine_after_nearest_body(Window* win)
{
    /* The counters are cumulative over the run, so every check is a delta. */
    int rows0 = test_render_refine_rows(window_render(win)), cells0 = test_render_refine_cells(window_render(win));
    int aborts0 = test_render_refine_aborts(window_render(win));

    Frame* f = downsample_scene(win);

    long long n, d;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 4 && d == 5, "the view is at %lld/%lld, expected 4/5", n, d);

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 80 && y1 - y0 == 40, "the media is displayed as %dx%d",
           x1 - x0, y1 - y0);

    expect(test_render_refine_rows(window_render(win)) == rows0 + 40,
           "the refinement sampled %d of the 40 visible rows",
           test_render_refine_rows(window_render(win)) - rows0);
    expect(test_render_refine_cells(window_render(win)) == cells0 + 80 * 40,
           "the refinement sampled %d cells, expected %d",
           test_render_refine_cells(window_render(win)) - cells0, 80 * 40);

    rows0 = test_render_refine_rows(window_render(win));
    cells0 = test_render_refine_cells(window_render(win));
    aborts0 = test_render_refine_aborts(window_render(win));

    /* Input is waiting, so the pass stops at its first row. */
    PostMessageW(window_handle(win), WM_MOUSEMOVE, 0, MAKELONG(10, 10));
    ui_invalidate(window_render(win));

    expect(test_render_refine_aborts(window_render(win)) == aborts0 + 1,
           "pending input stopped the refinement %d times instead of once",
           test_render_refine_aborts(window_render(win)) - aborts0);
    expect(test_render_refine_rows(window_render(win)) == rows0,
           "the refinement published %d rows while input was waiting",
           test_render_refine_rows(window_render(win)) - rows0);

    /* Every cell of this view is sampled already, so the repaint is exact. */
    Frame* g = test_frame_capture(win, window_render(win));
    expect_region_is(g, x0, y0, x0, y0, 49, 43, 69, 255,
                     "a view whose cells are all sampled shows the exact averages");
    test_frame_free(g);

    test_input_pump(win);
    expect(test_render_refine_cells(window_render(win)) == cells0,
           "the empty pass resampled %d cells", test_render_refine_cells(window_render(win)) - cells0);

    /* A new zoom builds a new cell grid: the picture starts with the nearest
       source pixels and the exact averages follow row by row. */
    PostMessageW(window_handle(win), WM_MOUSEMOVE, 0, MAKELONG(12, 12));
    test_press(win, CMD_ZOOM_OUT, 1);                    /* 4/5 -> 2/5: 40x20, pass stops */

    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 40 && y1 - y0 == 20, "the zoomed-out view is %dx%d",
           x1 - x0, y1 - y0);

    /* A cell reads the source pixel at its centre: destination (0,0) samples
       source (1,1), destination (1,1) samples (3,3). */
    int sr, sg, sb, sa;
    g = test_frame_capture(win, window_render(win));
    fixture_expected_pixel(13, 1, 1, &sr, &sg, &sb, &sa);
    expect_region_is(g, x0, y0, x0, y0, sr, sg, sb, sa,
                     "the fast pass shows the source pixel at the cell centre");
    fixture_expected_pixel(13, 3, 3, &sr, &sg, &sb, &sa);
    expect_region_is(g, x0 + 1, y0 + 1, x0 + 1, y0 + 1, sr, sg, sb, sa,
                     "the fast pass shows the source pixel at the cell centre");
    test_frame_free(g);

    test_input_pump(win);                              /* nothing queued: the pass finishes */
    g = test_frame_capture(win, window_render(win));
    expect(test_render_refine_rows(window_render(win)) >= rows0 + 20,
           "the refinement of the 40x20 view sampled only %d rows",
           test_render_refine_rows(window_render(win)) - rows0);

    /* Destination (0,0) covers source columns 0,1,2 with weights 40,40,20 and
       rows 0,1,2 with weights 20,20,10. */
    const int wx[3] = { 40, 40, 20 }, wy[3] = { 20, 20, 10 };
    long long num[3] = { 0, 0, 0 };
    for (int sy = 0; sy < 3; ++sy)
        for (int sx = 0; sx < 3; ++sx) {
            int r, gr, gb, ga;
            fixture_expected_pixel(13, sx, sy, &r, &gr, &gb, &ga);
            long long w = (long long)wx[sx] * wy[sy];
            num[0] += w * r; num[1] += w * gr; num[2] += w * gb;
        }
    long long tot = 100 * 50;
    expect_region_is(g, x0, y0, x0, y0,
                     (int)((num[0] + tot / 2) / tot),
                     (int)((num[1] + tot / 2) / tot),
                     (int)((num[2] + tot / 2) / tot), 255,
                     "the refined pixel is the exact area average");
    test_frame_free(g);

    /* A nearest downsample is already exact: nothing is left to refine. */
    rows0 = test_render_refine_rows(window_render(win));
    config_set("downscale-image", "nearest");
    ui_invalidate(window_render(win));
    expect(test_render_refine_rows(window_render(win)) == rows0,
           "a nearest downsample scheduled %d refinement rows",
           test_render_refine_rows(window_render(win)) - rows0);

    test_close_scene(win, f);
}

static void t6_20_refine_after_nearest(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_20_refine_after_nearest_body(win);
    window_destroy(win);
}

/* ---------------------- T6.21 input during refinement restarts the render */

static void t6_21_refine_restart_on_pan_body(Window* win)
{
    Frame* f = downsample_scene(win);

    HWND hwnd = window_handle(win);
    int rows0 = test_render_refine_rows(window_render(win)), aborts0 = test_render_refine_aborts(window_render(win));
    int cells0 = test_render_refine_cells(window_render(win));

    PostMessageW(hwnd, WM_LBUTTONDOWN, 0, MAKELONG(300, 230));
    test_input_pump(win);                                        /* the drag is underway */
    PostMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELONG(310, 230));   /* waiting, unhandled */

    MediaRect before = test_display_rect(win);
    ui_invalidate(window_render(win));                                    /* repaint, refinement stops */
    expect(test_render_refine_aborts(window_render(win)) == aborts0 + 1,
           "the drag did not interrupt the refinement");
    expect(test_render_refine_rows(window_render(win)) == rows0, "rows %d..%d were refined during the drag",
           rows0, test_render_refine_rows(window_render(win)));

    test_input_pump(win);                                        /* the pointer move pans */
    MediaRect after = test_display_rect(win);
    expect(after.x0 - before.x0 == 10 && after.y0 == before.y0,
           "the pending drag moved the view by (10,0), got (%d,%d)",
           after.x0 - before.x0, after.y0 - before.y0);

    /* The media is fully on screen before and after the pan, so every cell of
       the view was sampled already: the restarted pass has nothing to do. */
    expect(test_render_refine_cells(window_render(win)) == cells0,
           "the pan resampled %d cells", test_render_refine_cells(window_render(win)) - cells0);

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    Frame* g = test_frame_capture(win, window_render(win));
    expect_region_is(g, x0, y0, x0, y0, 49, 43, 69, 255,
                     "the panned view is the exact picture");

    PostMessageW(hwnd, WM_LBUTTONUP, 0, MAKELONG(310, 230));
    test_input_pump(win);
    test_frame_free(g);
    test_close_scene(win, f);
}

static void t6_21_refine_restart_on_pan(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_21_refine_restart_on_pan_body(win);
    window_destroy(win);
}

/* ---------------------- T6.22 a large downsample: nearest, then the average */

static void t6_22_large_downsample_refines_body(Window* win)
{
    int rows0 = test_render_refine_rows(window_render(win)), cells0 = test_render_refine_cells(window_render(win));
    int aborts0 = test_render_refine_aborts(window_render(win));

    Frame* f = test_scene(win, "media1200x600.ppm", 640, 480);

    /* Input is already queued when the 640x320 (Fit, 8/15) view is composited,
       so the pass stops after the nearest samples have been painted. */
    PostMessageW(window_handle(win), WM_MOUSEMOVE, 0, MAKELONG(5, 5));
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    ui_invalidate(window_render(win));

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 640 && y1 - y0 == 320, "the 1200x600 media fits as %dx%d",
           x1 - x0, y1 - y0);

    expect(test_render_refine_aborts(window_render(win)) == aborts0 + 1,
           "the pending pointer move did not stop the pass");
    expect(test_render_refine_rows(window_render(win)) == rows0,
           "the pass published %d rows while input waited",
           test_render_refine_rows(window_render(win)) - rows0);

    /* Destination (0,0) covers source columns 0,1 with weights 640,560 and
       rows 0,1 with weights 320,280: the exact average of the four pixels. */
    const int wx[2] = { 640, 560 }, wy[2] = { 320, 280 };
    long long num[3] = { 0, 0, 0 };
    for (int sy = 0; sy < 2; ++sy)
        for (int sx = 0; sx < 2; ++sx) {
            int r, g, b, a;
            fixture_expected_pixel(9, sx, sy, &r, &g, &b, &a);
            long long w = (long long)wx[sx] * wy[sy];
            num[0] += w * r; num[1] += w * g; num[2] += w * b;
        }
    long long tot = 1200 * 600;
    int er = (int)((num[0] + tot / 2) / tot);
    int eg = (int)((num[1] + tot / 2) / tot);
    int eb = (int)((num[2] + tot / 2) / tot);

    Frame* g = test_frame_capture(win, window_render(win));
    expect_region_is(g, x0, y0, x0, y0, 43, 27, 45, 255,
                     "the fast pass shows the nearest source pixel");

    /* The finished picture arrives as one frame, never row by row. */
    int commits0 = test_render_commit_count(window_render(win)), blits0 = test_render_blit_count(window_render(win));
    test_input_pump(win);                                   /* no repaint: the pass resumes */
    expect(test_render_commit_count(window_render(win)) == commits0 + 1,
           "the finished refinement published %d frames",
           test_render_commit_count(window_render(win)) - commits0);
    expect(test_render_blit_count(window_render(win)) == blits0 + 1,
           "the finished refinement reached the window %d times",
           test_render_blit_count(window_render(win)) - blits0);

    test_frame_free(g);
    g = test_frame_capture(win, window_render(win));
    expect(test_render_refine_rows(window_render(win)) >= rows0 + 320,
           "the resumed refinement sampled only %d rows",
           test_render_refine_rows(window_render(win)) - rows0);
    expect_region_is(g, x0, y0, x0, y0, er, eg, eb, 255,
                     "the refined pixel is the exact area average");

    test_frame_free(g);
    test_close_scene(win, f);
}

static void t6_22_large_downsample_refines(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_22_large_downsample_refines_body(win);
    window_destroy(win);
}

/* ------------------------------- T6.24 panning reuses the sampled cells */

static void t6_24_pan_reuses_cells_body(Window* win)
{
    int cells0 = test_render_refine_cells(window_render(win));

    Frame* f = test_scene(win, "media1200x600.ppm", 640, 480);
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);                   /* 8/15 */
    test_press(win, CMD_ZOOM_IN, 1);                          /* 44/75 -> 704x352 */

    MediaRect view = test_display_rect(win);
    expect(view.dw == 704 && view.dh == 352, "the media displays as %dx%d, expected 704x352",
           view.dw, view.dh);

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    int rows = y1 - y0;
    expect(test_render_refine_cells(window_render(win)) == cells0 + (x1 - x0) * rows,
           "the first view sampled %d cells, expected %d",
           test_render_refine_cells(window_render(win)) - cells0, (x1 - x0) * rows);
    cells0 = test_render_refine_cells(window_render(win));

    Frame* g0 = test_frame_capture(win, window_render(win));

    transform_pan(media_view(render_media(window_render(win))), 100, 0);                          /* the media slides right */
    ui_invalidate(window_render(win));

    MediaRect after = test_display_rect(win);
    expect(after.x0 - view.x0 == 100, "the pan moved the media by %d px",
           after.x0 - view.x0);

    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    int revealed = test_render_refine_cells(window_render(win)) - cells0;

    /* Destination columns that were off-screen and are now on it. */
    int before_first = view.x0 < 0 ? -view.x0 : 0;
    int after_first  = after.x0 < 0 ? -after.x0 : 0;
    int new_columns  = before_first - after_first;
    expect(new_columns == 32, "%d columns came into view, expected 32", new_columns);
    expect(revealed == new_columns * rows,
           "the pan sampled %d cells, expected the %d newly visible columns x %d rows",
           revealed, new_columns, rows);

    Frame* g1 = test_frame_capture(win, window_render(win));

    /* A cell the pan carried over is the same picture one hundred px further
       right: nothing about it was recalculated. */
    int r0, g0c, b0c, a0, r1, g1c, b1c, a1;
    expect(test_frame_px(g0, view.x0 + 300, view.y0 + 100, &r0, &g0c, &b0c, &a0),
           "the carried-over cell is outside the frame");
    expect(test_frame_px(g1, after.x0 + 300, after.y0 + 100, &r1, &g1c, &b1c, &a1),
           "the panned cell is outside the frame");
    expect(r0 == r1 && g0c == g1c && b0c == b1c && a0 == a1,
           "the carried-over cell changed from (%d,%d,%d) to (%d,%d,%d)",
           r0, g0c, b0c, r1, g1c, b1c);

    /* The newly visible cells match the kernel applied directly to the media. */
    MediaBg bg;
    bg.mode = MEDIA_BG_SOLID;
    bg.rgb[0] = config()->display_bg[0];
    bg.rgb[1] = config()->display_bg[1];
    bg.rgb[2] = config()->display_bg[2];
    bg.tile = 0;

    unsigned char* row = heap_alloc_zero((size_t)view.dw * 4);
    expect(row != NULL, "could not allocate the reference row");
    scale_composite_row(test_media_image(render_media(window_render(win))), view.dw, view.dh, KERNEL_LINEAR,
                        row, view.dw, 0, 0, 0, 0, view.dw, &bg);

    for (int i = 0; i < new_columns; ++i) {
        int r, g, b, a;
        expect(test_frame_px(g1, after.x0 + i, after.y0, &r, &g, &b, &a),
               "the revealed cell at column %d is outside the frame", i);
        expect(r == row[i * 4 + 2] && g == row[i * 4 + 1] && b == row[i * 4 + 0],
               "the revealed cell at column %d is (%d,%d,%d), the kernel gives (%d,%d,%d)",
               i, r, g, b, row[i * 4 + 2], row[i * 4 + 1], row[i * 4 + 0]);
    }
    free(row);

    /* Space the media no longer covers is the display background. */
    const Config* c = config();
    expect_region_is(g1, 0, 200, after.x0 - 1, 210,
                     c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                     "the area the media left shows the display background");

    test_frame_free(g0);
    test_frame_free(g1);
    test_close_scene(win, f);
}

static void t6_24_pan_reuses_cells(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_24_pan_reuses_cells_body(win);
    window_destroy(win);
}

/* ---------------------- T6.25 the cache follows the visible rect, not the media */

static void t6_25_cache_follows_visible_rect_body(Window* win)
{
    Frame* f = test_scene(win, "media1200x600.ppm", 640, 480);
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    test_press(win, CMD_ZOOM_IN, 1);                          /* 44/75 -> 704x352 */

    MediaRect view = test_display_rect(win);
    expect(view.dw == 704 && view.dh == 352, "the media displays as %dx%d",
           view.dw, view.dh);

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    int da0 = x0 - view.x0, da1 = x1 - view.x0;          /* cached dest columns  */
    int rows = y1 - y0;
    int visible = (x1 - x0) * rows;
    MediaRefine* refine = media_refine(render_media(window_render(win)));
    expect(test_media_cell_cache_cells(refine) == visible,
           "the cache holds %d cells, expected the %d of the visible rect",
           test_media_cell_cache_cells(refine), visible);
    expect(visible < view.dw * view.dh,
           "the 704x352 view is not clipped by the area, so this test proves nothing");

    transform_pan(media_view(render_media(window_render(win))), 100, 0);                          /* part of the media leaves */
    ui_invalidate(window_render(win));
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    MediaRect after = test_display_rect(win);
    int db0 = x0 - after.x0, db1 = x1 - after.x0;
    int carried = (da1 < db1 ? da1 : db1) - (da0 > db0 ? da0 : db0);
    int forgotten = (da1 - da0) - carried;
    rows = y1 - y0;

    expect(test_media_cell_cache_cells(refine) == (db1 - db0) * rows,
           "after the pan the cache holds %d cells, expected the %d now visible",
           test_media_cell_cache_cells(refine), (db1 - db0) * rows);

    /* The cells that scrolled off screen are gone: coming back samples them again. */
    Frame* g = test_frame_capture(win, window_render(win));
    int before = test_render_refine_cells(window_render(win));
    transform_pan(media_view(render_media(window_render(win))), -100, 0);
    ui_invalidate(window_render(win));
    int again = test_render_refine_cells(window_render(win)) - before;
    expect(again == forgotten * rows,
           "panning back resampled %d cells, expected the %d forgotten ones",
           again, forgotten * rows);

    /* Same destination cell before and after the round trip: the recomputed
       cells agree with the ones that were carried over. */
    Frame* g2 = test_frame_capture(win, window_render(win));
    MediaRect back = test_display_rect(win);
    int r0, g0, b0, a0, r1, g1, b1, a1;
    expect(test_frame_px(g, after.x0 + 300, after.y0 + 100, &r0, &g0, &b0, &a0) &&
           test_frame_px(g2, back.x0 + 300, back.y0 + 100, &r1, &g1, &b1, &a1),
           "the checked cell is outside the frame");
    expect(r0 == r1 && g0 == g1 && b0 == b1,
           "the round trip changed the picture from (%d,%d,%d) to (%d,%d,%d)",
           r0, g0, b0, r1, g1, b1);

    test_frame_free(g);
    test_frame_free(g2);
    test_close_scene(win, f);
}

static void t6_25_cache_follows_visible_rect(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_25_cache_follows_visible_rect_body(win);
    window_destroy(win);
}

/* ------------- T6.32 an empty media area drops the outstanding refinement */

static void t6_32_empty_area_cancels_refinement_body(Window* win)
{
    config_set("control-bar-visibility", "always");

    Frame* f = test_scene(win, "media1200x600.ppm", 640, 480);
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);                      /* 640x320 in the area */
    ui_invalidate(window_render(win));

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 640 && y1 - y0 == 320, "the 1200x600 media fits as %dx%d",
           x1 - x0, y1 - y0);

    /* Input is queued, so the downsample stops after the nearest samples and the
       refinement keeps its rows. */
    PostMessageW(window_handle(win), WM_MOUSEMOVE, 0, MAKELONG(10, 10));
    ui_invalidate(window_render(win));

    int rx0, ry0, rx1, ry1;
    MediaRefine* refine = media_refine(render_media(window_render(win)));
    expect(media_refine_range(refine, &rx0, &ry0, &rx1, &ry1),
           "the interrupted pass has no rows left outstanding");
    expect(ry0 == y0 && ry1 == y1, "the outstanding pass covers rows %d..%d, expected %d..%d",
           ry0, ry1, y0, y1);

    /* A client no taller than the band has no media area at all: the queued rows
       belong to a buffer that no longer contains them. */
    int band = ui_bar_band_height(window_bar(win), 400);
    window_set_size(win, 400, band);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    expect(!media_refine_range(refine, &rx0, &ry0, &rx1, &ry1),
           "the composite left rows %d..%d queued for a %d-row client area",
           ry0, ry1, band);

    config_set("control-bar-visibility", "video+animation");
    test_close_scene(win, f);
}

static void t6_32_empty_area_cancels_refinement(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_32_empty_area_cancels_refinement_body(win);
    window_destroy(win);
}

/* ------------- T6.33 a shrink clips the outstanding refinement rows */

static void t6_33_refine_clipped_to_the_buffer_body(Window* win)
{
    Frame* f = test_scene(win, "media1200x600.ppm", 640, 480);

    /* Queue input so the 640x320 pass stops with its rows still outstanding. */
    PostMessageW(window_handle(win), WM_MOUSEMOVE, 0, MAKELONG(5, 5));
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    ui_invalidate(window_render(win));

    int x0, y0, x1, y1;
    MediaRefine* refine = media_refine(render_media(window_render(win)));
    expect(media_refine_range(refine, &x0, &y0, &x1, &y1),
           "the interrupted pass has no rows left outstanding");
    expect(x1 - x0 == 640, "the outstanding rows span columns %d..%d", x0, x1);

    /* Draw one of those rows into a buffer narrower than the one the pass was
       queued for: nothing outside the row may be written. */
    int narrow = 300;
    size_t bytes = (size_t)y1 * (size_t)narrow * 4 + 1024;
    unsigned char* bits = (unsigned char*)heap_alloc(bytes);
    if (!bits) { test_close_scene(win, f); return; }
    memset(bits, 0x5A, bytes);

    int cells = media_refine_row(refine, y0, bits, narrow, narrow);
    expect(cells == narrow - x0, "row %d drew %d cells into a %d-wide buffer",
           y0, cells, narrow);

    size_t past = (size_t)(y0 + 1) * (size_t)narrow * 4;
    bool overrun = false;
    for (size_t i = past; i < bytes; ++i)
        if (bits[i] != 0x5A) { overrun = true; break; }
    expect(!overrun, "refining row %d wrote %d bytes past the end of its row",
           y0, y0);

    free(bits);
    test_close_scene(win, f);
}

static void t6_33_refine_clipped_to_the_buffer(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_33_refine_clipped_to_the_buffer_body(win);
    window_destroy(win);
}

const Test phase6_refine_tests[] = {
    { "T6.20", "a linear downsample paints nearest first, then refines", t6_20_refine_after_nearest },
    { "T6.21", "input during the refinement restarts it with the new view", t6_21_refine_restart_on_pan },
    { "T6.22", "a large downsample finishes its refinement after the input", t6_22_large_downsample_refines },
    { "T6.24", "panning resamples only the cells that were off-screen", t6_24_pan_reuses_cells },
    { "T6.25", "the cell cache covers the visible rect, not the whole media", t6_25_cache_follows_visible_rect },
    { "T6.32", "a client area with no media drops the outstanding refinement", t6_32_empty_area_cancels_refinement },
    { "T6.33", "a shrink clips the outstanding refinement rows", t6_33_refine_clipped_to_the_buffer },
    { NULL, NULL, NULL },   /* end of table */
};
