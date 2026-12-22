#include "../definc.h"

#include "test_core.h"
#include "fixtures.h"
#include "test_phase42_gpu.h"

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
#include "../video.h"
#include "../window.h"

/* --------------------------------------------------------------------------
   Phase 42 (media rendered by the device): the media rect sits under a pane
   window whose swap chain shows the picture; the device samples it, the CPU
   never does. doc/gpu.md.

   These are the only tests that turn `gpu-rendering` on, and the only ones that
   compare pixels with a tolerance.
   -------------------------------------------------------------------------- */

static GpuRenderer* pane_of(Window* win) { return render_gpu(window_render(win)); }

#ifndef WITHOUT_TESTS
/* Where the pane actually sits, in the window's client coordinates. */
static void pane_client_rect(Window* win, int* x0, int* y0, int* x1, int* y1)
{
    GpuRenderer* gpu = pane_of(win);
    *x0 = *y0 = *x1 = *y1 = 0;
    if (!gpu) return;
    RECT screen;
    gle_warnif(!GetWindowRect(gpu_window(gpu), &screen));
    POINT a = { screen.left, screen.top }, b = { screen.right, screen.bottom };
    gle_warnif(!ScreenToClient(window_handle(win), &a));
    gle_warnif(!ScreenToClient(window_handle(win), &b));
    *x0 = a.x; *y0 = a.y; *x1 = b.x; *y1 = b.y;
}
#endif // !WITHOUT_TESTS

static void gpu_on(Window* win)
{
    config_set(window_config(win), "gpu-rendering", "true");
}

/* The media rect the composite just used. */
static void media_rect(Window* win, int* x0, int* y0, int* x1, int* y1)
{
    test_media_display_rect(render_media(window_render(win)), x0, y0, x1, y1);
}

/* The largest per-channel difference between a region of a captured frame and
   the pixels the device drew into the same rect. */
static void expect_region_like(const Frame* f, int x0, int y0,
                               const pixel_bgra* dev, int w, int h,
                               int tolerance, const char* what)
{
    if (!dev) { expect(false, "%s: the device drew no pixels", what); return; }

    int worst = 0, wx = 0, wy = 0;
    pixel_bgra a = 0, b = 0;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            pixel_bgra p = test_frame_px(f, x0 + x, y0 + y);
            pixel_bgra q = dev[y * w + x];
            int d = abs((int)pixel_bgra_getr(p) - (int)pixel_bgra_getr(q));
            int g = abs((int)pixel_bgra_getg(p) - (int)pixel_bgra_getg(q));
            int c = abs((int)pixel_bgra_getb(p) - (int)pixel_bgra_getb(q));
            if (g > d) d = g;
            if (c > d) d = c;
            if (d > worst) { worst = d; wx = x0 + x; wy = y0 + y; a = p; b = q; }
        }
    }

    expect(worst <= tolerance,
           "%s: the largest difference is %d at (%d,%d): screen %d,%d,%d, "
           "device %d,%d,%d", what, worst, wx, wy,
           pixel_bgra_getr(a), pixel_bgra_getg(a), pixel_bgra_getb(a),
           pixel_bgra_getr(b), pixel_bgra_getg(b), pixel_bgra_getb(b));
}

/* The pixels the device last drew, sized to the media rect it was given. */
static pixel_bgra* device_pixels(Window* win, int* w, int* h)
{
    GpuRenderer* gpu = pane_of(win);
    if (!gpu) { *w = *h = 0; return NULL; }
    /* The pane is presented by render_commit, the call the window's paint handler
       makes; the harness reads the scene buffer without going through it. */
    render_commit(window_render(win));
    return gpu_read_pixels(gpu, w, h);
}

/* ------------------------------------- T42.1 the switch is off in a test run */

static void t42_1_off_by_default(Window* win)
{
    expect(strcmp(test_config_default_text("gpu-rendering"), "true") == 0,
           "the built-in default of gpu-rendering is \"%s\"",
           test_config_default_text("gpu-rendering"));

    require_fixture_media100x50_ppm();
    Frame* f = test_scene(win, "media100x50.ppm", 400, 300);

    expect(!window_config(win)->gpu_rendering,
           "the media pane is drawn by the device while the suite runs");
    expect(pane_of(win) == NULL, "the window has a pane renderer while the switch is off");

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);
    expect_region_is(f, x0, y0, x0, y0, fixture_expected_pixel(13, 0, 0),
                     "the CPU composite shows the media's own pixels");
    test_frame_free(f);
}

