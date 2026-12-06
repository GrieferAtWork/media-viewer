#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase6_render.h"

#include "../media.h"
#include "../config.h"
#include "../input.h"
#include "../transform.h"
#include "../window.h"
#include "../render.h"
#include "../image.h"
#include "../util.h"

#include <stdlib.h>

/* --------------------------------------------------------------------------
   Phase 6: the zoom/pan model.

   Zoom is a rational zn/zd, so every expectation here is exact: Fit of a
   100x50 media in a 200x200 area is 2/1, two steps of 15% is 529/400, and a
   displayed size is round(src * zn / zd) with integer arithmetic.
   -------------------------------------------------------------------------- */

/* ui_invalidate() repaints the stage; a captured frame is only current if it
   is taken after the repaint, so refresh it before probing pixels. */
static Frame* refreshed(Window* win, Frame* f)
{
    ui_invalidate(window_render(win));
    test_frame_free(f);
    return test_frame_capture(win, window_render(win));
}

/* ---------------------------------------------------------- T6.1 fit vs fill */

static void t6_1_fit_vs_fill_body(Window* win)
{
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);
    long long n, d;
    int x0, y0, x1, y1;

    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 2 && d == 1, "Fit of 100x50 in 200x200 is %lld/%lld, not 2/1", n, d);
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 200 && y1 - y0 == 100,
           "Fit displays the 100x50 media as %dx%d, expected 200x100", x1 - x0, y1 - y0);

    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FILL);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 4 && d == 1, "Fill of 100x50 in 200x200 is %lld/%lld, not 4/1", n, d);
    MediaRect r = test_display_rect(win);
    expect(r.dw == 400 && r.dh == 200, "Fill displays %dx%d, expected 400x200", r.dw, r.dh);
    expect(r.clipped, "Fill at 4x in a 200x200 area has to be clipped");
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 200 && y1 - y0 == 200, "the clipped Fill rect is %dx%d", x1 - x0, y1 - y0);

    test_close_scene(win, f);
}

static void t6_1_fit_vs_fill(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_1_fit_vs_fill_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T6.2 100% zoom */

static void t6_2_zoom_100_body(Window* win)
{
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);   /* the harness pins 100% */
    long long n, d;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "the default view is Fit, not 100%%: zoom is %lld/%lld", n, d);

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 100 && y1 - y0 == 50,
           "100%% zoom displays %dx%d of a 100x50 media", x1 - x0, y1 - y0);
    expect(x0 == 50 && y0 == 75, "the 100x50 media sits at (%d,%d), expected (50,75)", x0, y0);

    int er, eg, eb, ea;
    fixture_expected_pixel(13, 0, 0, &er, &eg, &eb, &ea);
    expect_region_is(f, x0, y0, x0, y0, er, eg, eb, 255, "100% zoom shows the media pixel for pixel");

    test_close_scene(win, f);
}

static void t6_2_zoom_100(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_2_zoom_100_body(win);
    window_destroy(win);
}

/* ------------------------------------------------------ T6.3 the zoom step is exact */

static void t6_3_plus_minus_step_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    long long n, d;

    config_set("zoom-step", "0.15");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    test_press(win, CMD_ZOOM_IN, 2);
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 529 && d == 400,
           "two zoom-ins with zoom-step 0.15 give %lld/%lld; 1.15^2 is exactly 529/400", n, d);

    MediaRect r = test_display_rect(win);
    expect(r.dw == 11 && r.dh == 11, "8 pixels at 529/400 render as %dx%d, expected 11x11", r.dw, r.dh);

    test_press(win, CMD_ZOOM_OUT, 2);
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "zooming out twice returns to 1/1, got %lld/%lld", n, d);

    /* The step itself is a config value: 0.5 halves-and-doubles in one press. */
    config_set("zoom-step", "0.5");
    test_press(win, CMD_ZOOM_IN, 1);
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 3 && d == 2, "zoom-step 0.5 turns 1/1 into %lld/%lld, expected 3/2", n, d);

    test_close_scene(win, f);
}

static void t6_3_plus_minus_step(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_3_plus_minus_step_body(win);
    window_destroy(win);
}

/* ------------------------------------------------------- T6.4 wheel zoom anchor */

static void t6_4_wheel_anchor_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    config_set("zoom-step", "1");          /* every wheel notch doubles the zoom */

    /* At 100% the 8x8 media occupies (316,236)-(324,244); the cursor at
       (320,240) sits on media pixel (4,4). */
    input_handle_mouse_wheel(win, 320, 240, 120);
    MediaRect r = test_display_rect(win);
    f = refreshed(win, f);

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
    input_handle_mouse_wheel(win, 316, 236, 120);
    r = test_display_rect(win);
    f = refreshed(win, f);

    expect(r.dw == 32 && r.dh == 32, "a second doubling gives %dx%d, expected 32x32", r.dw, r.dh);
    expect(r.x0 == 308 && r.y0 == 228,
           "zooming about (316,236) leaves the anchor at the media corner (308,228), got (%d,%d)",
           r.x0, r.y0);

    fixture_expected_pixel(1, 0, 0, &er, &eg, &eb, &ea);
    expect_region_is(f, 308, 228, 309, 229, er, eg, eb, 255,
                     "the anchored media corner stays at the cursor");

    test_close_scene(win, f);
}

