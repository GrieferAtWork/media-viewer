#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase6_zoompan.h"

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
 * Phase 6: the zoom/pan model.

 * Zoom is a rational zn/zd, so every expectation here is exact: Fit of a
 * 100x50 media in a 200x200 area is 2/1, two steps of 15% is 529/400, and a
 * displayed size is round(src * zn / zd) with integer arithmetic.
 * -------------------------------------------------------------------------- */

/* ui_invalidate() repaints the stage; a captured frame is only current if it
 * is taken after the repaint, so refresh it before probing pixels. */
static Frame* refreshed(Window* win, Frame* f)
{
    ui_invalidate(window_render(win));
    test_frame_free(f);
    return test_frame_capture(win, window_render(win));
}

/* ---------------------------------------------------------- T6.1 fit vs fill */

static void t6_1_fit_vs_fill(Window* win)
{
    require_fixture_media100x50_ppm();
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);
    long long n, d;
    int x0, y0, x1, y1;

    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 2 && d == 1, "Fit of 100x50 in 200x200 is %lld/%lld, not 2/1", n, d);
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 200 && y1 - y0 == 100,
           "Fit displays the 100x50 media as %dx%d, expected 200x100", x1 - x0, y1 - y0);

    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FILL);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 4 && d == 1, "Fill of 100x50 in 200x200 is %lld/%lld, not 4/1", n, d);
    MediaRect r = test_display_rect(win);
    expect(r.dw == 400 && r.dh == 200, "Fill displays %dx%d, expected 400x200", r.dw, r.dh);
    expect(r.clipped, "Fill at 4x in a 200x200 area has to be clipped");
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 200 && y1 - y0 == 200, "the clipped Fill rect is %dx%d", x1 - x0, y1 - y0);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T6.2 100% zoom */

static void t6_2_zoom_100(Window* win)
{
    require_fixture_media100x50_ppm();
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);   /* the harness pins 100% */
    long long n, d;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "the default view is Fit, not 100%%: zoom is %lld/%lld", n, d);

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 100 && y1 - y0 == 50,
           "100%% zoom displays %dx%d of a 100x50 media", x1 - x0, y1 - y0);
    expect(x0 == 50 && y0 == 75, "the 100x50 media sits at (%d,%d), expected (50,75)", x0, y0);

    pixel_bgra want = fixture_expected_pixel(13, 0, 0);
    expect_region_is(f, x0, y0, x0, y0,
                     want, "100% zoom shows the media pixel for pixel");

    test_frame_free(f);
}

/* ------------------------------------------------------ T6.3 the zoom step is exact */

static void t6_3_plus_minus_step(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    long long n, d;

    config_set(cfg, "zoom-step", "0.15");
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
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
    config_set(cfg, "zoom-step", "0.5");
    test_press(win, CMD_ZOOM_IN, 1);
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 3 && d == 2, "zoom-step 0.5 turns 1/1 into %lld/%lld, expected 3/2", n, d);

    test_frame_free(f);
}

/* ------------------------------------------------------- T6.4 wheel zoom anchor */

static void t6_4_wheel_anchor(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    config_set(cfg, "zoom-step", "1");          /* every wheel notch doubles the zoom */

    /* At 100% the 8x8 media occupies (316,236)-(324,244); the cursor at
     * (320,240) sits on media pixel (4,4). */
    input_handle_mouse_wheel(win, 320, 240, 120);
    MediaRect r = test_display_rect(win);
    f = refreshed(win, f);

    expect(r.dw == 16 && r.dh == 16, "doubling an 8x8 media gives %dx%d, expected 16x16", r.dw, r.dh);
    expect(r.x0 == 312 && r.y0 == 232,
           "zooming about (320,240) puts the top-left corner at (312,232), got (%d,%d)", r.x0, r.y0);

    pixel_bgra want = fixture_expected_pixel(1, 4, 4);
    expect_region_is(f, 320, 240, 321, 241, want,
                     "media pixel (4,4) stays under the cursor after zooming about it");

    want = fixture_expected_pixel(1, 0, 0);
    expect_region_is(f, 312, 232, 313, 233, want,
                     "the media corner moves away from the anchor, not towards it");

    /* Anchor at the media's own corner: zooming about (316,236) keeps that
     * corner exactly at (316,236) while the media grows left and up. */
    input_handle_mouse_wheel(win, 316, 236, 120);
    r = test_display_rect(win);
    f = refreshed(win, f);

    expect(r.dw == 32 && r.dh == 32, "a second doubling gives %dx%d, expected 32x32", r.dw, r.dh);
    expect(r.x0 == 308 && r.y0 == 228,
           "zooming about (316,236) leaves the anchor at the media corner (308,228), got (%d,%d)",
           r.x0, r.y0);

    want = fixture_expected_pixel(1, 0, 0);
    expect_region_is(f, 308, 228, 309, 229, want,
                     "the anchored media corner stays at the cursor");

    test_frame_free(f);
}

/* -------------------------------------------------------- T6.5 resizing at Fit/Fill */

static void t6_5_resize_fit(Window* win)
{
    require_fixture_media100x50_ppm();
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);
    long long n, d;

    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    ui_invalidate(window_render(win));

    window_set_size(win, 300, 300);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 3 && d == 1, "Fit after a resize to 300x300 is %lld/%lld, expected 3/1", n, d);
    MediaRect r = test_display_rect(win);
    expect(r.dw == 300 && r.dh == 150, "Fit displays %dx%d, expected 300x150", r.dw, r.dh);

    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FILL);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 6 && d == 1, "Fill in 300x300 is %lld/%lld, expected 6/1", n, d);
    r = test_display_rect(win);
    expect(r.dw == 600 && r.dh == 300, "Fill displays %dx%d, expected 600x300", r.dw, r.dh);

    test_frame_free(f);
}

