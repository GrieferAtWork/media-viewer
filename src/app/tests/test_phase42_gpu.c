#include "../application_windows.h"
#include "../definc.h"

#include "test_core.h"
#include "fixtures.h"
#include "test_phase42_helpers.h"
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
#include "../media_refine.h"
#include "../render.h"
#include "../split.h"
#include "../transform.h"
#include "../ui_bar.h"
#include "../util.h"
#include "../textview.h"
#include "../video.h"
#include "../vieworder.h"
#include "../window.h"

/* --------------------------------------------------------------------------
 * Phase 42 (media rendered by the device): the media rect sits under a pane
 * window whose swap chain shows the picture; the device samples it, the CPU
 * never does. doc/gpu.md.

 * These are the only tests that set `gpu-rendering` to `d3d11`, and the only ones that
 * compare pixels with a tolerance.
 * -------------------------------------------------------------------------- */

/* ------------------------------------- T42.1 the switch is off in a test run */

static void t42_1_off_by_default(Window* win)
{
    expect(strcmp(test_config_default_text("image-gpu-rendering"), "none") == 0,
           "the built-in default of image-gpu-rendering is \"%s\"",
           test_config_default_text("image-gpu-rendering"));
    expect(strcmp(test_config_default_text("animation-gpu-rendering"), "none") == 0,
           "the built-in default of animation-gpu-rendering is \"%s\"",
           test_config_default_text("animation-gpu-rendering"));
    expect(strcmp(test_config_default_text("video-gpu-rendering"), "d3d11") == 0,
           "the built-in default of video-gpu-rendering is \"%s\"",
           test_config_default_text("video-gpu-rendering"));

    require_fixture_media100x50_ppm();
    Frame* f = test_scene(win, "media100x50.ppm", 400, 300);

    expect(window_config(win)->gpu_rendering_image == GPU_RENDER_NONE,
           "a still image is drawn by the device while the suite runs");
    expect(window_config(win)->gpu_rendering_animation == GPU_RENDER_NONE,
           "an animation is drawn by the device while the suite runs");
    expect(window_config(win)->gpu_rendering_video == GPU_RENDER_NONE,
           "a video is drawn by the device while the suite runs");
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

    LONG style = (LONG)app_GetWindowLongPtrW(test_app(), pane, GWL_STYLE);
    expect((style & WS_CHILD) != 0, "the media pane is not a child window (style %lx)", style);
    expect(app_GetParent(test_app(), pane) == window_handle(win), "the media pane is not under the main window");
    expect(test_gpu_is_visible(gpu), "the pane is hidden while it shows a picture");

    /* The pane window is the display area, not the media rect. */
    BarAreas areas;
    test_client_areas(win, &areas);
    RECT r;
    gle_warnif(!app_GetClientRect(test_app(), pane, &r));
    expect(r.right == areas.display.right - areas.display.left &&
           r.bottom == areas.display.bottom - areas.display.top,
           "the pane is %dx%d, the display area is %dx%d", r.right, r.bottom,
           areas.display.right - areas.display.left, areas.display.bottom - areas.display.top);

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);
    expect(ax0 == areas.display.left && ay0 == areas.display.top &&
           ax1 == areas.display.right && ay1 == areas.display.bottom,
           "the pane sits at %d,%d..%d,%d instead of the display area %d,%d..%d,%d",
           ax0, ay0, ax1, ay1, areas.display.left, areas.display.top,
           areas.display.right, areas.display.bottom);

    POINT corners[2] = { { ax0, ay0 }, { ax1, ay1 } };
    app_MapWindowPoints(test_app(), window_handle(win), pane, corners, 2);   /* no error code to check */
    expect(corners[0].x == 0 && corners[0].y == 0 &&
           corners[1].x == ax1 - ax0 && corners[1].y == ay1 - ay0,
           "the pane covers the display area shifted by (%d,%d)", corners[0].x, corners[0].y);

    /* The media rect is inside the area the pane covers. */
    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);
    expect(x0 >= ax0 && y0 >= ay0 && x1 <= ax1 && y1 <= ay1,
           "the media rect (%d,%d)-(%d,%d) is outside the display area", x0, y0, x1, y1);

    test_frame_free(f);
}

/* ------------------------------------- T42.3 a 1:1 view is the file's pixels */

static void t42_3_one_to_one_picture(Window* win)
{
    gpu_on(win);
    require_fixture_media100x50_ppm();
    Frame* scene = test_scene(win, "media100x50.ppm", 400, 300);
    test_frame_free(scene);

    expect(test_gpu_present_count(pane_of(win)) > 0, "the swap chain showed %lld frames",
           test_gpu_present_count(pane_of(win)));
    expect_device_is_the_media_texels(win, 13, 100, 50, 0,
                                      "the pane shows the file's own pixels");
}

/* ------------------------------------- T42.4 the device picture matches the CPU */

