#include "../definc.h"

#include "test_core.h"
#include "test_phase13_video.h"
#include "fixtures.h"
#include "fixtures_video.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <commctrl.h>

#include "../render.h"
#include "../window.h"
#include "../media.h"
#include "../mediatype.h"
#include "../video.h"
#include "../video_decoder.h"   /* the read heads: the test looks at their file positions */
#include "../video_audio.h"
#include "../dynlib/ffmpeg.h"
#include "../image.h"
#include "../loaderthread.h"
#include "../split.h"
#include "../vieworder.h"
#include "../ui_bar.h"
#include "../config.h"
#include "../stubs.h"
#include "../util.h"

/* --------------------------------------------------------------------------
 * Phase 13: video decoded by FFmpeg on its own decoder thread. doc/video.md.

 * video_av.mkv / video_noaudio.mkv: ten flat 32x24 frames, 100 ms apart; the
 * first also carries one second of pcm_s16le audio at 48000 Hz.
 * video_long.mkv: 600 frames of 64x48 - far more than the lookahead can hold.
 * video10.mkv: the same ten frames, used by the frame step keys.
 * video_100s.mkv: 1000 frames of 32x24 - a seek range wider than the 16-bit
 * thumb field of WM_HSCROLL.
 * video_24fps.mkv: 24 frames at 24 fps - a frame interval that is not a whole
 * number of milliseconds.
 * audio_last.mkv: 60 frames of 32x24 at 30 fps carrying one second of PCM that
 * starts at 1000 ms, so its packets sit past the first second of picture.
 * broken.mkv: a real MKV whose container is cut off after 256 bytes.
 * -------------------------------------------------------------------------- */

/* A UI pass: poll, composite and repaint, so the screen is current. */
void test_video_settle(Window* win)
{
    Render* r = window_render(win);
    render_poll(r);              /* the frame boundary: take what is due */
    ui_invalidate(r);
    test_input_pump(win);
}

/* Load a fixture and wait for the decoder to come to rest. The screen is not
 * painted yet. NULL when it failed. */
Video* test_video_scene_dry(Window* win, const char* fixture)
{
    char* path = fixture_path(fixture);
    bool ok = test_render_load(window_render(win), path);
    free(path);

    Media* item = render_media(window_render(win));
    expect(ok, "%s did not load: %s", fixture, media_error_text(item));

    Video* video = media_video(item);
    expect(video != NULL, "%s is not a video item: %s", fixture, media_error_text(item));
    if (!video) return NULL;

    expect(test_video_wait_terminal(video, 900), "the decoder for %s published nothing: %s",
           fixture, video_error(video));
    window_set_size(win, 400, 300);
    return video;
}

/* The same, with the first frame on screen. */
Video* test_video_scene(Window* win, const char* fixture)
{
    Video* video = test_video_scene_dry(win, fixture);
    if (video) test_video_settle(win);
    return video;
}

/* The picture on screen is the flat colour of frame `frame`: the composite scaled
 * the FFmpeg frame straight into the media rectangle. */
void test_expect_flat_frame(Window* win, int frame, const char* what)
{
    Media* item = render_media(window_render(win));
    int r, g, b;
    fixture_frame_colour(frame, &r, &g, &b);

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    test_media_display_rect(item, &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0, "%s: no part of the frame is on screen", what);
    if (x1 <= x0 || y1 <= y0) return;

    Frame* f = test_frame_capture(win, window_render(win));
    expect_region_is(f, x0, y0, x1 - 1, y1 - 1, pixel_bgra_of(b, g, r, 255), "%s", what);
    test_frame_free(f);
}

/* Advance playback by one frame and let the UI catch up. The wait makes the
 * decoder's buffers deterministic: they hold exactly the lookahead. */
static void advance_one_frame(Video* video, Window* win)
{
    expect(video_playing(video), "the playing video is not playing");
    video_tick(video, kFrameMs);
    expect(test_video_wait_lookahead(video, 900), "the decoder fell behind at position %d ms",
           video_position_ms(video));
    test_video_settle(win);
}

/* Advance playback frame by frame until the run ends. */
static void play_to_end(Video* video, Window* win)
{
    for (int step = 0; step < 40 && video_playing(video); ++step) advance_one_frame(video, win);
    test_video_settle(win);
}

/* ---------------------------------------------- T13.2 the frames are the ones baked */

static void t13_2_frame_pixels(Window* win)
{
    require_fixture_video_av_mkv();
    Video* video = test_video_scene(win, "video_av.mkv");
    if (!video) return;

    expect(video_width(video) == kVideoW, "the fixture is %d wide", video_width(video));
    expect(video_height(video) == kVideoH, "the fixture is %d tall", video_height(video));
    expect(video_duration_ms(video) == kVideoMs, "the fixture is %d ms long", video_duration_ms(video));
    expect(video_frame_delay_ms(video) == kFrameMs, "a frame lasts %d ms", video_frame_delay_ms(video));
    expect(video_playing(video), "autoplay did not start the video");

    expect(test_video_wait_frames(video, 1, 500), "not one frame was decoded");
    test_video_settle(win);
    test_expect_flat_frame(win, 0, "the first frame");

    for (int frame = 1; frame < kVideoFrames; ++frame) {
        advance_one_frame(video, win);
        test_expect_flat_frame(win, frame, "the frame the position reached");
    }
}

/* ------------------------------------------------ T13.3 seeking lands on the frame */

