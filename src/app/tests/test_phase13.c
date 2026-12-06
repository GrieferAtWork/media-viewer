#include "../definc.h"

#include "test_core.h"
#include "test_phase13.h"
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
#include "../ffmpeg.h"
#include "../image.h"
#include "../loaderthread.h"
#include "../split.h"
#include "../ui_bar.h"
#include "../config.h"
#include "../stubs.h"
#include "../util.h"

/* --------------------------------------------------------------------------
   Phase 13: video decoded by FFmpeg on its own decoder thread. doc/video.md.

   video_av.mkv / video_noaudio.mkv: ten flat 32x24 frames, 100 ms apart; the
   first also carries one second of pcm_s16le audio at 48000 Hz.
   video_long.mkv: 600 frames of 64x48 - far more than the lookahead can hold.
    video10.mkv: the same ten frames, used by the frame step keys.
     video_big.mkv: 150 frames of 480x360 - a decode that outlasts the overlay mark.
    video_100s.mkv: 1000 frames of 32x24 - a seek range wider than the 16-bit
    thumb field of WM_HSCROLL.
   broken.mkv: a real MKV whose container is cut off after 256 bytes.
   -------------------------------------------------------------------------- */

static const int kVideoW      = 32;
static const int kVideoH      = 24;
enum { kVideoFrames = 10, kFrameMs = 100, kVideoMs = 10 * 100, kAudioRate = 48000,
       kAudioBlockMs = 50 };

/* A UI pass: poll, composite and repaint, so the screen is current. */
static void video_settle(Window* win)
{
    Render* r = window_render(win);
    render_poll(r);              /* the frame boundary: take what is due */
    ui_invalidate(r);
    test_input_pump(win);
}

/* Load a fixture and wait for the decoder to come to rest. The screen is not
   painted yet. NULL when it failed. */
static Video* video_scene_dry(Window* win, const char* fixture)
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
static Video* video_scene(Window* win, const char* fixture)
{
    Video* video = video_scene_dry(win, fixture);
    if (video) video_settle(win);
    return video;
}

/* The picture on screen is the flat colour of frame `frame`: the composite scaled
   the FFmpeg frame straight into the media rectangle. */
static void expect_flat_frame(Window* win, int frame, const char* what)
{
    Media* item = render_media(window_render(win));
    int r, g, b;
    fixture_frame_colour(frame, &r, &g, &b);

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    test_media_display_rect(item, &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0, "%s: no part of the frame is on screen", what);
    if (x1 <= x0 || y1 <= y0) return;

    Frame* f = test_frame_capture(win, window_render(win));
    expect_region_is(f, x0, y0, x1 - 1, y1 - 1, r, g, b, 255, what);
    test_frame_free(f);
}

/* Advance playback by one frame and let the UI catch up. The wait makes the
   decoder's buffers deterministic: they hold exactly the lookahead. */
static void advance_one_frame(Video* video, Window* win)
{
    expect(video_playing(video), "the playing video is not playing");
    video_tick(video, kFrameMs);
    expect(test_video_wait_lookahead(video, 900), "the decoder fell behind at position %d ms",
           video_position_ms(video));
    video_settle(win);
}

/* Advance playback frame by frame until the run ends. */
static void play_to_end(Video* video, Window* win)
{
    for (int step = 0; step < 40 && video_playing(video); ++step) advance_one_frame(video, win);
    video_settle(win);
}

/* --------------------------------------------- T13.1 the DLLs come in lazily */

static void t13_1_lazy_dll(Window* win)
{
    char* path = fixture_path("video_av.mkv");
    Media* item = media_create(win, path);
    free(path);
    if (!item) return;

    expect(test_media_wait_loaded(item, 900), "the video never came to rest");

    Video* video = media_video(item);
    expect(video != NULL, "the video item has no playback object");
    expect(test_ffmpeg_loaded(), "opening a video did not bind FFmpeg");

    LibFFmpeg* ff = ffmpeg_require();
    expect(ff->avformat_open_input != NULL, "the container entry point is missing");
    expect(ff->sws_scale != NULL, "the scaling entry point is missing");

    /* The singleton is the same object every time. */
    expect(ffmpeg_require() == ff, "ffmpeg_require returned a different object");

    /* The decoder dies with the item, so nothing uses the modules any more. */
    media_destroy(item);
    ffmpeg_shutdown();
    expect(!test_ffmpeg_loaded(), "ffmpeg_shutdown left the modules bound");
    expect(ffmpeg_require() == ff, "the reloaded singleton changed identity");
    expect(test_ffmpeg_loaded(), "the modules did not come back");
}

/* ---------------------------------------------- T13.2 the frames are the ones baked */