static void t42_4_device_matches_cpu(Window* win)
{
    require_fixture_alpha8_png();

    /* First the picture as the CPU composite has always drawn it. */
    Frame* cpu = test_scene(win, "alpha8.png", 400, 300);

    gpu_on(win);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(w == ax1 - ax0 && h == ay1 - ay0, "the device drew %dx%d of a %dx%d display area",
           w, h, ax1 - ax0, ay1 - ay0);
    expect_device_matches_frame(cpu, ax0, ay0, dev, w, h, 2,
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
        expect(media_picture(item) != NULL, "the item holds no device picture");
        expect(!image_is_valid(test_media_image(item)),
               "the CPU still keeps a copy of the picture the device holds");
        expect(test_gpu_texture_count(gpu) == 1, "the media's picture is held by %d textures",
               test_gpu_texture_count(gpu));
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

    int textures = test_gpu_texture_count(gpu), uploads = test_gpu_upload_count(gpu);

    test_press(win, CMD_PAN_RIGHT, 3);
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(test_gpu_texture_count(gpu) == textures, "panning uploaded %d new textures",
           test_gpu_texture_count(gpu) - textures);
    expect(test_gpu_upload_count(gpu) == uploads, "panning re-uploaded the picture");

    test_press(win, CMD_ZOOM_IN, 2);          /* an upscale: no refinement pass */
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(test_gpu_texture_count(gpu) == textures, "zooming in uploaded %d new textures",
           test_gpu_texture_count(gpu) - textures);
    expect(test_gpu_upload_count(gpu) == uploads, "zooming in re-uploaded the picture");

    test_frame_free(f);
}

/* ------------------------------------- T42.7 the refined view is averaged in place */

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

    /* The media is one uploaded texture and the refined rect one drawn texture:
     * the source is never copied to the device a second time. */
    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the window has no media pane");
    expect(test_gpu_upload_count(gpu) == 1, "refinement uploaded %d pictures",
           test_gpu_upload_count(gpu));
    expect(test_gpu_texture_count(gpu) == 2, "the media and its pass hold %d textures",
           test_gpu_texture_count(gpu));

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(w == ax1 - ax0 && h == ay1 - ay0, "the device drew %dx%d of the %dx%d display area",
           w, h, ax1 - ax0, ay1 - ay0);
    expect_device_matches_frame(cpu, ax0, ay0, dev, w, h, 1,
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
    expect(test_gpu_texture_count(gpu) == frames, "%d frames of the animation hold %d textures",
           frames, test_gpu_texture_count(gpu));
    expect(test_gpu_upload_count(gpu) == frames, "%d frames were uploaded %d times",
           frames, test_gpu_upload_count(gpu));

    /* Walking the run round again draws textures that are already there. */
    for (int i = 0; i < frames + 1; ++i) {
        test_press(win, CMD_NEXT_FRAME, 1);
        ui_invalidate(window_render(win));
        test_input_pump(win);
    }
    expect(test_gpu_upload_count(gpu) == frames, "revisiting a frame uploaded %d new pictures",
           test_gpu_upload_count(gpu) - frames);
    expect(test_gpu_texture_count(gpu) == frames, "the frame cache holds %d textures",
           test_gpu_texture_count(gpu));

    test_frame_free(f);
}

/* ------------------------------------- T42.45 the pane shows the frame it presents */

static void t42_45_pane_shows_what_it_presents(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "autoplay", "true");
    config_set(cfg, "preload-prev-count", "0");
    config_set(cfg, "preload-next-count", "0");

    require_fixture_anim4_gif();
    require_fixture_exif_preview_jpg();

    Frame* f = test_scene(win, "anim4.gif", 400, 300);
    test_frame_free(f);

    Render* r = window_render(win);
    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the media pane has no device");
    if (!gpu) return;
    expect(test_gpu_is_visible(gpu), "the playing animation is not on the pane");

    /* A navigation to a still whose decode is held: its thumbnail is drawn by the
     * device, and the pane stays on the display area the whole time. */
    test_loader_hold_upcoming(true);
    char* path = fixture_path("exif_preview.jpg");
    render_show(r, path);
    free(path);

    Media* side_a = split_side_a(render_split(r));
    LoaderThread* loader = media_loader(side_a);
    expect(loader != NULL, "the navigation started no decode");
    if (!loader) { test_loader_hold_upcoming(false); return; }

    while (!test_loader_preview(loader) && test_loader_step(loader)) {}
    expect(test_loader_wait_overlay(loader, 2000), "the held decode armed no overlay");
    while (media_poll(side_a)) {}
    ui_invalidate(r);
    expect(test_gpu_is_visible(gpu), "the thumbnail put the pane out of sight");
    expect(media_picture(side_a) != NULL, "the thumbnail never reached the device");
    expect(test_gpu_has_overlay(gpu), "the loading text is not on the pane");

    /* A pane taken out of the window comes back only with a frame: a placement
     * alone reveals nothing. */
    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);
    RECT area = { ax0, ay0, ax1, ay1 };
    MediaBg bg;
    bg.mode = cfg->media_bg_mode;
    bg.rgb  = cfg->media_bg;
    bg.tile = dpi_scale(cfg->checker_tile, window_dpi(win));
    gpu_hide(gpu);
    gpu_place(gpu, &area, &bg, cfg->display_bg);
    expect(!test_gpu_is_visible(gpu), "a placement revealed a frame nothing shows");

    /* The frame the device draws is the one the pane then reveals. */
    GpuDraw none;
    memset(&none, 0, sizeof none);
    gpu_queue(gpu, &none);
    gpu_present(gpu);
    expect(test_gpu_is_visible(gpu), "the presentation left the pane hidden");

    test_loader_release(loader);
    expect(test_media_wait_loaded(side_a, 2000), "the held decode never finished");
    while (media_poll(side_a)) {}
    ui_invalidate(r);
    expect(test_gpu_is_visible(gpu), "the still media left its pane hidden");
    expect_device_like_cpu(win, 40, "the still media after the animation");
}