static void t6_4_wheel_anchor(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_4_wheel_anchor_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------- T6.5 resizing at Fit/Fill */

static void t6_5_resize_fit_body(Window* win)
{
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);
    long long n, d;

    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    ui_invalidate(window_render(win));

    window_set_size(win, 300, 300);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 3 && d == 1, "Fit after a resize to 300x300 is %lld/%lld, expected 3/1", n, d);
    MediaRect r = test_display_rect(win);
    expect(r.dw == 300 && r.dh == 150, "Fit displays %dx%d, expected 300x150", r.dw, r.dh);

    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FILL);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 6 && d == 1, "Fill in 300x300 is %lld/%lld, expected 6/1", n, d);
    r = test_display_rect(win);
    expect(r.dw == 600 && r.dh == 300, "Fill displays %dx%d, expected 600x300", r.dw, r.dh);

    test_close_scene(win, f);
}

static void t6_5_resize_fit(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_5_resize_fit_body(win);
    window_destroy(win);
}

/* ------------------------------------------------------- T6.6 resizing at 100% */

static void t6_6_resize_100pct_body(Window* win)
{
    Frame* f = test_scene(win, "seed64.png", 400, 300);
    long long n, d;

    MediaRect before = test_display_rect(win);
    int cx_before = (before.x0 + before.x1) / 2;
    int cy_before = (before.y0 + before.y1) / 2;
    expect(cx_before == 200 && cy_before == 150,
           "the 64x64 media is centred at (%d,%d) in a 400x300 client", cx_before, cy_before);

    window_set_size(win, 600, 400);
    ui_invalidate(window_render(win));

    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "resizing at 100%% keeps the zoom, got %lld/%lld", n, d);

    MediaRect after = test_display_rect(win);
    expect(after.x0 == 268 && after.y0 == 168,
           "the media keeps its relative position: its corner is (%d,%d), expected (268,168)",
           after.x0, after.y0);
    expect((after.x0 + after.x1) / 2 == 300 && (after.y0 + after.y1) / 2 == 200,
           "the media centre stays at the centre of the media area");

    test_close_scene(win, f);
}

static void t6_6_resize_100pct(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_6_resize_100pct_body(win);
    window_destroy(win);
}

/* ----------------------------------------------------------- T6.7 pan clamping */

static void t6_7_pan_clamp_body(Window* win)
{
    const Config* c = config();

    /* Clamping on: the media is never pushed out of the media area. */
    config_set("pan-beyond-edges", "false");
    config_set("zoom-step", "10");          /* one pan press = 10% of the media */
    Frame* f = test_scene(win, "seed8.png", 640, 480);

    test_press(win, CMD_PAN_LEFT, 20);
    MediaRect r = test_display_rect(win);
    f = refreshed(win, f);
    expect(r.x0 == 632 && r.x1 == 640,
           "a 1760px pan is clamped to the area's right edge; got (%d,%d)", r.x0, r.x1);

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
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
    test_press(win, CMD_PAN_RIGHT, 1);
    r = test_display_rect(win);
    expect(r.x0 == 632 - 80, "one press back pans by one step (80 px); x0 = %d", r.x0);

    /* Clamping off: the media can be panned completely out of view. */
    config_set("pan-beyond-edges", "true");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);       /* resets the pan */
    test_press(win, CMD_PAN_LEFT, 20);
    r = test_display_rect(win);
    f = refreshed(win, f);
    expect(r.x0 >= 640, "with pan-beyond-edges the media may leave the area entirely; x0 = %d", r.x0);
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 <= x0 || y1 <= y0, "nothing of the media is visible, yet the rect is %dx%d",
           x1 - x0, y1 - y0);
    expect_region_is(f, 0, 0, 639, 479,
                     c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                     "everything beyond the panned-out media is display background");

    test_close_scene(win, f);
}

static void t6_7_pan_clamp(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_7_pan_clamp_body(win);
    window_destroy(win);
}

/* ------------------------------------------------------ T6.12 the checkerboard */