static void t13_3_seek_accuracy(Window* win)
{
    require_fixture_video_av_mkv();
    Video* video = test_video_scene(win, "video_av.mkv");
    if (!video) return;

    video_set_playing(video, false);
    test_video_settle(win);

    static const int targets[4] = { 700, 300, 900, 0 };
    for (int i = 0; i < 4; ++i) {
        video_seek(video, targets[i]);
        expect(test_video_wait_seek(video, targets[i], 500),
               "seeking to %d ms decoded nothing: %s", targets[i], video_error(video));
        test_video_settle(win);

        expect(video_position_ms(video) == targets[i], "the position after a seek to %d ms is %d ms",
               targets[i], video_position_ms(video));
        test_expect_flat_frame(win, targets[i] / kFrameMs, "the frame the seek selected");
    }

    /* A seek past the end clamps to the last frame. */
    video_seek(video, 99999);
    expect(test_video_wait_seek(video, kVideoMs, 500), "the seek past the end decoded nothing: %s",
           video_error(video));
    test_video_settle(win);
    expect(video_position_ms(video) == kVideoMs, "the seek past the end landed at %d ms",
           video_position_ms(video));
    test_expect_flat_frame(win, kVideoFrames - 1, "the frame after the seek past the end");
}

/* ------------------------------------------------ T13.4 the PCM is what the fixture has */

static void t13_4_audio_samples(Window* win)
{
    require_fixture_video_av_mkv();
    Config* cfg = window_config(win);
    /* Without looping the sink sees exactly one pass of the audio track. */
    test_config_set_bool(cfg, "loop-videos", false);

    long before = test_audio_sample_count();
    Video* video = test_video_scene(win, "video_av.mkv");
    if (!video) return;
    expect(video_has_audio(video), "the fixture has no audio stream");

    play_to_end(video, win);
    expect(!video_playing(video), "the video with audio never reached the end");

    long count = test_audio_sample_count() - before;
    expect(count == (long)kAudioRate * 2, "the sink recorded %ld samples, expected %d",
           count, kAudioRate * 2);

    int mismatches = 0;
    short first_bad = 0, first_want = 0;
    for (long i = 0; i < count; ++i) {
        short got  = test_audio_sample_at(before + i);
        short want = (short)fixture_audio_sample((int)(i / 2), kAudioRate);
        if (got != want) {
            if (!mismatches) { first_bad = got; first_want = want; }
            mismatches++;
        }
    }
    expect(mismatches == 0, "%ld of %ld samples differ (first: %d instead of %d)",
           (long)mismatches, count, first_bad, first_want);

    /* Half the volume: the seek flushes the sink, so every sample submitted after
     * it was set comes out at 50%. */
    video = test_video_scene_dry(win, "video_av.mkv");
    if (!video) return;
    video_set_volume(video, 50);
    expect(test_video_volume(video) == 50, "the volume is %d", test_video_volume(video));
    video_seek(video, 0);
    expect(test_video_wait_seek(video, 0, 900), "the restart after the seek decoded nothing: %s",
           video_error(video));
    /* The picture at the target says nothing about the sound: the PCM of the
     * restarted run is decoded on the loader thread and has to reach the
     * lookahead before the sink is measured. */
    expect(test_video_wait_lookahead(video, 900), "the restarted run decoded no lookahead: %s",
           video_error(video));

    before = test_audio_sample_count();
    test_video_settle(win);
    play_to_end(video, win);
    count = test_audio_sample_count() - before;
    expect(count == (long)kAudioRate * 2, "the restarted run recorded %ld samples, expected %d",
           count, kAudioRate * 2);

    mismatches = 0;
    first_bad = 0; first_want = 0;
    long first_index = -1;
    for (long i = 0; i < count; ++i) {
        short got  = test_audio_sample_at(before + i);
        short want = (short)(fixture_audio_sample((int)(i / 2), kAudioRate) / 2);
        if (got != want) {
            if (!mismatches) { first_index = i; first_bad = got; first_want = want; }
            mismatches++;
        }
    }
    expect(mismatches == 0, "at 50%% volume %ld of %ld samples are wrong (first at %ld: %d instead of %d)",
           (long)mismatches, count, first_index, first_bad, first_want);
}

/* -------------------------------------------------- T13.5 looping past the end */

static void t13_5_loop_video(Window* win)
{
    require_fixture_video_noaudio_mkv();
    Config* cfg = window_config(win);
    expect(cfg->loop_videos, "loop-videos is off by default");

    Video* video = test_video_scene(win, "video_noaudio.mkv");
    if (!video) return;

    for (int frame = 0; frame < kVideoFrames; ++frame) advance_one_frame(video, win);

    expect(video_playing(video), "the video stopped at the end although looping is on");
    expect(video_position_ms(video) == 0, "after the loop the position is %d ms",
           video_position_ms(video));
    expect(test_video_frames_ready(video) > 0, "the loop queued nothing for the new run");
    test_video_settle(win);
    test_expect_flat_frame(win, 0, "the frame the loop returned to");

    /* Looping off: the last frame stays and playback stops. */
    test_config_set_bool(cfg, "loop-videos", false);
    video = test_video_scene(win, "video_noaudio.mkv");
    if (!video) return;

    for (int frame = 0; frame < kVideoFrames; ++frame) advance_one_frame(video, win);

    expect(!video_playing(video), "the video keeps playing past the end without looping");
    expect(video_position_ms(video) == kVideoMs, "the position at the end is %d ms",
           video_position_ms(video));
    test_expect_flat_frame(win, kVideoFrames - 1, "the last frame of the file");
}

/* ------------------------------------------------ T13.6 the buffers stay short */