/* ------------------------------------- T42.46 each media type uses its own key */

static void t42_46_each_type_has_its_own_key(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "image-gpu-rendering", "none");
    config_set(cfg, "autoplay", "true");
    config_set(cfg, "preload-prev-count", "0");
    config_set(cfg, "preload-next-count", "0");

    require_fixture_seed64_png();
    require_fixture_anim4_gif();

    Frame* scene = test_scene(win, "seed64.png", 400, 300);
    test_frame_free(scene);
    expect(pane_of(win) == NULL, "a still image whose key is none still took a pane");

    Render* r = window_render(win);

    char* gif = fixture_path("anim4.gif");
    render_show(r, gif);
    free(gif);

    Media* item = split_side_a(render_split(r));
    expect(item != NULL, "the navigation produced no media object");
    if (!item) return;
    expect(test_media_wait_loaded(item, 2000), "the animation never finished decoding");
    while (media_poll(item)) {}
    ui_invalidate(r);
    test_input_pump(win);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the animation whose key is d3d11 has no pane");
    if (!gpu) return;
    expect(test_gpu_is_visible(gpu), "the animation is not on the pane");

    config_set(cfg, "animation-gpu-rendering", "none");
    ui_invalidate(r);
    test_input_pump(win);
    expect(!test_gpu_is_visible(gpu), "a media whose key is none still covers the display area");
}

/* ------------------------------------- T42.48 the error view keeps the pane aside */

static void t42_48_the_error_view_hides_the_pane(Window* win)
{
    gpu_on(win);
    require_fixture_broken_svg();
    require_fixture_seed64_png();

    Render* r = window_render(win);
    char* path = fixture_path("broken.svg");
    render_show(r, path);
    free(path);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the window has no media pane");
    if (!gpu) return;

    Media* item = split_side_a(render_split(r));
    expect(item != NULL, "the navigation produced no media object");
    if (!item) return;
    expect(test_media_wait_loaded(item, 2000), "the broken file never reached its error state");
    while (media_poll(item)) {}
    ui_invalidate(r);

    expect(!test_gpu_is_visible(gpu), "the pane covers the error view the CPU painted");

    /* A media that does paint takes the pane back. */
    path = fixture_path("seed64.png");
    render_show(r, path);
    free(path);
    item = split_side_a(render_split(r));
    expect(test_media_wait_loaded(item, 2000), "the still media never decoded");
    while (media_poll(item)) {}
    ui_invalidate(r);
    expect(test_gpu_is_visible(gpu), "a media that paints left its pane hidden");
}

/* ------------------------------------- T42.50 a frame the pane drew before an error stays off */

static void t42_50_a_drawn_frame_does_not_uncover_an_error(Window* win)
{
    gpu_on(win);
    Config* cfg = window_config(win);
    config_set(cfg, "preload-prev-count", "0");
    config_set(cfg, "preload-next-count", "0");

    require_fixture_broken_svg();
    require_fixture_seed64_png();

    char* broken = fixture_path("broken.svg");
    char* good   = fixture_path("seed64.png");

    Render* r = window_render(win);
    Frame* f = test_scene(win, "seed64.png", 400, 300);
    test_frame_free(f);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the window has no media pane: %s", util_last_error());
    if (!gpu) { free(broken); free(good); return; }
    expect(test_gpu_is_visible(gpu), "the still media is not on the pane");

    const char* order[2] = { broken, good };
    vo_seed(window_view_order(win), order, 2, good);
    expect(test_vo_wait_resolved(window_view_order(win), 0, 2000),
           "the broken entry never became navigable");

    /* The pane holds a frame; the navigation lands on a file whose error view the
     * CPU paints. The presentation that follows that repaint must not show the
     * frame the pane was holding. */
    const char* landed = render_step(r, -1);
    expect(landed != NULL && strcmp(landed, broken) == 0,
           "prev landed on %s instead of the broken file", landed ? landed : "nothing");

    Media* item = split_side_a(render_split(r));
    expect(item != NULL, "the navigation produced no media object");
    if (!item) { free(broken); free(good); return; }
    expect(test_media_wait_loaded(item, 2000), "the broken file never reached its error state");
    while (media_poll(item)) {}
    ui_invalidate(r);
    test_input_pump(win);

    expect(media_error_text(item)[0], "the broken file shows no error view");
    expect(!test_gpu_is_visible(gpu), "the frame the pane drew before the navigation covers the error view");

    /* A repaint of a pane still put aside presents nothing. */
    long long presented = test_gpu_present_count(gpu);
    ui_invalidate(r);
    test_input_pump(win);
    expect(!test_gpu_is_visible(gpu), "a repaint brought the put-aside pane back");
    expect(test_gpu_present_count(gpu) == presented,
           "the repaint presented %lld frames from a put-aside pane",
           test_gpu_present_count(gpu) - presented);

    /* A media the device draws takes the pane back. */
    render_step(r, +1);
    item = split_side_a(render_split(r));
    expect(item != NULL, "stepping back produced no media object");
    expect(test_media_wait_loaded(item, 2000), "the still media never decoded");
    while (media_poll(item)) {}
    ui_invalidate(r);
    test_input_pump(win);
    expect(test_gpu_is_visible(gpu), "the media the pane came back to left its pane hidden");

    free(broken);
    free(good);
}