/* ------------------------------------------------------- T6.6 resizing at 100% */

static void t6_6_resize_100pct(Window* win)
{
    require_fixture_seed64_png();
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
           "the media centre stays at the centre of the display area");

    test_frame_free(f);
}

/* ----------------------------------------------------------- T6.7 pan clamping */

static void t6_7_pan_clamp(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);

    /* Clamping on: the media is never pushed out of the display area. */
    config_set(cfg, "pan-beyond-edges", "bounded");
    config_set(cfg, "zoom-step", "10");          /* one pan press = 10% of the media */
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

    pixel_bgra want = fixture_expected_pixel(1, 7, 4);
    expect_region_is(f, 639, 240, 639, 240, want,
                     "the last media column sits at the area's right edge");
    expect_region_is(f, 631, 240, 631, 240,
                     color_bgr_aspixel(cfg->display_bg, 255),
                     "beyond the media edge is the display background");

    /* The pan itself stops at the limit, so one press back moves the media
     * instead of unwinding hundreds of presses. */
    test_press(win, CMD_PAN_RIGHT, 1);
    r = test_display_rect(win);
    expect(r.x0 == 632 - 80, "one press back pans by one step (80 px); x0 = %d", r.x0);

    /* Clamping off: the media can be panned completely out of view. */
    config_set(cfg, "pan-beyond-edges", "always");
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);       /* resets the pan */
    test_press(win, CMD_PAN_LEFT, 20);
    r = test_display_rect(win);
    f = refreshed(win, f);
    expect(r.x0 >= 640, "with pan-beyond-edges the media may leave the area entirely; x0 = %d", r.x0);
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 <= x0 || y1 <= y0, "nothing of the media is visible, yet the rect is %dx%d",
           x1 - x0, y1 - y0);
    expect_region_is(f, 0, 0, 639, 479,
                     color_bgr_aspixel(cfg->display_bg, 255),
                     "everything beyond the panned-out media is display background");

    /* `never`: every axis the media does not fill is pinned to the centre of the
     * area, so no pan moves it at all. */
    config_set(cfg, "pan-beyond-edges", "never");
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    test_press(win, CMD_PAN_LEFT, 20);
    test_press(win, CMD_PAN_UP, 20);
    r = test_display_rect(win);
    expect(r.x0 == 316 && r.x1 == 324 && r.y0 == 236 && r.y1 == 244,
           "with pan-beyond-edges never the media stays centred: (%d,%d)-(%d,%d)",
           r.x0, r.y0, r.x1, r.y1);

    test_frame_free(f);
}

/* ------------------------------------------------------ T6.12 the checkerboard */

static int checker_shift(int v)
{
    return (v + 64 <= 255) ? v + 64 : v - 64;
}

static void expect_checker_pixel(const Frame* f, int x, int y, int tile, const char* what)
{
    const Config* cfg = app_config(test_app());
    pixel_bgra px = test_frame_px(f, x, y);

    int tx = x / tile, ty = y / tile;
    color_bgr want = cfg->media_bg;
    if (((tx + ty) & 1) != 0)
        want = color_bgr_of(checker_shift(color_bgr_getb(want)),
                            checker_shift(color_bgr_getg(want)),
                            checker_shift(color_bgr_getr(want)));

    expect_region_is(f, x, y, x, y, color_bgr_aspixel(want, 255), "%s", what);
}

static void t6_12_checkerboard_invariant(Window* win)
{
    require_fixture_clear8_png();
    Config* cfg = window_config(win);
    config_set(cfg, "checker-tile", "8");
    config_set(cfg, "media-background-mode", "checkerboard");
    test_config_set_colour(cfg, "media-background", color_bgr_of(64, 64, 64));

    Frame* f = test_scene(win, "clear8.png", 640, 480);
    int tile = dpi_scale(cfg->checker_tile, window_dpi(win));

    /* The pattern is defined by the client-anchored grid, not by the media. */
    for (int x = 316; x < 324; ++x)
        expect_checker_pixel(f, x, 236, tile, "the checkerboard under the media at 100% zoom");

    /* Outside the media rect there is no checkerboard at all. */
    expect_region_is(f, 315, 236, 315, 243,
                     color_bgr_aspixel(cfg->display_bg, 255),
                     "outside the media rect the display background shows");

    /* Zoom 4x: the tiles do not move. Every screen pixel that is inside the
     * media at both zooms keeps exactly the colour it had before. */
    config_set(cfg, "zoom-step", "1");
    test_press(win, CMD_ZOOM_IN, 2);
    ui_invalidate(window_render(win));
    Frame* g = test_frame_capture(win, window_render(win));

    MediaRect r = test_display_rect(win);
    expect(r.dw == 32 && r.dh == 32, "two doublings give %dx%d, expected 32x32", r.dw, r.dh);
    expect(r.x0 <= 316 && r.x1 >= 324 && r.y0 <= 236 && r.y1 >= 244,
           "the 4x media still covers the screen area being probed");

    expect_region_like_rgb(f, 316, 236, 323, 243, g, 316, 236, 0,
                           "the checkerboard moved with the zoom");

    for (int x = 316; x < 324; ++x)
        expect_checker_pixel(g, x, 236, tile, "the same screen pixel at 4x zoom");

    test_frame_free(g);
    test_frame_free(f);
}

/* --------------------------------------------------------- T6.13 Fit leaves bars */

