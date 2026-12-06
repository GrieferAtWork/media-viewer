#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"

#include "../media.h"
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
   Phase 6, the resampling kernels and compositing: the kernels are checked
   pixel by pixel, and a linear downsample is painted with nearest samples and
   finished by a row-by-row pass that samples each destination cell once. The
   cells of a view are cached, so panning costs only the cells that were
   off-screen, and a finished picture is published in a single frame.
   -------------------------------------------------------------------------- */

/* A 100x50 media at 4/5 zoom is an 80x40 downsample in a 640x480 area. */
static Frame* downsample_scene(void)
{
    Frame* f = test_scene("media100x50.ppm", 640, 480);
    config_set("zoom-step", "1");
    transform_set_mode(ZOOM_FIT);          /* 32/5 */
    test_press(CMD_ZOOM_OUT, 3);                /* 32/5 -> 16/5 -> 8/5 -> 4/5 */
    ui_invalidate();
    return f;
}

/* --------------------------------------------------------- T6.8 nearest upscale */

static void t6_8_upscale_nearest(void)
{
    unsigned char src[8] = { 30, 20, 10, 255,  60, 40, 20, 128 };   /* 2x1, BGRA */
    unsigned char dst[16];

    expect(scale_nearest(src, 2, 1, dst, 4, 1), "scale_nearest could not run");

    const int want[4] = { 10, 10, 20, 20 };
    for (int x = 0; x < 4; ++x)
        expect(dst[x * 4 + 2] == want[x],
               "nearest upscale of [10,20] gives %d at x=%d, expected %d",
               dst[x * 4 + 2], x, want[x]);
    expect(dst[3] == 255 && dst[11] == 128, "nearest carries the alpha of the source pixel");
    expect(dst[10] == 20 && dst[9] == 40 && dst[8] == 60, "nearest copies all three channels");
}

/* --------------------------------------------------------- T6.9 linear upscale */

static void t6_9_upscale_linear(void)
{
    unsigned char src[8] = { 30, 20, 10, 255,  60, 40, 20, 255 };   /* 2x1, BGRA */
    unsigned char dst[16];

    expect(scale_linear(src, 2, 1, dst, 4, 1), "scale_linear could not run");

    const int want[4] = { 10, 15, 20, 20 };
    for (int x = 0; x < 4; ++x)
        expect(dst[x * 4 + 2] == want[x],
               "linear upscale of [10,20] gives %d at x=%d, expected %d",
               dst[x * 4 + 2], x, want[x]);

    /* A 2x2 to 4x4 upsample is the same rule on both axes. */
    unsigned char sq[16] = { 0,0,0,255,   0,0,100,255,
                             0,100,0,255, 0,100,100,255 };
    unsigned char out[64];
    expect(scale_linear(sq, 2, 2, out, 4, 4), "scale_linear could not run on a 2x2");

    /* Dest (1,1) overlaps the source span [0.5,1) on both axes, so it is the
       average of the four corners with equal weight. */
    int r = out[((size_t)1 * 4 + 1) * 4 + 2];
    int g = out[((size_t)1 * 4 + 1) * 4 + 1];
    expect(r == 50 && g == 50, "linear (1,1) is %d,%d; the weighted corners give 50,50", r, g);
}

/* -------------------------------------------------------- T6.10 area downsample */

static void t6_10_downsample_area(void)
{
    unsigned char src[16] = { 0,0,10,255,  0,0,20,255,  0,0,30,255,  0,0,40,255 };  /* 4x1 */
    unsigned char dst[8];

    /* "linear" is the config's name for the area kernel on a shrinking axis. */
    expect(scale_linear(src, 4, 1, dst, 2, 1), "area downsample could not run");
    expect(dst[2] == 15 && dst[6] == 35,
           "area average of [10,20,30,40] to 2 pixels is %d,%d, expected 15,35",
           dst[2], dst[6]);

    unsigned char sq[16] = { 0,0,1,255,  0,0,2,255,
                             0,0,3,255,  0,0,4,255 };
    unsigned char one[4];
    expect(scale_area(sq, 2, 2, one, 1, 1), "scale_area could not run");
    expect(one[2] == 3, "the area average of 1,2,3,4 is %d, expected 3 (2.5 rounded)", one[2]);
    expect(one[3] == 255, "the alpha is averaged too, not dropped");

    /* Nearest on a shrinking axis picks the source pixel containing the span. */
    unsigned char nearest_dst[8];
    expect(scale_nearest(src, 4, 1, nearest_dst, 2, 1), "nearest downsample could not run");
    expect(nearest_dst[2] == 10 && nearest_dst[6] == 30,
           "nearest downsample of [10,20,30,40] is %d,%d, expected 10,30",
           nearest_dst[2], nearest_dst[6]);
}

/* ------------------------------------------------------ T6.11 the four kernels */