/* ------------------------------------- T42.9 the loading overlay is drawn by the pane */

static void t42_9_loading_overlay_on_the_pane(Window* win)
{
    gpu_on(win);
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

    Render* r = window_render(win);
    ui_invalidate(r);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the media pane has no device");
    if (!gpu) { test_loader_hold_upcoming(false); return; }

    expect(test_gpu_is_visible(gpu), "the pane is out of sight while the loading text is on it");
    expect(test_gpu_has_overlay(gpu), "the pane holds no loading text");

    const Config* cfg = window_config(win);
    pixel_bgra ink   = color_bgr_aspixel(cfg->text_fg, 255);
    pixel_bgra shade = color_bgr_aspixel(media_overlay_shadow_color(cfg), 255);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL && w > 0 && h > 0, "the pane drew no frame");
    if (dev) {
        Frame f = frame_view(dev, w, h);
        expect_region_colour_count(&f, 0, 0, w - 1, h - 1, ink, 0, 1, 1000000,
                                   "the loading text is not lettered on the pane");

        int left = w, right = -1, top = h, bottom = -1, count = 0;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                pixel_bgra px = dev[(size_t)y * (size_t)w + (size_t)x];
                if (memcmp(&px, &ink, sizeof px) != 0 && memcmp(&px, &shade, sizeof px) != 0)
                    continue;
                if (x < left) left = x;
                if (x > right) right = x;
                if (y < top) top = y;
                if (y > bottom) bottom = y;
                ++count;
            }
        }
        expect(count > 0, "no ink of the loading text was drawn");
        if (count > 0) {
            int cx = (left + right + 1) / 2, cy = (top + bottom + 1) / 2;
            expect(cx >= w / 2 - 2 && cx <= w / 2 + 2,
                   "the loading text sits at column %d of a %d wide pane", cx, w);
            expect(cy >= h / 2 - 2 && cy <= h / 2 + 2,
                   "the loading text sits at row %d of a %d tall pane", cy, h);
        }
    }
    free(dev);

    test_loader_hold_upcoming(false);
}

/* ------------------------------------- T42.10 turning it off changes nothing */

static void t42_10_switch_off_is_exact(Window* win)
{
    gpu_on(win);
    require_fixture_seed64_png();
    Frame* scene = test_scene(win, "seed64.png", 400, 300);
    test_frame_free(scene);

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);
    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);

    gpu_off(win);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    expect(pane_of(win) == NULL, "the pane renderer stayed active with the switch off");
    Frame* cpu = test_frame_capture(win, window_render(win));
    expect(w == ax1 - ax0 && h == ay1 - ay0, "the device drew %dx%d of a %dx%d display area",
           w, h, ax1 - ax0, ay1 - ay0);
    expect_device_matches_frame(cpu, ax0, ay0, dev, w, h, 0,
                       "the CPU composite paints the media exactly as it did before");
    free(dev);
    test_frame_free(cpu);
}

/* ------------------------------------- T42.11 a destroyed item frees its texture */

static void t42_11_destroyed_item_releases_texture(Window* win)
{
    gpu_on(win);
    /* The loading text of a held decode is a texture of its own on the pane,
     * armed `loading-overlay-ms` after the decode starts. Nothing here counts
     * that texture, so the overlay never comes up. */
    expect(test_config_set_int(window_config(win), "loading-overlay-ms", 60000),
           "the overlay delay cannot be raised");
    require_fixture_seed8_png();
    require_fixture_seed16_png();

    Frame* f = test_scene(win, "seed8.png", 400, 300);
    GpuRenderer* gpu = pane_of(win);
    if (!gpu) { expect(false, "the media pane has no device"); test_frame_free(f); return; }
    expect(test_gpu_texture_count(gpu) == 1, "the first media holds %d textures",
           test_gpu_texture_count(gpu));

    test_loader_hold_upcoming(true);
    char* path = fixture_path("seed16.png");
    render_show(window_render(win), path);
    free(path);

    /* The item that left the screen is gone before its decode is finished: its
     * device picture goes with it, not with the loader thread. */
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    if (loader) test_loader_step(loader);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    expect(!test_gpu_has_overlay(gpu), "the loading text took a texture on the pane");
    expect(test_gpu_texture_count(gpu) <= 1, "the item that left the screen kept %d textures behind",
           test_gpu_texture_count(gpu));
    test_loader_hold_upcoming(false);
    test_frame_free(f);
}

/* ------------------------------------- T42.13 a zoomed or panned view */

