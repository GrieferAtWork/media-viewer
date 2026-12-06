#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase6_render.h"

#include "../media.h"
#include "../config.h"
#include "../input.h"
#include "../transform.h"
#include "../scale.h"
#include "../window.h"
#include "../render.h"
#include "../image.h"
#include "../util.h"

#include <stdlib.h>

/* --------------------------------------------------------------------------
   Phase 6: the zoom/pan model and the resampling kernels.

   Zoom is a rational zn/zd, so every expectation here is exact: Fit of a
   100x50 media in a 200x200 area is 2/1, two steps of 15% is 529/400, and a
   displayed size is round(src * zn / zd) with integer arithmetic.
   -------------------------------------------------------------------------- */

static Frame* scene_with(const char* fixture, int w, int h)
{
    char* path = fixture_path(fixture);
    media_load(path);
    free(path);
    return test_open_scene(w, h);
}

static void press(Command cmd, int times)
{
    for (int i = 0; i < times; ++i) input_execute_command(cmd);
}

static MediaRect current_rect(void)
{
    MediaRect r;
    transform_rect(&r);
    return r;
}

/* ui_invalidate() repaints the stage; a captured frame is only current if it
   is taken after the repaint, so refresh it before probing pixels. */
static Frame* refreshed(Frame* f)
{
    ui_invalidate();
    frame_free(f);
    return frame_capture();
}

/* ---------------------------------------------------------- T6.1 fit vs fill */

static void t6_1_fit_vs_fill(void)
{
    Frame* f = scene_with("media100x50.ppm", 200, 200);
    long long n, d;
    int x0, y0, x1, y1;

    transform_set_mode(ZOOM_FIT);
    ui_invalidate();
    transform_zoom_rational(&n, &d);
    expect(n == 2 && d == 1, "Fit of 100x50 in 200x200 is %lld/%lld, not 2/1", n, d);
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x1 - x0 == 200 && y1 - y0 == 100,
           "Fit displays the 100x50 media as %dx%d, expected 200x100", x1 - x0, y1 - y0);

    transform_set_mode(ZOOM_FILL);
    ui_invalidate();
    transform_zoom_rational(&n, &d);
    expect(n == 4 && d == 1, "Fill of 100x50 in 200x200 is %lld/%lld, not 4/1", n, d);
    MediaRect r = current_rect();
    expect(r.dw == 400 && r.dh == 200, "Fill displays %dx%d, expected 400x200", r.dw, r.dh);
    expect(r.clipped, "Fill at 4x in a 200x200 area has to be clipped");
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x1 - x0 == 200 && y1 - y0 == 200, "the clipped Fill rect is %dx%d", x1 - x0, y1 - y0);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T6.2 100% zoom */

static void t6_2_zoom_100(void)
{
    Frame* f = scene_with("media100x50.ppm", 200, 200);   /* the harness pins 100% */
    long long n, d;
    transform_zoom_rational(&n, &d);
    expect(n == 1 && d == 1, "the default view is Fit, not 100%%: zoom is %lld/%lld", n, d);

    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x1 - x0 == 100 && y1 - y0 == 50,
           "100%% zoom displays %dx%d of a 100x50 media", x1 - x0, y1 - y0);
    expect(x0 == 50 && y0 == 75, "the 100x50 media sits at (%d,%d), expected (50,75)", x0, y0);

    int er, eg, eb, ea;
    fixture_expected_pixel(13, 0, 0, &er, &eg, &eb, &ea);
    expect_region_is(f, x0, y0, x0, y0, er, eg, eb, 255, "100% zoom shows the media pixel for pixel");

    test_close_scene(f);
}

/* ------------------------------------------------------ T6.3 the zoom step is exact */

static void t6_3_plus_minus_step(void)
{
    Frame* f = scene_with("seed8.png", 640, 480);
    long long n, d;

    config_set("zoom-step", "0.15");
    transform_set_mode(ZOOM_HUNDRED);
    ui_invalidate();

    press(CMD_ZOOM_IN, 2);
    transform_zoom_rational(&n, &d);
    expect(n == 529 && d == 400,
           "two zoom-ins with zoom-step 0.15 give %lld/%lld; 1.15^2 is exactly 529/400", n, d);

    int dw, dh;
    transform_displayed_size(8, 8, n, d, &dw, &dh);
    expect(dw == 11 && dh == 11, "8 pixels at 529/400 render as %dx%d, expected 11x11", dw, dh);

    press(CMD_ZOOM_OUT, 2);
    transform_zoom_rational(&n, &d);
    expect(n == 1 && d == 1, "zooming out twice returns to 1/1, got %lld/%lld", n, d);

    /* The step itself is a config value: 0.5 halves-and-doubles in one press. */
    config_set("zoom-step", "0.5");
    press(CMD_ZOOM_IN, 1);
    transform_zoom_rational(&n, &d);
    expect(n == 3 && d == 2, "zoom-step 0.5 turns 1/1 into %lld/%lld, expected 3/2", n, d);

    test_close_scene(f);
}

/* ------------------------------------------------------- T6.4 wheel zoom anchor */

