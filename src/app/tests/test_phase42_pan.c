#include "../definc.h"

#include "test_core.h"
#include "fixtures.h"
#include "test_phase42_helpers.h"
#include "test_phase42_pan.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../anim.h"
#include "../config.h"
#include "../gpu.h"
#include "../image.h"
#include "../input.h"
#include "../loaderthread.h"
#include "../media.h"
#include "../media_refine.h"
#include "../render.h"
#include "../transform.h"
#include "../ui_bar.h"
#include "../util.h"

/* --------------------------------------------------------------------------
    Panning the device-drawn media rect: every pan step leaves the pane on the
    media's own pixels, the backdrop never shows through an opaque picture, and
    no pan keeps memory the window does not need. doc/gpu.md.
    -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T42.47 */

/* Ten pan steps, each compared with the CPU composite's picture of the same
   view: a step that lets the backdrop through the pane is caught here. */
static void t42_47_every_pan_step_draws_the_media(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "upscale-image", "nearest");
    config_set(cfg, "downscale-image", "nearest");
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    Render* r = window_render(win);
    transform_set_mode(media_view(render_media(r)), ZOOM_HUNDRED);
    pane_redraw(win);

    for (int step = 1; step <= 10; ++step) {
        test_press(win, CMD_PAN_RIGHT, 1);
        test_press(win, CMD_PAN_DOWN,  1);
        pane_redraw(win);

        expect_pane_on_the_display_area(win, "the pane after pan step");
        expect_device_like_cpu(win, 0, "the pane after pan step");
    }
}

/* -------------------------------------------------------------- T42.49 */

/* The weight source texels [a0,a1) carry for destination cells [d0,d1) of an
   axis of D destination cells built from S source texels. */
static long long cell_overlap(int a0, int a1, int d0, int d1, int D, int S)
{
    long long lo = (long long)a0 * D > (long long)d0 * S ? (long long)a0 * D : (long long)d0 * S;
    long long hi = (long long)a1 * D < (long long)d1 * S ? (long long)a1 * D : (long long)d1 * S;
    return hi > lo ? hi - lo : 0;
}

/* A 1200x600 media zoomed down tenfold: every displayed cell covers dozens of
   texels, and the pane averages all of them. */
static void t42_49_a_wide_cell_averages_every_texel(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "downscale-image", "linear");
    require_fixture_media1200x600_ppm();

    Frame* opened = test_scene(win, "media1200x600.ppm", 600, 400);
    test_frame_free(opened);

    Render* r = window_render(win);
    transform_zoom_ratio(media_view(render_media(r)), 1, 10);   /* a tenfold downsample */
    pane_redraw(win);
    if (!test_render_wait_idle(r, 2000)) return;

    MediaRect view = test_display_rect(win);
    app_assert(view.dw > 0); app_assert(view.dh > 0);

    int cw = 1200 / view.dw, ch = 600 / view.dh;
    expect(cw > 8 && ch > 8, "the %dx%d view puts only %dx%d texels in a cell",
           view.dw, view.dh, cw, ch);
    expect(media_refine_is_device(media_refine(render_media(r))),
           "the coarse downsample opened no device averaging pass");

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0, "the media covers no rect");

    /* The exact average of the texels the cell at the middle of the rect covers. */
    int px = x0 + (x1 - x0) / 2, py = y0 + (y1 - y0) / 2;
    int gx = px - view.x0, gy = py - view.y0;
    int sx0 = gx * 1200 / view.dw, sy0 = gy * 600 / view.dh;
    int sx1 = ((gx + 1) * 1200 + view.dw - 1) / view.dw;
    int sy1 = ((gy + 1) * 600 + view.dh - 1) / view.dh;

    long long sum[3] = { 0, 0, 0 };
    for (int sy = sy0; sy < sy1; ++sy) {
        long long wy = cell_overlap(sy, sy + 1, gy, gy + 1, view.dh, 600);
        for (int sx = sx0; sx < sx1; ++sx) {
            long long wx = cell_overlap(sx, sx + 1, gx, gx + 1, view.dw, 1200);
            pixel_bgra c = fixture_expected_pixel(9, sx, sy);
            sum[0] += wx * wy * color_bgr_getb(c);
            sum[1] += wx * wy * color_bgr_getg(c);
            sum[2] += wx * wy * color_bgr_getr(c);
        }
    }

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);
    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL && w == ax1 - ax0 && h == ay1 - ay0,
           "the pane drew %dx%d of the %dx%d display area", w, h, ax1 - ax0, ay1 - ay0);
    if (dev) {
        pixel_bgra got = dev_pixel(dev, w, ax0, ay0, px, py);
        int got_b = color_bgr_getb(got), got_g = color_bgr_getg(got), got_r = color_bgr_getr(got);
        long long want_b = (sum[0] + 360000) / 720000;   /* the rounded byte */
        long long want_g = (sum[1] + 360000) / 720000;
        long long want_r = (sum[2] + 360000) / 720000;
        expect(got_b >= want_b - 1 && got_b <= want_b + 1 &&
               got_g >= want_g - 1 && got_g <= want_g + 1 &&
               got_r >= want_r - 1 && got_r <= want_r + 1,
               "the cell of %dx%d texels reads %d,%d,%d, expected %lld,%lld,%lld",
               sx1 - sx0, sy1 - sy0, got_b, got_g, got_r, want_b, want_g, want_r);
        free(dev);
    }

    expect_device_like_cpu(win, 1, "the pane averages every texel of a %dx%d cell", cw, ch);
}