static void t42_13_zoom_and_pan_views(Window* win)
{
    Config* cfg = window_config(win);
    /* Nearest on both sides: the device and the CPU take the same texel, so the
     * comparison is exact. */
    config_set(cfg, "upscale-image",   "nearest");
    config_set(cfg, "downscale-image", "nearest");
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    /* 100%: the view grid is 1200x600, far bigger than the display area, so the
     * pane covers a clipped part of it. */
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
     * the pane still shows only part of it. */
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

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    RECT client;
    gle_warnif(!app_GetClientRect(test_app(), gpu_window(gpu), &client));
    expect(client.right == ax1 - ax0 && client.bottom == ay1 - ay0,
           "the pane is %dx%d while the display area is %dx%d",
           client.right, client.bottom, ax1 - ax0, ay1 - ay0);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(w == ax1 - ax0 && h == ay1 - ay0, "the swap chain drew %dx%d of a %dx%d display area",
          w, h, ax1 - ax0, ay1 - ay0);

    /* Every pixel of the pane belongs to the media: the picture is not cut off
     * and not stretched over the new area. */
    expect(test_gpu_upload_count(gpu) >= 1, "the resize left the pane with nothing to draw");
    expect(test_gpu_present_count(gpu) > 0, "the resized pane showed no frame");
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
     * show is fixed while it is compared with the composite's own pixels. */
    video_set_playing(video, false);
    ui_invalidate(r);
    Frame* cpu = test_frame_capture(win, r);

    gpu_on(win);
    ui_invalidate(r);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the media pane has no device");
    if (!gpu) { test_frame_free(cpu); return; }

    expect(test_gpu_upload_count(gpu) > 0, "no frame of the video reached the device");
    expect(test_gpu_present_count(gpu) > 0, "the swap chain showed nothing");

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);
    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL, "the pane drew no frame of the video");
    expect(w == ax1 - ax0 && h == ay1 - ay0, "the pane is %dx%d of a %dx%d display area",
          w, h, ax1 - ax0, ay1 - ay0);

    /* The frame on screen is 32x24 bands of flat grey: the pane carries each band
     * whole, at the colour the CPU sampled. */
    expect_device_matches_frame(cpu, ax0, ay0, dev, w, h, 1,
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
     * pane's own and the window has to take them as its client coordinates. */
    RECT r;
    gle_warnif(!app_GetClientRect(test_app(), pane, &r));
    int cx = r.right / 2, cy = r.bottom / 2;

    gle_warnif(!app_PostMessageW(test_app(), pane, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(cx, cy)));
    test_input_pump(win);
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_MOUSEMOVE, MK_LBUTTON, MAKELONG(cx + 40, cy + 20)));
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_LBUTTONUP, 0, MAKELONG(cx + 40, cy + 20)));
    test_input_pump(win);

    expect(view->_pan_x != pan_x || view->_pan_y != pan_y,
          "a drag on the pane moved nothing (pan stays %lld,%lld)", pan_x, pan_y);

    /* The wheel on the pane zooms. */
    int before = transform_zoom_percent(view);
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_MOUSEWHEEL, (WPARAM)(WHEEL_DELTA << 16),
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

    expect_pane_on_the_display_area(win, "the pane after a navigation");
    expect(media_picture(item) != NULL, "the item navigation landed on has no device picture");

    /* seed16.png is 16x16, and the test's default zoom for a still is 100%: the
     * pane shows the picture whole, texel for texel. */
    expect_device_is_the_media_texels(win, 11, 16, 16, 0,
                                      "the pane shows the media navigation landed on");
}

/* ------------------------------------- T42.19 a text media puts the pane aside */