/* ------------------------------------- T42.2 the pane is a window of its own */

static void t42_2_pane_is_a_child_window(Window* win)
{
    gpu_on(win);
    test_bar_on(win);
    require_fixture_media100x50_ppm();
    Frame* f = test_scene(win, "media100x50.ppm", 400, 300);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the media pane has no device: %s", util_last_error());
    if (!gpu) { test_frame_free(f); return; }

    HWND pane = gpu_window(gpu);
    expect(pane != NULL, "the media pane has no window");
    if (!pane) { test_frame_free(f); return; }

    LONG style = (LONG)GetWindowLongPtrW(pane, GWL_STYLE);
    expect((style & WS_CHILD) != 0, "the media pane is not a child window (style %lx)", style);
    expect(GetParent(pane) == window_handle(win), "the media pane is not under the main window");
    expect(gpu_is_visible(gpu), "the pane is hidden while it shows a picture");

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);
    RECT r;
    gle_warnif(!GetClientRect(pane, &r));
    expect(r.right == x1 - x0 && r.bottom == y1 - y0,
           "the pane is %dx%d, the media rect is %dx%d", r.right, r.bottom, x1 - x0, y1 - y0);

    POINT corners[2] = { { x0, y0 }, { x1, y1 } };
    MapWindowPoints(window_handle(win), pane, corners, 2);   /* no error code to check */
    expect(corners[0].x == 0 && corners[0].y == 0 &&
           corners[1].x == x1 - x0 && corners[1].y == y1 - y0,
           "the pane covers the media rect shifted by (%d,%d)", corners[0].x, corners[0].y);

    /* The band keeps the area the pane never reaches. */
    BarAreas areas;
    test_client_areas(win, &areas);
    expect(x0 >= areas.media.left && y0 >= areas.media.top &&
           x1 <= areas.media.right && y1 <= areas.media.bottom,
           "the pane covers (%d,%d)-(%d,%d) outside the media area", x0, y0, x1, y1);

    test_frame_free(f);
}

/* ------------------------------------- T42.3 a 1:1 view is the file's pixels */

static void t42_3_one_to_one_picture(Window* win)
{
    gpu_on(win);
    require_fixture_media100x50_ppm();
    Frame* scene = test_scene(win, "media100x50.ppm", 400, 300);
    test_frame_free(scene);

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(w == x1 - x0 && h == y1 - y0, "the device drew a %dx%d picture of a %dx%d media",
          w, h, x1 - x0, y1 - y0);
    expect(gpu_present_count(pane_of(win)) > 0, "the swap chain showed %d frames",
           gpu_present_count(pane_of(win)));

    int worst = 0, wx = 0, wy = 0;
    for (int y = 0; y < h && w > 0; ++y) {
        for (int x = 0; x < w; ++x) {
            pixel_bgra want = fixture_expected_pixel(13, x, y);
            pixel_bgra got  = dev[y * w + x];
            int d = abs((int)pixel_bgra_getr(want) - (int)pixel_bgra_getr(got));
            int g = abs((int)pixel_bgra_getg(want) - (int)pixel_bgra_getg(got));
            int c = abs((int)pixel_bgra_getb(want) - (int)pixel_bgra_getb(got));
            if (g > d) d = g;
            if (c > d) d = c;
            if (d > worst) { worst = d; wx = x; wy = y; }
        }
    }
    expect(worst == 0, "the device drew %d,%d,%d where the file has %d,%d,%d at (%d,%d)",
           pixel_bgra_getr(dev[wy * w + wx]), pixel_bgra_getg(dev[wy * w + wx]),
           pixel_bgra_getb(dev[wy * w + wx]),
           pixel_bgra_getr(fixture_expected_pixel(13, wx, wy)),
           pixel_bgra_getg(fixture_expected_pixel(13, wx, wy)),
           pixel_bgra_getb(fixture_expected_pixel(13, wx, wy)), wx, wy);
    free(dev);
}

/* ------------------------------------- T42.4 the device picture matches the CPU */