static void t6_4_wheel_anchor(void)
{
    Frame* f = scene_with("seed8.png", 640, 480);
    config_set("zoom-step", "1");          /* every wheel notch doubles the zoom */

    /* At 100% the 8x8 media occupies (316,236)-(324,244); the cursor at
       (320,240) sits on media pixel (4,4). */
    input_handle_mouse_wheel(320, 240, 120);
    MediaRect r = current_rect();
    f = refreshed(f);

    expect(r.dw == 16 && r.dh == 16, "doubling an 8x8 media gives %dx%d, expected 16x16", r.dw, r.dh);
    expect(r.x0 == 312 && r.y0 == 232,
           "zooming about (320,240) puts the top-left corner at (312,232), got (%d,%d)", r.x0, r.y0);

    int er, eg, eb, ea;
    fixture_expected_pixel(1, 4, 4, &er, &eg, &eb, &ea);
    expect_region_is(f, 320, 240, 321, 241, er, eg, eb, 255,
                     "media pixel (4,4) stays under the cursor after zooming about it");

    fixture_expected_pixel(1, 0, 0, &er, &eg, &eb, &ea);
    expect_region_is(f, 312, 232, 313, 233, er, eg, eb, 255,
                     "the media corner moves away from the anchor, not towards it");

    /* Anchor at the media's own corner: zooming about (316,236) keeps that
       corner exactly at (316,236) while the media grows left and up. */
    input_handle_mouse_wheel(316, 236, 120);
    r = current_rect();
    f = refreshed(f);

    expect(r.dw == 32 && r.dh == 32, "a second doubling gives %dx%d, expected 32x32", r.dw, r.dh);
    expect(r.x0 == 308 && r.y0 == 228,
           "zooming about (316,236) leaves the anchor at the media corner (308,228), got (%d,%d)",
           r.x0, r.y0);

    fixture_expected_pixel(1, 0, 0, &er, &eg, &eb, &ea);
    expect_region_is(f, 308, 228, 309, 229, er, eg, eb, 255,
                     "the anchored media corner stays at the cursor");

    test_close_scene(f);
}

/* -------------------------------------------------------- T6.5 resizing at Fit/Fill */

static void t6_5_resize_fit(void)
{
    Frame* f = scene_with("media100x50.ppm", 200, 200);
    long long n, d;

    transform_set_mode(ZOOM_FIT);
    ui_invalidate();

    window_set_size(300, 300);
    ui_invalidate();
    transform_zoom_rational(&n, &d);
    expect(n == 3 && d == 1, "Fit after a resize to 300x300 is %lld/%lld, expected 3/1", n, d);
    MediaRect r = current_rect();
    expect(r.dw == 300 && r.dh == 150, "Fit displays %dx%d, expected 300x150", r.dw, r.dh);

    transform_set_mode(ZOOM_FILL);
    ui_invalidate();
    transform_zoom_rational(&n, &d);
    expect(n == 6 && d == 1, "Fill in 300x300 is %lld/%lld, expected 6/1", n, d);
    r = current_rect();
    expect(r.dw == 600 && r.dh == 300, "Fill displays %dx%d, expected 600x300", r.dw, r.dh);

    test_close_scene(f);
}

/* ------------------------------------------------------- T6.6 resizing at 100% */

static void t6_6_resize_100pct(void)
{
    Frame* f = scene_with("seed64.png", 400, 300);
    long long n, d;

    MediaRect before = current_rect();
    int cx_before = (before.x0 + before.x1) / 2;
    int cy_before = (before.y0 + before.y1) / 2;
    expect(cx_before == 200 && cy_before == 150,
           "the 64x64 media is centred at (%d,%d) in a 400x300 client", cx_before, cy_before);

    window_set_size(600, 400);
    ui_invalidate();

    transform_zoom_rational(&n, &d);
    expect(n == 1 && d == 1, "resizing at 100%% keeps the zoom, got %lld/%lld", n, d);

    MediaRect after = current_rect();
    expect(after.x0 == 268 && after.y0 == 168,
           "the media keeps its relative position: its corner is (%d,%d), expected (268,168)",
           after.x0, after.y0);
    expect((after.x0 + after.x1) / 2 == 300 && (after.y0 + after.y1) / 2 == 200,
           "the media centre stays at the centre of the media area");

    test_close_scene(f);
}

/* ----------------------------------------------------------- T6.7 pan clamping */

static void t6_7_pan_clamp(void)
{
    const Config* c = config();

    /* Clamping on: the media is never pushed out of the media area. */
    config_set("pan-beyond-edges", "false");
    config_set("zoom-step", "10");          /* one pan press = 10% of the media */
    Frame* f = scene_with("seed8.png", 640, 480);

    press(CMD_PAN_LEFT, 20);
    MediaRect r = current_rect();
    f = refreshed(f);
    expect(r.x0 == 632 && r.x1 == 640,
           "a 1760px pan is clamped to the area's right edge; got (%d,%d)", r.x0, r.x1);

    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x0 == 632 && x1 == 640 && y0 == 236 && y1 == 244,
           "the whole 8x8 media is visible at (%d,%d)-(%d,%d)", x0, y0, x1, y1);

    int er, eg, eb, ea;
    fixture_expected_pixel(1, 7, 4, &er, &eg, &eb, &ea);
    expect_region_is(f, 639, 240, 639, 240, er, eg, eb, 255,
                     "the last media column sits at the area's right edge");
    expect_region_is(f, 631, 240, 631, 240,
                     c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                     "beyond the media edge is the display background");

    /* The pan itself stops at the limit, so one press back moves the media
       instead of unwinding hundreds of presses. */
    press(CMD_PAN_RIGHT, 1);
    r = current_rect();
    expect(r.x0 == 632 - 80, "one press back pans by one step (80 px); x0 = %d", r.x0);

    /* Clamping off: the media can be panned completely out of view. */
    config_set("pan-beyond-edges", "true");
    transform_set_mode(ZOOM_HUNDRED);       /* resets the pan */
    press(CMD_PAN_LEFT, 20);
    r = current_rect();
    f = refreshed(f);
    expect(r.x0 >= 640, "with pan-beyond-edges the media may leave the area entirely; x0 = %d", r.x0);
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x1 <= x0 || y1 <= y0, "nothing of the media is visible, yet the rect is %dx%d",
           x1 - x0, y1 - y0);
    expect_region_is(f, 0, 0, 639, 479,
                     c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                     "everything beyond the panned-out media is display background");

    test_close_scene(f);
}