static void t13_2_frame_pixels(Window* win)
{
    Video* video = video_scene(win, "video_av.mkv");
    if (!video) return;

    expect(video_width(video) == kVideoW, "the fixture is %d wide", video_width(video));
    expect(video_height(video) == kVideoH, "the fixture is %d tall", video_height(video));
    expect(video_duration_ms(video) == kVideoMs, "the fixture is %d ms long", video_duration_ms(video));
    expect(video_frame_delay_ms(video) == kFrameMs, "a frame lasts %d ms", video_frame_delay_ms(video));
    expect(video_playing(video), "autoplay did not start the video");

    expect(test_video_wait_frames(video, 1, 500), "not one frame was decoded");
    video_settle(win);
    expect_flat_frame(win, 0, "the first frame");

    for (int frame = 1; frame < kVideoFrames; ++frame) {
        advance_one_frame(video, win);
        expect_flat_frame(win, frame, "the frame the position reached");
    }
}

/* ------------------------------------------------ T13.3 seeking lands on the frame */

static void t13_3_seek_accuracy(Window* win)
{
    Video* video = video_scene(win, "video_av.mkv");
    if (!video) return;

    video_set_playing(video, false);
    video_settle(win);

    static const int targets[4] = { 700, 300, 900, 0 };
    for (int i = 0; i < 4; ++i) {
        video_seek(video, targets[i]);
        expect(test_video_wait_seek(video, targets[i], 500),
               "seeking to %d ms decoded nothing: %s", targets[i], video_error(video));
        video_settle(win);

        expect(video_position_ms(video) == targets[i], "the position after a seek to %d ms is %d ms",
               targets[i], video_position_ms(video));
        expect_flat_frame(win, targets[i] / kFrameMs, "the frame the seek selected");
    }

    /* A seek past the end clamps to the last frame. */
    video_seek(video, 99999);
    expect(test_video_wait_seek(video, kVideoMs, 500), "the seek past the end decoded nothing: %s",
           video_error(video));
    video_settle(win);
    expect(video_position_ms(video) == kVideoMs, "the seek past the end landed at %d ms",
           video_position_ms(video));
    expect_flat_frame(win, kVideoFrames - 1, "the frame after the seek past the end");
}

/* ------------------------------------------------ T13.4 the PCM is what the fixture has */

static void t13_4_audio_samples(Window* win)
{
    /* Without looping the sink sees exactly one pass of the audio track. */
    test_config_set_bool("loop-videos", false);

    long before = test_audio_sample_count();
    Video* video = video_scene(win, "video_av.mkv");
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
       it was set comes out at 50%. */
    video = video_scene_dry(win, "video_av.mkv");
    if (!video) return;
    video_set_volume(video, 50);
    expect(video_volume(video) == 50, "the volume is %d", video_volume(video));
    video_seek(video, 0);
    expect(test_video_wait_seek(video, 0, 500), "the restart after the seek decoded nothing");

    before = test_audio_sample_count();
    video_settle(win);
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
    expect(config()->loop_videos, "loop-videos is off by default");

    Video* video = video_scene(win, "video_noaudio.mkv");
    if (!video) return;

    for (int frame = 0; frame < kVideoFrames; ++frame) advance_one_frame(video, win);

    expect(video_playing(video), "the video stopped at the end although looping is on");
    expect(video_position_ms(video) == 0, "after the loop the position is %d ms",
           video_position_ms(video));
    expect(test_video_wait_seek(video, 0, 500), "the loop decoded nothing");
    video_settle(win);
    expect_flat_frame(win, 0, "the frame the loop returned to");

    /* Looping off: the last frame stays and playback stops. */
    test_config_set_bool("loop-videos", false);
    video = video_scene(win, "video_noaudio.mkv");
    if (!video) return;

    for (int frame = 0; frame < kVideoFrames; ++frame) advance_one_frame(video, win);

    expect(!video_playing(video), "the video keeps playing past the end without looping");
    expect(video_position_ms(video) == kVideoMs, "the position at the end is %d ms",
           video_position_ms(video));
    expect_flat_frame(win, kVideoFrames - 1, "the last frame of the file");
}

/* ------------------------------------------------ T13.6 the buffers stay short */

static void t13_6_streaming_bound(Window* win)
{
    Video* video = video_scene(win, "video_long.mkv");
    if (!video) return;

    int ahead  = test_video_decode_ahead_ms(video);
    int delay  = video_frame_delay_ms(video);
    expect(delay == kFrameMs, "the long fixture runs at %d ms per frame", delay);
    expect(video_duration_ms(video) == 60000, "the long fixture is %d ms long",
           video_duration_ms(video));

    /* Never more than the lookahead plus the frame on screen. */
    int frame_bound = ahead / delay + 2;
    /* Never more than the lookahead plus one audio packet: the decoder fills
       whole packets. */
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
    expect(!video_eof(video), "the whole 60 second fixture was read into memory");
    expect(test_video_decoded_ms(video) <= 12000 + ahead + delay,
           "the decoder ran ahead to %d ms at position %d ms",
           test_video_decoded_ms(video), video_position_ms(video));
    expect(peak_frames <= frame_bound, "the decoder peaked at %d frames", peak_frames);
    expect(peak_pcm <= pcm_bound, "the audio peaked at %d samples", peak_pcm);
}

/* ---------------------------------------------- T13.7 an undecodable stream */