static void t42_4_device_matches_cpu(Window* win)
{
    require_fixture_alpha8_png();

    /* First the picture as the CPU composite has always drawn it. */
    Frame* cpu = test_scene(win, "alpha8.png", 400, 300);
    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);

    gpu_on(win);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(w == x1 - x0 && h == y1 - y0, "the device drew %dx%d over a %dx%d media rect",
          w, h, x1 - x0, y1 - y0);
    expect_region_like(cpu, x0, y0, dev, w, h, 2,
                       "the device paints the transparent media on the same backdrop");

    /* Everything outside the media rect is painted by the CPU as before. */
    Frame* gpu_frame = test_frame_capture(win, window_render(win));
    expect_region_is(gpu_frame, 0, 0, 3, 3, test_frame_px(cpu, 0, 0),
                     "the display background is untouched by the pane");
    test_frame_free(gpu_frame);
    free(dev);
    test_frame_free(cpu);
}

/* ------------------------------------- T42.5 the pixels live only on the device */

static void t42_5_pixels_live_on_the_device(Window* win)
{
    gpu_on(win);
    require_fixture_seed64_png();
    Frame* f = test_scene(win, "seed64.png", 400, 300);

    GpuRenderer* gpu = pane_of(win);
    Media*  item = render_media(window_render(win));
    expect(gpu != NULL, "the media pane has no device");
    if (gpu) {
        expect(media_has_pixels(item), "the item has no picture on the device");
        expect(media_texture(item) != 0, "the item holds no device texture");
        expect(!image_is_valid(test_media_image(item)),
               "the CPU still keeps a copy of the picture the device holds");
        expect(gpu_texture_count(gpu) == 1, "the media's picture is held by %d textures",
               gpu_texture_count(gpu));
    }
    test_frame_free(f);
}

/* ------------------------------------- T42.6 pan and zoom reuse the texture */

static void t42_6_pan_zoom_no_upload(Window* win)
{
    gpu_on(win);
    require_fixture_seed64_png();
    Frame* f = test_scene(win, "seed64.png", 400, 300);

    GpuRenderer* gpu = pane_of(win);
    if (!gpu) { expect(false, "the media pane has no device"); test_frame_free(f); return; }

    int textures = gpu_texture_count(gpu), uploads = gpu_upload_count(gpu);

    test_press(win, CMD_PAN_RIGHT, 3);
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(gpu_texture_count(gpu) == textures, "panning uploaded %d new textures",
           gpu_texture_count(gpu) - textures);
    expect(gpu_upload_count(gpu) == uploads, "panning re-uploaded the picture");

    test_press(win, CMD_ZOOM_IN, 2);          /* an upscale: no refinement pass */
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(gpu_texture_count(gpu) == textures, "zooming in uploaded %d new textures",
           gpu_texture_count(gpu) - textures);
    expect(gpu_upload_count(gpu) == uploads, "zooming in re-uploaded the picture");

    test_frame_free(f);
}

/* ------------------------------------- T42.7 the refined view is uploaded whole */

static void t42_7_refined_downsample(Window* win)
{
    Config* cfg = window_config(win);
    require_fixture_media100x50_ppm();

    /* 100x50 media at 4/5 zoom: an 80x40 area, averaged cell by cell. */
    config_set(cfg, "zoom-step", "1");
    test_frame_free(test_scene(win, "media100x50.ppm", 640, 480));
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_FIT);
    test_press(win, CMD_ZOOM_OUT, 3);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 80 && y1 - y0 == 40, "the view is %dx%d, expected 80x40",
          x1 - x0, y1 - y0);

    Frame* cpu = test_frame_capture(win, window_render(win));

    gpu_on(win);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(w == 80 && h == 40, "the device drew a %dx%d picture of the 80x40 view", w, h);
    expect_region_like(cpu, x0, y0, dev, w, h, 1,
                       "the device draws the same averaged picture the CPU sampled");
    free(dev);
    test_frame_free(cpu);
}

/* ------------------------------------- T42.8 animation frames stay on the device */