static void expect_checker_pixel(const Frame* f, int x, int y, int tile, const char* what)
{
    const Config* c = config();
    int r, g, b, a;
    if (!test_frame_px(f, x, y, &r, &g, &b, &a)) {
        expect(false, "screen pixel (%d,%d) is outside the capture", x, y);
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

static void t6_12_checkerboard_invariant_body(Window* win)
{
    config_set("checker-tile", "8");
    config_set("media-background-mode", "checkerboard");
    test_config_set_colour("media-background", 64, 64, 64);

    Frame* f = test_scene(win, "clear8.png", 640, 480);
    int tile = dpi_scale(config()->checker_tile, window_dpi(win));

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
    test_press(win, CMD_ZOOM_IN, 2);
    ui_invalidate(window_render(win));
    Frame* g = test_frame_capture(win, window_render(win));

    MediaRect r = test_display_rect(win);
    expect(r.dw == 32 && r.dh == 32, "two doublings give %dx%d, expected 32x32", r.dw, r.dh);
    expect(r.x0 <= 316 && r.x1 >= 324 && r.y0 <= 236 && r.y1 >= 244,
           "the 4x media still covers the screen area being probed");

    for (int y = 236; y < 244; ++y)
        for (int x = 316; x < 324; ++x) {
            int r1, g1, b1, a1, r2, g2, b2, a2;
            test_frame_px(f, x, y, &r1, &g1, &b1, &a1);
            test_frame_px(g, x, y, &r2, &g2, &b2, &a2);
            expect(r1 == r2 && g1 == g2 && b1 == b2,
                   "the checkerboard moved with the zoom: screen pixel (%d,%d) is %d,%d,%d at 4x "
                   "but was %d,%d,%d at 1x", x, y, r2, g2, b2, r1, g1, b1);
        }

    for (int x = 316; x < 324; ++x)
        expect_checker_pixel(g, x, 236, tile, "the same screen pixel at 4x zoom");

    test_frame_free(g);
    test_close_scene(win, f);
}

static void t6_12_checkerboard_invariant(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_12_checkerboard_invariant_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------- T6.13 Fit leaves bars */

static void t6_13_fit_bars_visible_body(Window* win)
{
    config_set("pan-beyond-edges", "false");
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);

    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    ui_invalidate(window_render(win));

    const Config* c = config();
    expect_region_is(f, 0, 0, 199, 49, c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                     "Fit leaves display-background bars above the media");
    expect_region_is(f, 0, 150, 199, 199, c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                     "Fit leaves display-background bars below the media");

    int er, eg, eb, ea;
    fixture_expected_pixel(13, 50, 25, &er, &eg, &eb, &ea);
    expect_region_is(f, 100, 100, 100, 100, er, eg, eb, 255,
                     "the Fit-scaled media is still composited where it lives");

    test_close_scene(win, f);
}

static void t6_13_fit_bars_visible(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_13_fit_bars_visible_body(win);
    window_destroy(win);
}

/* ---------------------------------------------------- T6.14 zoom out stops at Fit */

static void t6_14_zoom_out_clamped_at_fit_body(Window* win)
{
    config_set("pan-beyond-edges", "false");
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);

    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    ui_invalidate(window_render(win));

    test_press(win, CMD_ZOOM_OUT, 10);
    long long n, d;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 2 && d == 1,
           "zooming out below Fit with pan-beyond-edges off is clamped to Fit: got %lld/%lld", n, d);
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_FIT,
           "a clamped zoom-out leaves the mode at Fit");

    MediaRect r = test_display_rect(win);
    expect(r.dw == 200 && r.dh == 100, "the media is still displayed as %dx%d", r.dw, r.dh);

    test_close_scene(win, f);
}

static void t6_14_zoom_out_clamped_at_fit(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_14_zoom_out_clamped_at_fit_body(win);
    window_destroy(win);
}

/* ------------------------------------------------ T6.15 zoom out to a single pixel */

static void t6_15_zoom_floor_one_pixel_body(Window* win)
{
    config_set("pan-beyond-edges", "true");
    config_set("zoom-step", "1");
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);

    test_press(win, CMD_ZOOM_OUT, 20);
    long long n, d;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 100,
           "the zoom floor for a 100x50 media is 1/100, got %lld/%lld", n, d);

    ui_invalidate(window_render(win));
    test_frame_free(f);
    f = test_frame_capture(win, window_render(win));

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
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

    test_press(win, CMD_ZOOM_OUT, 5);
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 100, "zooming out further stays at the floor: %lld/%lld", n, d);

    test_close_scene(win, f);
}

static void t6_15_zoom_floor_one_pixel(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_15_zoom_floor_one_pixel_body(win);
    window_destroy(win);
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

static void t6_16_zoom_rails_body(Window* win)
{
    const long long MAG = 1LL << 30;
    long long n, d;

    /* Repeated zooming through the UI must never overflow the rational. */
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    config_set("zoom-step", "10");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    test_press(win, CMD_ZOOM_IN, 40);
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n > 0 && d > 0 && n <= MAG && d <= MAG,
           "40 zoom-ins with step 10 give %lld/%lld, which is outside the rails", n, d);

    MediaRect r = test_display_rect(win);
    ui_invalidate(window_render(win));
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
    f = refreshed(win, f);

    int checked = 0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            long long dx = (long long)x - r.x0, dy = (long long)y - r.y0;
            if (dx < 0 || dy < 0 || dx >= r.dw || dy >= r.dh) continue;

            int want[3], got_r, got_g, got_b, got_a;
            rail_expected(dx, dy, r.dw, want);
            if (!test_frame_px(f, x, y, &got_r, &got_g, &got_b, &got_a)) continue;
            expect(got_r == want[0] && got_g == want[1] && got_b == want[2],
                   "a cell at the rail samples %d,%d,%d; its exact weights give "
                   "%d,%d,%d", got_r, got_g, got_b, want[0], want[1], want[2]);
            ++checked;
        }
    }
    expect(checked > 0, "the rail composite sampled no cells");

    test_close_scene(win, f);
}