/* --------------------------------------------------------- T6.8 nearest upscale */

static void t6_8_upscale_nearest(void)
{
    unsigned char src[8] = { 10, 20, 30, 255,  20, 40, 60, 128 };   /* 2x1 */
    unsigned char dst[16];

    expect(scale_nearest(src, 2, 1, dst, 4, 1), "scale_nearest could not run");

    const int want[4] = { 10, 10, 20, 20 };
    for (int x = 0; x < 4; ++x)
        expect(dst[x * 4] == want[x],
               "nearest upscale of [10,20] gives %d at x=%d, expected %d",
               dst[x * 4], x, want[x]);
    expect(dst[3] == 255 && dst[11] == 128, "nearest carries the alpha of the source pixel");
    expect(dst[8] == 20 && dst[9] == 40 && dst[10] == 60, "nearest copies all three channels");
}

/* --------------------------------------------------------- T6.9 linear upscale */

static void t6_9_upscale_linear(void)
{
    unsigned char src[8] = { 10, 20, 30, 255,  20, 40, 60, 255 };   /* 2x1 */
    unsigned char dst[16];

    expect(scale_linear(src, 2, 1, dst, 4, 1), "scale_linear could not run");

    const int want[4] = { 10, 15, 20, 20 };
    for (int x = 0; x < 4; ++x)
        expect(dst[x * 4] == want[x],
               "linear upscale of [10,20] gives %d at x=%d, expected %d",
               dst[x * 4], x, want[x]);

    /* A 2x2 to 4x4 upsample is the same rule on both axes. */
    unsigned char sq[16] = { 0,0,0,255,   100,0,0,255,
                             0,100,0,255, 100,100,0,255 };
    unsigned char out[64];
    expect(scale_linear(sq, 2, 2, out, 4, 4), "scale_linear could not run on a 2x2");

    /* Dest (1,1) overlaps the source span [0.5,1) on both axes, so it is the
       average of the four corners with equal weight. */
    int r = out[((size_t)1 * 4 + 1) * 4];
    int g = out[((size_t)1 * 4 + 1) * 4 + 1];
    expect(r == 50 && g == 50, "linear (1,1) is %d,%d; the weighted corners give 50,50", r, g);
}

/* -------------------------------------------------------- T6.10 area downsample */

static void t6_10_downsample_area(void)
{
    unsigned char src[16] = { 10,0,0,255,  20,0,0,255,  30,0,0,255,  40,0,0,255 };  /* 4x1 */
    unsigned char dst[8];

    /* "linear" is the config's name for the area kernel on a shrinking axis. */
    expect(scale_linear(src, 4, 1, dst, 2, 1), "area downsample could not run");
    expect(dst[0] == 15 && dst[4] == 35,
           "area average of [10,20,30,40] to 2 pixels is %d,%d, expected 15,35",
           dst[0], dst[4]);

    unsigned char sq[16] = { 1,0,0,255,  2,0,0,255,
                             3,0,0,255,  4,0,0,255 };
    unsigned char one[4];
    expect(scale_area(sq, 2, 2, one, 1, 1), "scale_area could not run");
    expect(one[0] == 3, "the area average of 1,2,3,4 is %d, expected 3 (2.5 rounded)", one[0]);
    expect(one[3] == 255, "the alpha is averaged too, not dropped");

    /* Nearest on a shrinking axis picks the source pixel containing the span. */
    unsigned char nearest_dst[8];
    expect(scale_nearest(src, 4, 1, nearest_dst, 2, 1), "nearest downsample could not run");
    expect(nearest_dst[0] == 10 && nearest_dst[4] == 30,
           "nearest downsample of [10,20,30,40] is %d,%d, expected 10,30",
           nearest_dst[0], nearest_dst[4]);
}

/* ------------------------------------------------------ T6.11 the four kernels */

static void t6_11_four_mode_configs(void)
{
    const Config* c = config();

    config_set("upscale-image",    "linear");
    config_set("downscale-image",  "nearest");
    config_set("upscale-video",    "nearest");
    config_set("downscale-video",  "linear");

    expect(scale_method_for(c, 0, 10, 10, 20, 20) == KERNEL_LINEAR,
           "an image that grows must use upscale-image (linear)");
    expect(scale_method_for(c, 0, 20, 20, 10, 10) == KERNEL_NEAREST,
           "an image that shrinks must use downscale-image (nearest)");
    expect(scale_method_for(c, 1, 10, 10, 20, 20) == KERNEL_NEAREST,
           "a video that grows must use upscale-video (nearest)");
    expect(scale_method_for(c, 1, 20, 20, 10, 10) == KERNEL_LINEAR,
           "a video that shrinks must use downscale-video (linear)");

    /* One axis grows while the other shrinks: the kernel of the axis that
       moves is the one that matters. */
    expect(scale_method_for(c, 0, 10, 20, 20, 10) == KERNEL_LINEAR,
           "a mixed image pair follows the growing axis (upscale-image)");
    expect(scale_method_for(c, 0, 10, 10, 10, 10) == KERNEL_NEAREST,
           "an unchanged size is copied pixel for pixel");
    expect(scale_method_for(c, 0, 10, 10, 10, 11) == KERNEL_LINEAR,
           "one axis unchanged and one growing is an upscale (upscale-image), "
           "not a downsample");

    config_set("upscale-image",    "nearest");
    config_set("downscale-image",  "linear");
    expect(scale_method_for(c, 0, 10, 10, 20, 20) == KERNEL_NEAREST,
           "the config is read live, not at load time");
}