static void t13_6_streaming_bound(Window* win)
{
    require_fixture_video_long_mkv();
    Video* video = test_video_scene(win, "video_long.mkv");
    if (!video) return;

    int ahead  = test_video_decode_ahead_ms(video);
    int delay  = video_frame_delay_ms(video);
    expect(delay == kFrameMs, "the long fixture runs at %d ms per frame", delay);
    expect(video_duration_ms(video) == 60000, "the long fixture is %d ms long",
           video_duration_ms(video));

    /* Never more than the lookahead plus the frame on screen. */
    int frame_bound = ahead / delay + 2;
    /* Never more than the lookahead plus one audio packet: the decoder fills
     * whole packets. */
    int pcm_bound   = ((ahead + kAudioBlockMs) * kAudioRate / 1000) * 2;

    int peak_frames = 0, peak_pcm = 0;
    for (int frame = 0; frame < 120; ++frame) {
        advance_one_frame(video, win);

        int queued = test_video_frames_ready(video);
        int pcm    = test_video_pcm_samples(video);
        if (queued > peak_frames) peak_frames = queued;
        if (pcm > peak_pcm)       peak_pcm = pcm;

        expect(queued <= frame_bound, "%d frames queued at position %d ms (bound %d)",
               queued, video_position_ms(video), frame_bound);
        expect(pcm <= pcm_bound, "%d audio samples buffered at position %d ms (bound %d)",
               pcm, video_position_ms(video), pcm_bound);
    }

    expect(video_position_ms(video) == 12000, "playback only reached %d ms of the 60 s file",
           video_position_ms(video));
    expect(!test_video_eof(video), "the whole 60 second fixture was read into memory");
    expect(test_video_decoded_ms(video) <= 12000 + ahead + delay,
           "the decoder ran ahead to %d ms at position %d ms",
           test_video_decoded_ms(video), video_position_ms(video));
    expect(peak_frames <= frame_bound, "the decoder peaked at %d frames", peak_frames);
    expect(peak_pcm <= pcm_bound, "the audio peaked at %d samples", peak_pcm);
}

/* ---------------------------------------------- T13.7 an undecodable stream */

static void t13_7_unsupported_codec(Window* win)
{
    require_fixture_broken_mkv();
    /* FFmpeg's own message is expected here, so it is collected instead of
     * printed; everything else keeps printing. */
    test_ffmpeg_capture_logs(true);

    char* path = fixture_path("broken.mkv");
    test_render_load(window_render(win), path);
    free(path);

    Media* item = render_media(window_render(win));
    Video* video = media_video(item);
    expect(video != NULL, "the broken fixture is not a video item");
    expect(video_failed(video), "the decoder did not report a failure");
    expect(!media_has_pixels(item), "the broken fixture produced pixels");
    expect(strstr(media_error_text(item), "FFmpeg") != NULL,
           "the error view reads \"%s\"", media_error_text(item));

    char* log = test_ffmpeg_log_text();
    expect(strstr(log, "Truncating") != NULL, "FFmpeg reported \"%s\"", log);
    free(log);

    test_ffmpeg_capture_logs(false);
}

/* ---------------------------------------------- T13.8 a video without audio */

static void t13_8_video_without_audio(Window* win)
{
    require_fixture_video_noaudio_mkv();
    Config* cfg = window_config(win);
    long before = test_audio_sample_count();
    test_config_set_bool(cfg, "loop-videos", false);   /* so the run has an end */

    Video* video = test_video_scene(win, "video_noaudio.mkv");
    if (!video) return;

    expect(!video_has_audio(video), "a silent fixture reports an audio stream");
    play_to_end(video, win);

    expect(test_audio_sample_count() == before, "the silent fixture fed %ld samples to the sink",
           test_audio_sample_count() - before);
    expect(test_video_pcm_samples(video) == 0, "the silent fixture buffered %d audio samples",
           test_video_pcm_samples(video));
    expect(test_video_eof(video), "the silent fixture never reached the end");
    expect(!video_playing(video), "the silent fixture is still playing");
    expect(video_frame_delay_ms(video) == kFrameMs, "the silent fixture runs at %d ms per frame",
           video_frame_delay_ms(video));
}

/* ---------------------------------------------- T13.9 pause stops the frames */

static void t13_9_pause_stops_playback(Window* win)
{
    require_fixture_seed8_png();
    require_fixture_video_noaudio_mkv();
    Video* video = test_video_scene(win, "video_noaudio.mkv");
    if (!video) return;

    expect(video_playing(video), "autoplay did not start playback");

    video_set_playing(video, false);
    expect(!video_playing(video), "pause did not stop playback");
    expect(!video_playing(video), "pause left playback running");

    video_set_playing(video, true);
    expect(video_playing(video), "resume did not restart playback");
    expect(video_frame_delay_ms(video) == kFrameMs,
           "a frame of this file is held %d ms", video_frame_delay_ms(video));

    /* A still image never has a playback object, and therefore never plays. */
    char* path = fixture_path("seed8.png");
    test_render_load(window_render(win), path);
    free(path);
    Media* item = render_media(window_render(win));
    expect(media_anim(item) == NULL, "a still image has a playback object");
    expect(media_video(item) == NULL, "a still image has a video object");
}

/* ---------------------------------------------- T13.10 volume follows the audio */