/* -------------------------------------------------------------- T42.20 */

/* Presenting the same queued frame twice gives the same pixels: the pane's
   picture does not jitter between frames. */
static void t42_20_presenting_twice_draws_the_same_frame(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "upscale-image", "nearest");
    config_set(cfg, "downscale-image", "nearest");
    config_set(cfg, "media-background-mode", "checkerboard");
    config_set(cfg, "checker-tile", "8");
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    Render* r = window_render(win);
    test_press(win, CMD_PAN_RIGHT, 3);
    pane_redraw(win);

    int w1 = 0, h1 = 0, w2 = 0, h2 = 0;
    pixel_bgra* a = device_pixels(win, &w1, &h1);
    pixel_bgra* b = device_pixels(win, &w2, &h2);

    expect(w1 == w2 && h1 == h2, "the pane's frame changed size: %dx%d then %dx%d",
           w1, h1, w2, h2);

    Frame a_view = frame_view(a, w1, h1);
    Frame b_view = frame_view(b, w2, h2);
    expect_region_like(&a_view, 0, 0, w1 - 1, h1 - 1, &b_view, 0, 0, 0,
                       "the pane's second frame");

    free(a);
    free(b);
}

/* -------------------------------------------------------------- T42.21 */

/* A picture with no alpha at all: the pane's texels are opaque everywhere, so
   the media background can never be seen through it. */
static void t42_21_a_media_without_alpha_never_shows_the_backdrop(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "media-background-mode", "checkerboard");
    config_set(cfg, "media-background", "#123456");
    config_set(cfg, "checker-tile", "8");
    config_set(cfg, "upscale-image", "nearest");
    config_set(cfg, "downscale-image", "nearest");
    require_fixture_media100x50_ppm();

    Frame* f = test_scene(win, "media100x50.ppm", 400, 300);
    test_frame_free(f);

    MediaBg bg;
    bg.mode = cfg->media_bg_mode;
    bg.rgb  = cfg->media_bg;
    bg.tile = dpi_scale(cfg->checker_tile, window_dpi(win));

    test_press(win, CMD_ZOOM_FIT, 1);
    pane_redraw(win);

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);
    expect_pane_on_the_display_area(win, "the pane of an alpha-less media");

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);
    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL && w == ax1 - ax0 && h == ay1 - ay0,
           "the pane drew %dx%d of the %dx%d display area", w, h, ax1 - ax0, ay1 - ay0);

    expect_no_backdrop_texels(win, dev, w, h, ax0, ay0, x0, y0, x1, y1, &bg,
                              "the media rect of an alpha-less media");

    free(dev);
}