static void t13_7_unsupported_codec(Window* win)
{
    /* FFmpeg's own message is expected here, so it is collected instead of
       printed; everything else keeps printing. */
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
    long before = test_audio_sample_count();
    test_config_set_bool("loop-videos", false);   /* so the run has an end */

    Video* video = video_scene(win, "video_noaudio.mkv");
    if (!video) return;

    expect(!video_has_audio(video), "a silent fixture reports an audio stream");
    play_to_end(video, win);

    expect(test_audio_sample_count() == before, "the silent fixture fed %ld samples to the sink",
           test_audio_sample_count() - before);
    expect(test_video_pcm_samples(video) == 0, "the silent fixture buffered %d audio samples",
           test_video_pcm_samples(video));
    expect(video_eof(video), "the silent fixture never reached the end");
    expect(!video_playing(video), "the silent fixture is still playing");
    expect(video_frame_delay_ms(video) == kFrameMs, "the silent fixture runs at %d ms per frame",
           video_frame_delay_ms(video));
}

/* ---------------------------------------------- T13.9 pause stops the frames */

static void t13_9_pause_stops_playback(Window* win)
{
    Video* video = video_scene(win, "video_noaudio.mkv");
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
    /* Wide enough that the whole control band fits. */
    Video* video = video_scene_dry(win, "video_av.mkv");
    if (!video) return;
    window_set_size(win, 900, 400);
    video_settle(win);

    expect(ui_bar_is_visible(window_bar(win)), "a playing video has no control bar");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME),
           "a video with audio has no volume control");

    video = video_scene_dry(win, "video_noaudio.mkv");
    if (!video) return;
    video_settle(win);
    expect(ui_bar_is_visible(window_bar(win)), "a silent video has no control bar");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME),
           "a video without audio shows a volume control");

    char* path = fixture_path("seed8.png");
    test_render_load(window_render(win), path);
    free(path);
    video_settle(win);
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME),
           "a still image shows a volume control");
}

/* ------------------ T13.11 the backdrop follows the view, not the frames */

/* Pixels where two captures of the same viewport disagree. */
static int frame_differences(const Frame* a, const Frame* b)
{
    if (!a || !b || a->w != b->w || a->h != b->h) return -1;
    int diff = 0;
    for (int i = 0; i < a->w * a->h; ++i)
        if (memcmp(a->bgra + (size_t)i * 4, b->bgra + (size_t)i * 4, 4) != 0) ++diff;
    return diff;
}

/* Pixels of the media area - the client area above the band - that lie outside the
   media rect and are not the given display colour. */
static int area_pixels_off_colour(const Frame* f, int band_top, int x0, int y0, int x1, int y1,
                                  int r, int g, int b)
{
    int off = 0;
    for (int y = 0; y < band_top; ++y)
        for (int x = 0; x < f->w; ++x) {
            if (x >= x0 && x < x1 && y >= y0 && y < y1) continue;
            int pr, pg, pb, pa;
            if (test_frame_px(f, x, y, &pr, &pg, &pb, &pa) &&
                (pr != r || pg != g || pb != b)) ++off;
        }
    return off;
}

static void t13_11_backdrop_tracks_view(Window* win)
{
    Video* video = video_scene(win, "video_noaudio.mkv");
    if (!video) return;
    video_set_playing(video, false);
    video_settle(win);

    Media* item = render_media(window_render(win));
    int x0, y0, x1, y1;
    test_media_display_rect(item, &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0, "no part of the video is on screen");

    test_config_set_colour("display-background", 0x11, 0x22, 0x33);
    video_settle(win);
    Frame* a = test_frame_capture(win, window_render(win));
    int band_top = ui_bar_composite_band(window_bar(win), a->w, a->h);
    if (band_top < 0) band_top = a->h;

    int off = area_pixels_off_colour(a, band_top, x0, y0, x1, y1, 0x11, 0x22, 0x33);
    expect(off == 0, "%d area pixels are not the display background", off);

    /* Nothing changed: the area keeps the backdrop it already has. */
    video_settle(win);
    Frame* b = test_frame_capture(win, window_render(win));
    int changed = frame_differences(a, b);
    expect(changed == 0, "compositing the same view again changed %d pixels", changed);
    test_frame_free(a);
    test_frame_free(b);

    /* A bar-colour change repaints the band with the view unchanged. */
    test_config_set_colour("bar-background", 0x77, 0x88, 0x99);
    video_settle(win);
    Frame* band = test_frame_capture(win, window_render(win));
    expect_region_is(band, 0, band_top, band->w - 1, band->h - 1, 0x77, 0x88, 0x99, 255,
                     "the band did not take the changed bar colour");
    test_frame_free(band);

    /* A display-background change repaints the area with the view unchanged. */
    test_config_set_colour("display-background", 0x44, 0x55, 0x66);
    video_settle(win);
    Frame* c = test_frame_capture(win, window_render(win));
    off = area_pixels_off_colour(c, band_top, x0, y0, x1, y1, 0x44, 0x55, 0x66);
    expect(off == 0, "the display-background change left %d area pixels on the old colour", off);

    /* A pan moves the rect: the area it vacated comes back to the background. */
    test_transform_set_mode(media_view(item), ZOOM_HUNDRED);
    transform_pan(media_view(item), 30, 20);
    video_settle(win);
    test_media_display_rect(item, &x0, &y0, &x1, &y1);
    Frame* d = test_frame_capture(win, window_render(win));
    off = area_pixels_off_colour(d, band_top, x0, y0, x1, y1, 0x44, 0x55, 0x66);
    expect(off == 0, "the panned view left %d area pixels of the previous frame", off);
    test_frame_free(d);

    /* Panning back reproduces the earlier picture exactly. */
    transform_pan(media_view(item), -30, -20);
    video_settle(win);
    Frame* e = test_frame_capture(win, window_render(win));
    changed = frame_differences(c, e);
    expect(changed == 0, "panning back changed %d pixels", changed);
    test_frame_free(c);
    test_frame_free(e);

    config_reset();
}