static void t13_10_volume_only_with_audio(Window* win)
{
    test_bar_on(win);
    require_fixture_seed8_png();
    require_fixture_video_av_mkv();
    require_fixture_video_noaudio_mkv();
    /* Wide enough that the whole control band fits. */
    Video* video = test_video_scene_dry(win, "video_av.mkv");
    if (!video) return;
    window_set_size(win, 900, 400);
    test_video_settle(win);

    expect(ui_bar_is_visible(window_bar(win)), "a playing video has no control bar");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME),
           "a video with audio has no volume control");

    video = test_video_scene_dry(win, "video_noaudio.mkv");
    if (!video) return;
    test_video_settle(win);
    expect(ui_bar_is_visible(window_bar(win)), "a silent video has no control bar");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME),
           "a video without audio shows a volume control");

    char* path = fixture_path("seed8.png");
    test_render_load(window_render(win), path);
    free(path);
    test_video_settle(win);
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME),
           "a still image shows a volume control");
}

/* ------------------ T13.11 the backdrop follows the view, not the frames */

/* Pixels of the display area - the client area above the band - that lie outside the
 * media rect must be the given display colour. */
static void expect_area_outside_is_colour(const Frame* f, int band_top, int x0, int y0,
                                         int x1, int y1, color_bgr colour, const char* what)
{
    pixel_bgra want = color_bgr_aspixel(colour, 255);
    if (y0 > 0)        expect_region_is(f, 0, 0, f->w - 1, y0 - 1, want, "%s", what);
    if (y1 < band_top) expect_region_is(f, 0, y1, f->w - 1, band_top - 1, want, "%s", what);
    if (x0 > 0)        expect_region_is(f, 0, y0, x0 - 1, y1 - 1, want, "%s", what);
    if (x1 < f->w)     expect_region_is(f, x1, y0, f->w - 1, y1 - 1, want, "%s", what);
}

static void t13_11_backdrop_tracks_view(Window* win)
{
    test_bar_on(win);
    require_fixture_video_noaudio_mkv();
    Config* cfg = window_config(win);
    Video* video = test_video_scene(win, "video_noaudio.mkv");
    if (!video) return;
    video_set_playing(video, false);
    test_video_settle(win);

    Media* item = render_media(window_render(win));
    int x0, y0, x1, y1;
    test_media_display_rect(item, &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0, "no part of the video is on screen");

    test_config_set_colour(cfg, "display-background", color_bgr_of(0x33, 0x22, 0x11));
    test_video_settle(win);
    Frame* a = test_frame_capture(win, window_render(win));
    BarAreas areas;
    ui_bar_composite_band(window_bar(win), a->w, a->h, &areas);
    int area_bottom = areas.display.bottom;

    expect_area_outside_is_colour(a, area_bottom, x0, y0, x1, y1,
                                  color_bgr_of(0x33, 0x22, 0x11),
                                  "the area outside the video keeps the display background");

    /* Nothing changed: the area keeps the backdrop it already has. */
    test_video_settle(win);
    Frame* b = test_frame_capture(win, window_render(win));
    expect_region_like(a, 0, 0, a->w - 1, a->h - 1, b, 0, 0, 0,
                       "compositing the same view again changed the picture");
    test_frame_free(a);
    test_frame_free(b);

    /* A bar-colour change repaints the band with the view unchanged. */
    test_config_set_colour(cfg, "bar-background", color_bgr_of(0x99, 0x88, 0x77));
    test_video_settle(win);
    Frame* band = test_frame_capture(win, window_render(win));
    expect_region_is(band, areas.band.left, areas.band.top, band->w - 1, band->h - 1,
                     color_bgr_aspixel(color_bgr_of(0x99, 0x88, 0x77), 255),
                     "the band did not take the changed bar colour");
    test_frame_free(band);

    /* A display-background change repaints the area with the view unchanged. */
    test_config_set_colour(cfg, "display-background", color_bgr_of(0x66, 0x55, 0x44));
    test_video_settle(win);
    Frame* c = test_frame_capture(win, window_render(win));
    expect_area_outside_is_colour(c, area_bottom, x0, y0, x1, y1,
                                  color_bgr_of(0x66, 0x55, 0x44),
                                  "the display-background change repainted the area");

    /* A pan moves the rect: the area it vacated comes back to the background. */
    transform_set_mode(media_view(item), ZOOM_HUNDRED);
    transform_pan(media_view(item), 30, 20, false);
    test_video_settle(win);
    test_media_display_rect(item, &x0, &y0, &x1, &y1);
    Frame* d = test_frame_capture(win, window_render(win));
    expect_area_outside_is_colour(d, area_bottom, x0, y0, x1, y1,
                                  color_bgr_of(0x66, 0x55, 0x44),
                                  "the panned view left the previous frame in the area");
    test_frame_free(d);

    /* Panning back reproduces the earlier picture exactly. */
    transform_pan(media_view(item), -30, -20, false);
    test_video_settle(win);
    Frame* e = test_frame_capture(win, window_render(win));
    expect_region_like(c, 0, 0, c->w - 1, c->h - 1, e, 0, 0, 0,
                       "panning back did not reproduce the earlier picture");
    test_frame_free(c);
    test_frame_free(e);
}

/* ------------- T13.12 a video panned above the top edge scales its visible rows */

enum { kBandRows = 8 };   /* video_bands.mkv: three eight-row bands of flat grey */

/* Index of the first pixel of the region that is not within `tol` of (r,g,b), -1 if
 * the whole region matches. */