/* ------------------------------------------------------ T6.12 the checkerboard */

static void expect_checker_pixel(const Frame* f, int x, int y, int tile, const char* what)
{
    const Config* c = config();
    int r, g, b, a;
    if (!frame_px(f, x, y, &r, &g, &b, &a)) {
        expect(0, "screen pixel (%d,%d) is outside the capture", x, y);
        return;
    }

    int want[3];
    for (int i = 0; i < 3; ++i) {
        int v = c->media_bg[i];
        want[i] = (v + 64 <= 255) ? v + 64 : v - 64;
    }
    int tx = x / tile, ty = y / tile;
    if (((tx + ty) & 1) == 0)
        for (int i = 0; i < 3; ++i) want[i] = c->media_bg[i];

    expect(r == want[0] && g == want[1] && b == want[2],
           "%s: screen pixel (%d,%d) is %d,%d,%d; the tile (%d,%d) of a %d,%d,%d background "
           "is %d,%d,%d", what, x, y, r, g, b, tx, ty,
           c->media_bg[0], c->media_bg[1], c->media_bg[2], want[0], want[1], want[2]);
}

static void t6_12_checkerboard_invariant(void)
{
    config_set("checker-tile", "8");
    config_set("media-background-mode", "checkerboard");
    config_set_colour("media-background", 64, 64, 64);

    Frame* f = scene_with("clear8.png", 640, 480);
    int tile = dpi_scale(config()->checker_tile, window_dpi());

    /* The pattern is defined by the client-anchored grid, not by the media. */
    for (int x = 316; x < 324; ++x)
        expect_checker_pixel(f, x, 236, tile, "the checkerboard under the media at 100% zoom");

    /* Outside the media rect there is no checkerboard at all. */
    expect_region_is(f, 315, 236, 315, 243,
                     config()->display_bg[0], config()->display_bg[1], config()->display_bg[2], 255,
                     "outside the media rect the display background shows");

    /* Zoom 4x: the tiles do not move. Every screen pixel that is inside the
       media at both zooms keeps exactly the colour it had before. */
    config_set("zoom-step", "1");
    press(CMD_ZOOM_IN, 2);
    ui_invalidate();
    Frame* g = frame_capture();

    MediaRect r = current_rect();
    expect(r.dw == 32 && r.dh == 32, "two doublings give %dx%d, expected 32x32", r.dw, r.dh);
    expect(r.x0 <= 316 && r.x1 >= 324 && r.y0 <= 236 && r.y1 >= 244,
           "the 4x media still covers the screen area being probed");

    for (int y = 236; y < 244; ++y)
        for (int x = 316; x < 324; ++x) {
            int r1, g1, b1, a1, r2, g2, b2, a2;
            frame_px(f, x, y, &r1, &g1, &b1, &a1);
            frame_px(g, x, y, &r2, &g2, &b2, &a2);
            expect(r1 == r2 && g1 == g2 && b1 == b2,
                   "the checkerboard moved with the zoom: screen pixel (%d,%d) is %d,%d,%d at 4x "
                   "but was %d,%d,%d at 1x", x, y, r2, g2, b2, r1, g1, b1);
        }

    for (int x = 316; x < 324; ++x)
        expect_checker_pixel(g, x, 236, tile, "the same screen pixel at 4x zoom");

    frame_free(g);
    test_close_scene(f);
}

/* --------------------------------------------------------- T6.13 Fit leaves bars */

static void t6_13_fit_bars_visible(void)
{
    config_set("pan-beyond-edges", "false");
    Frame* f = scene_with("media100x50.ppm", 200, 200);

    transform_set_mode(ZOOM_FIT);
    ui_invalidate();

    const Config* c = config();
    expect_region_is(f, 0, 0, 199, 49, c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                     "Fit leaves display-background bars above the media");
    expect_region_is(f, 0, 150, 199, 199, c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                     "Fit leaves display-background bars below the media");

    int er, eg, eb, ea;
    fixture_expected_pixel(13, 50, 25, &er, &eg, &eb, &ea);
    expect_region_is(f, 100, 100, 100, 100, er, eg, eb, 255,
                     "the Fit-scaled media is still composited where it lives");

    test_close_scene(f);
}

/* ---------------------------------------------------- T6.14 zoom out stops at Fit */

static void t6_14_zoom_out_clamped_at_fit(void)
{
    config_set("pan-beyond-edges", "false");
    Frame* f = scene_with("media100x50.ppm", 200, 200);

    transform_set_mode(ZOOM_FIT);
    ui_invalidate();

    press(CMD_ZOOM_OUT, 10);
    long long n, d;
    transform_zoom_rational(&n, &d);
    expect(n == 2 && d == 1,
           "zooming out below Fit with pan-beyond-edges off is clamped to Fit: got %lld/%lld", n, d);
    expect(transform_mode() == ZOOM_FIT,
           "a clamped zoom-out leaves the mode at Fit rather than making it custom");

    MediaRect r = current_rect();
    expect(r.dw == 200 && r.dh == 100, "the media is still displayed as %dx%d", r.dw, r.dh);

    test_close_scene(f);
}

/* ------------------------------------------------ T6.15 zoom out to a single pixel */