/* -------------------------------------------------------------- T42.22 */

/* Panning an opaque media at its own pixel size: texel (x,y) of the pane is the
   media's own pixel at the view position, so the checkerboard cannot appear. */
static void t42_22_pan_at_100_percent_shows_the_media_pixels(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "media-background-mode", "checkerboard");
    config_set(cfg, "checker-tile", "8");
    config_set(cfg, "upscale-image", "nearest");
    config_set(cfg, "downscale-image", "nearest");
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    Render* r = window_render(win);
    MediaBg bg;
    bg.mode = cfg->media_bg_mode;
    bg.rgb  = cfg->media_bg;
    bg.tile = dpi_scale(cfg->checker_tile, window_dpi(win));

    transform_set_mode(media_view(render_media(r)), ZOOM_HUNDRED);
    pane_redraw(win);

    for (int n = 0; n < 6; ++n) {
        int x0, y0, x1, y1;
        media_rect(win, &x0, &y0, &x1, &y1);
        expect_pane_on_the_display_area(win, "the pane at pan step");

        int ax0, ay0, ax1, ay1;
        display_area(win, &ax0, &ay0, &ax1, &ay1);
        int w = 0, h = 0;
        pixel_bgra* dev = device_pixels(win, &w, &h);

        expect_no_backdrop_texels(win, dev, w, h, ax0, ay0, x0, y0, x1, y1, &bg,
                                  "the media rect after pan step %d", n);
        free(dev);

        test_press(win, CMD_PAN_RIGHT, 1);
        pane_redraw(win);
    }
}

/* -------------------------------------------------------------- T42.23 */

/* Thirty pans through a linear downsample: the refine pass restarts on every
   view change, so nothing a pan builds is left behind. */
static void t42_23_panning_holds_no_extra_buffers(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "upscale-image", "nearest");
    config_set(cfg, "downscale-image", "linear");
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "there is no media pane");

    long long buffers_before = test_image_live_buffers();
    size_t bytes_before = test_image_live_bytes();
    int textures_before = test_gpu_texture_count(gpu);

    for (int step = 0; step < 30; ++step) {
        test_press(win, CMD_PAN_RIGHT, 1);
        test_press(win, CMD_PAN_DOWN,  1);
        pane_redraw(win);
        render_refine(window_render(win));
    }

    expect(test_image_live_buffers() == buffers_before,
           "30 pans left %d pixel buffers alive", (int)(test_image_live_buffers() - buffers_before));
    expect(test_image_live_bytes() <= bytes_before,
           "30 pans grew the live pixel buffers by %zu bytes",
           test_image_live_bytes() - bytes_before);
    expect(test_gpu_texture_count(gpu) <= textures_before + 2,
           "30 pans left %d textures on the device", test_gpu_texture_count(gpu));

    expect(test_gpu_is_visible(gpu), "the pane ended the pan sequence hidden");
    expect_pane_on_the_display_area(win, "the pane after 30 pans");
    expect_device_like_cpu(win, 1, "the pane after 30 pans");
}

/* -------------------------------------------------------------- T42.24 */

/* A pan that changes the view presents the pane exactly once per composite:
   the picture is not queued and redrawn in two steps. */
static void t42_24_a_pan_presents_the_pane_once(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "upscale-image", "nearest");
    config_set(cfg, "downscale-image", "nearest");
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    GpuRenderer* gpu = pane_of(win);
    Render* r = window_render(win);
    test_press(win, CMD_ZOOM_HUNDRED, 1);
    test_input_pump(win);

    long long presents   = test_gpu_present_count(gpu);
    int composites = test_render_composite_count(r);

    for (int step = 0; step < 5; ++step) {
        test_press(win, CMD_PAN_RIGHT, 1);
        test_input_pump(win);
    }

    int draws = test_render_composite_count(r) - composites;
    long long shown = test_gpu_present_count(gpu) - presents;
    expect(draws > 0, "the pans did not composite the window");
    expect(shown == draws, "the %d composites presented the pane %lld times", draws, shown);
}