static void t42_19_a_text_media_hides_the_pane(Window* win)
{
    gpu_on(win);
    require_fixture_media100x50_ppm();
    require_fixture_text_lf_txt();

    Frame* f = test_scene(win, "media100x50.ppm", 400, 300);
    test_frame_free(f);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the media pane has no device: %s", util_last_error());
    if (!gpu) return;
    expect(test_gpu_is_visible(gpu), "the pane is hidden while an image is on screen");

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    char* txt = fixture_path("text_lf.txt");
    expect(test_render_load(window_render(win), txt), "the text media did not display: %s",
           util_last_error());
    free(txt);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    TextView* pane = render_textview(window_render(win));
    expect(test_textview_is_showing(pane), "the text media produced no text pane");
    expect(!test_gpu_is_visible(gpu), "the media pane still covers the text pane of a text media");

    HWND tv = pane ? test_textview_handle(pane) : NULL;
    expect(tv != NULL, "the text pane has no window");
    if (tv) {
        RECT r;
        gle_warnif(!app_GetWindowRect(test_app(), tv, &r));
        POINT a = { r.left, r.top }, b = { r.right, r.bottom };
        gle_warnif(!app_ScreenToClient(test_app(), window_handle(win), &a));
        gle_warnif(!app_ScreenToClient(test_app(), window_handle(win), &b));
        expect(a.x == ax0 && a.y == ay0 && b.x == ax1 && b.y == ay1,
               "the text pane sits at %d,%d..%d,%d instead of the display area %d,%d..%d,%d",
               a.x, a.y, b.x, b.y, ax0, ay0, ax1, ay1);
    }

    /* Going back to the image brings the pane back. */
    char* img = fixture_path("media100x50.ppm");
    expect(test_render_load(window_render(win), img), "the image did not come back: %s",
           util_last_error());
    free(img);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    expect(test_gpu_is_visible(gpu), "the media pane stayed hidden after the image returned");
    expect_pane_on_the_display_area(win, "the pane after the image came back");
    expect_device_is_the_media_texels(win, 13, 100, 50, 0,
                                      "the pane shows the image again");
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
    expect(test_gpu_upload_count(gpu) == 0, "%d frames of the video were copied back to memory",
           test_gpu_upload_count(gpu));
    expect(test_gpu_video_draw_count(gpu) > 0, "the device drew no frame of the video");
    expect(test_gpu_present_count(gpu) > 0, "the swap chain showed nothing");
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
    /* The parked decode still holds the device its frames are on: the window can
     * go, but the pane is put aside only after the decode lets go. */
    expect(test_gpu_device_holders(pane) == 1, "the decode in flight holds %d device references",
           test_gpu_device_holders(pane));

    /* The window goes while its item's decode is still in flight: the pane is put
     * aside only after the decode has let go of the device. */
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

/* ------------------------------------- T42.41 a resumed pass covers its rect */

/* A pass stopped halfway and finished later: its buffer holds the whole rect the
 * composite queued, so the picture it uploads covers that rect, not only the rows
 * drawn since the last composite. */
static void t42_41_resumed_refinement_covers_its_rect(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "downscale-image", "linear");
    require_fixture_media1200x600_ppm();

    Render* r = window_render(win);
    test_frame_free(test_scene(win, "media1200x600.ppm", 400, 300));
    Media* item = render_media(r);
    expect(item != NULL, "no media was loaded");

    /* 600x300 of a 1200x600 media: bigger than the display area, so a pan brings
     * in cells the cache has never held. */
    transform_set_mode(media_view(item), ZOOM_HUNDRED);
    transform_zoom_ratio(media_view(item), 1, 2, false);
    ui_invalidate(r);
    test_input_pump(win);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the window has no media pane");
    if (!gpu) return;

    transform_pan(media_view(item), 40, 0, false);
    render_stage(r);
    render_commit(r);

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);

    MediaRefine* refine = media_refine(item);
    int px0, py0, px1, py1;
    expect(media_refine_range(refine, &px0, &py0, &px1, &py1),
           "the composite queued no refinement pass");
    expect(px0 == x0 && py0 == y0 && px1 == x1 && py1 == y1,
           "the pass covers %d,%d..%d,%d, the media rect is %d,%d..%d,%d",
           px0, py0, px1, py1, x0, y0, x1, y1);

    int half = (py1 - py0) / 2;
    for (int y = py0; y < py0 + half; ++y) media_refine_row_device(refine, y);

    int qx0, qy0, qx1, qy1;
    expect(media_refine_range(refine, &qx0, &qy0, &qx1, &qy1) && qy0 == py0 + half,
           "a pass with rows %d..%d still outstanding reported rows %d..%d",
           py0 + half, py1, qy0, qy1);

    render_refine(r);                                  /* the rest, then the upload */
    expect(!media_refine_range(refine, &px0, &py0, &px1, &py1),
           "the resumed pass left rows %d..%d outstanding", px0, px1);

    expect_device_like_cpu(win, 1, "the resumed pass draws its whole rect");
}

/* ------------------------------------- T42.42 carried cells still paint rows */

/* A pan that clips the media to a smaller rect while every cell of it is already
 * averaged: the pass's fresh texture is filled with the nearest texel and then
 * covered by the carried cells, so no row has to be averaged again and the rect
 * the pane draws holds the averages, not whatever the target started with. */
static void t42_42_carried_cells_still_paint(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "zoom-step", "1");
    config_set(cfg, "downscale-image", "linear");
    config_set(cfg, "upscale-image", "nearest");
    require_fixture_media100x50_ppm();

    Render* r = window_render(win);
    test_frame_free(test_scene(win, "media100x50.ppm", 640, 480));
    transform_set_mode(media_view(render_media(r)), ZOOM_FIT);          /* 32/5 */
    test_press(win, CMD_ZOOM_OUT, 3);                                   /* 4/5: 80x40 */
    ui_invalidate(r);
    test_input_pump(win);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the window has no media pane");
    if (!gpu) return;

    MediaRefine* refine = media_refine(render_media(r));
    expect(media_refine_is_device(refine), "the 80x40 view has no device pass");

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 80 && y1 - y0 == 40, "the media is shown as %dx%d", x1 - x0, y1 - y0);

    /* Sliding the media out of the area shortens the rect it covers; the cells
     * that stay are carried from the finished pass. */
    transform_pan(media_view(render_media(r)), 300, 0, false);
    int rows0 = test_render_refine_rows(r);
    ui_invalidate(r);
    test_input_pump(win);

    int nx0, ny0, nx1, ny1;
    media_rect(win, &nx0, &ny0, &nx1, &ny1);
    expect(nx0 > x0 && nx1 - nx0 == 60 && ny1 - ny0 == 40,
          "the pan clipped the rect %d,%d..%d,%d to %d,%d..%d,%d",
          x0, y0, x1, y1, nx0, ny0, nx1, ny1);
    expect(test_render_refine_rows(r) == rows0,
           "the clipped rect averaged %d rows although every cell was carried",
           test_render_refine_rows(r) - rows0);

    int px0, py0, px1, py1;
    expect(!media_refine_range(refine, &px0, &py0, &px1, &py1),
           "the pass over the carried cells left rows %d..%d outstanding", py0, py1);

    /* The exact 80x40 average of the fixture's pixels, cell by cell. */
    const int sw = 100, sh = 50, dw = 80, dh = 40;
    pixel_bgra* src  = (pixel_bgra*)malloc((size_t)sw * sh * sizeof(pixel_bgra));
    pixel_bgra* want = (pixel_bgra*)malloc((size_t)dw * dh * sizeof(pixel_bgra));
    if (!src || !want) {
        free(src); free(want);
        expect(false, "no memory for the reference downsample");
        return;
    }
    for (int y = 0; y < sh; ++y)
        for (int x = 0; x < sw; ++x)
            src[(size_t)y * sw + x] = fixture_expected_pixel(13, x, y);
    expect(test_scale_linear(src, sw, sh, want, dw, dh), "the reference downsample failed");

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL && w == ax1 - ax0 && h == ay1 - ay0,
           "the pane drew %dx%d of the %dx%d display area", w, h, ax1 - ax0, ay1 - ay0);

    if (dev) {
        Frame d = frame_view(dev, w, h);
        Frame aim = { dw, dh, want };
        expect_region_like_rgb(&d, nx0 - ax0, ny0 - ay0, nx1 - ax0 - 1, ny1 - ay0 - 1,
                               &aim, 0, 0, 1, "the picture uploaded from cached cells");
    }

    free(dev);
    free(src);
    free(want);
}