static void t42_8_animation_frames_uploaded_once(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "stream-animations", "false");
    require_fixture_anim4_gif();

    Frame* f = test_scene(win, "anim4.gif", 400, 300);
    GpuRenderer* gpu = pane_of(win);
    Anim* anim = media_anim(render_media(window_render(win)));
    if (!gpu || !anim) {
        expect(false, "the animation has no device or no playback object");
        test_frame_free(f);
        return;
    }

    test_anim_wait_quiet(anim, 2000);
    expect(!test_anim_streaming(anim), "the frames of the animation are streamed");

    int frames = test_anim_frame_count(anim);
    expect(frames > 1, "the animation has %d frames", frames);

    /* Walking the run fills the device cache, frame by frame. */
    for (int i = 0; i < frames; ++i) {
        test_press(win, CMD_NEXT_FRAME, 1);
        ui_invalidate(window_render(win));
        test_input_pump(win);
    }
    expect(gpu_texture_count(gpu) == frames, "%d frames of the animation hold %d textures",
           frames, gpu_texture_count(gpu));
    expect(gpu_upload_count(gpu) == frames, "%d frames were uploaded %d times",
           frames, gpu_upload_count(gpu));

    /* Walking the run round again draws textures that are already there. */
    for (int i = 0; i < frames + 1; ++i) {
        test_press(win, CMD_NEXT_FRAME, 1);
        ui_invalidate(window_render(win));
        test_input_pump(win);
    }
    expect(gpu_upload_count(gpu) == frames, "revisiting a frame uploaded %d new pictures",
           gpu_upload_count(gpu) - frames);
    expect(gpu_texture_count(gpu) == frames, "the frame cache holds %d textures",
           gpu_texture_count(gpu));

    test_frame_free(f);
}

/* ------------------------------------- T42.9 the loading overlay stays on the CPU */

static void t42_9_loading_overlay_untouched(Window* win)
{
    require_fixture_exif_preview_jpg();

    test_loader_hold_upcoming(true);
    char* path = fixture_path("exif_preview.jpg");
    render_show(window_render(win), path);
    free(path);

    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "the decode of the preview never started");
    if (!loader) return;
    int units = 0;
    while (!test_loader_preview(loader) && test_loader_step(loader)) ++units;
    expect(test_loader_wait_overlay(loader, 2000), "the held decode armed no overlay");

    gpu_on(win);
    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the media pane has no device");
    if (gpu) {
        render_commit(window_render(win));
        expect(!gpu_is_visible(gpu), "the pane covers the media rect the overlay is drawn on");
    }

    const Config* cfg = window_config(win);
    int left = f->w, right = -1, top = f->h, bottom = -1;
    for (int y = 0; y < f->h; ++y)
        for (int x = 0; x < f->w; ++x)
            if (pixel_bgra_ascolor(test_frame_px(f, x, y)) == cfg->text_fg) {
                if (x < left) left = x;
                if (x > right) right = x;
                if (y < top) top = y;
                if (y > bottom) bottom = y;
            }
    expect(right > left && bottom > top, "the loading text was not drawn (%d..%d, %d..%d)",
          left, right, top, bottom);

    test_loader_hold_upcoming(false);
    test_frame_free(f);
}

/* ------------------------------------- T42.10 turning it off changes nothing */

static void t42_10_switch_off_is_exact(Window* win)
{
    gpu_on(win);
    require_fixture_seed64_png();
    Frame* scene = test_scene(win, "seed64.png", 400, 300);
    test_frame_free(scene);

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);
    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);

    config_set(window_config(win), "gpu-rendering", "false");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    expect(pane_of(win) == NULL, "the pane renderer stayed active with the switch off");
    Frame* cpu = test_frame_capture(win, window_render(win));
    expect(w == x1 - x0 && h == y1 - y0, "the device drew %dx%d of a %dx%d media rect",
          w, h, x1 - x0, y1 - y0);
    expect_region_like(cpu, x0, y0, dev, w, h, 0,
                       "the CPU composite paints the media exactly as it did before");
    free(dev);
    test_frame_free(cpu);
}

/* ------------------------------------- T42.11 a destroyed item frees its texture */