/* ------------- T13.12 a video panned above the top edge scales its visible rows */

enum { kBandRows = 8 };   /* video_bands.mkv: three eight-row bands of flat grey */

/* Index of the first pixel of the region that is not within `tol` of (r,g,b), -1 if
   the whole region matches. */
static int region_off_colour(const Frame* f, int x0, int y0, int x1, int y1,
                             int r, int g, int b, int tol)
{
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            int pr, pg, pb, pa;
            if (!test_frame_px(f, x, y, &pr, &pg, &pb, &pa)) return -2;
            if (abs(pr - r) > tol || abs(pg - g) > tol || abs(pb - b) > tol)
                return y * (x1 - x0 + 1) + x;
        }
    }
    return -1;
}

static void t13_12_pan_above_top_edge(Window* win)
{
    Video* video = video_scene_dry(win, "video_bands.mkv");
    if (!video) return;
    video_set_playing(video, false);

    Media* item = render_media(window_render(win));
    Transform* view = media_view(item);

    /* At 100% the frame shows three flat stripes; the chroma of grey is neutral, so
       each stripe is the band's own value give or take the yuv round trip. */
    test_transform_set_mode(view, ZOOM_HUNDRED);
    video_settle(win);

    int x0, y0, x1, y1;
    test_media_display_rect(item, &x0, &y0, &x1, &y1);

    int bottom_band = kVideoH / kBandRows - 1;
    int br, bg, bb;
    fixture_band_colour(0, bottom_band, &br, &bg, &bb);

    Frame* f = test_frame_capture(win, window_render(win));
    int off = region_off_colour(f, x0, y0 + bottom_band * kBandRows, x1 - 1, y1 - 1, br, bg, bb, 2);
    expect(off < 0, "the bottom band of the video is not its flat colour (pixel %d)", off);

    /* The colour the app renders for that band, taken as the reference for the pans. */
    int ar, ag, ab, aa;
    if (test_frame_px(f, x0 + 1, y1 - 1, &ar, &ag, &ab, &aa)) { br = ar; bg = ag; bb = ab; }
    test_frame_free(f);

    /* 100x: the frame is far taller than the media area, so panning up moves its
       top edge out of the area while only the bottom band stays visible. */
    transform_zoom_ratio(view, 100, 1);

    int views = 0;
    for (int pan = 0; pan >= -120; --pan) {
        transform_pan(view, 0, pan);
        video_settle(win);

        MediaRect rect;
        transform_rect(view, &rect);
        if (rect.y0 >= 0) continue;

        /* Rows of the frame the composite reads: the bottom band only. */
        int sy0 = (int)((long long)(0 - rect.y0) * kVideoH / rect.dh);
        if (sy0 < bottom_band * kBandRows || sy0 >= kVideoH) continue;

        test_media_display_rect(item, &x0, &y0, &x1, &y1);
        if (x1 - x0 < 8 || y1 - y0 < 8) continue;

        f = test_frame_capture(win, window_render(win));
        off = region_off_colour(f, x0, y0, x1 - 1, y1 - 1, br, bg, bb, 2);
        expect(off < 0, "the frame panned up past the top edge (first source row %d) "
                        "shows the wrong colour at pixel %d", sy0, off);
        test_frame_free(f);
        ++views;
    }

    expect(views >= 3, "the sweep clipped the top edge in only %d views", views);
}

/* ---------------- T13.13 a video frame leaves the backdrop beside its rect */

enum { kTintW = 8, kTintH = 6 };
enum { kTintR = 0xFF, kTintG = 0x00, kTintB = 0xFF };

static void t13_13_a_frame_leaves_the_backdrop(Window* win)
{
    Video* video = video_scene_dry(win, "video_noaudio.mkv");
    if (!video) return;

    Render* r = window_render(win);
    Media* item = render_media(r);

    test_transform_set_mode(media_view(item), ZOOM_FIT);
    test_config_set_colour("display-background", 0x11, 0x22, 0x33);
    video_settle(win);

    int x0, y0, x1, y1;
    test_media_display_rect(item, &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0 && x0 > kTintW,
           "the video leaves no background beside its rect to tint (rect %d,%d..%d,%d)",
           x0, y0, x1, y1);

    /* Mark the background beside the rect by hand. */
    test_frame_paint(r, 0, 0, kTintW, kTintH, kTintR, kTintG, kTintB);

    /* A frame advance paints inside the rect only: the mark is still there. */
    video_set_playing(video, true);
    advance_one_frame(video, win);
    Frame* f = test_frame_capture(win, r);
    expect_region_is(f, 0, 0, kTintW - 1, kTintH - 1, kTintR, kTintG, kTintB, 255,
                     "the frame composite repainted the backdrop beside the media rect");
    test_frame_free(f);

    /* A pan moves the rect: the backdrop is painted again and the mark is gone. */
    transform_pan(media_view(item), 40, 0);
    video_settle(win);
    f = test_frame_capture(win, r);
    expect_region_is(f, 0, 0, kTintW - 1, kTintH - 1, 0x11, 0x22, 0x33, 255,
                     "the pan did not repaint the backdrop beside the media rect");
    test_frame_free(f);

    config_reset();
}