static void t13_12_pan_above_top_edge(Window* win)
{
    require_fixture_video_bands_mkv();
    Video* video = test_video_scene_dry(win, "video_bands.mkv");
    if (!video) return;
    video_set_playing(video, false);

    Media* item = render_media(window_render(win));
    Transform* view = media_view(item);

    /* At 100% the frame shows three flat stripes; the chroma of grey is neutral, so
     * each stripe is the band's own value give or take the yuv round trip. */
    transform_set_mode(view, ZOOM_HUNDRED);
    test_video_settle(win);

    int x0, y0, x1, y1;
    test_media_display_rect(item, &x0, &y0, &x1, &y1);

    int bottom_band = kVideoH / kBandRows - 1;
    int br, bg, bb;
    fixture_band_colour(0, bottom_band, &br, &bg, &bb);

    Frame* f = test_frame_capture(win, window_render(win));
    expect_region_close(f, x0, y0 + bottom_band * kBandRows, x1 - 1, y1 - 1,
                        pixel_bgra_of(bb, bg, br, 255), 2,
                        "the bottom band of the video is not its flat colour");

    /* The colour the app renders for that band, taken as the reference for the pans. */
    pixel_bgra ref = test_frame_px(f, x0 + 1, y1 - 1);
    if (ref) { br = pixel_bgra_getr(ref); bg = pixel_bgra_getg(ref); bb = pixel_bgra_getb(ref); }
    test_frame_free(f);

    /* 100x: the frame is far taller than the display area, so panning up moves its
     * top edge out of the area while only the bottom band stays visible. */
    transform_zoom_ratio(view, 100, 1, false);

    int views = 0;
    for (int pan = 0; pan >= -120; --pan) {
        transform_pan(view, 0, pan, false);
        test_video_settle(win);

        MediaRect rect;
        transform_rect(view, &rect);
        if (rect.y0 >= 0) continue;

        /* Rows of the frame the composite reads: the bottom band only. */
        int sy0 = (int)((long long)(0 - rect.y0) * kVideoH / rect.dh);
        if (sy0 < bottom_band * kBandRows || sy0 >= kVideoH) continue;

        test_media_display_rect(item, &x0, &y0, &x1, &y1);
        if (x1 - x0 < 8 || y1 - y0 < 8) continue;

        f = test_frame_capture(win, window_render(win));
        expect_region_close(f, x0, y0, x1 - 1, y1 - 1,
                            pixel_bgra_of(bb, bg, br, 255), 2,
                            "the frame panned past the top edge (first source row %d) "
                            "shows the wrong colour", sy0);
        test_frame_free(f);
        ++views;
    }

    expect(views >= 3, "the sweep clipped the top edge in only %d views", views);
}

/* ---------------- T13.13 a video frame leaves the backdrop beside its rect */

enum { kTintW = 8, kTintH = 6 };
static const color_bgr kTint = color_bgr_of(0xFF, 0x00, 0xFF);

static void t13_13_a_frame_leaves_the_backdrop(Window* win)
{
    test_bar_on(win);
    require_fixture_video_noaudio_mkv();
    Config* cfg = window_config(win);
    Video* video = test_video_scene_dry(win, "video_noaudio.mkv");
    if (!video) return;

    Render* r = window_render(win);
    Media* item = render_media(r);

    transform_set_mode(media_view(item), ZOOM_FIT);
    test_config_set_colour(cfg, "display-background", color_bgr_of(0x33, 0x22, 0x11));
    test_video_settle(win);

    int x0, y0, x1, y1;
    test_media_display_rect(item, &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0 && x0 > kTintW,
           "the video leaves no background beside its rect to tint (rect %d,%d..%d,%d)",
           x0, y0, x1, y1);

    /* Mark the background beside the rect by hand. */
    test_frame_paint(r, 0, 0, kTintW, kTintH, kTint);

    /* A frame advance paints inside the rect only: the mark is still there. */
    video_set_playing(video, true);
    advance_one_frame(video, win);
    Frame* f = test_frame_capture(win, r);
    expect_region_is(f, 0, 0, kTintW - 1, kTintH - 1, color_bgr_aspixel(kTint, 255),
                     "the frame composite repainted the backdrop beside the media rect");
    test_frame_free(f);

    /* A pan moves the rect: the backdrop is painted again and the mark is gone. */
    transform_pan(media_view(item), 40, 0, false);
    test_video_settle(win);
    f = test_frame_capture(win, r);
    expect_region_is(f, 0, 0, kTintW - 1, kTintH - 1, pixel_bgra_of(0x33, 0x22, 0x11, 255),
                     "the pan did not repaint the backdrop beside the media rect");
    test_frame_free(f);
}


/* -------------------------------------- T13.22 the frames follow the audio clock */