static void t6_15_zoom_floor_one_pixel(void)
{
    config_set("pan-beyond-edges", "true");
    config_set("zoom-step", "1");
    Frame* f = scene_with("media100x50.ppm", 200, 200);

    press(CMD_ZOOM_OUT, 20);
    long long n, d;
    transform_zoom_rational(&n, &d);
    expect(n == 1 && d == 100,
           "the zoom floor for a 100x50 media is 1/100, got %lld/%lld", n, d);

    int dw, dh;
    transform_displayed_size(100, 50, n, d, &dw, &dh);
    expect(dw == 1 && dh == 1, "at the floor the media renders as %dx%d, expected 1x1", dw, dh);

    ui_invalidate();
    frame_free(f);
    f = frame_capture();

    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x1 - x0 == 1 && y1 - y0 == 1, "one pixel of media is visible: %dx%d", x1 - x0, y1 - y0);

    /* Downscaling averages the whole media: the one rendered pixel is the area
       average of all 100x50 of them. */
    long long sr = 0, sg = 0, sb = 0;
    for (int y = 0; y < 50; ++y)
        for (int x = 0; x < 100; ++x) {
            int r, g, b, a;
            fixture_expected_pixel(13, x, y, &r, &g, &b, &a);
            sr += r; sg += g; sb += b;
            (void)a;
        }
    expect_region_is(f, x0, y0, x0, y0,
                     (int)((sr + 2500) / 5000), (int)((sg + 2500) / 5000),
                     (int)((sb + 2500) / 5000), 255,
                     "the single rendered pixel is the area average of the media");

    press(CMD_ZOOM_OUT, 5);
    transform_zoom_rational(&n, &d);
    expect(n == 1 && d == 100, "zooming out further stays at the floor: %lld/%lld", n, d);

    test_close_scene(f);
}

/* ------------------------------------------------------ T6.16 the integer rails */

/* The exact value of destination cell (dx,dy) when an 8x8 seeded source is
   displayed with D cells along each axis: the weighted average of the source
   pixels the cell covers, with the same integer weights scale.c uses. */
static void rail_expected(long long dx, long long dy, long long D, int out[3])
{
    const long long S = 8;
    long long sx = dx * S / D, sy = dy * S / D;
    long long fx = (dx * S) % D, fy = (dy * S) % D;
    if (sx > S - 1) sx = S - 1;
    if (sy > S - 1) sy = S - 1;
    long long nx = sx + 1, ny = sy + 1;
    if (nx > S - 1) nx = S - 1;
    if (ny > S - 1) ny = S - 1;

    long long w[4] = { (D - fx) * (D - fy), (D - fx) * fy,
                       fx * (D - fy),       fx * fy };
    int px[4] = { (int)sx, (int)sx, (int)nx, (int)nx };
    int py[4] = { (int)sy, (int)ny, (int)sy, (int)ny };

    long long tot = D * D;
    long long sum[3] = { 0, 0, 0 };
    for (int i = 0; i < 4; ++i) {
        int r, g, b, a;
        fixture_expected_pixel(1, px[i], py[i], &r, &g, &b, &a);
        sum[0] += w[i] * r;
        sum[1] += w[i] * g;
        sum[2] += w[i] * b;
    }
    for (int i = 0; i < 3; ++i) out[i] = (int)((sum[i] + tot / 2) / tot);
}

static void t6_16_zoom_rails(void)
{
    const long long MAG = 1LL << 30;

    long long n = 1LL << 60, d = 3;
    transform_quantise(&n, &d);
    expect(n > 0 && d > 0 && n <= MAG && d <= MAG,
           "quantising %lld/%lld leaves the rails: %lld/%lld", 1LL << 60, 3LL, n, d);
    expect(d >= 1, "the denominator after quantising is %lld", d);

    int dw, dh;
    transform_displayed_size(1, 1, 1LL << 40, 1, &dw, &dh);
    expect(dw == (1 << 27) && dh == (1 << 27),
           "a displayed side saturates at the limit: %dx%d", dw, dh);

    /* Repeated zooming through the UI must never overflow the rational. */
    Frame* f = scene_with("seed8.png", 640, 480);
    config_set("zoom-step", "10");
    transform_set_mode(ZOOM_HUNDRED);
    ui_invalidate();

    press(CMD_ZOOM_IN, 40);
    transform_zoom_rational(&n, &d);
    expect(n > 0 && d > 0 && n <= MAG && d <= MAG,
           "40 zoom-ins with step 10 give %lld/%lld, which is outside the rails", n, d);

    MediaRect r = current_rect();
    ui_invalidate();
    int cw, ch;
    transform_displayed_size(8, 8, n, d, &cw, &ch);
    expect(r.dw == cw && r.dh == ch,
           "the composite sizes the media as the model computes it: %dx%d vs %dx%d",
           r.dw, r.dh, cw, ch);
    expect(r.x0 + r.dw == r.x1 && r.y0 + r.dh == r.y1,
           "the rect is consistent with its own size: (%d,%d)-(%d,%d) of %dx%d",
           r.x0, r.y0, r.x1, r.y1, r.dw, r.dh);
    expect(r.dw > 0 && r.dw <= (1 << 27) && r.dh > 0 && r.dh <= (1 << 27),
           "the displayed side stays inside the limit: %dx%d", r.dw, r.dh);

    /* A cell at the rail carries the biggest weights the model allows, so this
       is where the exact sums come closest to leaving 64 bits. A linear upscale
       of an 8x8 media must still give the exact average of the pixels the cell
       covers. */
    config_set("upscale-image", "linear");
    f = refreshed(f);

    int checked = 0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            long long dx = (long long)x - r.x0, dy = (long long)y - r.y0;
            if (dx < 0 || dy < 0 || dx >= r.dw || dy >= r.dh) continue;

            int want[3], got_r, got_g, got_b, got_a;
            rail_expected(dx, dy, r.dw, want);
            if (!frame_px(f, x, y, &got_r, &got_g, &got_b, &got_a)) continue;
            expect(got_r == want[0] && got_g == want[1] && got_b == want[2],
                   "a cell at the rail samples %d,%d,%d; its exact weights give "
                   "%d,%d,%d", got_r, got_g, got_b, want[0], want[1], want[2]);
            ++checked;
        }
    }
    expect(checked > 0, "the rail composite sampled no cells");

    test_close_scene(f);
}