static void t6_16_zoom_rails(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_16_zoom_rails_body(win);
    window_destroy(win);
}

/* ------------------------------------------------- T6.17 pan follows the zoom */

static void t6_17_pan_step_follows_zoom_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    config_set("zoom-step", "0.5");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    MediaRect before = test_display_rect(win);
    test_press(win, CMD_PAN_UP, 1);
    MediaRect after = test_display_rect(win);
    ui_invalidate(window_render(win));
    expect(after.y0 - before.y0 == 4,
           "one pan press moves an 8px media by 4 px at 100%% zoom, got %d px",
           after.y0 - before.y0);

    config_set("zoom-step", "1");
    test_press(win, CMD_ZOOM_IN, 2);              /* 4x: the media is 32 px on screen */
    config_set("zoom-step", "0.5");
    ui_invalidate(window_render(win));

    before = test_display_rect(win);
    test_press(win, CMD_PAN_UP, 1);
    after = test_display_rect(win);
    ui_invalidate(window_render(win));
    expect(after.y0 - before.y0 == 16,
           "at 4x zoom the same pan press moves 16 px, got %d", after.y0 - before.y0);

    test_close_scene(win, f);
}

static void t6_17_pan_step_follows_zoom(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_17_pan_step_follows_zoom_body(win);
    window_destroy(win);
}

/* ------------------------------------------------- T6.18 solid media background */

static void t6_18_solid_media_background_body(Window* win)
{
    config_set("media-background-mode", "solid");
    test_config_set_colour("media-background", 250, 100, 20);

    Frame* f = test_scene(win, "clear8.png", 640, 480);
    expect_region_is(f, 316, 236, 323, 243, 250, 100, 20, 255,
                     "a fully transparent media shows the solid media background");
    expect_region_is(f, 315, 236, 315, 243,
                     config()->display_bg[0], config()->display_bg[1], config()->display_bg[2], 255,
                     "the solid background stops at the media edge");

    test_close_scene(win, f);
}

static void t6_18_solid_media_background(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_18_solid_media_background_body(win);
    window_destroy(win);
}

/* ------------------------------------------------- T6.19 the pan key directions */

static void t6_19_pan_directions_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    config_set("zoom-step", "0.5");      /* one press = 4 px of an 8 px media */
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    /* The keys steer the view, so the media slides the other way. */
    static const struct { int vk; int dx; int dy; const char* name; } keys[] = {
        { 'A',  4,  0, "A" },
        { 'D', -4,  0, "D" },
        { 'W',  0,  4, "W" },
        { 'S',  0, -4, "S" },
    };

    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        int before_count = test_input_command_exec_count(CMD_PAN_LEFT) +
                           test_input_command_exec_count(CMD_PAN_RIGHT) +
                           test_input_command_exec_count(CMD_PAN_UP) +
                           test_input_command_exec_count(CMD_PAN_DOWN);
        MediaRect before = test_display_rect(win);
        test_ui_send_key(win, keys[i].vk);
        MediaRect after = test_display_rect(win);
        int after_count = test_input_command_exec_count(CMD_PAN_LEFT) +
                          test_input_command_exec_count(CMD_PAN_RIGHT) +
                          test_input_command_exec_count(CMD_PAN_UP) +
                          test_input_command_exec_count(CMD_PAN_DOWN);
        expect(after_count == before_count + 1,
               "%s did not reach a pan command", keys[i].name);
        expect(after.x0 - before.x0 == keys[i].dx && after.y0 - before.y0 == keys[i].dy,
               "%s pans the view by (%d,%d), moving the media by (%d,%d), got (%d,%d)",
               keys[i].name, keys[i].dx, keys[i].dy, keys[i].dx, keys[i].dy,
               after.x0 - before.x0, after.y0 - before.y0);
    }

    /* A single press of A shows the media's first column on the left edge. */
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    test_press(win, CMD_PAN_LEFT, 1);
    ui_invalidate(window_render(win));
    f = refreshed(win, f);

    int er, eg, eb, ea;
    fixture_expected_pixel(1, 0, 0, &er, &eg, &eb, &ea);
    expect_region_is(f, 320, 236, 320, 236, er, eg, eb, 255,
                     "A pans the view left, so the media's first column sits at x=320");

    test_close_scene(win, f);
}

static void t6_19_pan_directions(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_19_pan_directions_body(win);
    window_destroy(win);
}


/* ------------------------- T6.23 a wheel message carries many notches */

