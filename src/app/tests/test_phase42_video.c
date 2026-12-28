#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "fixtures_video.h"
#include "test_phase42_helpers.h"
#include "test_phase42_video.h"
#include "test_phase13_video.h"

#include "../media.h"
#include "../render.h"
#include "../video.h"
#include "../vieworder.h"
#include "../window.h"

/* --------------------------------------------------------------------------
 * Phase 42, the video half: a streamed video is drawn by the media pane from
 * the frames the decoder publishes, never from its thumbnail. doc/gpu.md,
 * doc/video.md.
 * -------------------------------------------------------------------------- */

/* ------------------------------------- T42.38 the pane shows moving frames */

static void t42_38_a_playing_video_advances_on_the_pane(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "upscale-image", "nearest");
    config_set(cfg, "downscale-image", "nearest");
    require_fixture_video_bands_mkv();

    Video* video = test_video_scene(win, "video_bands.mkv");
    if (!video) return;

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the video window has no media pane");
    expect(test_gpu_is_visible(gpu), "the pane stayed hidden while the video played");
    expect_pane_on_the_display_area(win, "the pane of a playing video");

    int w = 0, h = 0;
    pixel_bgra* first = device_pixels(win, &w, &h);
    expect(first != NULL && w > 0 && h > 0, "the pane drew no video frame");
    expect_device_like_cpu(win, 0, "the first frame of the video");

    video_set_playing(video, false);
    test_video_settle(win);

    video_seek(video, 500);
    expect(test_video_wait_seek(video, 500, 900),
           "the video never reached 500 ms: %s", video_error(video));
    test_video_settle(win);
    pane_redraw(win);

    int w2 = 0, h2 = 0;
    pixel_bgra* later = device_pixels(win, &w2, &h2);
    expect(later != NULL && w2 > 0 && h2 > 0, "the pane drew nothing after the seek");
    expect(w2 == w && h2 == h, "the pane changed size during the seek: %dx%d to %dx%d",
           w, h, w2, h2);

    Frame before = test_frame_view(first, w, h);
    Frame after  = test_frame_view(later, w2, h2);
    expect_region_differs(&before, 0, 0, w - 1, h - 1, &after, 0, 0,
                          "the pane shows the same picture after seeking to 500 ms");
    expect(video_position_ms(video) == 500, "the seek landed at %d ms",
           video_position_ms(video));
    expect_device_like_cpu(win, 0, "the video frame at 500 ms");

    free(first);
    free(later);
}

/* ------------------------------------- T42.39 a video needs no backdrop */

/* A video frame is opaque: wherever the media rect is, the pane shows the
 * frame, never the media background, whatever that background is. */
static void t42_39_a_video_frame_covers_the_backdrop(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "media-background-mode", "checkerboard");
    config_set(cfg, "checker-tile", "16");
    config_set(cfg, "media-background", "#112233");
    require_fixture_video_bands_mkv();

    test_video_scene(win, "video_bands.mkv");

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL && w > 0 && h > 0, "the pane drew no video frame");

    MediaBg bg;
    bg.mode = MEDIA_BG_CHECKERBOARD;
    bg.rgb  = cfg->media_bg;
    bg.tile = dpi_scale(cfg->checker_tile, window_dpi(win));

    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            pixel_bgra want = color_bgr_aspixel(test_media_bg_colour(&bg, x0 + x, y0 + y), 255);
            expect(dev[y * w + x] != want,
                   "the video showed the media background at pane pixel (%d,%d)", x, y);
        }
    }
    free(dev);
}

/* ------------------------------------- T42.51 the pane clips its rect to itself */

/* A video bigger than its pane: the part of the media rect outside the pane is
 * cut off, never squeezed into the part inside it. The pane's picture is then
 * the one the CPU composite paints for the same view. */
static void t42_51_a_rect_running_past_the_pane_edge(Window* win)
{
    Config* cfg = window_config(win);
    gpu_on(win);
    config_set(cfg, "video-hardware-decode", "d3d11va");
    config_set(cfg, "control-bar-visibility", "never");
    config_set(cfg, "split-separator", "0.5");
    window_set_size(win, 400, 300);
    require_fixture_video_tiles_h264_mkv();
    require_fixture_video_tiles_txt();

    char* media = fixture_path("video_tiles_h264.mkv");
    char* text  = fixture_path("video_tiles_h264.txt");
    const char* order[2] = { media, text };
    vo_seed(window_view_order(win), order, 2, media);
    render_show(window_render(win), media);
    free(media);
    free(text);

    expect(test_render_wait_idle(window_render(win), 2000), "the unit never came to rest");
    test_video_settle(win);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the media pane has no device: %s", util_last_error());
    if (!gpu) return;

    Media* item  = render_media(window_render(win));
    Video* video = media_video(item);
    expect(video != NULL, "the media on the pane is not a video");
    if (!video) return;
    video_set_playing(video, false);
    pane_redraw(win);

    const AVFrame* fr = video_frame(video);
    expect(fr != NULL, "no frame of the video is on the pane");
    if (!fr) return;
    expect(fr->format == (int)AV_PIX_FMT_D3D11,
           "the pane is not drawing from a decoder surface (format %d)", (int)fr->format);
    expect(test_gpu_video_draw_count(gpu) > 0, "the device drew no frame of the video");

    /* 320x240 at 100%: wider than a left/right pane, taller than a top/bottom
     * one, so the pane's rect is clipped on the split axis. */
    const char* layouts[4] = { "left-right", "right-left", "top-bottom", "bottom-top" };

    transform_set_mode(media_view(item), ZOOM_HUNDRED);
    pane_redraw(win);

    for (int c = 0; c < 4; ++c) {
        config_set(cfg, "split-layout", layouts[c]);
        pane_redraw(win);

        MediaRect view = test_display_rect(win);
        int px0, py0, px1, py1;
        pane_client_rect(win, &px0, &py0, &px1, &py1);
        expect(view.x0 < 0 || view.x1 > px1 - px0 || view.y0 < 0 || view.y1 > py1 - py0,
               "%s: the view %d,%d..%d,%d lies inside the pane, so the pane clips nothing",
               layouts[c], view.x0, view.y0, view.x1, view.y1);
        expect_pane_like_cpu(win, 8, "%s: the pane of a clipped media rect", layouts[c]);
    }
}

const Test phase42_video_tests[] = {
    REAL_INTEGRATION_TEST("T42.38", "a playing video advances on the pane",            t42_38_a_playing_video_advances_on_the_pane),
    REAL_INTEGRATION_TEST("T42.39", "a video frame covers the media background",       t42_39_a_video_frame_covers_the_backdrop),
    REAL_INTEGRATION_TEST("T42.51", "a media rect running past the pane is clipped to it", t42_51_a_rect_running_past_the_pane_edge),
    { 0, NULL, NULL }
};