static void t6_11_four_mode_configs(void)
{
    const Config* c = config();

    config_set("upscale-image",    "linear");
    config_set("downscale-image",  "nearest");
    config_set("upscale-video",    "nearest");
    config_set("downscale-video",  "linear");

    expect(scale_method_for(c, false, 10, 10, 20, 20) == KERNEL_LINEAR,
           "an image that grows must use upscale-image (linear)");
    expect(scale_method_for(c, false, 20, 20, 10, 10) == KERNEL_NEAREST,
           "an image that shrinks must use downscale-image (nearest)");
    expect(scale_method_for(c, true, 10, 10, 20, 20) == KERNEL_NEAREST,
           "a video that grows must use upscale-video (nearest)");
    expect(scale_method_for(c, true, 20, 20, 10, 10) == KERNEL_LINEAR,
           "a video that shrinks must use downscale-video (linear)");

    /* One axis grows while the other shrinks: the kernel of the axis that
       moves is the one that matters. */
    expect(scale_method_for(c, false, 10, 20, 20, 10) == KERNEL_LINEAR,
           "a mixed image pair follows the growing axis (upscale-image)");
    expect(scale_method_for(c, false, 10, 10, 10, 10) == KERNEL_NEAREST,
           "an unchanged size is copied pixel for pixel");
    expect(scale_method_for(c, false, 10, 10, 10, 11) == KERNEL_LINEAR,
           "one axis unchanged and one growing is an upscale (upscale-image), "
           "not a downsample");

    config_set("upscale-image",    "nearest");
    config_set("downscale-image",  "linear");
    expect(scale_method_for(c, false, 10, 10, 20, 20) == KERNEL_NEAREST,
           "the config is read live, not at load time");
}

/* --------------------------------- T6.20 nearest first, then the exact average */

static void t6_20_refine_after_nearest(void)
{
    /* The counters are cumulative over the run, so every check is a delta. */
    int rows0 = render_refine_rows(), cells0 = render_refine_cells();
    int aborts0 = render_refine_aborts();

    Frame* f = downsample_scene();

    long long n, d;
    transform_zoom_rational(&n, &d);
    expect(n == 4 && d == 5, "the view is at %lld/%lld, expected 4/5", n, d);

    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x1 - x0 == 80 && y1 - y0 == 40, "the media is displayed as %dx%d",
           x1 - x0, y1 - y0);

    expect(render_refine_rows() == rows0 + 40,
           "the refinement sampled %d of the 40 visible rows",
           render_refine_rows() - rows0);
    expect(render_refine_cells() == cells0 + 80 * 40,
           "the refinement sampled %d cells, expected %d",
           render_refine_cells() - cells0, 80 * 40);

    rows0 = render_refine_rows();
    cells0 = render_refine_cells();
    aborts0 = render_refine_aborts();

    /* Input is waiting, so the pass stops at its first row. */
    PostMessageW(window_handle(), WM_MOUSEMOVE, 0, MAKELONG(10, 10));
    ui_invalidate();

    expect(render_refine_aborts() == aborts0 + 1,
           "pending input stopped the refinement %d times instead of once",
           render_refine_aborts() - aborts0);
    expect(render_refine_rows() == rows0,
           "the refinement published %d rows while input was waiting",
           render_refine_rows() - rows0);

    /* Every cell of this view is sampled already, so the repaint is exact. */
    Frame* g = frame_capture();
    expect_region_is(g, x0, y0, x0, y0, 49, 43, 69, 255,
                     "a view whose cells are all sampled shows the exact averages");
    frame_free(g);

    input_pump();
    expect(render_refine_cells() == cells0,
           "the empty pass resampled %d cells", render_refine_cells() - cells0);

    /* A new zoom builds a new cell grid: the picture starts with the nearest
       source pixels and the exact averages follow row by row. */
    PostMessageW(window_handle(), WM_MOUSEMOVE, 0, MAKELONG(12, 12));
    test_press(CMD_ZOOM_OUT, 1);                    /* 4/5 -> 2/5: 40x20, pass stops */

    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x1 - x0 == 40 && y1 - y0 == 20, "the zoomed-out view is %dx%d",
           x1 - x0, y1 - y0);

    /* Destination (0,0) samples source (0,0); destination (1,1) samples (2,2). */
    g = frame_capture();
    expect_region_is(g, x0, y0, x0, y0, 55, 39, 65, 255,
                     "the fast pass shows the nearest source pixel");
    expect_region_is(g, x0 + 1, y0 + 1, x0 + 1, y0 + 1, 109, 75, 101, 255,
                     "the fast pass shows the nearest source pixel");
    frame_free(g);

    input_pump();                              /* nothing queued: the pass finishes */
    g = frame_capture();
    expect(render_refine_rows() >= rows0 + 20,
           "the refinement of the 40x20 view sampled only %d rows",
           render_refine_rows() - rows0);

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
    frame_free(g);

    /* A nearest downsample is already exact: nothing is left to refine. */
    rows0 = render_refine_rows();
    config_set("downscale-image", "nearest");
    ui_invalidate();
    expect(render_refine_rows() == rows0,
           "a nearest downsample scheduled %d refinement rows",
           render_refine_rows() - rows0);

    test_close_scene(f);
}