/* ---------------- T13.14 a click past the 16-bit thumb field seeks there ---- */

/* WM_HSCROLL carries the thumb position in the high word of wParam: 16 bits.
   A thumb beyond 65535 comes back truncated, so the seek has to read the
   position the track bar itself holds. */
enum { kWideFrames = 1000, kWideFrameMs = 100, kWideMs = 1000 * 100 };

static void seek_bar_click(Window* win, int percent)
{
    HWND seek = ui_bar_control(window_bar(win), SLOT_SEEK);
    int bx, by, bw, bh;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_SEEK, &bx, &by, &bw, &bh),
           "the seek bar has no geometry");
    SendMessageW(seek, TBM_SETPOS, TRUE, (LPARAM)0);
    SendMessageW(seek, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(bw * percent / 100, bh / 2));
    test_input_pump(win);
}

static void t13_14_seek_bar_beyond_16_bits(Window* win)
{
    Video* video = video_scene_dry(win, "video_100s.mkv");
    if (!video) return;

    window_set_size(win, 900, 300);
    video_set_playing(video, false);
    video_settle(win);

    expect(video_duration_ms(video) == kWideMs, "the 100 second fixture reports %d ms",
           video_duration_ms(video));

    HWND seek = ui_bar_control(window_bar(win), SLOT_SEEK);
    expect(seek != NULL, "the video has no seek control");
    if (!seek) return;
    expect((int)SendMessageW(seek, TBM_GETRANGEMAX, 0, 0) == kWideMs,
           "the seek bar spans 0..%d, not 0..%d", (int)SendMessageW(seek, TBM_GETRANGEMAX, 0, 0), kWideMs);

    static const int percent[] = { 20, 90, 50, 100 };
    for (int i = 0; i < (int)countof(percent); ++i) {
        seek_bar_click(win, percent[i]);

        int thumb = (int)SendMessageW(seek, TBM_GETPOS, 0, 0);
        expect(thumb > 0, "the click at %d%% left the thumb at %d", percent[i], thumb);
        /* The clicks at 90% and 100% put the thumb beyond the 16-bit thumb field. */
        if (percent[i] >= 90)
            expect(thumb > 65535, "clicking at %d%% of the bar left the thumb at %d ms",
                   percent[i], thumb);
        expect(video_position_ms(video) == thumb, "the thumb at %d ms seeked to %d ms",
               thumb, video_position_ms(video));

        /* The seek lands on the first frame at or after the thumb position. */
        expect(test_video_wait_seek(video, thumb, 900), "the seek to %d ms never landed", thumb);
        video_settle(win);
        expect(test_ui_bar_seek_position(window_bar(win)) == thumb,
               "the bar's own position is %d, the thumb is at %d",
               test_ui_bar_seek_position(window_bar(win)), thumb);

        int frame = (thumb + kWideFrameMs - 1) / kWideFrameMs;
        if (frame >= kWideFrames) frame = kWideFrames - 1;
        expect_flat_frame(win, frame, "the frame the seek bar selected");
    }
}

/* ---------------- T13.15 comma and period step a video one frame at a time -- */

/* A key press, the frame it asked for decoded, and the UI thread taking it: no
   render_poll here - a paused video has no frame boundary, so the picture can
   only change through the nudge the decoder posts. */
static void step_key(Window* win, Video* video, int vk)
{
    test_ui_send_key(win, vk);
    expect(test_video_wait_seek(video, video_position_ms(video), 900),
           "the stepped position never landed a frame");
    test_input_pump(win);
}

static void t13_15_frame_step(Window* win)
{
    Video* video = video_scene_dry(win, "video10.mkv");
    if (!video) return;

    window_set_size(win, 500, 300);
    video_set_playing(video, false);
    video_seek(video, 5 * kFrameMs);
    expect(test_video_wait_seek(video, 5 * kFrameMs, 900), "the start position never landed");
    test_input_pump(win);
    expect_flat_frame(win, 5, "the frame the video was parked on");

    for (int frame = 6; frame <= kVideoFrames - 1; ++frame) {
        step_key(win, video, VK_OEM_PERIOD);
        expect(video_position_ms(video) == frame * kFrameMs,
               "next frame moved the position to %d ms", video_position_ms(video));
        expect_flat_frame(win, frame, "the frame next frame showed");
    }

    /* Past the last frame the position stops at the end of the file. */
    step_key(win, video, VK_OEM_PERIOD);
    expect(video_position_ms(video) == kVideoMs, "stepping past the end moved to %d ms",
           video_position_ms(video));

    for (int frame = kVideoFrames - 1; frame >= 0; --frame) {
        step_key(win, video, VK_OEM_COMMA);
        expect(video_position_ms(video) == frame * kFrameMs,
               "previous frame moved the position to %d ms", video_position_ms(video));
        expect_flat_frame(win, frame, "the frame previous frame showed");
    }

    step_key(win, video, VK_OEM_COMMA);
    expect(video_position_ms(video) == 0, "stepping before the start moved to %d ms",
           video_position_ms(video));
    expect_flat_frame(win, 0, "the first frame");
}