static void t6_13_fit_bars_visible(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "pan-beyond-edges", "bounded");
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);

    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    ui_invalidate(window_render(win));

    expect_region_is(f, 0, 0, 199, 49, color_bgr_aspixel(cfg->display_bg, 255),
                     "Fit leaves display-background bars above the media");
    expect_region_is(f, 0, 150, 199, 199, color_bgr_aspixel(cfg->display_bg, 255),
                     "Fit leaves display-background bars below the media");

    pixel_bgra want = fixture_expected_pixel(13, 50, 25);
    expect_region_is(f, 100, 100, 100, 100, want,
                     "the Fit-scaled media is still composited where it lives");

    test_frame_free(f);
}

/* ------------------------- T6.14 zoom out stops at Fit or at 100% */

static void t6_14_zoom_out_clamped_at_fit(Window* win)
{
    require_fixture_media100x50_ppm();
    require_fixture_media1200x600_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "pan-beyond-edges", "bounded");

    long long n, d;
    Transform* view;

    /* A media smaller than its pane: Fit upscales it, so the floor is its own
     * pixels and the zoom becomes a level of its own. */
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);
    view = media_view(render_media(window_render(win)));
    transform_set_mode(view, ZOOM_FIT);
    ui_invalidate(window_render(win));

    test_press(win, CMD_ZOOM_OUT, 10);
    transform_zoom_rational(view, &n, &d);
    expect(n == 1 && d == 1,
           "zooming out below Fit on a 100x50 media in a 200x200 pane stops at 1/1: got %lld/%lld", n, d);
    expect(transform_mode(view) == ZOOM_CUSTOM,
           "a zoom-out below Fit leaves the mode at %d", (int)transform_mode(view));

    MediaRect r = test_display_rect(win);
    expect(r.dw == 100 && r.dh == 50, "the floor displays the media as %dx%d", r.dw, r.dh);
    test_frame_free(f);

    /* A media bigger than its pane: the floor is Fit, and a zoom-out that hits it
     * leaves the mode alone. */
    f = test_scene(win, "media1200x600.ppm", 600, 400);
    view = media_view(render_media(window_render(win)));
    transform_set_mode(view, ZOOM_FIT);
    ui_invalidate(window_render(win));

    long long fn, fd;
    transform_zoom_rational(view, &fn, &fd);
    expect(fn < fd, "a 1200x600 media in a 600x400 pane fits at %lld/%lld", fn, fd);

    test_press(win, CMD_ZOOM_OUT, 10);
    transform_zoom_rational(view, &n, &d);
    expect(n == fn && d == fd, "zooming out below Fit is clamped to Fit: got %lld/%lld", n, d);
    expect(transform_mode(view) == ZOOM_FIT, "a clamped zoom-out leaves the mode at Fit");

    test_frame_free(f);
}

/* ------------------------------------------------ T6.15 zoom out to a single pixel */

static void t6_15_zoom_floor_one_pixel(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "zoom-step", "1");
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
     * average of all 100x50 of them. */
    long long sr = 0, sg = 0, sb = 0;
    for (int y = 0; y < 50; ++y)
        for (int x = 0; x < 100; ++x) {
            pixel_bgra p = fixture_expected_pixel(13, x, y);
            sr += pixel_bgra_getr(p); sg += pixel_bgra_getg(p); sb += pixel_bgra_getb(p);
        }
    pixel_bgra want = pixel_bgra_of((int)((sb + 2500) / 5000),
                                    (int)((sg + 2500) / 5000),
                                    (int)((sr + 2500) / 5000), 255);
    expect_region_is(f, x0, y0, x0, y0, want,
                     "the single rendered pixel is the area average of the media");

    test_press(win, CMD_ZOOM_OUT, 5);
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 100, "zooming out further stays at the floor: %lld/%lld", n, d);

    test_frame_free(f);
}

/* ------------------------------------------------------ T6.16 the integer rails */

/* The exact value of destination cell (dx,dy) when an 8x8 seeded source is
 * displayed with D cells along each axis: the weighted average of the source
 * pixels the cell covers, with the same integer weights scale.c uses. */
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
        pixel_bgra p = fixture_expected_pixel(1, px[i], py[i]);
        sum[0] += w[i] * pixel_bgra_getr(p);
        sum[1] += w[i] * pixel_bgra_getg(p);
        sum[2] += w[i] * pixel_bgra_getb(p);
    }
    for (int i = 0; i < 3; ++i) out[i] = (int)((sum[i] + tot / 2) / tot);
}

static void t6_16_zoom_rails(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    const long long MAG = 1LL << 30;
    long long n, d;

    /* Repeated zooming through the UI must never overflow the rational. */
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    config_set(cfg, "zoom-step", "10");
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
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
     * is where the exact sums come closest to leaving 64 bits. A linear upscale
     * of an 8x8 media must still give the exact average of the pixels the cell
     * covers. */
    config_set(cfg, "upscale-image", "linear");
    f = refreshed(win, f);

    int checked = 0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            long long dx = (long long)x - r.x0, dy = (long long)y - r.y0;
            if (dx < 0 || dy < 0 || dx >= r.dw || dy >= r.dh) continue;

            int want[3];
            rail_expected(dx, dy, r.dw, want);
            expect_region_is(f, x, y, x, y,
                             pixel_bgra_of(want[2], want[1], want[0], 255),
                             "the rail cell at screen (%d,%d)", x, y);
            ++checked;
        }
    }
    expect(checked > 0, "the rail composite sampled no cells");

    test_frame_free(f);
}

/* ------------------------------------------------- T6.17 pan follows the zoom */