/* ---------------------- T6.21 input during refinement restarts the render */

static void t6_21_refine_restart_on_pan(void)
{
    Frame* f = downsample_scene();

    HWND hwnd = window_handle();
    int rows0 = render_refine_rows(), aborts0 = render_refine_aborts();
    int cells0 = render_refine_cells();

    PostMessageW(hwnd, WM_LBUTTONDOWN, 0, MAKELONG(300, 230));
    input_pump();                                        /* the drag is underway */
    PostMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELONG(310, 230));   /* waiting, unhandled */

    MediaRect before = test_display_rect();
    ui_invalidate();                                    /* repaint, refinement stops */
    expect(render_refine_aborts() == aborts0 + 1,
           "the drag did not interrupt the refinement");
    expect(render_refine_rows() == rows0, "rows %d..%d were refined during the drag",
           rows0, render_refine_rows());

    input_pump();                                        /* the pointer move pans */
    MediaRect after = test_display_rect();
    expect(after.x0 - before.x0 == 10 && after.y0 == before.y0,
           "the pending drag moved the view by (10,0), got (%d,%d)",
           after.x0 - before.x0, after.y0 - before.y0);

    /* The media is fully on screen before and after the pan, so every cell of
       the view was sampled already: the restarted pass has nothing to do. */
    expect(render_refine_cells() == cells0,
           "the pan resampled %d cells", render_refine_cells() - cells0);

    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    Frame* g = frame_capture();
    expect_region_is(g, x0, y0, x0, y0, 49, 43, 69, 255,
                     "the panned view is the exact picture");

    PostMessageW(hwnd, WM_LBUTTONUP, 0, MAKELONG(310, 230));
    input_pump();
    frame_free(g);
    test_close_scene(f);
}

/* ---------------------- T6.22 a large downsample: nearest, then the average */

static void t6_22_large_downsample_refines(void)
{
    int rows0 = render_refine_rows(), cells0 = render_refine_cells();
    int aborts0 = render_refine_aborts();

    Frame* f = test_scene("media1200x600.ppm", 640, 480);

    /* Input is already queued when the 640x320 (Fit, 8/15) view is composited,
       so the pass stops after the nearest samples have been painted. */
    PostMessageW(window_handle(), WM_MOUSEMOVE, 0, MAKELONG(5, 5));
    transform_set_mode(ZOOM_FIT);
    ui_invalidate();

    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x1 - x0 == 640 && y1 - y0 == 320, "the 1200x600 media fits as %dx%d",
           x1 - x0, y1 - y0);

    expect(render_refine_aborts() == aborts0 + 1,
           "the pending pointer move did not stop the pass");
    expect(render_refine_rows() == rows0,
           "the pass published %d rows while input waited",
           render_refine_rows() - rows0);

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

    Frame* g = frame_capture();
    expect_region_is(g, x0, y0, x0, y0, 43, 27, 45, 255,
                     "the fast pass shows the nearest source pixel");

    /* The finished picture arrives as one frame, never row by row. */
    int commits0 = render_commit_count(), blits0 = render_blit_count();
    input_pump();                                   /* no repaint: the pass resumes */
    expect(render_commit_count() == commits0 + 1,
           "the finished refinement published %d frames",
           render_commit_count() - commits0);
    expect(render_blit_count() == blits0 + 1,
           "the finished refinement reached the window %d times",
           render_blit_count() - blits0);

    frame_free(g);
    g = frame_capture();
    expect(render_refine_rows() >= rows0 + 320,
           "the resumed refinement sampled only %d rows",
           render_refine_rows() - rows0);
    expect_region_is(g, x0, y0, x0, y0, er, eg, eb, 255,
                     "the refined pixel is the exact area average");

    frame_free(g);
    test_close_scene(f);
}

/* ------------------------------- T6.24 panning reuses the sampled cells */