/* ------------- T13.16 the volume control belongs to the media on screen ------ */

/* Put a fixture on screen and repaint: the bar's controls reflect it. */
static void show_media(Window* win, const char* fixture)
{
    char* path = fixture_path(fixture);
    bool ok = test_render_load(window_render(win), path);
    free(path);
    expect(ok, "%s could not be loaded: %s", fixture,
           media_error_text(render_media(window_render(win))));

    /* Wide enough for the whole control band, so nothing is dropped for space. */
    window_set_size(win, 900, 400);
    render_poll(window_render(win));
    ui_invalidate(window_render(win));
    test_input_pump(win);
}

/* The audio of a video does not outlive it: replacing the item takes the volume
   control with it, and a later item with sound brings it back. */
static void t13_16_volume_follows_the_media(Window* win)
{
    config_set("control-bar-visibility", "always");

    show_media(win, "video_av.mkv");
    expect(ui_bar_has_audio(window_bar(win)), "the bar does not know the video has audio");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME), "the volume control is missing");

    show_media(win, "seed8.png");
    expect(!ui_bar_has_audio(window_bar(win)), "a still image keeps the audio of the video it replaced");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME),
           "the volume control stayed after the video left the screen");

    show_media(win, "anim4.gif");
    expect(!ui_bar_has_audio(window_bar(win)), "an animation keeps the audio of the video it replaced");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME),
           "the volume control stayed for the animation");

    show_media(win, "video_av.mkv");
    expect(ui_bar_has_audio(window_bar(win)), "the sound of the returned video is unknown");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME),
           "the volume control did not come back with the audio");
}

/* --------- T13.17 every container the registry routes to FFmpeg decodes ------ */

/* One real file per container family the format table knows: each is opened,
   comes to rest and publishes its geometry. */
static void t13_17_containers_route_to_ffmpeg(Window* win)
{
    static const struct { const char* name; MediaFormat want; } containers[] = {
        { "container.webm", FMT_MKV },
        { "container.m4v",  FMT_MP4 },
        { "container.wmv",  FMT_ASF },
        { "container.mpg",  FMT_MPEG },
        { "container.m2ts", FMT_MPEGTS },
        { "container.ts",   FMT_MPEGTS },
        { "container.ogv",  FMT_OGG },
        { "container.webp", FMT_WEBP }
    };

    for (size_t i = 0; i < countof(containers); ++i) {
        Video* video = video_scene_dry(win, containers[i].name);
        if (!video) continue;

        expect(video_width(video) == kVideoW && video_height(video) == kVideoH,
               "%s reports %dx%d, the fixture is %dx%d", containers[i].name,
               video_width(video), video_height(video), kVideoW, kVideoH);
        expect(test_video_wait_frames(video, 1, 900),
               "%s decoded no frame: %s", containers[i].name, video_error(video));
    }
}

/* ------------- T13.18 a frame step pauses a playing video ------------------- */

/* The step is a manual move: playback stops with it, so the frame it asked for
   is the one the nudge paints and no frame boundary follows. */
static void t13_18_step_pauses_playing(Window* win)
{
    Video* video = video_scene_dry(win, "video10.mkv");
    if (!video) return;

    window_set_size(win, 500, 300);
    expect(video_playing(video), "autoplay did not start the video");

    test_ui_send_key(win, VK_OEM_PERIOD);          /* next frame */
    expect(!video_playing(video), "the frame step left the video playing");
    expect(!ui_bar_playing(window_bar(win)), "the band still says the video is playing");
    expect(video_position_ms(video) == kFrameMs, "the step moved to %d ms",
           video_position_ms(video));
    expect(test_video_wait_seek(video, kFrameMs, 900), "the stepped frame never landed");
    test_input_pump(win);
    expect_flat_frame(win, 1, "the frame the step of a playing video showed");

    /* A step of an already paused video changes nothing but the position. */
    test_ui_send_key(win, VK_OEM_COMMA);           /* previous frame */
    expect(!video_playing(video), "stepping a paused video started playback");
    expect(video_position_ms(video) == 0, "the step back moved to %d ms",
           video_position_ms(video));
    expect(test_video_wait_seek(video, 0, 900), "the stepped frame never landed");
    test_input_pump(win);
    expect_flat_frame(win, 0, "the frame the step back showed");
}

/* ------------- T13.19 a decoding video keeps the picture it replaced --------- */