static void t13_22_audio_sync(Window* win)
{
    require_fixture_video_av_mkv();
    require_fixture_video_noaudio_mkv();
    Config* cfg = window_config(win);
    test_config_set_bool(cfg, "loop-videos", false);

    Video* video = test_video_scene(win, "video_av.mkv");
    if (!video) return;

    /* The sink's clock keeps step with the ticks: nothing needs correcting. */
    advance_one_frame(video, win);
    expect(video_position_ms(video) == kFrameMs, "a tick landed at %d ms", video_position_ms(video));
    expect(test_video_audio_position_ms(video) == kFrameMs, "the sink clock reads %d ms",
           test_video_audio_position_ms(video));

    /* The sound is ahead of the picture: the position is pulled to it. */
    test_video_audio_clock_ms(video, 250);
    test_video_settle(win);
    expect(video_position_ms(video) == 250, "the position did not follow the clock to 250 ms",
           video_position_ms(video));
    expect(test_video_wait_seek(video, 250, 500), "the sync queued no frame at 250 ms: %s",
           video_error(video));
    test_video_settle(win);
    test_expect_flat_frame(win, 2, "the frame the audio clock reached");

    /* Within half a frame of the sound the picture is left alone. */
    test_video_audio_clock_ms(video, 260);
    test_video_settle(win);
    expect(video_position_ms(video) == 250, "a 10 ms drift moved the position to %d ms",
           video_position_ms(video));

    /* Beyond it the frames wait for the sound. */
    test_video_audio_clock_ms(video, 190);
    test_video_settle(win);
    expect(video_position_ms(video) == 190, "the position ran to %d ms while the clock sat at 190",
           video_position_ms(video));

    /* A video with no sound has no sink, and so no clock to follow. */
    video = test_video_scene(win, "video_noaudio.mkv");
    if (!video) return;
    expect(test_video_audio_position_ms(video) == -1, "a silent video reports a clock at %d ms",
           test_video_audio_position_ms(video));
    advance_one_frame(video, win);
    expect(video_position_ms(video) == kFrameMs, "the silent video's position is %d ms",
           video_position_ms(video));
}

/* ------------------------------------- T13.23 the audio clock restarts at a seek */

static void t13_23_sync_after_seek(Window* win)
{
    require_fixture_video_av_mkv();
    Config* cfg = window_config(win);
    test_config_set_bool(cfg, "loop-videos", false);

    Video* video = test_video_scene(win, "video_av.mkv");
    if (!video) return;

    test_video_audio_clock_ms(video, 300);
    test_video_settle(win);
    expect(video_position_ms(video) == 300, "the position did not follow the clock to 300 ms",
           video_position_ms(video));

    /* The sink's clock starts over with the seek, so the position it belongs to is
     * the target and not the 300 ms the clock was sitting at. */
    video_seek(video, 700);
    expect(test_video_wait_seek(video, 700, 500), "the seek queued no frame: %s", video_error(video));
    test_video_settle(win);
    int clock = test_video_audio_position_ms(video);
    expect(clock >= 700 && clock < 700 + kAudioBlockMs, "the clock restarted at %d ms after a seek to 700",
           clock);
    expect(video_position_ms(video) == 700, "the seek to 700 ms ended up at %d ms",
           video_position_ms(video));
    test_expect_flat_frame(win, 7, "the frame the seek landed on");
}

/* ---------------- T13.24 a video in a split unit plays with its sound and loops */

/* Put a video and its description side by side on the pipeline and wait for the
 * video's decoder to come to rest. NULL when the unit did not come up. */
static Video* split_video_scene(Window* win, const char* video_name, const char* text_name)
{
    char* video = fixture_path(video_name);
    char* text  = fixture_path(text_name);
    const char* order[2] = { video, text };

    vo_seed(window_view_order(win), order, 2, video);
    bool ok = test_render_load(window_render(win), video);
    free(video);
    free(text);
    expect(ok, "%s did not load: %s", video_name, media_error_text(render_media(window_render(win))));

    expect(split_active(render_split(window_render(win))), "%s and %s are not a unit",
           video_name, text_name);

    Media* item = render_media(window_render(win));
    Video* video_item = media_video(item);
    expect(video_item != NULL, "the media side of the unit is not a video item");
    if (!video_item) return NULL;

    expect(test_video_wait_terminal(video_item, 900), "the decoder for %s published nothing: %s",
           video_name, video_error(video_item));
    window_set_size(win, 900, 400);
    test_video_settle(win);
    return video_item;
}

static void t13_24_split_video_keeps_its_audio(Window* win)
{
    test_bar_on(win);
    require_fixture_video_av_mkv();
    require_fixture_video_av_txt();
    long before = test_audio_sample_count();
    Video* video = split_video_scene(win, "video_av.mkv", "video_av.txt");
    if (!video) return;

    expect(video_has_audio(video), "the split video reports no audio stream");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME),
           "a split video with sound has no volume control");

    for (int frame = 0; frame < kVideoFrames; ++frame) advance_one_frame(video, win);

    /* The whole track reaches the sink; the restarted run may have begun already. */
    long count = test_audio_sample_count() - before;
    expect(count >= (long)kAudioRate * 2, "the split video fed %ld samples to the sink, expected at least %d",
           count, kAudioRate * 2);

    expect(video_playing(video), "the split video stopped at the end although looping is on");
    expect(video_position_ms(video) == 0, "the split video ended at %d ms instead of looping",
           video_position_ms(video));
    expect(test_video_wait_seek(video, 0, 500), "the loop decoded nothing");
    test_video_settle(win);
    test_expect_flat_frame(win, 0, "the frame the loop returned to");
}

/* ---------------- T13.26 the looped run is decoded before the wrap, with its sound */