static void t6_17_pan_step_follows_zoom(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    config_set(cfg, "zoom-step", "0.5");
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    MediaRect before = test_display_rect(win);
    test_press(win, CMD_PAN_UP, 1);
    MediaRect after = test_display_rect(win);
    ui_invalidate(window_render(win));
    expect(after.y0 - before.y0 == 4,
           "one pan press moves an 8px media by 4 px at 100%% zoom, got %d px",
           after.y0 - before.y0);

    config_set(cfg, "zoom-step", "1");
    test_press(win, CMD_ZOOM_IN, 2);              /* 4x: the media is 32 px on screen */
    config_set(cfg, "zoom-step", "0.5");
    ui_invalidate(window_render(win));

    before = test_display_rect(win);
    test_press(win, CMD_PAN_UP, 1);
    after = test_display_rect(win);
    ui_invalidate(window_render(win));
    expect(after.y0 - before.y0 == 16,
           "at 4x zoom the same pan press moves 16 px, got %d", after.y0 - before.y0);

    test_frame_free(f);
}

/* ------------------------------------------------- T6.18 solid media background */

static void t6_18_solid_media_background(Window* win)
{
    require_fixture_clear8_png();
    Config* cfg = window_config(win);
    config_set(cfg, "media-background-mode", "solid");
    test_config_set_colour(cfg, "media-background", color_bgr_of(20, 100, 250));

    Frame* f = test_scene(win, "clear8.png", 640, 480);
    expect_region_is(f, 316, 236, 323, 243, pixel_bgra_of(20, 100, 250, 255),
                     "a fully transparent media shows the solid media background");
    expect_region_is(f, 315, 236, 315, 243,
                     color_bgr_aspixel(cfg->display_bg, 255),
                     "the solid background stops at the media edge");

    test_frame_free(f);
}

/* ------------------------------------------------- T6.19 the pan key directions */

static void t6_19_pan_directions(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    config_set(cfg, "zoom-step", "0.5");      /* one press = 4 px of an 8 px media */
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    /* The keys steer the view, so the media slides the other way. */
    static const struct { int vk; int dx; int dy; const char* name; } keys[] = {
        { 'A',  4,  0, "A" },
        { 'D', -4,  0, "D" },
        { 'W',  0,  4, "W" },
        { 'S',  0, -4, "S" },
    };

    for (size_t i = 0; i < countof(keys); ++i) {
        int before_count = test_input_command_exec_count(win, CMD_PAN_LEFT) +
                           test_input_command_exec_count(win, CMD_PAN_RIGHT) +
                           test_input_command_exec_count(win, CMD_PAN_UP) +
                           test_input_command_exec_count(win, CMD_PAN_DOWN);
        MediaRect before = test_display_rect(win);
        test_ui_send_key(win, keys[i].vk);
        MediaRect after = test_display_rect(win);
        int after_count = test_input_command_exec_count(win, CMD_PAN_LEFT) +
                          test_input_command_exec_count(win, CMD_PAN_RIGHT) +
                          test_input_command_exec_count(win, CMD_PAN_UP) +
                          test_input_command_exec_count(win, CMD_PAN_DOWN);
        expect(after_count == before_count + 1,
               "%s did not reach a pan command", keys[i].name);
        expect(after.x0 - before.x0 == keys[i].dx && after.y0 - before.y0 == keys[i].dy,
               "%s pans the view by (%d,%d), moving the media by (%d,%d), got (%d,%d)",
               keys[i].name, keys[i].dx, keys[i].dy, keys[i].dx, keys[i].dy,
               after.x0 - before.x0, after.y0 - before.y0);
    }

    /* A single press of A shows the media's first column on the left edge. */
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    test_press(win, CMD_PAN_LEFT, 1);
    ui_invalidate(window_render(win));
    f = refreshed(win, f);

    pixel_bgra want = fixture_expected_pixel(1, 0, 0);
    expect_region_is(f, 320, 236, 320, 236, want,
                     "A pans the view left, so the media's first column sits at x=320");

    test_frame_free(f);
}

/* ------------------------- T6.23 a wheel message carries many notches */

static void t6_23_wheel_notches(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "media100x50.ppm", 640, 480);
    config_set(cfg, "zoom-step", "1");
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    int composites0 = test_render_composite_count(window_render(win));
    int accum0 = test_input_wheel_accum(win);

    /* A notch is WHEEL_DELTA units; a fast scroll delivers several notches in
     * one message and every one of them is a step, exactly like ten separate
     * clicks. */
    test_ui_mouse_wheel(win, 320, 240, 10 * WHEEL_DELTA);

    long long n, d;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1024 && d == 1, "ten notches zoomed by %lld/%lld, expected 1024/1", n, d);

    MediaRect r = test_display_rect(win);
    expect(r.dw == 102400 && r.dh == 51200, "the 100x50 media at 1024/1 displays as %dx%d",
           r.dw, r.dh);

    expect(test_input_wheel_accum(win) - accum0 == 10 * WHEEL_DELTA,
           "the wheel accumulated %d units", test_input_wheel_accum(win) - accum0);
    expect(test_render_composite_count(window_render(win)) == composites0 + 1,
           "one wheel message repainted %d scenes", test_render_composite_count(window_render(win)) - composites0);

    test_frame_free(f);
}

/* ------------------- T6.26 a drag keeps working outside the window */