/* -------------------------------------------------------------- T42.25 */

/* Zooming in from fit, step by step: the pane rect follows the view, the view
   keeps the media's aspect, and every texel drawn is the media pixel the nearest
   mapping puts there - the picture is neither stretched nor shifted. */
static void t42_25_zoom_steps_draw_the_view_right(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "upscale-image", "nearest");
    config_set(cfg, "downscale-image", "nearest");
    config_set(cfg, "zoom-step", "0.25");
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    Render* r = window_render(win);
    transform_set_mode(media_view(render_media(r)), ZOOM_FIT);
    pane_redraw(win);

    expect_device_is_the_media_texels(win, 9, 1200, 600, 0, "the media at fit zoom");

    for (int step = 0; step < 6; ++step) {
        test_press(win, CMD_ZOOM_IN, 1);
        pane_redraw(win);

        /* The view keeps the media's own aspect: nothing is stretched. */
        MediaRect view = test_display_rect(win);
        double got  = (double)view.dw / (double)view.dh;
        expect(view.dw > 0 && view.dh > 0 && fabs(got - 2.0) < 0.02,
               "zoom step %d: the view is %dx%d of a 1200x600 media", step, view.dw, view.dh);

        int x0, y0, x1, y1;
        media_rect(win, &x0, &y0, &x1, &y1);
        expect(x1 > x0 && y1 > y0, "zoom step %d: the media rect is empty", step);

        expect_device_is_the_media_texels(win, 9, 1200, 600, 0,
                                         "the media after zoom step %d", step);
    }

    for (int step = 0; step < 4; ++step) {
        test_press(win, CMD_ZOOM_OUT, 1);
        pane_redraw(win);

        expect_device_is_the_media_texels(win, 9, 1200, 600, 0,
                                         "the media after zoom-out step %d", step);
    }
}

/* -------------------------------------------------------------- T42.26 */

/* Toggling a layer of a layered file redraws the pane with the new composite:
   the picture changes, and it matches what the CPU paints for the same view. */
static void t42_26_layer_toggles_redraw_the_pane(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "upscale-image", "nearest");
    config_set(cfg, "downscale-image", "nearest");
    require_fixture_pdn_two();

    Frame* f = test_scene(win, "pdn_two.pdn", 400, 300);
    test_frame_free(f);

    if (!test_render_wait_idle(window_render(win), 2000)) return;

    Media* item = render_media(window_render(win));
    UIMenu* menu = window_menu(win);
    int header = -1;
    if (!test_ui_menu_header_of(menu, CMD_LAYERS, &header)) return;
    if (media_layer_count(item) < 1) return;

    expect_pane_on_the_display_area(win, "the pane of a layered file");

    for (int layer = 0; layer < media_layer_count(item); ++layer) {
        test_ui_menu_invoke_at(menu, header, layer);
        pane_redraw(win);
        render_refine(window_render(win));

        expect(test_gpu_is_visible(pane_of(win)), "toggling layer %d hid the pane", layer);
        expect_pane_on_the_display_area(win, "the pane after a layer toggle");
        expect_device_like_cpu(win, 0, "the pane after a layer toggle");
    }
}

/* -------------------------------------------------------------- T42.33 */

/* A fully transparent media shows nothing but the backdrop: panning must not
    move the checkerboard's tiles, and every step of the pan must show the same
    picture as the CPU composite. */