static void t13_26_soft_loop(Window* win)
{
    require_fixture_video_av_mkv();
    Config* cfg = window_config(win);
    test_config_set_bool(cfg, "loop-videos", true);
    long before = test_audio_sample_count();

    Video* video = test_video_scene(win, "video_av.mkv");
    if (!video) return;

    /* Still inside the first run, the decoder is already reading the next one:
     * it reaches past the end of the file without the container being exhausted. */
    for (int frame = 0; frame < kVideoFrames - 2; ++frame) advance_one_frame(video, win);
    expect(video_position_ms(video) == (kVideoFrames - 2) * kFrameMs, "the run is at %d ms",
           video_position_ms(video));
    expect(test_video_decoded_ms(video) >= video_duration_ms(video),
           "the decoder stopped at %d ms of a %d ms file",
           test_video_decoded_ms(video), video_duration_ms(video));
    expect(test_video_run_ms(video) == kVideoMs, "the decoder rewound by %d ms",
           test_video_run_ms(video));
    expect(!test_video_eof(video), "the loop left the container exhausted");

    /* The wrap: the clock and the sink start over, the decoded frames stay put. */
    advance_one_frame(video, win);
    advance_one_frame(video, win);

    expect(video_playing(video), "the looping video stopped at the end");
    expect(video_position_ms(video) == 0, "the loop wrapped to %d ms", video_position_ms(video));
    expect(test_video_run_ms(video) == 0, "the wrap left the run offset at %d ms",
           test_video_run_ms(video));
    expect(test_video_frames_ready(video) > 0, "the rewind dropped the frames of the new run");
    test_video_settle(win);
    test_expect_flat_frame(win, 0, "the frame the loop returned to");

    /* The sound carries on: the whole first pass, then the second run from its
     * first sample, with no gap. */
    long count = test_audio_sample_count() - before;
    expect(count > (long)kAudioRate * 2, "the loop fed only %ld samples to the sink", count);

    int mismatches = 0;
    short second_start = test_audio_sample_at(before + (long)kAudioRate * 2);
    short want_first = (short)fixture_audio_sample(0, kAudioRate);
    expect(second_start == want_first, "the looped audio starts with %d, expected %d",
          second_start, want_first);
    for (long i = (long)kAudioRate * 2; i < count; ++i) {
        short got  = test_audio_sample_at(before + i);
        short want = (short)fixture_audio_sample((int)((i - (long)kAudioRate * 2) / 2), kAudioRate);
        if (got != want) mismatches++;
    }
    expect(mismatches == 0, "%ld of the %ld looped samples differ from the fixture",
           (long)mismatches, count - (long)kAudioRate * 2);
}

/* ---------------- T13.27 the two heads read the file on their own positions */

/* audio_last.mkv is two seconds of picture whose sound is a second of PCM that
 * starts at 1000 ms: every one of its packets lies past the picture packets of
 * the first second. With the lookahead at its smallest the picture head stops
 * almost at the start of the file, so only a head carrying its own file position
 * can get at that sound. */
static void t13_27_heads_read_independently(Window* win)
{
    require_fixture_audio_last_mkv();
    Config* cfg = window_config(win);
    config_set(cfg, "video-decode-ahead", "1");

    Video* video = test_video_scene_dry(win, "audio_last.mkv");
    if (!video) return;

    expect(test_video_decode_ahead_ms(video) == 1, "the lookahead is %d ms",
           test_video_decode_ahead_ms(video));
    expect(video_duration_ms(video) == 2000, "the fixture is %d ms long",
           video_duration_ms(video));
    expect(video_frame_delay_ms(video) == 33, "the fixture runs at %d ms per frame",
           video_frame_delay_ms(video));

    const Decoder* d = &video->_decoder;
    expect(d->_vhead._codec != NULL, "the picture head has no decoder");
    expect(d->_ahead._codec != NULL, "the audio head has no decoder");

    /* Pin the position at the start of the file: the lookahead window is then one
     * millisecond wide. No UI pass runs before the heads are read: a harvest hands
     * the sound to the sink, and the sink's clock takes the picture position to the
     * first sample of that sound, a whole second further in the file. A seek empties
     * the frame ring, so a frame in it is one the heads read from the sought
     * position: the wait proves that round ran. */
    video_seek(video, 0);
    expect(test_video_wait_frames(video, 2, 900),
           "the heads read nothing after the seek to %d ms", video_position_ms(video));

    /* The picture head stopped at the lookahead around the position; the audio head
     * reached the packets past the first second: each one read the file at the
     * position its own handle carries. */
    expect(d->_vhead._to_ms >= 0 && d->_vhead._to_ms < 1000,
           "the picture head read as far as %lld ms of the file", (long long)d->_vhead._to_ms);
    expect(d->_ahead._to_ms >= 1000, "the audio head read no further than %lld ms",
           (long long)d->_ahead._to_ms);

    /* The sound the picture head never read reaches the sink: the lookahead wait
     * proves the audio head handed its PCM to the decoder buffer, so the harvest
     * that follows has samples to submit. */
    /* The sound the picture head never read reaches the sink: the wait proves the
     * audio head handed PCM to the decode buffer, so the harvest that follows has
     * samples to submit. */
    long before = test_audio_sample_count();
    expect(test_video_wait_pcm(video, 900), "the audio head queued no PCM for the sink");
    test_video_settle(win);
    long fed = test_audio_sample_count() - before;
    expect(fed > 0, "the audio head fed no sample to the sink");
    long mismatches = 0;
    for (long i = 0; i < fed; ++i) {
        if (test_audio_sample_at(before + i) != (short)fixture_audio_sample((int)(i / 2), kAudioRate))
            mismatches++;
    }
    expect(mismatches == 0, "%ld of the %ld samples differ from the fixture", mismatches, fed);
}

/* ---------------- T13.25 the sink accepts an apartment it did not open */

/* A text pane's Scintilla window opens an STA COM apartment on the UI thread
 * before any video's sink is reached: the engine has to work in the apartment
 * that is already there, and must not release one it did not open. */