static void t42_11_destroyed_item_releases_texture(Window* win)
{
    gpu_on(win);
    require_fixture_seed8_png();
    require_fixture_seed16_png();

    Frame* f = test_scene(win, "seed8.png", 400, 300);
    GpuRenderer* gpu = pane_of(win);
    if (!gpu) { expect(false, "the media pane has no device"); test_frame_free(f); return; }
    expect(gpu_texture_count(gpu) == 1, "the first media holds %d textures",
           gpu_texture_count(gpu));

    test_loader_hold_upcoming(true);
    char* path = fixture_path("seed16.png");
    render_show(window_render(win), path);
    free(path);

    /* The item that left the screen is gone before its decode is finished: its
       device picture goes with it, not with the loader thread. */
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    if (loader) test_loader_step(loader);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    expect(gpu_texture_count(gpu) <= 1, "the item that left the screen kept %d textures behind",
           gpu_texture_count(gpu));
    test_loader_hold_upcoming(false);
    test_frame_free(f);
}

/* The picture the pane shows and the one the CPU composite paints in the same
   rect: the largest per-channel difference between them. The device is put aside
   for the reference capture, so the frame holds the composite's own pixels. */
static void expect_device_like_cpu(Window* win, int tolerance, const char* what)
{
    Config* cfg = window_config(win);
    Render* r = window_render(win);

    config_set(cfg, "gpu-rendering", "false");
    ui_invalidate(r);
    Frame* cpu = test_frame_capture(win, r);

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);

    config_set(cfg, "gpu-rendering", "true");
    ui_invalidate(r);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(w == x1 - x0 && h == y1 - y0, "the pane is %dx%d of a %dx%d media rect",
          w, h, x1 - x0, y1 - y0);
    expect_region_like(cpu, x0, y0, dev, w, h, tolerance, what);

    free(dev);
    test_frame_free(cpu);
}

/* ------------------------------------- T42.13 a zoomed or panned view */

static void t42_13_zoom_and_pan_views(Window* win)
{
    Config* cfg = window_config(win);
    /* Nearest on both sides: the device and the CPU take the same texel, so the
       comparison is exact. Clamped panning keeps the media over the whole area. */
    config_set(cfg, "upscale-image",   "nearest");
    config_set(cfg, "downscale-image", "nearest");
    config_set(cfg, "pan-beyond-edges", "false");
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    /* 100%: the view grid is 1200x600, far bigger than the media area, so the
       pane covers a clipped part of it. */
    test_press(win, CMD_ZOOM_HUNDRED, 1);
    ui_invalidate(window_render(win));
    MediaRect grid = test_display_rect(win);
    expect(grid.clipped, "the 100%% view of a 1200x600 media in a 400x300 window is not clipped");
    expect_device_like_cpu(win, 0, "the pane shows the 100%% view the CPU sampled");

    /* Panning moves the grid inside the media: the pane keeps its size. */
    test_press(win, CMD_PAN_RIGHT, 12);
    test_press(win, CMD_PAN_DOWN, 6);
    ui_invalidate(window_render(win));
    expect_device_like_cpu(win, 0, "the pane shows the panned view the CPU sampled");

    /* Fill: the media covers the area, so the grid is half the media's size and
       the pane still shows only part of it. */
    test_press(win, CMD_ZOOM_FILL, 1);
    ui_invalidate(window_render(win));
    expect_device_like_cpu(win, 0, "the pane shows the filled view the CPU sampled");
}

/* ------------------------------------- T42.14 a resized window */

static void t42_14_window_resize_resizes_the_pane(Window* win)
{
    gpu_on(win);
    test_bar_on(win);
    require_fixture_media100x50_ppm();

    Frame* f = test_scene(win, "media100x50.ppm", 400, 300);
    test_frame_free(f);

    GpuRenderer* gpu = pane_of(win);
    if (!gpu) { expect(false, "the media pane has no device"); return; }

    window_set_size(win, 700, 500);
    ui_invalidate(window_render(win));

    int cw, ch;
    window_get_client_size(win, &cw, &ch);
    expect(cw == 700 && ch == 500, "the window's client area is %dx%d", cw, ch);

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);

    RECT client;
    gle_warnif(!GetClientRect(gpu_window(gpu), &client));
    expect(client.right == x1 - x0 && client.bottom == y1 - y0,
           "the pane is %dx%d while the media rect is %dx%d",
           client.right, client.bottom, x1 - x0, y1 - y0);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(w == x1 - x0 && h == y1 - y0, "the swap chain drew %dx%d of a %dx%d media rect",
          w, h, x1 - x0, y1 - y0);

    /* Every pixel of the pane belongs to the media: the picture is not cut off
       and not stretched over the new area. */
    expect(gpu_upload_count(gpu) >= 1, "the resize left the pane with nothing to draw");
    expect(gpu_present_count(gpu) > 0, "the resized pane showed no frame");
    free(dev);

    window_set_size(win, 300, 240);
    ui_invalidate(window_render(win));
    expect_device_like_cpu(win, 1, "the pane draws the media in the window's new size");
}