static void t6_26_drag_past_the_window_edge(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "pan-beyond-edges", "always");     /* unclamped: the pan is measurable */
    Frame* f = test_scene(win, "media100x50.ppm", 640, 480);
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    RECT cl;
    gle_warnif(!app_GetClientRect(test_app(), window_handle(win), &cl));
    int start_x = cl.right / 2, start_y = cl.bottom / 2;
    int far_x = cl.right + 200;                 /* outside the client area */

    test_ui_mouse_down(win, start_x, start_y);
    expect(app_GetCapture(test_app()) == window_handle(win), "the press did not take mouse capture");

    MediaRect before = test_display_rect(win);
    test_ui_mouse_move(win, cl.right - 1, start_y);
    test_ui_mouse_move(win, far_x, start_y);              /* the pointer has left the window */
    MediaRect after = test_display_rect(win);
    expect(after.x0 - before.x0 == far_x - start_x,
           "the media followed the pointer by %d px, expected %d",
           after.x0 - before.x0, far_x - start_x);

    test_ui_mouse_up(win, far_x, start_y);                /* released outside the window */
    expect(app_GetCapture(test_app()) == NULL, "the release left mouse capture in place");
    expect(!test_input_drag_active(win), "the drag was still active after the release");

    MediaRect now = test_display_rect(win);
    test_ui_mouse_move(win, start_x, start_y);            /* pointer back inside, no button held */
    expect(test_display_rect(win).x0 == now.x0, "a move without a held button panned the media");

    test_frame_free(f);
}

/* ------------------- T6.27 losing mouse capture ends the drag */

static void t6_27_capture_lost_ends_drag(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "pan-beyond-edges", "always");
    Frame* f = test_scene(win, "media100x50.ppm", 640, 480);
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    int drags0 = test_input_drag_count(win);

    test_ui_mouse_down(win, 100, 100);
    test_ui_mouse_move(win, 160, 100);
    expect(test_input_drag_active(win), "pressing and moving did not start a drag");

    /* Capturing the mouse again for the same window is not a lost capture. */
    app_SetCapture(test_app(), window_handle(win));
    test_input_pump(win);
    expect(test_input_drag_active(win), "a repeated capture ended the drag");

    gle_warnif(!app_ReleaseCapture(test_app()));        /* the capture is taken away */
    test_input_pump(win);

    expect(!test_input_drag_active(win), "the drag survived the lost capture");
    expect(test_input_drag_count(win) == drags0 + 1, "the interrupted drag counted as %d drags",
           test_input_drag_count(win) - drags0);

    MediaRect before = test_display_rect(win);
    test_ui_mouse_move(win, 400, 100);                    /* the pointer still travels */
    expect(test_display_rect(win).x0 == before.x0, "the media kept following the pointer without capture");

    test_frame_free(f);
}

/* ------------------- T6.28 a clamped drag stops at the area edge */

static void t6_28_drag_is_clamped(Window* win)
{
    require_fixture_media1200x600_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "pan-beyond-edges", "bounded");
    Frame* f = test_scene(win, "media1200x600.ppm", 640, 480);
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);               /* 640x320 in a 640x480 area */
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

    test_frame_free(f);
}

/* ------------------- T6.29 an anchored zoom keeps the media inside the area */

static void t6_29_zoom_keeps_media_inside(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "pan-beyond-edges", "bounded");
    config_set(cfg, "zoom-step", "1");
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);          /* origin (50,75) */
    ui_invalidate(window_render(win));

    /* Anchored at the top-left corner: without clamping the media would end up
     * at (100,150)-(300,250), outside the area. */
    test_ui_mouse_wheel(win, 0, 0, WHEEL_DELTA);
    MediaRect r = test_display_rect(win);
    expect(r.x0 >= 0 && r.y0 >= 0 && r.x1 <= 200 && r.y1 <= 200,
           "the anchored zoom put the media at (%d,%d)-(%d,%d)", r.x0, r.y0, r.x1, r.y1);

    test_frame_free(f);
}

/* ----------------------- T6.30 the pan step at the largest zoom */

static void t6_30_pan_step_at_the_rails(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    config_set(cfg, "zoom-step", "10");
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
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

    test_frame_free(f);
}

/* -------------------------- T6.31 the zoom percentage is bounded */

static void t6_31_zoom_percent_bounded(void)
{
    Config* cfg = app_config(test_app());
    /* A 1x1 media at the rail is a zoom of 1<<27, i.e. 13,421,772,800 percent -
     * more than an int can hold, so the read-out saturates. */
    Transform view;
    transform_init(&view, cfg);
    transform_note_media(&view, 1, 1, DISPLAY_LIMIT, false);
    transform_note_area(&view, 640, 480, false);
    transform_set_mode(&view, ZOOM_HUNDRED);
    expect(transform_zoom_percent(&view) == 100, "100%% zoom reads %d%%",
           transform_zoom_percent(&view));

    config_set(cfg, "zoom-step", "10");
    for (int i = 0; i < 40; ++i) transform_zoom_in(&view, false);
    long long n, d;
    transform_zoom_rational(&view, &n, &d);
    expect(transform_zoom_percent(&view) == INT_MAX,
           "the zoom %lld/%lld reads %d percent", n, d, transform_zoom_percent(&view));

    transform_zoom_out(&view, false);
    transform_zoom_rational(&view, &n, &d);
    long long pct = (n * 100 + d / 2) / d;
    expect(pct <= INT_MAX && transform_zoom_percent(&view) == (int)pct,
           "the zoom %lld/%lld reads %d percent, expected %lld",
           n, d, transform_zoom_percent(&view), pct);
}

/* --------------------- T6.34 a zoom factor that is not a step */