/* ------------------------------------------------- T6.17 pan follows the zoom */

static void t6_17_pan_step_follows_zoom(void)
{
    Frame* f = scene_with("seed8.png", 640, 480);
    config_set("zoom-step", "0.5");
    transform_set_mode(ZOOM_HUNDRED);
    ui_invalidate();

    MediaRect before = current_rect();
    press(CMD_PAN_UP, 1);
    MediaRect after = current_rect();
    ui_invalidate();
    expect(after.y0 - before.y0 == 4,
           "one pan press moves an 8px media by 4 px at 100%% zoom, got %d px",
           after.y0 - before.y0);

    config_set("zoom-step", "1");
    press(CMD_ZOOM_IN, 2);              /* 4x: the media is 32 px on screen */
    config_set("zoom-step", "0.5");
    ui_invalidate();

    before = current_rect();
    press(CMD_PAN_UP, 1);
    after = current_rect();
    ui_invalidate();
    expect(after.y0 - before.y0 == 16,
           "at 4x zoom the same pan press moves 16 px, got %d", after.y0 - before.y0);

    test_close_scene(f);
}

/* ------------------------------------------------- T6.18 solid media background */

static void t6_18_solid_media_background(void)
{
    config_set("media-background-mode", "solid");
    config_set_colour("media-background", 250, 100, 20);

    Frame* f = scene_with("clear8.png", 640, 480);
    expect_region_is(f, 316, 236, 323, 243, 250, 100, 20, 255,
                     "a fully transparent media shows the solid media background");
    expect_region_is(f, 315, 236, 315, 243,
                     config()->display_bg[0], config()->display_bg[1], config()->display_bg[2], 255,
                     "the solid background stops at the media edge");

    test_close_scene(f);
}

/* ------------------------------------------------- T6.19 the pan key directions */

static void t6_19_pan_directions(void)
{
    Frame* f = scene_with("seed8.png", 640, 480);
    config_set("zoom-step", "0.5");      /* one press = 4 px of an 8 px media */
    transform_set_mode(ZOOM_HUNDRED);
    ui_invalidate();

    /* The keys steer the view, so the media slides the other way. */
    static const struct { int vk; int dx; int dy; const char* name; } keys[] = {
        { 'A',  4,  0, "A" },
        { 'D', -4,  0, "D" },
        { 'W',  0,  4, "W" },
        { 'S',  0, -4, "S" },
    };

    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        int before_count = input_command_exec_count(CMD_PAN_LEFT) +
                           input_command_exec_count(CMD_PAN_RIGHT) +
                           input_command_exec_count(CMD_PAN_UP) +
                           input_command_exec_count(CMD_PAN_DOWN);
        MediaRect before = current_rect();
        ui_send_key(keys[i].vk);
        MediaRect after = current_rect();
        int after_count = input_command_exec_count(CMD_PAN_LEFT) +
                          input_command_exec_count(CMD_PAN_RIGHT) +
                          input_command_exec_count(CMD_PAN_UP) +
                          input_command_exec_count(CMD_PAN_DOWN);
        expect(after_count == before_count + 1,
               "%s did not reach a pan command (binding for %d is %d)",
               keys[i].name, keys[i].vk, input_binding_for_key(keys[i].vk));
        expect(after.x0 - before.x0 == keys[i].dx && after.y0 - before.y0 == keys[i].dy,
               "%s pans the view by (%d,%d), moving the media by (%d,%d), got (%d,%d)",
               keys[i].name, keys[i].dx, keys[i].dy, keys[i].dx, keys[i].dy,
               after.x0 - before.x0, after.y0 - before.y0);
    }

    /* A single press of A shows the media's first column on the left edge. */
    transform_set_mode(ZOOM_HUNDRED);
    ui_invalidate();
    press(CMD_PAN_LEFT, 1);
    ui_invalidate();
    f = refreshed(f);

    int er, eg, eb, ea;
    fixture_expected_pixel(1, 0, 0, &er, &eg, &eb, &ea);
    expect_region_is(f, 320, 236, 320, 236, er, eg, eb, 255,
                     "A pans the view left, so the media's first column sits at x=320");

    test_close_scene(f);
}


/* ------------------------- T6.23 a wheel message carries many notches */

static void t6_23_wheel_notches(void)
{
    Frame* f = scene_with("media100x50.ppm", 640, 480);
    config_set("zoom-step", "1");
    transform_set_mode(ZOOM_HUNDRED);
    ui_invalidate();

    int composites0 = render_composite_count();
    int accum0 = input_wheel_accum();

    /* A notch is WHEEL_DELTA units; a fast scroll delivers several notches in
       one message and every one of them is a step, exactly like ten separate
       clicks. */
    ui_mouse_wheel(320, 240, 10 * WHEEL_DELTA);

    long long n, d;
    transform_zoom_rational(&n, &d);
    expect(n == 1024 && d == 1, "ten notches zoomed by %lld/%lld, expected 1024/1", n, d);

    MediaRect r = current_rect();
    expect(r.dw == 102400 && r.dh == 51200, "the 100x50 media at 1024/1 displays as %dx%d",
           r.dw, r.dh);

    expect(input_wheel_accum() - accum0 == 10 * WHEEL_DELTA,
           "the wheel accumulated %d units", input_wheel_accum() - accum0);
    expect(render_composite_count() == composites0 + 1,
           "one wheel message repainted %d scenes", render_composite_count() - composites0);

    test_close_scene(f);
}