/* The media area: the client rect above the control band. */
static void video_media_area(Window* win, int* w, int* bottom)
{
    int h;
    window_get_client_size(win, w, &h);
    *bottom = h - ui_bar_height(window_bar(win));
}

/* The cell the centred "Loading..." text occupies in that area. */
static bool loading_cell(Window* win, int area_w, int area_h, int* x, int* y)
{
    static const wchar_t text[] = L"Loading...";
    SIZE ext;
    HDC dc = CreateCompatibleDC(NULL);

    *x = 0; *y = 0;
    if (!dc) return false;
    SelectObject(dc, render_text_font(window_render(win)));
    bool ok = GetTextExtentPoint32W(dc, text, (int)wcslen(text), &ext);
    DeleteDC(dc);
    if (!ok) return false;
    *x = (area_w - ext.cx) / 2;
    *y = (area_h - ext.cy) / 2;
    return true;
}

static int text_ink(const Frame* f, int x0, int y0, int x1, int y1)
{
    const Config* c = config();
    int count = 0;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            int r, g, b, a;
            if (test_frame_px(f, x, y, &r, &g, &b, &a) &&
                abs(r - c->text_fg[0]) <= 6 && abs(g - c->text_fg[1]) <= 6 &&
                abs(b - c->text_fg[2]) <= 6) ++count;
        }
    return count;
}

/* The container stage carries numbers, not pixels: the pane keeps painting the
   item before it, the loading text appears over that picture, and the first
   decoded frame takes the pane. */
static void t13_19_a_decoding_video_keeps_the_picture(Window* win)
{
    Render* r = window_render(win);
    config_set("video-decode-ahead", "60000");   /* the whole fixture decodes */

    char* picture = fixture_path("seed64.png");
    char* video   = fixture_path("video_big.mkv");

    window_set_size(win, 800, 600);
    expect(test_render_load(r, picture), "seed64.png never came up: %s", util_last_error());
    ui_invalidate(r);
    Media* held = render_media(r);
    expect(held != NULL && media_has_pixels(held), "the picture is not on screen");

    render_show(r, video);
    Media* item   = split_side_a(render_split(r));
    LoaderThread* loader = media_loader(item);
    expect(item != NULL, "the video produced no item: %s", util_last_error());
    expect(loader != NULL, "the video item has no loader: %s", util_last_error());
    if (!item || !loader) { free(picture); free(video); return; }

    /* Nothing of the video has reached the screen yet, so the pane still shows
       the picture it replaced and names the file it is working on. */
    expect(!media_item_present(item), "the video counts as shown with no frame and no thumbnail");
    expect(render_media(r) == held, "the pane dropped the picture the video replaced");
    expect(strcmp(test_render_status_text(r), "video_big.mkv") == 0,
           "the empty media area reads \"%s\"", test_render_status_text(r));

    Frame* before = test_frame_capture(win, r);

    /* The decode passes the overlay mark: the text is painted over the picture. */
    expect(test_loader_wait_overlay(loader, 2000), "the video decode never armed the loading text");
    expect(media_overlay_wanted(item), "the loading text is not wanted for the decoding video");
    ui_invalidate(r);
    Frame* during = test_frame_capture(win, r);

    int area_w = 0, area_h = 0, cx = 0, cy = 0;
    video_media_area(win, &area_w, &area_h);
    expect(loading_cell(win, area_w, area_h, &cx, &cy), "the loading text cannot be measured");
    expect(render_media(r) == held, "the picture was dropped before the video had a frame");
    expect(text_ink(during, cx, cy, cx + 100, cy + 40) > text_ink(before, cx, cy, cx + 100, cy + 40),
           "no loading text appeared over the picture");

    /* The first frame lands: it is the media, the backdrop is let go, the text is gone. */
    expect(test_loader_wait_terminal(loader, 8000), "the video decode never came to rest");
    render_poll(r);
    ui_invalidate(r);
    expect(media_item_present(item), "the video with a frame on screen is not counted as shown");
    expect(render_media(r) == item, "the pane still shows the picture the video replaced");
    expect(!media_overlay_wanted(item), "the loading text stayed once the video is on screen");
    expect_flat_frame(win, 0, "the first frame of the video");

    test_frame_free(before);
    test_frame_free(during);
    config_set("video-decode-ahead", "250");
    free(picture);
    free(video);
}

/* ------------- T13.20 the seek keys jump by the configured step ------------ */

/* 'l' moves forward seek-step-seconds, 'j' back; a jump past either end of the
   run stops at that end. The step is a config value, not a constant. */