static void t42_33_a_pan_leaves_the_backdrop_in_place(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "media-background-mode", "checkerboard");
    config_set(cfg, "checker-tile", "16");
    config_set(cfg, "media-background", "#112233");
    require_fixture_clear8_png();

    Frame* f = test_scene(win, "clear8.png", 400, 300);
    test_frame_free(f);

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL && w == ax1 - ax0 && h == ay1 - ay0,
           "the pane drew %dx%d of the %dx%d display area", w, h, ax1 - ax0, ay1 - ay0);
    if (dev) {
        expect_backdrop_is_the_checker(win, dev, w, h, ax0, ay0, x0, y0, x1, y1,
                                       "the backdrop before the pan");
        free(dev);
    }

    for (int step = 0; step < 4; ++step) {
        test_press(win, CMD_PAN_RIGHT, 1);
        pane_redraw(win);

        media_rect(win, &x0, &y0, &x1, &y1);
        dev = device_pixels(win, &w, &h);
        if (!dev || w <= 0 || h <= 0) { expect(false, "the pane drew no backdrop after pan step %d", step); return; }
        expect_backdrop_is_the_checker(win, dev, w, h, ax0, ay0, x0, y0, x1, y1,
                                       "the backdrop during the pan");
        free(dev);
    }
}

/* -------------------------------------------------------------- T42.34 */

/* The same while the pointer is held and dragged: the pane is redrawn at every
    move, and at each of those intermediate frames the tiles still sit where the
    client origin puts them. */
static void t42_34_a_drag_leaves_the_tiles_anchored(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "media-background-mode", "checkerboard");
    config_set(cfg, "checker-tile", "16");
    config_set(cfg, "media-background", "#112233");
    require_fixture_clear8_png();

    Frame* f = test_scene(win, "clear8.png", 400, 300);
    test_frame_free(f);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the window has no media pane");
    if (!gpu) return;

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    int px0, py0, px1, py1;
    pane_client_rect(win, &px0, &py0, &px1, &py1);
    expect(px0 == ax0 && py0 == ay0 && px1 == ax1 && py1 == ay1,
           "the pane covers %d,%d..%d,%d instead of the display area %d,%d..%d,%d",
           px0, py0, px1, py1, ax0, ay0, ax1, ay1);
    HWND pane = gpu_window(gpu);

    int x = (px1 - px0) / 2, y = (py1 - py0) / 2;
    gle_warnif(!PostMessage(pane, WM_LBUTTONDOWN, 0, MAKELONG(x, y)));
    test_input_pump(win);

    for (int step = 0; step < 4; ++step) {
        x += 25;
        gle_warnif(!PostMessage(pane, WM_MOUSEMOVE, 0, MAKELONG(x, y)));
        test_input_pump(win);

        int mx0, my0, mx1, my1;
        media_rect(win, &mx0, &my0, &mx1, &my1);
        int qx0, qy0, qx1, qy1;
        pane_client_rect(win, &qx0, &qy0, &qx1, &qy1);
        expect(qx0 == ax0 && qy0 == ay0 && qx1 == ax1 && qy1 == ay1,
               "drag step %d: the pane moved to %d,%d..%d,%d, the display area is "
               "fixed at %d,%d..%d,%d", step, qx0, qy0, qx1, qy1, ax0, ay0, ax1, ay1);

        int ax = 0, ay = 0;
        test_gpu_tile_anchor(gpu, &ax, &ay);
        expect(ax == ax0 && ay == ay0,
               "drag step %d: the tiles are anchored at %d,%d instead of the pane's "
               "origin %d,%d", step, ax, ay, ax0, ay0);

        int w = 0, h = 0;
        pixel_bgra* dev = device_pixels(win, &w, &h);
        if (!dev || w <= 0 || h <= 0) {
            expect(false, "the pane drew nothing during drag step %d", step);
            return;
        }
        expect_backdrop_is_the_checker(win, dev, w, h, ax0, ay0, mx0, my0, mx1, my1,
                                       "the backdrop during a drag");
        free(dev);
    }

    gle_warnif(!PostMessage(pane, WM_LBUTTONUP, 0, MAKELONG(x, y)));
    test_input_pump(win);

    int mx0, my0, mx1, my1;
    media_rect(win, &mx0, &my0, &mx1, &my1);
    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    if (dev) {
        expect_backdrop_is_the_checker(win, dev, w, h, ax0, ay0, mx0, my0, mx1, my1,
                                       "the backdrop after the drag");
        free(dev);
    }
}