/* ------------------- T6.26 a drag keeps working outside the window */

static void t6_26_drag_past_the_window_edge(void)
{
    config_set("pan-beyond-edges", "true");     /* unclamped: the pan is measurable */
    Frame* f = scene_with("media100x50.ppm", 640, 480);
    transform_set_mode(ZOOM_HUNDRED);
    ui_invalidate();

    RECT cl;
    GetClientRect(window_handle(), &cl);
    int start_x = cl.right / 2, start_y = cl.bottom / 2;
    int far_x = cl.right + 200;                 /* outside the client area */

    ui_mouse_down(start_x, start_y);
    expect(GetCapture() == window_handle(), "the press did not take mouse capture");

    MediaRect before = current_rect();
    ui_mouse_move(cl.right - 1, start_y);
    ui_mouse_move(far_x, start_y);              /* the pointer has left the window */
    MediaRect after = current_rect();
    expect(after.x0 - before.x0 == far_x - start_x,
           "the media followed the pointer by %d px, expected %d",
           after.x0 - before.x0, far_x - start_x);

    ui_mouse_up(far_x, start_y);                /* released outside the window */
    expect(GetCapture() == NULL, "the release left mouse capture in place");
    expect(input_drag_active() == 0, "the drag was still active after the release");

    MediaRect now = current_rect();
    ui_mouse_move(start_x, start_y);            /* pointer back inside, no button held */
    expect(current_rect().x0 == now.x0, "a move without a held button panned the media");

    test_close_scene(f);
}

/* ------------------- T6.27 losing mouse capture ends the drag */

static void t6_27_capture_lost_ends_drag(void)
{
    config_set("pan-beyond-edges", "true");
    Frame* f = scene_with("media100x50.ppm", 640, 480);
    transform_set_mode(ZOOM_HUNDRED);
    ui_invalidate();

    int drags0 = input_drag_count();

    ui_mouse_down(100, 100);
    ui_mouse_move(160, 100);
    expect(input_drag_active() == 1, "pressing and moving did not start a drag");

    /* Capturing the mouse again for the same window is not a lost capture. */
    SetCapture(window_handle());
    input_pump();
    expect(input_drag_active() == 1, "a repeated capture ended the drag");

    ReleaseCapture();                    /* the system takes the capture away */
    input_pump();

    expect(input_drag_active() == 0, "the drag survived the lost capture");
    expect(input_drag_count() == drags0 + 1, "the interrupted drag counted as %d drags",
           input_drag_count() - drags0);

    MediaRect before = current_rect();
    ui_mouse_move(400, 100);                    /* the pointer still travels */
    expect(current_rect().x0 == before.x0, "the media kept following the pointer without capture");

    test_close_scene(f);
}

/* ------------------- T6.28 a clamped drag stops at the area edge */

static void t6_28_drag_is_clamped(void)
{
    config_set("pan-beyond-edges", "false");
    Frame* f = scene_with("media1200x600.ppm", 640, 480);
    transform_set_mode(ZOOM_FIT);               /* 640x320 in a 640x480 area */
    ui_invalidate();

    MediaRect r = current_rect();
    expect(r.x0 == 0 && r.x1 == 640 && r.y0 == 80 && r.y1 == 400,
           "Fit puts the media at (%d,%d)-(%d,%d)", r.x0, r.y0, r.x1, r.y1);

    ui_mouse_down(100, 200);
    ui_mouse_move(100, 400);
    ui_mouse_move(100, 600);                   /* the pointer leaves the window */
    ui_mouse_up(100, 600);
    r = current_rect();
    expect(r.y0 == 160 && r.y1 == 480 && r.x0 == 0 && r.x1 == 640,
           "the drag stopped at the bottom edge: (%d,%d)-(%d,%d)", r.x0, r.y0, r.x1, r.y1);

    ui_mouse_drag(100, 200, 100, -100);        /* 300 px up, past the top edge */
    r = current_rect();
    expect(r.y0 == 0 && r.y1 == 320, "dragging up stopped at the top edge: (%d,%d)", r.y0, r.y1);

    test_close_scene(f);
}

/* ------------------- T6.29 an anchored zoom keeps the media inside the area */

static void t6_29_zoom_keeps_media_inside(void)
{
    config_set("pan-beyond-edges", "false");
    config_set("zoom-step", "1");
    Frame* f = scene_with("media100x50.ppm", 200, 200);
    transform_set_mode(ZOOM_HUNDRED);          /* origin (50,75) */
    ui_invalidate();

    /* Anchored at the top-left corner: without clamping the media would end up
       at (100,150)-(300,250), outside the area. */
    ui_mouse_wheel(0, 0, WHEEL_DELTA);
    MediaRect r = current_rect();
    expect(r.x0 >= 0 && r.y0 >= 0 && r.x1 <= 200 && r.y1 <= 200,
           "the anchored zoom put the media at (%d,%d)-(%d,%d)", r.x0, r.y0, r.x1, r.y1);

    test_close_scene(f);
}

/* ----------------------- T6.30 the pan step at the largest zoom */