static void t6_23_wheel_notches_body(Window* win)
{
    Frame* f = test_scene(win, "media100x50.ppm", 640, 480);
    config_set("zoom-step", "1");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    int composites0 = test_render_composite_count(window_render(win));
    int accum0 = test_input_wheel_accum();

    /* A notch is WHEEL_DELTA units; a fast scroll delivers several notches in
       one message and every one of them is a step, exactly like ten separate
       clicks. */
    test_ui_mouse_wheel(win, 320, 240, 10 * WHEEL_DELTA);

    long long n, d;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1024 && d == 1, "ten notches zoomed by %lld/%lld, expected 1024/1", n, d);

    MediaRect r = test_display_rect(win);
    expect(r.dw == 102400 && r.dh == 51200, "the 100x50 media at 1024/1 displays as %dx%d",
           r.dw, r.dh);

    expect(test_input_wheel_accum() - accum0 == 10 * WHEEL_DELTA,
           "the wheel accumulated %d units", test_input_wheel_accum() - accum0);
    expect(test_render_composite_count(window_render(win)) == composites0 + 1,
           "one wheel message repainted %d scenes", test_render_composite_count(window_render(win)) - composites0);

    test_close_scene(win, f);
}

static void t6_23_wheel_notches(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_23_wheel_notches_body(win);
    window_destroy(win);
}

/* ------------------- T6.26 a drag keeps working outside the window */

static void t6_26_drag_past_the_window_edge_body(Window* win)
{
    config_set("pan-beyond-edges", "true");     /* unclamped: the pan is measurable */
    Frame* f = test_scene(win, "media100x50.ppm", 640, 480);
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    RECT cl;
    GetClientRect(window_handle(win), &cl);
    int start_x = cl.right / 2, start_y = cl.bottom / 2;
    int far_x = cl.right + 200;                 /* outside the client area */

    test_ui_mouse_down(win, start_x, start_y);
    expect(GetCapture() == window_handle(win), "the press did not take mouse capture");

    MediaRect before = test_display_rect(win);
    test_ui_mouse_move(win, cl.right - 1, start_y);
    test_ui_mouse_move(win, far_x, start_y);              /* the pointer has left the window */
    MediaRect after = test_display_rect(win);
    expect(after.x0 - before.x0 == far_x - start_x,
           "the media followed the pointer by %d px, expected %d",
           after.x0 - before.x0, far_x - start_x);

    test_ui_mouse_up(win, far_x, start_y);                /* released outside the window */
    expect(GetCapture() == NULL, "the release left mouse capture in place");
    expect(!test_input_drag_active(), "the drag was still active after the release");

    MediaRect now = test_display_rect(win);
    test_ui_mouse_move(win, start_x, start_y);            /* pointer back inside, no button held */
    expect(test_display_rect(win).x0 == now.x0, "a move without a held button panned the media");

    test_close_scene(win, f);
}

static void t6_26_drag_past_the_window_edge(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_26_drag_past_the_window_edge_body(win);
    window_destroy(win);
}

/* ------------------- T6.27 losing mouse capture ends the drag */

static void t6_27_capture_lost_ends_drag_body(Window* win)
{
    config_set("pan-beyond-edges", "true");
    Frame* f = test_scene(win, "media100x50.ppm", 640, 480);
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    int drags0 = test_input_drag_count();

    test_ui_mouse_down(win, 100, 100);
    test_ui_mouse_move(win, 160, 100);
    expect(test_input_drag_active(), "pressing and moving did not start a drag");

    /* Capturing the mouse again for the same window is not a lost capture. */
    SetCapture(window_handle(win));
    test_input_pump(win);
    expect(test_input_drag_active(), "a repeated capture ended the drag");

    ReleaseCapture();                    /* the system takes the capture away */
    test_input_pump(win);

    expect(!test_input_drag_active(), "the drag survived the lost capture");
    expect(test_input_drag_count() == drags0 + 1, "the interrupted drag counted as %d drags",
           test_input_drag_count() - drags0);

    MediaRect before = test_display_rect(win);
    test_ui_mouse_move(win, 400, 100);                    /* the pointer still travels */
    expect(test_display_rect(win).x0 == before.x0, "the media kept following the pointer without capture");

    test_close_scene(win, f);
}

static void t6_27_capture_lost_ends_drag(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_27_capture_lost_ends_drag_body(win);
    window_destroy(win);
}

/* ------------------- T6.28 a clamped drag stops at the area edge */

static void t6_28_drag_is_clamped_body(Window* win)
{
    config_set("pan-beyond-edges", "false");
    Frame* f = test_scene(win, "media1200x600.ppm", 640, 480);
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);               /* 640x320 in a 640x480 area */
    ui_invalidate(window_render(win));

    MediaRect r = test_display_rect(win);
    expect(r.x0 == 0 && r.x1 == 640 && r.y0 == 80 && r.y1 == 400,
           "Fit puts the media at (%d,%d)-(%d,%d)", r.x0, r.y0, r.x1, r.y1);

    test_ui_mouse_down(win, 100, 200);
    test_ui_mouse_move(win, 100, 400);
    test_ui_mouse_move(win, 100, 600);                   /* the pointer leaves the window */
    test_ui_mouse_up(win, 100, 600);
    r = test_display_rect(win);
    expect(r.y0 == 160 && r.y1 == 480 && r.x0 == 0 && r.x1 == 640,
           "the drag stopped at the bottom edge: (%d,%d)-(%d,%d)", r.x0, r.y0, r.x1, r.y1);

    test_ui_mouse_drag(win, 100, 200, 100, -100);        /* 300 px up, past the top edge */
    r = test_display_rect(win);
    expect(r.y0 == 0 && r.y1 == 320, "dragging up stopped at the top edge: (%d,%d)", r.y0, r.y1);

    test_close_scene(win, f);
}