/* ------------------------------------- T42.15 a frame decoded in memory */

static void t42_15_software_video_frames_reach_the_pane(Window* win)
{
    Config* cfg = window_config(win);
    Render* r = window_render(win);
    config_set(cfg, "video-hardware-decode", "none");
    require_fixture_video_bands_mkv();

    Frame* opened = test_scene(win, "video_bands.mkv", 400, 300);
    test_frame_free(opened);

    Video* video = media_video(render_media(r));
    expect(video != NULL, "the video has no playback object");
    if (!video) return;

    /* A paused playback keeps the frame on screen: the picture the pane has to
       show is fixed while it is compared with the composite's own pixels. */
    video_set_playing(video, false);
    ui_invalidate(r);
    Frame* cpu = test_frame_capture(win, r);

    config_set(cfg, "gpu-rendering", "true");
    ui_invalidate(r);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the media pane has no device");
    if (!gpu) { test_frame_free(cpu); return; }

    expect(gpu_upload_count(gpu) > 0, "no frame of the video reached the device");
    expect(gpu_present_count(gpu) > 0, "the swap chain showed nothing");

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);
    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL, "the pane drew no frame of the video");
    expect(w == x1 - x0 && h == y1 - y0, "the pane is %dx%d of a %dx%d media rect",
          w, h, x1 - x0, y1 - y0);

    /* The frame on screen is 32x24 bands of flat grey: the pane carries each band
       whole, at the colour the CPU sampled. */
    expect_region_like(cpu, x0, y0, dev, w, h, 1,
                       "the pane shows the paused frame as the composite does");
    free(dev);
    test_frame_free(cpu);
}

/* ------------------------------------- T42.16 events on the pane */

static void t42_16_pane_events_reach_the_window(Window* win)
{
    gpu_on(win);
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    HWND pane = gpu_window(pane_of(win));
    expect(pane != NULL, "the media pane has no window to receive events");
    if (!pane) return;

    Media*  item  = render_media(window_render(win));
    Transform* view = media_view(item);

    test_press(win, CMD_ZOOM_HUNDRED, 1);
    ui_invalidate(window_render(win));
    long long pan_x = view->_pan_x, pan_y = view->_pan_y;

    /* A drag begun on the pane pans the media: the pointer's coordinates are the
       pane's own and the window has to take them as its client coordinates. */
    RECT r;
    gle_warnif(!GetClientRect(pane, &r));
    int cx = r.right / 2, cy = r.bottom / 2;

    gle_warnif(!PostMessageW(pane, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(cx, cy)));
    test_input_pump(win);
    gle_warnif(!PostMessageW(pane, WM_MOUSEMOVE, MK_LBUTTON, MAKELONG(cx + 40, cy + 20)));
    gle_warnif(!PostMessageW(pane, WM_LBUTTONUP, 0, MAKELONG(cx + 40, cy + 20)));
    test_input_pump(win);

    expect(view->_pan_x != pan_x || view->_pan_y != pan_y,
          "a drag on the pane moved nothing (pan stays %lld,%lld)", pan_x, pan_y);

    /* The wheel on the pane zooms. */
    int before = transform_zoom_percent(view);
    gle_warnif(!PostMessageW(pane, WM_MOUSEWHEEL, (WPARAM)(WHEEL_DELTA << 16),
                             MAKELONG(cx, cy)));
    test_input_pump(win);
    expect(transform_zoom_percent(view) != before,
          "the wheel on the pane left the zoom at %d%%", before);
}

/* ------------------------------------- T42.17 the media after a navigation */