static void t13_20_seek_keys_jump(Window* win)
{
    Video* video = video_scene(win, "video_100s.mkv");
    if (!video) return;

    /* Playback is stopped, so every position read below is exact. */
    video_set_playing(video, false);
    video_settle(win);

    const int total = video_duration_ms(video);
    int back_before    = test_input_command_exec_count(CMD_SEEK_BACK);
    int forward_before = test_input_command_exec_count(CMD_SEEK_FORWARD);

    test_ui_send_key(win, 'L');
    expect(test_video_wait_seek(video, 10000, 900), "the forward seek decoded nothing: %s",
           video_error(video));
    expect(video_position_ms(video) == 10000, "the ten-second forward seek landed at %d ms",
           video_position_ms(video));
    video_settle(win);
    expect(test_ui_bar_seek_position(window_bar(win)) == 10000,
           "the seek bar reads %d after the forward jump",
           test_ui_bar_seek_position(window_bar(win)));
    expect_flat_frame(win, 100, "the frame the forward seek selected");

    test_ui_send_key(win, 'J');
    expect(test_video_wait_frames(video, 1, 900), "the seek back decoded nothing: %s",
           video_error(video));
    expect(video_position_ms(video) == 0, "the seek back landed at %d ms",
           video_position_ms(video));
    video_settle(win);
    expect_flat_frame(win, 0, "the frame the seek back selected");

    /* A smaller step: the position moves by exactly what the config says. */
    config_set("seek-step-seconds", "2.5");
    test_ui_send_key(win, 'L');
    expect(video_position_ms(video) == 2500, "the 2.5-second step landed at %d ms",
           video_position_ms(video));

    /* A step past the end of the run clamps to its last millisecond. */
    config_set("seek-step-seconds", "3600");
    test_ui_send_key(win, 'L');
    expect(video_position_ms(video) == total, "the jump past the end landed at %d of %d ms",
           video_position_ms(video), total);

    config_set("seek-step-seconds", "10");
    expect(test_input_command_exec_count(CMD_SEEK_BACK)    == back_before + 1,
           "the 'j' key ran %d seek-back commands",
           test_input_command_exec_count(CMD_SEEK_BACK) - back_before);
    expect(test_input_command_exec_count(CMD_SEEK_FORWARD) == forward_before + 3,
           "the 'l' key ran %d seek-forward commands",
           test_input_command_exec_count(CMD_SEEK_FORWARD) - forward_before);
}

/* -------------------------------------- T13.21 an FFmpeg module is not beside the exe */

/* The five modules are moved aside for the duration of the test: the loader has no
   decoder to build, so the stage it publishes carries LoadLibrary's reason. */
static void t13_21_ffmpeg_dll_missing(Window* win)
{
    char* dir     = heap_module_dir();
    char* dll     = heap_join_path(dir, "avutil-61.dll");
    char* hidden  = heap_join_path(dir, "avutil-61.dll.selftest-hidden");
    free(dir);

    ffmpeg_shutdown();
    expect(!test_ffmpeg_loaded(), "the modules were still bound when the test started");

    wchar_t* from = wide_from_utf8(dll);
    wchar_t* to   = wide_from_utf8(hidden);
    bool moved = from && to && MoveFileW(from, to);
    free(from); free(to);
    char* why = win_error_text(GetLastError());
    expect(moved, "avutil-61.dll could not be moved aside (error %s)", why);
    free(why);
    if (!moved) { free(dll); free(hidden); return; }

    char* path = fixture_path("video10.mkv");
    test_render_load(window_render(win), path);
    free(path);

    Media* item = render_media(window_render(win));
    expect(test_media_wait_loaded(item, 900), "the decode never came to rest");

    const char* text = media_error_text(item);
    expect(strstr(text, "video10.mkv") != NULL, "the error names no file: \"%s\"", text);
    expect(strstr(text, "avutil-61.dll") != NULL, "the error names no module: \"%s\"", text);
    expect(strstr(text, "FFmpeg") != NULL, "the error says nothing about FFmpeg: \"%s\"", text);
    expect(!media_has_pixels(item), "a video with no decoder produced pixels");

    from = wide_from_utf8(hidden);
    to   = wide_from_utf8(dll);
    bool restored = from && to && MoveFileW(from, to);
    char* why_back = win_error_text(GetLastError());
    expect(restored, "avutil-61.dll could not be put back (error %s)", why_back);
    free(why_back);
    free(from); free(to);

    expect(ffmpeg_require() != NULL, "the modules did not bind again: %s", util_last_error());

    free(dll); free(hidden);
}

const Test phase13_video_tests[] = {    INTEGRATION_TEST("T13.1",  "FFmpeg is bound on the first video only",     t13_1_lazy_dll),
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
    INTEGRATION_TEST("T13.14", "a seek bar past the 16-bit thumb field keeps its position", t13_14_seek_bar_beyond_16_bits),
    INTEGRATION_TEST("T13.15", "the frame step keys move a video one frame at a time", t13_15_frame_step),
    INTEGRATION_TEST("T13.16", "the volume control belongs to the media on screen",    t13_16_volume_follows_the_media),
    INTEGRATION_TEST("T13.17", "every container routed to FFmpeg opens and publishes its geometry", t13_17_containers_route_to_ffmpeg),
    INTEGRATION_TEST("T13.18", "a frame step pauses a playing video",              t13_18_step_pauses_playing),
    INTEGRATION_TEST("T13.19", "a decoding video keeps the picture, then its first frame", t13_19_a_decoding_video_keeps_the_picture),
    INTEGRATION_TEST("T13.20", "the seek keys jump a video by the configured seconds", t13_20_seek_keys_jump),
    INTEGRATION_TEST("T13.21", "a video whose FFmpeg module is missing names it", t13_21_ffmpeg_dll_missing),
    TEST_TABLE_END
};