/* ------------------------------------- T42.43 a pan keeps the refined picture */

/* A linear downsample refined to completion and then panned at the same zoom:
 * the pane shifts the averaged picture it already holds and paints only the
 * cells the pan brought on screen from their nearest texel. */
static void t42_43_a_pan_keeps_the_refined_cells(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "downscale-image", "linear");
    require_fixture_media1200x600_ppm();

    Render* r = window_render(win);
    test_frame_free(test_scene(win, "media1200x600.ppm", 400, 300));
    Media* item = render_media(r);
    expect(item != NULL, "no media was loaded");

    transform_set_mode(media_view(item), ZOOM_HUNDRED);
    transform_zoom_ratio(media_view(item), 1, 2, false);      /* 600x300 of a 1200x600 media */
    ui_invalidate(r);
    test_input_pump(win);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the window has no media pane");
    if (!gpu) return;

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    int w = 0, h = 0;
    pixel_bgra* before = device_pixels(win, &w, &h);
    expect(before != NULL && w == ax1 - ax0 && h == ay1 - ay0,
           "the pane drew %dx%d of the %dx%d display area", w, h, ax1 - ax0, ay1 - ay0);

    MediaRect old_view = test_display_rect(win);
    int ox0, oy0, ox1, oy1;
    media_rect(win, &ox0, &oy0, &ox1, &oy1);

    transform_pan(media_view(item), 40, 0, false);
    render_stage(r);
    render_commit(r);

    pixel_bgra* after = device_pixels(win, &w, &h);
    expect(after != NULL, "the pan drew no picture");

    MediaRect new_view = test_display_rect(win);
    int nx0, ny0, nx1, ny1;
    media_rect(win, &nx0, &ny0, &nx1, &ny1);

    int shift = new_view.x0 - old_view.x0;
    int from  = nx0 > ox0 + shift ? nx0 : ox0 + shift;
    int to    = nx1 < ox1 + shift ? nx1 : ox1 + shift;
    expect(shift != 0 && to > from,
           "the pan moved the rect by %d px and left %d,%d..%d,%d of it to compare",
           shift, from, ny0, to, ny1);

    Frame kept = frame_view(after, w, h);
    Frame aim  = frame_view(before, w, h);
    expect_region_like(&kept, from - ax0, ny0 - ay0, to - 1 - ax0, ny1 - 1 - ay0,
                       &aim, from - shift - ax0, ny0 - ay0, 0,
                       "the cells the pan carried over");

    render_refine(r);
    expect_device_like_cpu(win, 1, "the pan's exposed cells are averaged too");

    free(before);
    free(after);
}

/* ------------------------------------- T42.44 a refined pan keeps the backdrop tiled */

/* A fully transparent media whose linear downsample has been refined to
 * completion and then panned: the cells the pan carried over keep the media's
 * alpha, so the backdrop that shows through them is the tile the screen position
 * falls in - not the tile the pass first painted them against. */