static void t6_34_zoom_ratio(void)
{
    Config* cfg = app_config(test_app());
    Transform view;                                   /* an 8x8 media in a 640 x 480 area */
    transform_init(&view, cfg);
    transform_note_media(&view, 8, 8, DISPLAY_LIMIT, false);
    transform_note_area(&view, 640, 480, false);

    long long n, d;
    MediaRect r;

    config_set(cfg, "zoom-step", "100");      /* a factor never consults the step */
    transform_set_mode(&view, ZOOM_HUNDRED);

    transform_zoom_ratio(&view, 1, 1, false);
    expect(transform_mode(&view) == ZOOM_HUNDRED, "a 1/1 factor left the zoom mode at %d",
           (int)transform_mode(&view));

    transform_zoom_ratio(&view, 1001, 1000, false);    /* a tenth of a percent, not a step */
    transform_zoom_rational(&view, &n, &d);
    expect(n == 1001 && d == 1000, "a 1001/1000 factor gives %lld/%lld", n, d);

    transform_zoom_ratio(&view, 1001, 1000, false);
    transform_zoom_rational(&view, &n, &d);
    expect(n == 1002001 && d == 1000000, "two of them give %lld/%lld", n, d);

    /* Pinched all the way shut: clamped at the zoom floor, where the shorter
     * side of the media rounds to a single displayed pixel. */
    transform_zoom_ratio(&view, 1, 1000000, false);
    transform_zoom_rational(&view, &n, &d);
    transform_rect(&view, &r);
    expect(n == 1 && d == 16, "the pinch is clamped to the minimum zoom %lld/%lld", n, d);
    expect(r.dw == 1 && r.dh == 1, "the floor zoom displays %dx%d", r.dw, r.dh);

    /* Spread all the way open from 100%: clamped at the zoom rail. */
    transform_set_mode(&view, ZOOM_HUNDRED);
    transform_zoom_ratio(&view, 100000000, 1, false);
    transform_zoom_rational(&view, &n, &d);
    transform_rect(&view, &r);
    expect(n == 16777216 && d == 1 && r.dw == (1 << 27) && r.dh == (1 << 27),
           "the spread is clamped to %lld/%lld displaying %dx%d", n, d, r.dw, r.dh);

    /* Degenerate factors do nothing at all. */
    transform_zoom_ratio(&view, 0, 1000, false);
    transform_zoom_ratio(&view, 1000, 0, false);
    transform_zoom_rational(&view, &n, &d);
    expect(n == 16777216 && d == 1, "a factor of 0/1000 or 1000/0 changed the zoom to %lld/%lld",
           n, d);
}

/* -------------------------- T6.40 auto-fit never upscales */

static void t6_40_auto_fit(Window* win)
{
    require_fixture_media100x50_ppm();
    require_fixture_media1200x600_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "default-zoom-image", "auto-fit");
    long long n, d, fn, fd;

    /* A media smaller than the display area: whole, at its own pixels. */
    Frame* f = test_scene(win, "media100x50.ppm", 800, 600);
    ui_invalidate(window_render(win));

    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_AUTO_FIT, "default-zoom-image=auto-fit left the mode at %d",
           (int)transform_mode(media_view(render_media(window_render(win)))));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "auto-fit of 100x50 in a larger area zooms to %lld/%lld, expected 1/1",
           n, d);

    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    transform_zoom_rational(media_view(render_media(window_render(win))), &fn, &fd);
    expect(fn > fd, "Fit of 100x50 in this area is %lld/%lld: nothing to clamp", fn, fd);
    test_reset_view_zoom(render_media(window_render(win)));                                  /* back to the configured auto-fit */

    MediaRect r = test_display_rect(win);
    expect(r.dw == 100 && r.dh == 50, "auto-fit displays %dx%d, expected 100x50", r.dw, r.dh);
    expect(!r.clipped, "a media smaller than the area is not clipped");

    pixel_bgra want = fixture_expected_pixel(13, 0, 0);
    expect_region_is(f, r.x0, r.y0, r.x0, r.y0, want,
                     "auto-fit shows the media pixel for pixel");
    want = fixture_expected_pixel(13, 99, 49);
    expect_region_is(f, r.x1 - 1, r.y1 - 1, r.x1 - 1, r.y1 - 1, want,
                     "the media's far corner is on screen");

    test_frame_free(f);

    /* A media larger than the area behaves exactly like Fit. */
    config_set(cfg, "default-zoom-image", "auto-fit");
    f = test_scene(win, "media1200x600.ppm", 400, 400);
    ui_invalidate(window_render(win));
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_AUTO_FIT, "auto-fit was not the mode after the reset, got %d",
           (int)transform_mode(media_view(render_media(window_render(win)))));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    transform_zoom_rational(media_view(render_media(window_render(win))), &fn, &fd);
    test_reset_view_zoom(render_media(window_render(win)));
    expect(n == fn && d == fd, "auto-fit of 1200x600 zooms to %lld/%lld instead of Fit's %lld/%lld",
           n, d, fn, fd);
    expect(n < d, "a media larger than the area zooms out, got %lld/%lld", n, d);
    r = test_display_rect(win);
    expect(!r.clipped, "auto-fit always shows the whole media");

    /* A zoom step leaves auto-fit for a custom ratio. */
    config_set(cfg, "zoom-step", "1");
    long long bn, bd;
    transform_zoom_rational(media_view(render_media(window_render(win))), &bn, &bd);
    test_press(win, CMD_ZOOM_IN, 1);
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_CUSTOM, "zooming in left the mode at %d", (int)transform_mode(media_view(render_media(window_render(win)))));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n * bd == d * 2 * bn, "zooming in doubled %lld/%lld to %lld/%lld", bn, bd, n, d);

    test_frame_free(f);
}