static void t6_28_drag_is_clamped(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_28_drag_is_clamped_body(win);
    window_destroy(win);
}

/* ------------------- T6.29 an anchored zoom keeps the media inside the area */

static void t6_29_zoom_keeps_media_inside_body(Window* win)
{
    config_set("pan-beyond-edges", "false");
    config_set("zoom-step", "1");
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);          /* origin (50,75) */
    ui_invalidate(window_render(win));

    /* Anchored at the top-left corner: without clamping the media would end up
       at (100,150)-(300,250), outside the area. */
    test_ui_mouse_wheel(win, 0, 0, WHEEL_DELTA);
    MediaRect r = test_display_rect(win);
    expect(r.x0 >= 0 && r.y0 >= 0 && r.x1 <= 200 && r.y1 <= 200,
           "the anchored zoom put the media at (%d,%d)-(%d,%d)", r.x0, r.y0, r.x1, r.y1);

    test_close_scene(win, f);
}

static void t6_29_zoom_keeps_media_inside(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_29_zoom_keeps_media_inside_body(win);
    window_destroy(win);
}

/* ----------------------- T6.30 the pan step at the largest zoom */

static void t6_30_pan_step_at_the_rails_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    config_set("zoom-step", "10");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    test_press(win, CMD_ZOOM_IN, 40);                 /* the displayed side saturates at 2^30 */

    int dx, dy;
    transform_pan_delta(media_view(render_media(window_render(win))), &dx, &dy);
    expect(dx > 0 && dy > 0, "the pan step at the maximum zoom is %d,%d", dx, dy);

    MediaRect before = test_display_rect(win);
    test_press(win, CMD_PAN_RIGHT, 1);
    test_press(win, CMD_PAN_DOWN, 1);
    MediaRect after = test_display_rect(win);
    ui_invalidate(window_render(win));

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

    test_close_scene(win, f);
}

static void t6_30_pan_step_at_the_rails(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_30_pan_step_at_the_rails_body(win);
    window_destroy(win);
}

/* -------------------------- T6.31 the zoom percentage is bounded */

static void t6_31_zoom_percent_bounded_body(Window* win)
{
    /* A 1x1 media at the rail is a zoom of 1<<27, i.e. 13,421,772,800 percent -
       more than an int can hold, so the read-out saturates. */
    Frame* f = test_scene(win, "dot.png", 640, 480);
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    expect(transform_zoom_percent(media_view(render_media(window_render(win)))) == 100, "100%% zoom reads %d%%",
           transform_zoom_percent(media_view(render_media(window_render(win)))));

    config_set("zoom-step", "10");
    test_press(win, CMD_ZOOM_IN, 40);
    long long n, d;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(transform_zoom_percent(media_view(render_media(window_render(win)))) == INT_MAX,
           "the zoom %lld/%lld reads %d percent", n, d, transform_zoom_percent(media_view(render_media(window_render(win)))));

    test_press(win, CMD_ZOOM_OUT, 1);
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    long long pct = (n * 100 + d / 2) / d;
    expect(pct <= INT_MAX && transform_zoom_percent(media_view(render_media(window_render(win)))) == (int)pct,
           "the zoom %lld/%lld reads %d percent, expected %lld",
           n, d, transform_zoom_percent(media_view(render_media(window_render(win)))), pct);

    test_close_scene(win, f);
}

static void t6_31_zoom_percent_bounded(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_31_zoom_percent_bounded_body(win);
    window_destroy(win);
}

/* --------------------- T6.34 a zoom factor that is not a step */

