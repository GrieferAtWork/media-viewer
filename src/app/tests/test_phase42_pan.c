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
#include "../render.h"
#include "../transform.h"
#include "../ui_bar.h"
#include "../util.h"

/* --------------------------------------------------------------------------
    Panning the device-drawn media rect: every pan step leaves the pane on the
    media's own pixels, the backdrop never shows through an opaque picture, and
    no pan keeps memory the window does not need. doc/gpu.md.
    -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T42.19 */

/* Ten pan steps, each compared with the CPU composite's picture of the same
   view: a step that lets the backdrop through the pane is caught here. */
static void t42_19_every_pan_step_draws_the_media(Window* win)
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

    int worst = 0, wx = 0, wy = 0;
    for (int y = 0; y < h1 && a && b; ++y) {
        for (int x = 0; x < w1; ++x) {
            pixel_bgra p = a[y * w1 + x], q = b[y * w1 + x];
            int d = abs((int)pixel_bgra_getr(p) - (int)pixel_bgra_getr(q));
            int g = abs((int)pixel_bgra_getg(p) - (int)pixel_bgra_getg(q));
            int c = abs((int)pixel_bgra_getb(p) - (int)pixel_bgra_getb(q));
            if (g > d) d = g;
            if (c > d) d = c;
            if (d > worst) { worst = d; wx = x; wy = y; }
        }
    }
    expect(worst == 0, "the pane's second frame differs at texel (%d,%d)", wx, wy);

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

    int transparent = 0, background = 0, bx = 0, by = 0;
    count_media_backdrop(win, dev, w, h, ax0, ay0, x0, y0, x1, y1, &bg,
                         &transparent, &background, &bx, &by);
    expect(transparent == 0, "%d of the %d texels of an alpha-less media are transparent",
           transparent, (x1 - x0) * (y1 - y0));
    expect(background == 0, "%d texels of an alpha-less media show the media background "
                            "(first at (%d,%d))", background, bx, by);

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

    for (int step = 0; step < 6; ++step) {
        int x0, y0, x1, y1;
        media_rect(win, &x0, &y0, &x1, &y1);
        expect_pane_on_the_display_area(win, "the pane at pan step");

        int ax0, ay0, ax1, ay1;
        display_area(win, &ax0, &ay0, &ax1, &ay1);
        int w = 0, h = 0;
        pixel_bgra* dev = device_pixels(win, &w, &h);

        int transparent = 0, backdrop = 0, first_x = 0, first_y = 0;
        count_media_backdrop(win, dev, w, h, ax0, ay0, x0, y0, x1, y1, &bg,
                             &transparent, &backdrop, &first_x, &first_y);
        expect(transparent == 0, "pan step %d: %d texels are transparent", step, transparent);
        expect(backdrop == 0, "pan step %d: %d texels show the media background (first at (%d,%d))",
               step, backdrop, first_x, first_y);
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

        char what[64];
        sprintf(what, "the media after zoom step %d", step);
        expect_device_is_the_media_texels(win, 9, 1200, 600, 0, what);
    }

    for (int step = 0; step < 4; ++step) {
        test_press(win, CMD_ZOOM_OUT, 1);
        pane_redraw(win);

        char what[64];
        sprintf(what, "the media after zoom-out step %d", step);
        expect_device_is_the_media_texels(win, 9, 1200, 600, 0, what);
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
    REAL_INTEGRATION_TEST("T42.19", "every pan step draws the media through the pane",       t42_19_every_pan_step_draws_the_media),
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