/* ----------------------- T6.44 the default zoom is per media class */

static void t6_44_default_zoom_per_class(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_media100x50_ppm();
    require_fixture_video10_mkv();
    Config* cfg = window_config(win);
    /* Three classes, three rules: the key belonging to the class the loader
     * identified is the one a fresh view starts from. */
    config_set(cfg, "default-zoom-image",     "fit");
    config_set(cfg, "default-zoom-animation", "fill");
    config_set(cfg, "default-zoom-video",     "100");

    static const struct { const char* fixture; ZoomMode want; const char* what; } cases[] = {
        { "media100x50.ppm", ZOOM_FIT,     "a still image" },
        { "anim4.gif",       ZOOM_FILL,    "an animation"  },
        { "video10.mkv",     ZOOM_HUNDRED, "a video"       },
    };

    for (size_t i = 0; i < countof(cases); ++i) {
        Frame* f = test_scene(win, cases[i].fixture, 400, 300);
        Media* item = render_media(window_render(win));
        expect(test_media_wait_loaded(item, 900), "%s never finished loading",
               cases[i].fixture);
        ui_invalidate(window_render(win));

        expect(transform_mode(media_view(item)) == cases[i].want,
               "%s is %s and starts in mode %d, expected %d",
               cases[i].fixture, cases[i].what,
               (int)transform_mode(media_view(item)), (int)cases[i].want);
        expect(config_default_zoom(cfg, media_kind(item), media_is_animated(item))
               == cases[i].want,
               "%s (%s: kind %d, animated %d) maps to zoom mode %d",
               cases[i].fixture, cases[i].what, (int)media_kind(item),
               media_is_animated(item) ? 1 : 0,
               (int)config_default_zoom(cfg, media_kind(item), media_is_animated(item)));
        test_frame_free(f);
    }

    /* The documented defaults: auto-fit for a still image and an animation,
     * Fit for a video. */
    test_config_reset(cfg);
    expect(config_default_zoom(cfg, KIND_IMAGE, false) == ZOOM_AUTO_FIT,
           "a still image defaults to %d", (int)config_default_zoom(cfg, KIND_IMAGE, false));
    expect(config_default_zoom(cfg, KIND_IMAGE, true) == ZOOM_AUTO_FIT,
           "an animation defaults to %d", (int)config_default_zoom(cfg, KIND_IMAGE, true));
    expect(config_default_zoom(cfg, KIND_VIDEO, false) == ZOOM_FIT,
           "a video defaults to %d", (int)config_default_zoom(cfg, KIND_VIDEO, false));
    expect(config_default_zoom(cfg, KIND_TEXT, true) == ZOOM_AUTO_FIT,
           "a text item defaults to %d", (int)config_default_zoom(cfg, KIND_TEXT, true));
}

/* ------------------- T6.45 a media drag carries the four-way pan pointer */

static void t6_45_a_drag_shows_the_pan_cursor(Window* win)
{
    require_fixture_media100x50_ppm();
    Frame* f = test_scene(win, "media100x50.ppm", 640, 480);

    HCURSOR arrow = LoadCursor(NULL, IDC_ARROW);
    HCURSOR pan   = LoadCursor(NULL, IDC_SIZEALL);
    gle_warnif(!arrow);
    gle_warnif(!pan);

    RECT cl;
    gle_warnif(!app_GetClientRect(test_app(), window_handle(win), &cl));
    int x = cl.right / 2, y = cl.bottom / 2;

    expect(input_cursor_at(win, x, y) == arrow, "the pointer over the media is not the arrow");

    test_ui_mouse_down(win, x, y);
    expect(input_cursor_at(win, x, y) == pan, "a press on the media does not show the four-way arrow");
    test_ui_mouse_move(win, x + 30, y);
    expect(input_cursor_at(win, x + 30, y) == pan, "the pointer lost the pan arrow once the drag began");

    /* WM_SETCURSOR is never delivered while the mouse is captured, so the press
     * itself installs the pointer shape. */
    SetCursor(input_cursor_at(win, x, y));
    POINT p;
    if (GetCursorPos(&p)) expect(GetCursor() == pan, "the held drag left the pointer as something else");

    test_ui_mouse_up(win, x + 30, y);
    expect(input_cursor_at(win, x + 30, y) == arrow, "the pointer kept the pan arrow after the release");
    expect(app_GetCapture(test_app()) == NULL, "the release left mouse capture in place");

    test_frame_free(f);
}

/* ------------------ T6.47 the three pan-beyond-edges modes */

