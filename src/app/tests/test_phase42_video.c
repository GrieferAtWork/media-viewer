#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase42_helpers.h"
#include "test_phase42_video.h"
#include "test_phase13_video.h"

#include "../media.h"
#include "../render.h"
#include "../video.h"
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

const Test phase42_video_tests[] = {
    REAL_INTEGRATION_TEST("T42.38", "a playing video advances on the pane",            t42_38_a_playing_video_advances_on_the_pane),
    REAL_INTEGRATION_TEST("T42.39", "a video frame covers the media background",       t42_39_a_video_frame_covers_the_backdrop),
    { 0, NULL, NULL }
};