/* -------------------------------------------------------------- T42.35 */

/* An item with per-pixel alpha panned step by step: the pane's picture is the
    CPU's picture at every step, transparent texels included. */
static void t42_35_an_alpha_pan_matches_the_cpu_every_step(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "media-background-mode", "checkerboard");
    config_set(cfg, "checker-tile", "16");
    config_set(cfg, "media-background", "#112233");
    require_fixture_alpha8_png();

    Frame* f = test_scene(win, "alpha8.png", 400, 300);
    test_frame_free(f);

    for (int step = 0; step < 3; ++step) {
        test_press(win, CMD_PAN_RIGHT, 1);
        pane_redraw(win);
        expect_device_like_cpu(win, 0, "the alpha media after a pan step");
    }
}

/* -------------------------------------------------------------- T42.36 */

/* Layer toggles on a two-layer file with a checkerboard behind: every
    intermediate frame sits on the media rect, shows the layer the CPU drew, and
    never lets the backdrop through an opaque texel. */
static void t42_36_layer_toggles_do_not_flicker(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "upscale-image", "nearest");
    config_set(cfg, "downscale-image", "nearest");
    config_set(cfg, "media-background-mode", "checkerboard");
    config_set(cfg, "checker-tile", "16");
    config_set(cfg, "media-background", "#112233");
    require_fixture_pdn_two();

    Frame* f = test_scene(win, "pdn_two.pdn", 400, 300);
    test_frame_free(f);
    if (!test_render_wait_idle(window_render(win), 2000)) return;

    Media* item  = render_media(window_render(win));
    UIMenu* menu = window_menu(win);
    GpuRenderer* gpu = pane_of(win);
    int header = -1;
    if (!test_ui_menu_header_of(menu, CMD_LAYERS, &header)) return;
    if (media_layer_count(item) < 1 || gpu == NULL) return;

    for (int round = 0; round < 3; ++round) {
        for (int layer = 0; layer < media_layer_count(item); ++layer) {
            long long presents_before = test_gpu_present_count(gpu);
            int composites_before = test_render_composite_count(window_render(win));

            test_ui_menu_invoke_at(menu, header, layer);
            pane_redraw(win);
            render_refine(window_render(win));

            expect_pane_on_the_display_area(win, "the pane during a layer toggle");
            expect_device_like_cpu(win, 0, "the pane during a layer toggle");
            long long presents = test_gpu_present_count(gpu) - presents_before;
            int composites = test_render_composite_count(window_render(win)) - composites_before;
            expect(presents >= 1, "a layer toggle left the pane undrawn");
            expect(presents <= composites,
                   "a layer toggle presented the pane %lld times for %d composites",
                   presents, composites);
        }
    }
}

/* -------------------------------------------------------------- T42.37 */

/* A long pan must not leave textures behind on the device: the media's own
    picture is uploaded once and every step samples that same texture. */
static void t42_37_a_long_pan_uploads_no_extra_textures(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "upscale-image", "nearest");
    config_set(cfg, "downscale-image", "nearest");
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "there is no media pane");

    int textures = test_gpu_texture_count(gpu);
    long long buffers = test_image_live_buffers();
    size_t bytes = test_image_live_bytes();

    for (int step = 0; step < 60; ++step) {
        test_press(win, CMD_PAN_RIGHT, 1);
        pane_redraw(win);
    }

    expect(test_gpu_texture_count(gpu) == textures,
           "60 pans left %d textures on the device instead of %d",
           test_gpu_texture_count(gpu), textures);
    expect(test_gpu_upload_count(gpu) <= textures,
           "60 pans uploaded %d textures for %d that exist",
           test_gpu_upload_count(gpu), test_gpu_texture_count(gpu));
    expect(test_image_live_buffers() <= buffers,
           "60 pans left %d more pixel buffers alive",
           (int)(test_image_live_buffers() - buffers));
    expect(test_image_live_bytes() <= bytes,
           "60 pans grew the live pixel buffers by %zu bytes",
           test_image_live_bytes() - bytes);
}