static void t13_25_sink_shares_an_existing_apartment(void)
{
    HRESULT first = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    expect(first == S_OK || first == S_FALSE, "the test could not open an STA apartment (0x%08lx)",
           (unsigned long)first);

    AudioSink sink;
    memset(&sink, 0, sizeof(sink));
    expect(audio_sink_com_open(&sink), "the audio engine refused a thread that already has an apartment: %s",
           util_last_error());
    expect(!sink._com_ready, "the sink claims an apartment it did not open");

    audio_sink_close(&sink);
    if (first == S_OK) CoUninitialize();
}

/* ---------------- T13.28 a boundary lands on every frame of a fractional rate */

/* The UI thread's frame boundary waits for the display time the decode has
 * queued for the next frame. At 24 fps that time is not a whole number of
 * milliseconds, so the frames are taken one by one in order. */
static void t13_28_boundary_lands_on_every_frame(Window* win)
{
    require_fixture_video_24fps_mkv();

    Video* video = test_video_scene(win, "video_24fps.mkv");
    if (!video) return;

    expect(video_frame_delay_ms(video) == 41, "24 fps is paced by 41 ms, not %d",
           video_frame_delay_ms(video));
    test_expect_flat_frame(win, 0, "the first frame of the 24 fps fixture is not on screen");

    for (int frame = 1; frame < 24; ++frame) {
        long long ahead = (long long)video_next_frame_ms(video) - video_position_ms(video);
        expect(ahead >= 0, "nothing is queued for the screen before frame %d", frame);
        if (ahead > 0) video_tick(video, (int)ahead);

        expect(test_video_wait_lookahead(video, 900), "the decode fell behind at frame %d", frame);
        test_video_settle(win);
        char what[64];
        sprintf(what, "the boundary skipped frame %d of the 24 fps fixture", frame);
        test_expect_flat_frame(win, frame, what);
    }
}

/* ---------------- T13.29 the sink clock counts the buffer being played */

/* A buffer only reaches `_played` when the device finishes it, so without the
 * block in progress the clock stands still for a whole `AUDIO_CHUNK_SAMPLES`. */
static void t13_29_sink_clock_counts_the_running_buffer(void)
{
    AudioSink sink;
    memset(&sink, 0, sizeof sink);
    sink._open        = true;
    sink._null_sink   = false;
    sink._sample_rate = 44100;
    sink._played      = 4410;                       /* one hundred ms finished */

    LARGE_INTEGER now, freq;
    expect(QueryPerformanceCounter(&now) && QueryPerformanceFrequency(&freq),
           "no performance counter to read the sink clock against");

    InterlockedExchange64((LONGLONG*)&sink._running_at, now.QuadPart - 10 * freq.QuadPart / 1000);
    InterlockedExchange64((LONGLONG*)&sink._running, 2048);

    long long clock = audio_sink_samples_played(&sink);
    expect(clock >= 4410 + 870 && clock <= 4410 + 900,
           "the clock counted %lld s16 values, not the 882 of a tenth of a second", clock);

    InterlockedExchange64((LONGLONG*)&sink._running, 0);
    expect(audio_sink_samples_played(&sink) == 4410, "a buffer that is not playing is counted");
}

const Test phase13_video_tests[] = {
    INTEGRATION_TEST("T13.2",  "decoded frames carry the fixture's colours",  t13_2_frame_pixels),
    INTEGRATION_TEST("T13.3",  "seeking selects the expected frame",          t13_3_seek_accuracy),
    INTEGRATION_TEST("T13.4",  "the PCM matches the fixture, volume scales it", t13_4_audio_samples),
    INTEGRATION_TEST("T13.5",  "looping returns to frame 0, otherwise it stops", t13_5_loop_video),
    INTEGRATION_TEST("T13.6",  "the decode buffers stay within the lookahead", t13_6_streaming_bound),
    INTEGRATION_TEST("T13.7",  "an undecodable stream reports FFmpeg's error", t13_7_unsupported_codec),
    INTEGRATION_TEST("T13.8",  "a video without audio takes no audio path",   t13_8_video_without_audio),
    INTEGRATION_TEST("T13.9",  "pausing stops the frames",                    t13_9_pause_stops_playback),
    INTEGRATION_TEST("T13.10", "volume exists only with audio",               t13_10_volume_only_with_audio),
    INTEGRATION_TEST("T13.11", "the backdrop follows the view, not the frames", t13_11_backdrop_tracks_view),
    INTEGRATION_TEST("T13.12", "a video panned above the top edge scales only its visible rows", t13_12_pan_above_top_edge),
    INTEGRATION_TEST("T13.13", "a frame composite paints nothing beside the media rect", t13_13_a_frame_leaves_the_backdrop),
    INTEGRATION_TEST("T13.22", "the frames are held to the sink's audio clock",    t13_22_audio_sync),
    INTEGRATION_TEST("T13.23", "the audio clock restarts with a seek",            t13_23_sync_after_seek),
    REAL_INTEGRATION_TEST("T13.24", "a split video keeps its sound and loops",         t13_24_split_video_keeps_its_audio),
    INTEGRATION_TEST("T13.26", "the looped run is decoded before the wrap",       t13_26_soft_loop),
    INTEGRATION_TEST("T13.27", "the picture and audio heads read the file separately", t13_27_heads_read_independently),
    INTEGRATION_TEST("T13.28", "every frame of a fractional frame rate reaches the screen", t13_28_boundary_lands_on_every_frame),
    UNIT_TEST("T13.29", "the sink clock counts the buffer the device is playing", t13_29_sink_clock_counts_the_running_buffer),
    UNIT_TEST("T13.25", "the audio engine accepts a thread already in an STA apartment", t13_25_sink_shares_an_existing_apartment),
    TEST_TABLE_END
};