static void t6_34_zoom_ratio_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 640, 480);   /* an 8x8 media */
    long long n, d;
    MediaRect r;

    config_set("zoom-step", "100");      /* a factor never consults the step */
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    transform_zoom_ratio(media_view(render_media(window_render(win))), 1, 1);
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_HUNDRED, "a 1/1 factor left the zoom mode at %d",
           (int)transform_mode(media_view(render_media(window_render(win)))));

    transform_zoom_ratio(media_view(render_media(window_render(win))), 1001, 1000);    /* a tenth of a percent, not a step */
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1001 && d == 1000, "a 1001/1000 factor gives %lld/%lld", n, d);

    transform_zoom_ratio(media_view(render_media(window_render(win))), 1001, 1000);
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1002001 && d == 1000000, "two of them give %lld/%lld", n, d);

    /* Pinched all the way shut: clamped at the zoom floor, where the shorter
       side of the media rounds to a single displayed pixel. */
    transform_zoom_ratio(media_view(render_media(window_render(win))), 1, 1000000);
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    r = test_display_rect(win);
    expect(n == 1 && d == 16, "the pinch is clamped to the minimum zoom %lld/%lld", n, d);
    expect(r.dw == 1 && r.dh == 1, "the floor zoom displays %dx%d", r.dw, r.dh);

    /* Spread all the way open from 100%: clamped at the zoom rail. */
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    transform_zoom_ratio(media_view(render_media(window_render(win))), 100000000, 1);
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    r = test_display_rect(win);
    expect(n == 16777216 && d == 1 && r.dw == (1 << 27) && r.dh == (1 << 27),
           "the spread is clamped to %lld/%lld displaying %dx%d", n, d, r.dw, r.dh);

    /* Degenerate factors do nothing at all. */
    transform_zoom_ratio(media_view(render_media(window_render(win))), 0, 1000);
    transform_zoom_ratio(media_view(render_media(window_render(win))), 1000, 0);
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 16777216 && d == 1, "a factor of 0/1000 or 1000/0 changed the zoom to %lld/%lld",
           n, d);

    test_close_scene(win, f);
}

static void t6_34_zoom_ratio(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_34_zoom_ratio_body(win);
    window_destroy(win);
}

/* -------------------------- T6.40 auto-fit never upscales */

static void t6_40_auto_fit_body(Window* win)
{
    config_set("default-zoom", "auto-fit");
    long long n, d, fn, fd;

    /* A media smaller than the media area: whole, at its own pixels. */
    Frame* f = test_scene(win, "media100x50.ppm", 800, 600);
    ui_invalidate(window_render(win));

    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_AUTO_FIT, "default-zoom=auto-fit left the mode at %d",
           (int)transform_mode(media_view(render_media(window_render(win)))));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "auto-fit of 100x50 in a larger area zooms to %lld/%lld, expected 1/1",
           n, d);

    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    transform_zoom_rational(media_view(render_media(window_render(win))), &fn, &fd);
    expect(fn > fd, "Fit of 100x50 in this area is %lld/%lld: nothing to clamp", fn, fd);
    transform_reset(media_view(render_media(window_render(win))));                      /* back to the configured auto-fit */

    MediaRect r = test_display_rect(win);
    expect(r.dw == 100 && r.dh == 50, "auto-fit displays %dx%d, expected 100x50", r.dw, r.dh);
    expect(!r.clipped, "a media smaller than the area is not clipped");

    int er, eg, eb, ea;
    fixture_expected_pixel(13, 0, 0, &er, &eg, &eb, &ea);
    expect_region_is(f, r.x0, r.y0, r.x0, r.y0, er, eg, eb, 255,
                     "auto-fit shows the media pixel for pixel");
    fixture_expected_pixel(13, 99, 49, &er, &eg, &eb, &ea);
    expect_region_is(f, r.x1 - 1, r.y1 - 1, r.x1 - 1, r.y1 - 1, er, eg, eb, 255,
                     "the media's far corner is on screen");

    test_close_scene(win, f);

    /* A media larger than the area behaves exactly like Fit. */
    config_set("default-zoom", "auto-fit");   /* test_close_scene restored the harness pin */
    f = test_scene(win, "media1200x600.ppm", 400, 400);
    ui_invalidate(window_render(win));
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_AUTO_FIT, "auto-fit was not the mode after the reset, got %d",
           (int)transform_mode(media_view(render_media(window_render(win)))));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    transform_zoom_rational(media_view(render_media(window_render(win))), &fn, &fd);
    transform_reset(media_view(render_media(window_render(win))));
    expect(n == fn && d == fd, "auto-fit of 1200x600 zooms to %lld/%lld instead of Fit's %lld/%lld",
           n, d, fn, fd);
    expect(n < d, "a media larger than the area zooms out, got %lld/%lld", n, d);
    r = test_display_rect(win);
    expect(!r.clipped, "auto-fit always shows the whole media");

    /* A zoom step leaves auto-fit for a custom ratio. */
    config_set("zoom-step", "1");
    long long bn, bd;
    transform_zoom_rational(media_view(render_media(window_render(win))), &bn, &bd);
    test_press(win, CMD_ZOOM_IN, 1);
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_CUSTOM, "zooming in left the mode at %d", (int)transform_mode(media_view(render_media(window_render(win)))));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n * bd == d * 2 * bn, "zooming in doubled %lld/%lld to %lld/%lld", bn, bd, n, d);

    test_close_scene(win, f);
}

static void t6_40_auto_fit(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_40_auto_fit_body(win);
    window_destroy(win);
}

/* -------------------------- T6.42 a view is an object the caller owns */