static void t6_24_pan_reuses_cells(void)
{
    int cells0 = render_refine_cells();

    Frame* f = test_scene("media1200x600.ppm", 640, 480);
    transform_set_mode(ZOOM_FIT);                   /* 8/15 */
    test_press(CMD_ZOOM_IN, 1);                          /* 44/75 -> 704x352 */

    MediaRect view = test_display_rect();
    expect(view.dw == 704 && view.dh == 352, "the media displays as %dx%d, expected 704x352",
           view.dw, view.dh);

    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    int rows = y1 - y0;
    expect(render_refine_cells() == cells0 + (x1 - x0) * rows,
           "the first view sampled %d cells, expected %d",
           render_refine_cells() - cells0, (x1 - x0) * rows);
    cells0 = render_refine_cells();

    Frame* g0 = frame_capture();

    transform_pan(100, 0);                          /* the media slides right */
    ui_invalidate();

    MediaRect after = test_display_rect();
    expect(after.x0 - view.x0 == 100, "the pan moved the media by %d px",
           after.x0 - view.x0);

    media_display_rect(&x0, &y0, &x1, &y1);
    int revealed = render_refine_cells() - cells0;

    /* Destination columns that were off-screen and are now on it. */
    int before_first = view.x0 < 0 ? -view.x0 : 0;
    int after_first  = after.x0 < 0 ? -after.x0 : 0;
    int new_columns  = before_first - after_first;
    expect(new_columns == 32, "%d columns came into view, expected 32", new_columns);
    expect(revealed == new_columns * rows,
           "the pan sampled %d cells, expected the %d newly visible columns x %d rows",
           revealed, new_columns, rows);

    Frame* g1 = frame_capture();

    /* A cell the pan carried over is the same picture one hundred px further
       right: nothing about it was recalculated. */
    int r0, g0c, b0c, a0, r1, g1c, b1c, a1;
    expect(frame_px(g0, view.x0 + 300, view.y0 + 100, &r0, &g0c, &b0c, &a0),
           "the carried-over cell is outside the frame");
    expect(frame_px(g1, after.x0 + 300, after.y0 + 100, &r1, &g1c, &b1c, &a1),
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
    scale_composite_row(media_image(), view.dw, view.dh, KERNEL_LINEAR,
                        row, view.dw, 0, 0, 0, 0, view.dw, &bg);

    for (int i = 0; i < new_columns; ++i) {
        int r, g, b, a;
        expect(frame_px(g1, after.x0 + i, after.y0, &r, &g, &b, &a),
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

    frame_free(g0);
    frame_free(g1);
    test_close_scene(f);
}

/* ---------------------- T6.25 the cache follows the visible rect, not the media */

static void t6_25_cache_follows_visible_rect(void)
{
    Frame* f = test_scene("media1200x600.ppm", 640, 480);
    transform_set_mode(ZOOM_FIT);
    test_press(CMD_ZOOM_IN, 1);                          /* 44/75 -> 704x352 */

    MediaRect view = test_display_rect();
    expect(view.dw == 704 && view.dh == 352, "the media displays as %dx%d",
           view.dw, view.dh);

    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    int da0 = x0 - view.x0, da1 = x1 - view.x0;          /* cached dest columns  */
    int rows = y1 - y0;
    int visible = (x1 - x0) * rows;
    expect(media_cell_cache_cells() == visible,
           "the cache holds %d cells, expected the %d of the visible rect",
           media_cell_cache_cells(), visible);
    expect(visible < view.dw * view.dh,
           "the 704x352 view is not clipped by the area, so this test proves nothing");

    transform_pan(100, 0);                          /* part of the media leaves */
    ui_invalidate();
    media_display_rect(&x0, &y0, &x1, &y1);
    MediaRect after = test_display_rect();
    int db0 = x0 - after.x0, db1 = x1 - after.x0;
    int carried = (da1 < db1 ? da1 : db1) - (da0 > db0 ? da0 : db0);
    int forgotten = (da1 - da0) - carried;
    rows = y1 - y0;

    expect(media_cell_cache_cells() == (db1 - db0) * rows,
           "after the pan the cache holds %d cells, expected the %d now visible",
           media_cell_cache_cells(), (db1 - db0) * rows);

    /* The cells that scrolled off screen are gone: coming back samples them again. */
    Frame* g = frame_capture();
    int before = render_refine_cells();
    transform_pan(-100, 0);
    ui_invalidate();
    int again = render_refine_cells() - before;
    expect(again == forgotten * rows,
           "panning back resampled %d cells, expected the %d forgotten ones",
           again, forgotten * rows);

    /* Same destination cell before and after the round trip: the recomputed
       cells agree with the ones that were carried over. */
    Frame* g2 = frame_capture();
    MediaRect back = test_display_rect();
    int r0, g0, b0, a0, r1, g1, b1, a1;
    expect(frame_px(g, after.x0 + 300, after.y0 + 100, &r0, &g0, &b0, &a0) &&
           frame_px(g2, back.x0 + 300, back.y0 + 100, &r1, &g1, &b1, &a1),
           "the checked cell is outside the frame");
    expect(r0 == r1 && g0 == g1 && b0 == b1,
           "the round trip changed the picture from (%d,%d,%d) to (%d,%d,%d)",
           r0, g0, b0, r1, g1, b1);

    frame_free(g);
    frame_free(g2);
    test_close_scene(f);
}

/* ------------- T6.32 an empty media area drops the outstanding refinement */

static void t6_32_empty_area_cancels_refinement(void)
{
    config_set("control-bar-visibility", "always");

    Frame* f = test_scene("media1200x600.ppm", 640, 480);
    transform_set_mode(ZOOM_FIT);                      /* 640x320 in the area */
    ui_invalidate();

    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x1 - x0 == 640 && y1 - y0 == 320, "the 1200x600 media fits as %dx%d",
           x1 - x0, y1 - y0);

    /* Input is queued, so the downsample stops after the nearest samples and the
       refinement keeps its rows. */
    PostMessageW(window_handle(), WM_MOUSEMOVE, 0, MAKELONG(10, 10));
    ui_invalidate();

    int rx0, ry0, rx1, ry1;
    expect(media_refine_range(&rx0, &ry0, &rx1, &ry1),
           "the interrupted pass has no rows left outstanding");
    expect(ry0 == y0 && ry1 == y1, "the outstanding pass covers rows %d..%d, expected %d..%d",
           ry0, ry1, y0, y1);

    /* A client no taller than the band has no media area at all: the queued rows
       belong to a buffer that no longer contains them. */
    int band = ui_bar_band_height(400);
    window_set_size(400, band);
    ui_invalidate();
    input_pump();

    expect(!media_refine_range(&rx0, &ry0, &rx1, &ry1),
           "the composite left rows %d..%d queued for a %d-row client area",
           ry0, ry1, band);

    config_set("control-bar-visibility", "video+animation");
    test_close_scene(f);
}

/* ------------- T6.33 a shrink clips the outstanding refinement rows */

static void t6_33_refine_clipped_to_the_buffer(void)
{
    Frame* f = test_scene("media1200x600.ppm", 640, 480);

    /* Queue input so the 640x320 pass stops with its rows still outstanding. */
    PostMessageW(window_handle(), WM_MOUSEMOVE, 0, MAKELONG(5, 5));
    transform_set_mode(ZOOM_FIT);
    ui_invalidate();

    int x0, y0, x1, y1;
    expect(media_refine_range(&x0, &y0, &x1, &y1),
           "the interrupted pass has no rows left outstanding");
    expect(x1 - x0 == 640, "the outstanding rows span columns %d..%d", x0, x1);

    /* Draw one of those rows into a buffer narrower than the one the pass was
       queued for: nothing outside the row may be written. */
    int narrow = 300;
    size_t bytes = (size_t)y1 * (size_t)narrow * 4 + 1024;
    unsigned char* bits = (unsigned char*)heap_alloc(bytes);
    if (!bits) { test_close_scene(f); return; }
    memset(bits, 0x5A, bytes);

    int cells = media_refine_row(y0, bits, narrow, narrow);
    expect(cells == narrow - x0, "row %d drew %d cells into a %d-wide buffer",
           y0, cells, narrow);

    size_t past = (size_t)(y0 + 1) * (size_t)narrow * 4;
    bool overrun = false;
    for (size_t i = past; i < bytes; ++i)
        if (bits[i] != 0x5A) { overrun = true; break; }
    expect(!overrun, "refining row %d wrote %d bytes past the end of its row",
           y0, y0);

    free(bits);
    test_close_scene(f);
}

/* ------------- T6.35 the composite blends media over background in one pass */

/* The blend, spelled out from the rules: media and background meet in the
   screen pixel, nothing is painted underneath it first. */
static int blend_ref(int c, int a, int back)
{
    return (c * a + back * (255 - a) + 127) / 255;
}

static void ref_bg(const MediaBg* bg, int x, int y, unsigned char* out)
{
    if (bg->mode == MEDIA_BG_SOLID || bg->tile <= 0) {
        out[0] = bg->rgb[0]; out[1] = bg->rgb[1]; out[2] = bg->rgb[2];
        return;
    }

    int tx = x / bg->tile, ty = y / bg->tile;
    for (int i = 0; i < 3; ++i) {
        int v = bg->rgb[i];
        out[i] = ((tx + ty) & 1) ? (unsigned char)(v + 64 <= 255 ? v + 64 : v - 64)
                                 : (unsigned char)v;
    }
}

static void t6_35_composite_blend_matches_the_formula(void)
{
    int w = 17;                                  /* 8-pixel chunks plus a tail */
    unsigned char* src = heap_alloc((size_t)w * 4);
    expect(src != NULL, "could not allocate the test row");

    for (int x = 0; x < w; ++x) {
        src[x * 4 + 0] = (unsigned char)(30 + x * 11);   /* b */
        src[x * 4 + 1] = (unsigned char)(200 - x * 7);   /* g */
        src[x * 4 + 2] = (unsigned char)(x * 15);        /* r: 0..240 */
        src[x * 4 + 3] = (unsigned char)(x * 15);        /* a: 0..240 */
    }

    Image im;
    image_init(&im);
    expect(image_set(&im, w, 1, src), "the test row could not become an image");

    MediaBg bg;
    bg.mode = MEDIA_BG_CHECKERBOARD;
    bg.rgb[0] = 40; bg.rgb[1] = 90; bg.rgb[2] = 140;
    bg.tile = 3;

    unsigned char* dst = heap_alloc_zero((size_t)w * 4);
    expect(dst != NULL, "could not allocate the composite row");

    /* Nearest at 1:1, starting mid-tile: every column is the source pixel over
       the checkerboard. */
    scale_composite_row(&im, w, 1, KERNEL_NEAREST, dst, w, 0, 0, 0, 1, w, &bg);

    for (int x = 1; x < w; ++x) {
        unsigned char back[3];
        ref_bg(&bg, x, 0, back);

        int r = blend_ref(src[x * 4 + 2], src[x * 4 + 3], back[0]);
        int g = blend_ref(src[x * 4 + 1], src[x * 4 + 3], back[1]);
        int b = blend_ref(src[x * 4 + 0], src[x * 4 + 3], back[2]);

        expect(dst[x * 4 + 2] == r && dst[x * 4 + 1] == g && dst[x * 4 + 0] == b,
               "column %d blends to (%d,%d,%d), the composite gives (%d,%d,%d)",
               x, r, g, b, dst[x * 4 + 2], dst[x * 4 + 1], dst[x * 4 + 0]);
        expect(dst[x * 4 + 3] == 255, "column %d keeps an alpha of %d", x, dst[x * 4 + 3]);
    }

    /* An opaque run ignores the background entirely. */
    Image solid;
    image_init(&solid);
    {
        unsigned char* opaque = heap_alloc((size_t)w * 4);
        expect(opaque != NULL, "could not allocate the opaque row");
        for (int x = 0; x < w; ++x) {
            opaque[x * 4 + 0] = src[x * 4 + 0];
            opaque[x * 4 + 1] = src[x * 4 + 1];
            opaque[x * 4 + 2] = src[x * 4 + 2];
            opaque[x * 4 + 3] = 255;
        }
        expect(image_set(&solid, w, 1, opaque), "the opaque row could not become an image");
    }

    memset(dst, 0, (size_t)w * 4);
    scale_composite_row(&solid, w, 1, KERNEL_NEAREST, dst, w, 0, 0, 0, 0, w, &bg);
    for (int x = 0; x < w; ++x)
        expect(dst[x * 4 + 2] == src[x * 4 + 2] &&
               dst[x * 4 + 1] == src[x * 4 + 1] &&
               dst[x * 4 + 0] == src[x * 4 + 0] &&
               dst[x * 4 + 3] == 255,
               "opaque column %d shows (%d,%d,%d), expected (%d,%d,%d)",
               x, dst[x * 4 + 2], dst[x * 4 + 1], dst[x * 4 + 0],
               src[x * 4 + 2], src[x * 4 + 1], src[x * 4 + 0]);

    /* Nearest 2x upscale: two screen columns share one source pixel, so runs of
       two are written before the checkerboard blend runs over the whole row. */
    int doubled = 2 * w;
    unsigned char* twice = heap_alloc_zero((size_t)doubled * 4);
    expect(twice != NULL, "could not allocate the doubled composite row");

    scale_composite_row(&im, doubled, 1, KERNEL_NEAREST, twice, doubled,
                        0, 0, 0, 0, doubled, &bg);

    for (int x = 0; x < doubled; ++x) {
        const unsigned char* p = src + (size_t)(x / 2) * 4;
        unsigned char back[3];
        ref_bg(&bg, x, 0, back);

        int r = blend_ref(p[2], p[3], back[0]);
        int g = blend_ref(p[1], p[3], back[1]);
        int b = blend_ref(p[0], p[3], back[2]);

        expect(twice[x * 4 + 2] == r && twice[x * 4 + 1] == g && twice[x * 4 + 0] == b,
               "doubled column %d blends to (%d,%d,%d), the composite gives (%d,%d,%d)",
               x, r, g, b, twice[x * 4 + 2], twice[x * 4 + 1], twice[x * 4 + 0]);
    }
    free(twice);

    /* Just above one-to-one: some columns get their own source pixel, some
       share one, and four consecutive columns can be copied as a vector. */
    int over = w + 3;
    unsigned char* near_dst = heap_alloc_zero((size_t)over * 4);
    expect(near_dst != NULL, "could not allocate the near-one-to-one row");

    scale_composite_row(&im, over, 1, KERNEL_NEAREST, near_dst, over, 0, 0, 0, 0, over, &bg);

    for (int x = 0; x < over; ++x) {
        const unsigned char* p = src + (size_t)((x * w) / over) * 4;
        unsigned char back[3];
        ref_bg(&bg, x, 0, back);

        int r = blend_ref(p[2], p[3], back[0]);
        int g = blend_ref(p[1], p[3], back[1]);
        int b = blend_ref(p[0], p[3], back[2]);

        expect(near_dst[x * 4 + 2] == r && near_dst[x * 4 + 1] == g && near_dst[x * 4 + 0] == b,
               "near-one-to-one column %d blends to (%d,%d,%d), the composite gives "
               "(%d,%d,%d)", x, r, g, b, near_dst[x * 4 + 2], near_dst[x * 4 + 1], near_dst[x * 4 + 0]);
    }

    /* Just below one-to-one: source pixels are dropped, never duplicated. */
    int less = w - 3;
    memset(near_dst, 0, (size_t)less * 4);
    scale_composite_row(&im, less, 1, KERNEL_NEAREST, near_dst, less, 0, 0, 0, 0, less, &bg);

    for (int x = 0; x < less; ++x) {
        const unsigned char* p = src + (size_t)((x * w) / less) * 4;
        unsigned char back[3];
        ref_bg(&bg, x, 0, back);

        int r = blend_ref(p[2], p[3], back[0]);
        int g = blend_ref(p[1], p[3], back[1]);
        int b = blend_ref(p[0], p[3], back[2]);

        expect(near_dst[x * 4 + 2] == r && near_dst[x * 4 + 1] == g && near_dst[x * 4 + 0] == b,
               "near-one-to-one column %d of the reduced row blends to (%d,%d,%d), "
               "the composite gives (%d,%d,%d)",
               x, r, g, b, near_dst[x * 4 + 2], near_dst[x * 4 + 1], near_dst[x * 4 + 0]);
    }
    free(near_dst);

    /* Linear upscale: the blend runs over interpolated pixels, so the runs are
       shorter than the eight-pixel chunks. */
    int up = 3 * w;
    unsigned char* upsrc = heap_alloc((size_t)up * 4);
    expect(upsrc != NULL, "could not allocate the upscaled row");
    expect(scale_linear(src, w, 1, upsrc, up, 1), "the linear upscale could not run");

    Image up_im;
    image_init(&up_im);
    expect(image_set(&up_im, up, 1, upsrc), "the upscaled row could not become an image");

    unsigned char* wide = heap_alloc_zero((size_t)up * 4);
    expect(wide != NULL, "could not allocate the wide composite row");

    scale_composite_row(&up_im, up, 1, KERNEL_LINEAR, wide, up, 0, 0, 0, 0, up, &bg);

    for (int x = 0; x < up; ++x) {
        unsigned char back[3];
        ref_bg(&bg, x, 0, back);

        int r = blend_ref(upsrc[x * 4 + 2], upsrc[x * 4 + 3], back[0]);
        int g = blend_ref(upsrc[x * 4 + 1], upsrc[x * 4 + 3], back[1]);
        int b = blend_ref(upsrc[x * 4 + 0], upsrc[x * 4 + 3], back[2]);

        expect(wide[x * 4 + 2] == r && wide[x * 4 + 1] == g && wide[x * 4 + 0] == b,
               "upscaled column %d blends to (%d,%d,%d), the composite gives (%d,%d,%d)",
               x, r, g, b, wide[x * 4 + 2], wide[x * 4 + 1], wide[x * 4 + 0]);
    }

    image_free(&im);
    image_free(&solid);
    image_free(&up_im);
    free(dst);
    free(wide);
}

/* ---------------- T6.36 a pan inside the world margin reuses the scene */

/* Every pixel of two captures that should be the same picture. */
static int frame_diff(const Frame* a, const Frame* b)
{
    if (!a || !b || a->w != b->w || a->h != b->h) return -1;
    int n = 0;
    for (int y = 0; y < a->h; ++y) {
        for (int x = 0; x < a->w; ++x) {
            size_t i = (size_t)(y * a->w + x) * 4;
            if (a->bgra[i] != b->bgra[i] || a->bgra[i + 1] != b->bgra[i + 1] ||
                a->bgra[i + 2] != b->bgra[i + 2] || a->bgra[i + 3] != b->bgra[i + 3])
                ++n;
        }
    }
    return n;
}

static void t6_36_pan_reuses_the_composited_scene(void)
{
    config_set("control-bar-visibility", "always");

    Frame* f = test_scene("media100x50.ppm", 640, 480);
    transform_set_mode(ZOOM_HUNDRED);
    ui_invalidate();

    transform_pan(20, 12);                    /* inside the PAN_MARGIN world */
    ui_invalidate();
    Frame* slid = frame_capture();

    /* The same view built from scratch: identical picture, strip by strip. */
    media_scene_reset();
    ui_invalidate();
    Frame* fresh = frame_capture();

    int diff = frame_diff(slid, fresh);
    expect(diff == 0, "the slid view differs from a full recomposite in %d pixels",
           diff);

    /* The area the media left is display background, the area it covers is media. */
    MediaRect view = test_display_rect();
    const Config* c = config();
    if (view.x0 > 0)
        expect_region_is(slid, 0, view.y0 + 10, view.x0 - 1, view.y0 + 20,
                         c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                         "the strip the media left shows the display background");

    int r, g, b, a;
    expect(frame_px(slid, view.x0 + 1, view.y0 + 1, &r, &g, &b, &a),
           "the media is not on screen after the pan");
    int er, eg, eb, ea;
    fixture_expected_pixel(13, 1, 1, &er, &eg, &eb, &ea);
    expect(r == er && g == eg && b == eb, "the media corner is (%d,%d,%d), the source is (%d,%d,%d)",
          r, g, b, er, eg, eb);

    frame_free(slid);
    frame_free(fresh);

    /* Sliding back the other way moves the control band over rows the world
       buffer still holds as media. */
    transform_pan(-40, -30);
    ui_invalidate();
    Frame* back = frame_capture();

    media_scene_reset();
    ui_invalidate();
    Frame* fresh2 = frame_capture();

    int diff2 = frame_diff(back, fresh2);
    expect(diff2 == 0, "the slid-back view differs from a full recomposite in %d pixels",
           diff2);

    frame_free(back);
    frame_free(fresh2);
    config_set("control-bar-visibility", "video+animation");
    test_close_scene(f);
}

/* -------------- T6.37 a pan past the world margin recomposites the scene */

static void t6_37_pan_past_the_world_margin(void)
{
    Frame* f = test_scene("media100x50.ppm", 640, 480);
    transform_set_mode(ZOOM_HUNDRED);
    ui_invalidate();

    /* Four steps of 100 px: the last viewport no longer fits inside the world,
       so that composite starts from scratch. */
    for (int i = 0; i < 4; ++i) {
        transform_pan(100, 0);
        ui_invalidate();
    }
    Frame* stepped = frame_capture();

    media_scene_reset();
    ui_invalidate();
    Frame* fresh = frame_capture();

    int diff = frame_diff(stepped, fresh);
    expect(diff == 0, "after panning past the margin the picture differs in %d pixels",
           diff);

    frame_free(stepped);
    frame_free(fresh);
    test_close_scene(f);
}

/* -------------- T6.38 an alpha media keeps the tiles client-anchored */

static void t6_38_alpha_pan_keeps_the_tiles_anchored(void)
{
    Frame* f = test_scene("alpha8.png", 640, 480);   /* per-pixel alpha, checkerboard bg */
    transform_set_mode(ZOOM_HUNDRED);
    ui_invalidate();

    transform_pan(13, 9);
    ui_invalidate();
    Frame* slid = frame_capture();

    media_scene_reset();
    ui_invalidate();
    Frame* fresh = frame_capture();

    int diff = frame_diff(slid, fresh);
    expect(diff == 0, "the panned alpha view differs from a full recomposite in %d pixels",
           diff);

    /* The tiles are anchored to the client origin, so a pixel of the media rect
       still sits on the tile its screen position belongs to. */
    MediaBg bg;
    bg.mode = MEDIA_BG_CHECKERBOARD;
    bg.rgb[0] = config()->media_bg[0];
    bg.rgb[1] = config()->media_bg[1];
    bg.rgb[2] = config()->media_bg[2];
    bg.tile = dpi_scale(config()->checker_tile, window_dpi());

    MediaRect view = test_display_rect();
    int x = view.x0 + 3, y = view.y0 + 3;   /* inside the media rect */
    unsigned char back[3];
    ref_bg(&bg, x, y, back);

    int r, g, b, a;
    expect(frame_px(slid, x, y, &r, &g, &b, &a), "the checked pixel is outside the frame");
    int er, eg, eb;
    {
        int sr, sg, sb, sa;
        fixture_expected_pixel(4, x - view.x0, y - view.y0, &sr, &sg, &sb, &sa);
        sa = (int)fixture_alpha_at(4, x - view.x0, y - view.y0);
        er = blend_ref(sr, sa, back[0]);
        eg = blend_ref(sg, sa, back[1]);
        eb = blend_ref(sb, sa, back[2]);
    }
    expect(r == er && g == eg && b == eb,
           "the tile at (%d,%d) blends to (%d,%d,%d), the composite gives (%d,%d,%d)",
           x, y, er, eg, eb, r, g, b);

    frame_free(slid);
    frame_free(fresh);
    test_close_scene(f);
}

const Test phase6_render_tests[] = {
    { "T6.8", "nearest upscale duplicates the source pixels", t6_8_upscale_nearest },
    { "T6.9", "linear upscale interpolates exactly", t6_9_upscale_linear },
    { "T6.10", "downsampling averages the overlapped area", t6_10_downsample_area },
    { "T6.11", "the four scale configs select the right kernel", t6_11_four_mode_configs },
    { "T6.20", "a linear downsample paints nearest first, then refines", t6_20_refine_after_nearest },
    { "T6.21", "input during the refinement restarts it with the new view", t6_21_refine_restart_on_pan },
    { "T6.22", "a large downsample finishes its refinement after the input", t6_22_large_downsample_refines },
    { "T6.24", "panning resamples only the cells that were off-screen", t6_24_pan_reuses_cells },
    { "T6.25", "the cell cache covers the visible rect, not the whole media", t6_25_cache_follows_visible_rect },
    { "T6.32", "a client area with no media drops the outstanding refinement", t6_32_empty_area_cancels_refinement },
    { "T6.33", "a shrink clips the outstanding refinement rows", t6_33_refine_clipped_to_the_buffer },
    { "T6.35", "the composite blends media and background in one pass", t6_35_composite_blend_matches_the_formula },
    { "T6.36", "a pan inside the world margin reuses the composited scene",
      t6_36_pan_reuses_the_composited_scene },
    { "T6.37", "a pan past the world margin recomposites the scene",
      t6_37_pan_past_the_world_margin },
    { "T6.38", "a panned alpha media keeps the tiles anchored to the client",
      t6_38_alpha_pan_keeps_the_tiles_anchored },
    { NULL, NULL, NULL },   /* end of table */
};