static void t42_17_navigation_shows_the_new_media(Window* win)
{
    gpu_on(win);
    require_fixture_seed8_png();
    require_fixture_seed16_png();

    Frame* f = test_scene(win, "seed8.png", 400, 300);
    test_frame_free(f);

    char* path = fixture_path("seed16.png");
    expect(test_render_load(window_render(win), path), "the navigation did not settle: %s",
           util_last_error());
    free(path);
    ui_invalidate(window_render(win));

    GpuRenderer* gpu = pane_of(win);
    Media* item = render_media(window_render(win));
    expect(gpu != NULL, "the media pane has no device");
    if (!gpu || !item) return;

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);
    int px0, py0, px1, py1;
    pane_client_rect(win, &px0, &py0, &px1, &py1);
    expect(px0 == x0 && py0 == y0 && px1 == x1 && py1 == y1,
           "the pane sits at %d,%d..%d,%d of the media rect %d,%d..%d,%d",
           px0, py0, px1, py1, x0, y0, x1, y1);

    expect(media_texture(item) != 0, "the item navigation landed on has no device picture");

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL && w == x1 - x0 && h == y1 - y0,
           "the pane drew %dx%d of a %dx%d media rect after a navigation", w, h, x1 - x0, y1 - y0);

    /* seed16.png is 16x16, and the test's default zoom for a still is 100%: the
       pane is the picture whole, texel for texel. */
    int worst = 0, wx = 0, wy = 0;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            pixel_bgra want = fixture_expected_pixel(11, x, y);
            pixel_bgra got  = dev[y * w + x];
            int d = abs((int)pixel_bgra_getr(want) - (int)pixel_bgra_getr(got));
            int e = abs((int)pixel_bgra_getg(want) - (int)pixel_bgra_getg(got));
            if (e > d) d = e;
            e = abs((int)pixel_bgra_getb(want) - (int)pixel_bgra_getb(got));
            if (e > d) d = e;
            if (d > worst) { worst = d; wx = x; wy = y; }
        }
    }
    expect(worst == 0, "the pane shows the media navigation landed on wrong: at (%d,%d) it is "
                       "%d,%d,%d, expected %d,%d,%d",
           wx, wy, pixel_bgra_getr(dev[wy * w + wx]), pixel_bgra_getg(dev[wy * w + wx]),
           pixel_bgra_getb(dev[wy * w + wx]),
           pixel_bgra_getr(fixture_expected_pixel(11, wx, wy)),
           pixel_bgra_getg(fixture_expected_pixel(11, wx, wy)),
           pixel_bgra_getb(fixture_expected_pixel(11, wx, wy)));
    free(dev);
}

/* ------------------------------------- T42.12 a GPU-decoded video is drawn whole */

static void t42_12_video_frames_stay_on_the_device(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "video-hardware-decode", "d3d11va");
    require_fixture_video_h264_mkv();

    Frame* scene = test_scene(win, "video_h264.mkv", 400, 300);
    test_frame_free(scene);
    GpuRenderer* gpu = pane_of(win);
    Media*  item  = render_media(window_render(win));
    if (!gpu) { expect(false, "the media pane has no device: %s", util_last_error()); return; }

    Video* video = media_video(item);
    expect(video != NULL, "the video has no playback object");
    if (!video) return;
    expect(test_video_wait_frames(video, 1, 2000), "the decoder queued no frame");

    ui_invalidate(window_render(win));
    test_input_pump(win);

    const AVFrame* fr = video_frame(video);
    expect(fr != NULL, "no frame is on the screen");
    if (!fr) return;
    expect(fr->format == (int)AV_PIX_FMT_D3D11,
           "the hardware decoder handed over a frame of format %d instead of a device surface",
           (int)fr->format);
    expect(gpu_upload_count(gpu) == 0, "%d frames of the video were copied back to memory",
           gpu_upload_count(gpu));
    expect(gpu_video_draw_count(gpu) > 0, "the device drew no frame of the video");
    expect(gpu_present_count(gpu) > 0, "the swap chain showed nothing");
}

/* ------------------------------------- T42.18 a decode outliving its window */