static void t6_47_pan_edges_modes(void)
{
    Config* cfg = app_config(test_app());
    Transform view;                       /* an 800x200 media in a 600x300 pane */
    transform_init(&view, cfg);
    transform_note_media(&view, 800, 200, DISPLAY_LIMIT, false);
    transform_note_area(&view, 600, 300, false);

    MediaRect r;
    long long n, d;

    config_set(cfg, "pan-beyond-edges", "always");
    transform_set_mode(&view, ZOOM_HUNDRED);
    transform_pan(&view, 2000, 0, false);
    transform_rect(&view, &r);
    expect(r.x0 >= 600, "`always`: the media is panned clean out of the pane, x0 = %d", r.x0);

    config_set(cfg, "pan-beyond-edges", "bounded");
    transform_set_mode(&view, ZOOM_HUNDRED);
    transform_pan(&view, 2000, 2000, false);
    transform_rect(&view, &r);
    expect(r.x0 <= 0 && r.x1 >= 600, "`bounded`: the wide axis keeps covering the pane, (%d,%d)", r.x0, r.x1);
    expect(r.y0 == 100 && r.y1 == 300, "`bounded`: the short axis stops at the bottom edge, (%d,%d)", r.y0, r.y1);

    config_set(cfg, "pan-beyond-edges", "never");
    transform_set_mode(&view, ZOOM_HUNDRED);
    transform_pan(&view, 2000, 2000, false);
    transform_rect(&view, &r);
    expect(r.x0 <= 0 && r.x1 >= 600, "`never`: the wide axis behaves like `bounded`, (%d,%d)", r.x0, r.x1);
    expect(r.y0 == 50 && r.y1 == 250, "`never`: the short axis is centred, (%d,%d)", r.y0, r.y1);

    transform_pan(&view, -2000, -2000, false);
    transform_rect(&view, &r);
    expect(r.x0 <= 0 && r.x1 >= 600 && r.y0 == 50 && r.y1 == 250,
           "`never`: panning the other way still leaves the short axis centred, (%d,%d)", r.y0, r.y1);

    /* The zoom floor of a media bigger than its pane is Fit. */
    config_set(cfg, "zoom-step", "1");
    config_set(cfg, "pan-beyond-edges", "never");
    for (int i = 0; i < 20; ++i) transform_zoom_out(&view, false);
    transform_zoom_rational(&view, &n, &d);
    expect(n == 3 && d == 4, "zooming out with `never` stops at Fit: got %lld/%lld", n, d);

    /* A media smaller than its pane stops at 100%. */
    Transform tiny;
    transform_init(&tiny, cfg);
    transform_note_media(&tiny, 200, 100, DISPLAY_LIMIT, false);
    transform_note_area(&tiny, 600, 300, false);
    for (int i = 0; i < 20; ++i) transform_zoom_out(&tiny, false);
    transform_zoom_rational(&tiny, &n, &d);
    expect(n == 1 && d == 1, "zooming out a 200x100 media in a 600x300 pane stops at %lld/%lld", n, d);
    transform_rect(&tiny, &r);
    expect(r.dw == 200 && r.dh == 100, "the floor displays that media as %dx%d", r.dw, r.dh);
}

const Test phase6_tests[] = {
    INTEGRATION_TEST("T6.1", "fit vs fill zoom are exact rationals", t6_1_fit_vs_fill),
    INTEGRATION_TEST("T6.2", "100% zoom displays the media pixel for pixel", t6_2_zoom_100),
    INTEGRATION_TEST("T6.3", "the zoom step is an exact rational", t6_3_plus_minus_step),
    INTEGRATION_TEST("T6.4", "wheel zoom is anchored at the cursor", t6_4_wheel_anchor),
    INTEGRATION_TEST("T6.5", "resizing recomputes Fit and Fill", t6_5_resize_fit),
    INTEGRATION_TEST("T6.6", "resizing at 100% keeps the relative centre", t6_6_resize_100pct),
    INTEGRATION_TEST("T6.7", "pan clamping in each pan-beyond-edges mode", t6_7_pan_clamp),
    INTEGRATION_TEST("T6.12", "the checkerboard is anchored to the client origin", t6_12_checkerboard_invariant),
    INTEGRATION_TEST("T6.13", "Fit leaves display-background bars", t6_13_fit_bars_visible),
    INTEGRATION_TEST("T6.14", "zooming out stops at Fit or at 100% when clamped", t6_14_zoom_out_clamped_at_fit),
    INTEGRATION_TEST("T6.15", "zooming out ends at a single rendered pixel", t6_15_zoom_floor_one_pixel),
    INTEGRATION_TEST("T6.16", "zoom rationals stay inside the integer rails", t6_16_zoom_rails),
    INTEGRATION_TEST("T6.17", "the pan step follows the zoom level", t6_17_pan_step_follows_zoom),
    INTEGRATION_TEST("T6.18", "a solid media background fills the media rect", t6_18_solid_media_background),
    INTEGRATION_TEST("T6.19", "the WASD keys pan in the direction they name", t6_19_pan_directions),
    INTEGRATION_TEST("T6.23", "a wheel message with several notches zooms that many steps", t6_23_wheel_notches),
    INTEGRATION_TEST("T6.26", "a drag keeps panning when the pointer leaves the window", t6_26_drag_past_the_window_edge),
    INTEGRATION_TEST("T6.27", "losing mouse capture ends the drag", t6_27_capture_lost_ends_drag),
    INTEGRATION_TEST("T6.28", "a clamped drag stops at the edge of the display area", t6_28_drag_is_clamped),
    INTEGRATION_TEST("T6.29", "an anchored zoom keeps the media inside the area", t6_29_zoom_keeps_media_inside),
    INTEGRATION_TEST("T6.30", "the pan step stays a positive int at the largest zoom", t6_30_pan_step_at_the_rails),
    UNIT_TEST("T6.31", "the zoom percentage is exact and bounded", t6_31_zoom_percent_bounded),
    UNIT_TEST("T6.34", "a zoom factor is applied exactly, not as a step", t6_34_zoom_ratio),
    INTEGRATION_TEST("T6.40", "auto-fit shows the whole media without upscaling", t6_40_auto_fit),
    INTEGRATION_TEST("T6.44", "the default zoom is the one of the media's class", t6_44_default_zoom_per_class),
    INTEGRATION_TEST("T6.45", "a media drag shows the four-way pan cursor", t6_45_a_drag_shows_the_pan_cursor),
    UNIT_TEST("T6.47", "the three pan-beyond-edges modes", t6_47_pan_edges_modes),
    TEST_TABLE_END,
};