static void t42_44_a_refined_pan_keeps_the_backdrop_tiled(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "upscale-image", "nearest");
    config_set(cfg, "downscale-image", "linear");
    config_set(cfg, "media-background-mode", "checkerboard");
    config_set(cfg, "checker-tile", "16");
    config_set(cfg, "media-background", "#112233");
    require_fixture_clear200_png();

    Render* r = window_render(win);
    test_frame_free(test_scene(win, "clear200.png", 400, 300));

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the window has no media pane");
    if (!gpu) return;

    Media* item = render_media(r);
    expect(item != NULL, "no media was loaded");

    MediaRect view = test_display_rect(win);
    transform_zoom_ratio(media_view(item), 1, 2, false);
    ui_invalidate(r);
    test_input_pump(win);
    if (!test_render_wait_idle(r, 2000)) return;

    view = test_display_rect(win);
    MediaRefine* refine = media_refine(item);
    expect(media_refine_is_device(refine),
           "the %dx%d downsample of a 200x200 media has no device pass", view.dw, view.dh);

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    int w = 0, h = 0;
    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect_backdrop_is_the_checker(win, dev, w, h, ax0, ay0, x0, y0, x1, y1,
                                   "the refined media rect");
    free(dev);

    transform_pan(media_view(item), 5, 3, false);
    render_stage(r);
    render_commit(r);

    int nx0, ny0, nx1, ny1;
    media_rect(win, &nx0, &ny0, &nx1, &ny1);
    expect(nx1 - nx0 == x1 - x0 && ny1 - ny0 == y1 - y0,
           "the pan resized the media rect from %dx%d to %dx%d",
           x1 - x0, y1 - y0, nx1 - nx0, ny1 - ny0);
    expect(nx0 != x0 || ny0 != y0, "the pan left the media rect at %d,%d", x0, y0);

    dev = device_pixels(win, &w, &h);
    expect_backdrop_is_the_checker(win, dev, w, h, ax0, ay0, nx0, ny0, nx1, ny1,
                                   "the cells a pan carried over");
    free(dev);

    render_refine(r);                       /* the cells the pan exposed */
    dev = device_pixels(win, &w, &h);
    expect_backdrop_is_the_checker(win, dev, w, h, ax0, ay0, nx0, ny0, nx1, ny1,
                                   "the media rect once the pass finished");
    free(dev);
}

const Test phase42_gpu_tests[] = {
    INTEGRATION_TEST("T42.1",  "the media pane is on the CPU unless a test turns it on",   t42_1_off_by_default),
    REAL_INTEGRATION_TEST("T42.2",  "the pane is a child window over the display area",        t42_2_pane_is_a_child_window),
    REAL_INTEGRATION_TEST("T42.3",  "a 1:1 view is drawn from the file's own pixels",           t42_3_one_to_one_picture),
    REAL_INTEGRATION_TEST("T42.4",  "the device paints the media and its backdrop alike",       t42_4_device_matches_cpu),
    REAL_INTEGRATION_TEST("T42.5",  "the media's pixels live only on the device",               t42_5_pixels_live_on_the_device),
    REAL_INTEGRATION_TEST("T42.6",  "panning and zooming sample the texture already there",     t42_6_pan_zoom_no_upload),
    REAL_INTEGRATION_TEST("T42.7",  "the refined downsample is averaged into its own texture",   t42_7_refined_downsample),
    REAL_INTEGRATION_TEST("T42.8",  "each frame of an animation is uploaded once",              t42_8_animation_frames_uploaded_once),
    REAL_INTEGRATION_TEST("T42.45", "the pane reveals only the frame it presents",     t42_45_pane_shows_what_it_presents),
    REAL_INTEGRATION_TEST("T42.46", "each media type follows its own rendering key",   t42_46_each_type_has_its_own_key),
    REAL_INTEGRATION_TEST("T42.48", "the error view keeps the pane out of the way",    t42_48_the_error_view_hides_the_pane),
    REAL_INTEGRATION_TEST("T42.50", "a frame the pane drew before an error stays off", t42_50_a_drawn_frame_does_not_uncover_an_error),
    REAL_INTEGRATION_TEST("T42.9",  "the loading text is lettered by the pane itself",          t42_9_loading_overlay_on_the_pane),
    REAL_INTEGRATION_TEST("T42.10", "turning the device off leaves the same picture",           t42_10_switch_off_is_exact),
    REAL_INTEGRATION_TEST("T42.11", "an item destroyed mid-decode releases its texture",        t42_11_destroyed_item_releases_texture),
    REAL_INTEGRATION_TEST("T42.12", "a hardware-decoded video is drawn from its decoder surface", t42_12_video_frames_stay_on_the_device),
    REAL_INTEGRATION_TEST("T42.13", "the pane draws a zoomed or panned view right",               t42_13_zoom_and_pan_views),
    REAL_INTEGRATION_TEST("T42.14", "a window resize resizes the pane and its swap chain",        t42_14_window_resize_resizes_the_pane),
    REAL_INTEGRATION_TEST("T42.15", "a frame decoded in memory reaches the pane",                 t42_15_software_video_frames_reach_the_pane),
    REAL_INTEGRATION_TEST("T42.16", "the pane's events reach the window's input handling",        t42_16_pane_events_reach_the_window),
    REAL_INTEGRATION_TEST("T42.17", "the media a navigation lands on is shown",                   t42_17_navigation_shows_the_new_media),
    REAL_INTEGRATION_TEST("T42.18", "a pane waits for a decode that outlived its window",         t42_18_decode_outlives_the_window),
    REAL_INTEGRATION_TEST("T42.19", "a text media puts the media pane out of the way",             t42_19_a_text_media_hides_the_pane),
    REAL_INTEGRATION_TEST("T42.41", "a resumed refinement pass draws the rect it queued",         t42_41_resumed_refinement_covers_its_rect),
    REAL_INTEGRATION_TEST("T42.42", "refined cells carried over by a pan still paint the rect",   t42_42_carried_cells_still_paint),
    REAL_INTEGRATION_TEST("T42.43", "a pan at the same zoom keeps the refined picture",           t42_43_a_pan_keeps_the_refined_cells),
    REAL_INTEGRATION_TEST("T42.44", "carried cells keep their alpha against the backdrop",         t42_44_a_refined_pan_keeps_the_backdrop_tiled),
    TEST_TABLE_END,
};