/* -------------------------------------------------------------- T42.40 */

/* A pointer drag: 40 moves of the media. Every texture the pane took is let go
    of again, so the device holds no more pictures than the media on screen. */
static void t42_40_a_drag_lets_go_of_every_texture(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "downscale-image", "linear");
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the window has no media pane");
    if (!gpu) return;

    int px0, py0, px1, py1;
    pane_client_rect(win, &px0, &py0, &px1, &py1);
    HWND pane = gpu_window(gpu);
    int x = (px1 - px0) / 2, y = (py1 - py0) / 2;

    int textures = test_gpu_texture_count(gpu);

    gle_warnif(!PostMessage(pane, WM_LBUTTONDOWN, 0, MAKELONG(x, y)));
    test_input_pump(win);
    for (int step = 0; step < 40; ++step) {
        x += 5;
        gle_warnif(!PostMessage(pane, WM_MOUSEMOVE, 0, MAKELONG(x, y)));
        test_input_pump(win);
    }
    gle_warnif(!PostMessage(pane, WM_LBUTTONUP, 0, MAKELONG(x, y)));
    test_input_pump(win);

    expect(test_gpu_texture_count(gpu) <= textures + 1,
           "a 40-step drag left %d device pictures alive where %d were needed",
           test_gpu_texture_count(gpu), textures);
}

const Test phase42_pan_tests[] = {
    REAL_INTEGRATION_TEST("T42.47", "every pan step draws the media through the pane",       t42_47_every_pan_step_draws_the_media),
    REAL_INTEGRATION_TEST("T42.49", "a cell wider than any span is averaged texel by texel",  t42_49_a_wide_cell_averages_every_texel),
    REAL_INTEGRATION_TEST("T42.20", "presenting the same frame twice draws the same pixels", t42_20_presenting_twice_draws_the_same_frame),
    REAL_INTEGRATION_TEST("T42.21", "a media without alpha never shows the media background", t42_21_a_media_without_alpha_never_shows_the_backdrop),
    REAL_INTEGRATION_TEST("T42.22", "a 100% pan shows the media's own pixels",               t42_22_pan_at_100_percent_shows_the_media_pixels),
    REAL_INTEGRATION_TEST("T42.23", "panning leaves no pixel buffers behind",                t42_23_panning_holds_no_extra_buffers),
    REAL_INTEGRATION_TEST("T42.24", "a pan presents the pane once",                          t42_24_a_pan_presents_the_pane_once),
    REAL_INTEGRATION_TEST("T42.25", "zoom steps draw the view with the right aspect",        t42_25_zoom_steps_draw_the_view_right),
    REAL_INTEGRATION_TEST("T42.26", "toggling a layer redraws the pane",                     t42_26_layer_toggles_redraw_the_pane),
    REAL_INTEGRATION_TEST("T42.33", "a pan leaves the backdrop's tiles in place",            t42_33_a_pan_leaves_the_backdrop_in_place),
    REAL_INTEGRATION_TEST("T42.34", "a drag leaves the backdrop's tiles in place",           t42_34_a_drag_leaves_the_tiles_anchored),
    REAL_INTEGRATION_TEST("T42.35", "an alpha media panned step by step matches the CPU",    t42_35_an_alpha_pan_matches_the_cpu_every_step),
    REAL_INTEGRATION_TEST("T42.36", "layer toggles never flicker the pane",                  t42_36_layer_toggles_do_not_flicker),
    REAL_INTEGRATION_TEST("T42.37", "a long pan uploads no extra textures",                  t42_37_a_long_pan_uploads_no_extra_textures),
    REAL_INTEGRATION_TEST("T42.40", "a drag lets go of every texture it took",               t42_40_a_drag_lets_go_of_every_texture),
    TEST_TABLE_END,
};