static void t6_30_pan_step_at_the_rails(void)
{
    Frame* f = scene_with("seed8.png", 640, 480);
    config_set("zoom-step", "10");
    transform_set_mode(ZOOM_HUNDRED);
    ui_invalidate();
    press(CMD_ZOOM_IN, 40);                 /* the displayed side saturates at 2^30 */

    int dx, dy;
    transform_pan_delta(&dx, &dy);
    expect(dx > 0 && dy > 0, "the pan step at the maximum zoom is %d,%d", dx, dy);

    MediaRect before = current_rect();
    press(CMD_PAN_RIGHT, 1);
    press(CMD_PAN_DOWN, 1);
    MediaRect after = current_rect();
    ui_invalidate();

    expect(after.x0 < before.x0, "panning right did not slide the media left: %d -> %d",
           before.x0, after.x0);
    expect(after.y0 < before.y0, "panning down did not slide the media up: %d -> %d",
           before.y0, after.y0);
    expect(after.x0 + after.dw == after.x1 && after.y0 + after.dh == after.y1,
           "the panned rect disagrees with its size: (%d,%d)-(%d,%d) of %dx%d",
           after.x0, after.y0, after.x1, after.y1, after.dw, after.dh);
    expect(after.x1 <= INT_MAX && after.y1 <= INT_MAX &&
           after.x0 >= INT_MIN && after.y0 >= INT_MIN,
           "the rect left the int range: (%d,%d)-(%d,%d)",
           after.x0, after.y0, after.x1, after.y1);

    test_close_scene(f);
}

/* -------------------------- T6.31 the zoom percentage is bounded */

static void t6_31_zoom_percent_bounded(void)
{
    /* A 1x1 media at the rail is a zoom of 1<<27, i.e. 13,421,772,800 percent -
       more than an int can hold, so the read-out saturates. */
    Frame* f = scene_with("dot.png", 640, 480);
    transform_set_mode(ZOOM_HUNDRED);
    expect(transform_zoom_percent() == 100, "100%% zoom reads %d%%",
           transform_zoom_percent());

    config_set("zoom-step", "10");
    press(CMD_ZOOM_IN, 40);
    long long n, d;
    transform_zoom_rational(&n, &d);
    expect(transform_zoom_percent() == INT_MAX,
           "the zoom %lld/%lld reads %d percent", n, d, transform_zoom_percent());

    press(CMD_ZOOM_OUT, 1);
    transform_zoom_rational(&n, &d);
    long long pct = (n * 100 + d / 2) / d;
    expect(pct <= INT_MAX && transform_zoom_percent() == (int)pct,
           "the zoom %lld/%lld reads %d percent, expected %lld",
           n, d, transform_zoom_percent(), pct);

    test_close_scene(f);
}

void register_phase6_tests(void)
{
    test_register("T6.1",  "fit vs fill zoom are exact rationals",              t6_1_fit_vs_fill);
    test_register("T6.2",  "100% zoom displays the media pixel for pixel",      t6_2_zoom_100);
    test_register("T6.3",  "the zoom step is an exact rational",                t6_3_plus_minus_step);
    test_register("T6.4",  "wheel zoom is anchored at the cursor",              t6_4_wheel_anchor);
    test_register("T6.5",  "resizing recomputes Fit and Fill",                  t6_5_resize_fit);
    test_register("T6.6",  "resizing at 100% keeps the relative centre",        t6_6_resize_100pct);
    test_register("T6.7",  "pan clamping with and without pan-beyond-edges",    t6_7_pan_clamp);
    test_register("T6.8",  "nearest upscale duplicates the source pixels",      t6_8_upscale_nearest);
    test_register("T6.9",  "linear upscale interpolates exactly",               t6_9_upscale_linear);
    test_register("T6.10", "downsampling averages the overlapped area",         t6_10_downsample_area);
    test_register("T6.11", "the four scale configs select the right kernel",    t6_11_four_mode_configs);
    test_register("T6.12", "the checkerboard is anchored to the client origin", t6_12_checkerboard_invariant);
    test_register("T6.13", "Fit leaves display-background bars",                t6_13_fit_bars_visible);
    test_register("T6.14", "zooming out stops at Fit when clamped",             t6_14_zoom_out_clamped_at_fit);
    test_register("T6.15", "zooming out ends at a single rendered pixel",       t6_15_zoom_floor_one_pixel);
    test_register("T6.16", "zoom rationals stay inside the integer rails",      t6_16_zoom_rails);
    test_register("T6.17", "the pan step follows the zoom level",               t6_17_pan_step_follows_zoom);
    test_register("T6.18", "a solid media background fills the media rect",     t6_18_solid_media_background);
    test_register("T6.19", "the WASD keys pan in the direction they name",       t6_19_pan_directions);
    test_register("T6.23", "a wheel message with several notches zooms that many steps", t6_23_wheel_notches);
    test_register("T6.26", "a drag keeps panning when the pointer leaves the window",     t6_26_drag_past_the_window_edge);
    test_register("T6.27", "losing mouse capture ends the drag",                          t6_27_capture_lost_ends_drag);
    test_register("T6.28", "a clamped drag stops at the edge of the media area",          t6_28_drag_is_clamped);
    test_register("T6.29", "an anchored zoom keeps the media inside the area",            t6_29_zoom_keeps_media_inside);
    test_register("T6.30", "the pan step stays a positive int at the largest zoom",       t6_30_pan_step_at_the_rails);
    test_register("T6.31", "the zoom percentage is exact and bounded",                    t6_31_zoom_percent_bounded);

    register_phase6_render_tests();
}