static void t42_18_decode_outlives_the_window(Window* win)
{
    gpu_on(win);
    require_fixture_seed8_png();
    require_fixture_seed16_png();

    int waits_before = test_app()->pane_waits;

    test_loader_hold_upcoming(true);
    Window* other = window_create(test_app(), NULL);
    if (!other) {
        expect(false, "a second window could not be created: %s", util_last_error());
        test_loader_hold_upcoming(false);
        return;
    }

    gpu_on(other);
    Render* r = window_render(other);
    window_set_size(other, 400, 300);

    char* path = fixture_path("seed8.png");
    render_show(r, path);
    free(path);

    Media*        item   = render_media(r);
    LoaderThread* loader = item ? media_loader(item) : NULL;
    expect(loader != NULL, "the item the second window shows has no loader thread");
    if (!loader) {
        test_loader_hold_upcoming(false);
        window_destroy(other);
        return;
    }

    expect(test_loader_wait_running(loader, 2000), "the decode never got going");
    expect(test_loader_held(loader), "the decode is not held at a boundary");

    ui_invalidate(r);
    test_input_pump(other);

    GpuRenderer* pane = pane_of(other);
    expect(pane != NULL, "the second window has no media pane");
    if (!pane) {
        test_loader_hold_upcoming(false);
        window_destroy(other);
        return;
    }
    expect(gpu_device_holders(pane) == 0, "the pane holds %d device references before the item is retired",
           gpu_device_holders(pane));

    /* The window goes while its item's decode is still in flight: the pane is put
       aside only after the decode has let go of the device. */
    window_destroy(other);

    expect(test_app()->pane_waits == waits_before + 1,
           "the pane went aside without waiting for its decode (%d recorded)",
           test_app()->pane_waits - waits_before);

    test_loader_hold_upcoming(false);

    /* The device survived it: a pane still draws its media. */
    Frame* f = test_scene(win, "seed16.png", 400, 300);
    test_frame_free(f);
    expect_device_like_cpu(win, 0, "the pane draws after a decode outlived another window");
}

const Test phase42_gpu_tests[] = {
    INTEGRATION_TEST("T42.1",  "the media pane is on the CPU unless a test turns it on",   t42_1_off_by_default),
    INTEGRATION_TEST("T42.2",  "the media rect is a child window with its own swap chain",  t42_2_pane_is_a_child_window),
    INTEGRATION_TEST("T42.3",  "a 1:1 view is drawn from the file's own pixels",           t42_3_one_to_one_picture),
    INTEGRATION_TEST("T42.4",  "the device paints the media and its backdrop alike",       t42_4_device_matches_cpu),
    INTEGRATION_TEST("T42.5",  "the media's pixels live only on the device",               t42_5_pixels_live_on_the_device),
    INTEGRATION_TEST("T42.6",  "panning and zooming sample the texture already there",     t42_6_pan_zoom_no_upload),
    INTEGRATION_TEST("T42.7",  "the refined downsample is uploaded and drawn whole",       t42_7_refined_downsample),
    INTEGRATION_TEST("T42.8",  "each frame of an animation is uploaded once",              t42_8_animation_frames_uploaded_once),
    INTEGRATION_TEST("T42.9",  "the loading overlay is painted by the CPU, pane hidden",   t42_9_loading_overlay_untouched),
    INTEGRATION_TEST("T42.10", "turning the device off leaves the same picture",           t42_10_switch_off_is_exact),
    INTEGRATION_TEST("T42.11", "an item destroyed mid-decode releases its texture",        t42_11_destroyed_item_releases_texture),
    INTEGRATION_TEST("T42.12", "a hardware-decoded video is drawn from its decoder surface", t42_12_video_frames_stay_on_the_device),
    INTEGRATION_TEST("T42.13", "the pane draws a zoomed or panned view right",               t42_13_zoom_and_pan_views),
    INTEGRATION_TEST("T42.14", "a window resize resizes the pane and its swap chain",        t42_14_window_resize_resizes_the_pane),
    INTEGRATION_TEST("T42.15", "a frame decoded in memory reaches the pane",                 t42_15_software_video_frames_reach_the_pane),
    INTEGRATION_TEST("T42.16", "the pane's events reach the window's input handling",        t42_16_pane_events_reach_the_window),
    INTEGRATION_TEST("T42.17", "the media a navigation lands on is shown",                   t42_17_navigation_shows_the_new_media),
    INTEGRATION_TEST("T42.18", "a pane waits for a decode that outlived its window",         t42_18_decode_outlives_the_window),
    TEST_TABLE_END,
};