static void t6_42_view_objects_are_independent_body(Window* win)
{
    /* Two views the test allocates and initializes itself. Both see the same
       media and the same area, and each keeps its own zoom and pan. */
    Transform a, b;
    transform_init(&a);
    transform_init(&b);

    transform_note_media(&a, 100, 50, DISPLAY_LIMIT);
    transform_note_media(&b, 100, 50, DISPLAY_LIMIT);
    transform_note_area(&a, 200, 200);
    transform_note_area(&b, 200, 200);
    test_transform_set_mode(&a, ZOOM_FIT);
    test_transform_set_mode(&b, ZOOM_HUNDRED);

    long long an, ad, bn, bd;
    transform_zoom_rational(&a, &an, &ad);
    transform_zoom_rational(&b, &bn, &bd);
    expect(an == 2 && ad == 1, "the fitted view zooms to %lld/%lld", an, ad);
    expect(bn == 1 && bd == 1, "the second view is untouched at %lld/%lld", bn, bd);

    transform_zoom_in(&b);
    transform_pan(&a, 10, 0);

    MediaRect ra, rb;
    transform_rect(&a, &ra);
    transform_rect(&b, &rb);
    expect(ra.x0 == 10 && ra.y0 == 50 && ra.dw == 200 && ra.dh == 100,
           "the panned view sits at [%d,%d)-[%d,%d)", ra.x0, ra.y0, ra.x1, ra.y1);
    expect(rb.dw == 110 && rb.dh == 55, "the zoomed view displays %dx%d", rb.dw, rb.dh);
    expect(transform_mode(&a) == ZOOM_FIT && transform_mode(&b) == ZOOM_CUSTOM,
           "zooming one view changed the other's mode (%d, %d)",
           (int)transform_mode(&a), (int)transform_mode(&b));

    int adx, ady, bdx, bdy;
    transform_pan_delta(&a, &adx, &ady);
    transform_pan_delta(&b, &bdx, &bdy);
    expect(adx == 20 && ady == 10, "the fitted view pans by %d x %d", adx, ady);
    expect(bdx == 11 && bdy == 6, "the zoomed view pans by %d x %d", bdx, bdy);

    /* The view the media module owns is not touched by either of them. */
    char* path = fixture_path("seed64.png");
    expect(render_load(window_render(win), path), "seed64.png did not come up: %s", util_last_error());
    Media* item = render_media(window_render(win));
    transform_zoom_rational(media_view(item), &bn, &bd);
    expect(transform_mode(media_view(item)) == ZOOM_HUNDRED && bn == 1 && bd == 1,
          "the module's own view reads %d at %lld/%lld", (int)transform_mode(media_view(item)), bn, bd);
    free(path);
}

static void t6_42_view_objects_are_independent(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t6_42_view_objects_are_independent_body(win);
    window_destroy(win);
}

const Test phase6_tests[] = {
    { "T6.1", "fit vs fill zoom are exact rationals", t6_1_fit_vs_fill },
    { "T6.2", "100% zoom displays the media pixel for pixel", t6_2_zoom_100 },
    { "T6.3", "the zoom step is an exact rational", t6_3_plus_minus_step },
    { "T6.4", "wheel zoom is anchored at the cursor", t6_4_wheel_anchor },
    { "T6.5", "resizing recomputes Fit and Fill", t6_5_resize_fit },
    { "T6.6", "resizing at 100% keeps the relative centre", t6_6_resize_100pct },
    { "T6.7", "pan clamping with and without pan-beyond-edges", t6_7_pan_clamp },
    { "T6.12", "the checkerboard is anchored to the client origin", t6_12_checkerboard_invariant },
    { "T6.13", "Fit leaves display-background bars", t6_13_fit_bars_visible },
    { "T6.14", "zooming out stops at Fit when clamped", t6_14_zoom_out_clamped_at_fit },
    { "T6.15", "zooming out ends at a single rendered pixel", t6_15_zoom_floor_one_pixel },
    { "T6.16", "zoom rationals stay inside the integer rails", t6_16_zoom_rails },
    { "T6.17", "the pan step follows the zoom level", t6_17_pan_step_follows_zoom },
    { "T6.18", "a solid media background fills the media rect", t6_18_solid_media_background },
    { "T6.19", "the WASD keys pan in the direction they name", t6_19_pan_directions },
    { "T6.23", "a wheel message with several notches zooms that many steps", t6_23_wheel_notches },
    { "T6.26", "a drag keeps panning when the pointer leaves the window", t6_26_drag_past_the_window_edge },
    { "T6.27", "losing mouse capture ends the drag", t6_27_capture_lost_ends_drag },
    { "T6.28", "a clamped drag stops at the edge of the media area", t6_28_drag_is_clamped },
    { "T6.29", "an anchored zoom keeps the media inside the area", t6_29_zoom_keeps_media_inside },
    { "T6.30", "the pan step stays a positive int at the largest zoom", t6_30_pan_step_at_the_rails },
    { "T6.31", "the zoom percentage is exact and bounded", t6_31_zoom_percent_bounded },
    { "T6.34", "a zoom factor is applied exactly, not as a step", t6_34_zoom_ratio },
    { "T6.40", "auto-fit shows the whole media without upscaling", t6_40_auto_fit },
    { "T6.42", "each view is an object the caller allocates and owns", t6_42_view_objects_are_independent },
    { NULL, NULL, NULL },   /* end of table */
};
