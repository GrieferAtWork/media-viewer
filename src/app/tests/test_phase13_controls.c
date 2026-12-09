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
#include "../input.h"
#include "../loaderthread.h"
#include "../split.h"
#include "../ui_bar.h"
#include "../config.h"
#include "../stubs.h"
#include "../util.h"

/* --------------------------------------------------------------------------
   Phase 13, the controls around a video: the seek bar, the frame step and seek
   keys, the volume slot, the containers FFmpeg is routed to, the loading overlay
   and the modules beside the exe. doc/video.md.
   -------------------------------------------------------------------------- */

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
    Video* video = test_video_scene_dry(win, "video_100s.mkv");
    if (!video) return;

    window_set_size(win, 900, 300);
    video_set_playing(video, false);
    test_video_settle(win);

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
        test_video_settle(win);
        expect(test_ui_bar_seek_position(window_bar(win)) == thumb,
               "the bar's own position is %d, the thumb is at %d",
               test_ui_bar_seek_position(window_bar(win)), thumb);

        int frame = (thumb + kWideFrameMs - 1) / kWideFrameMs;
        if (frame >= kWideFrames) frame = kWideFrames - 1;
        test_expect_flat_frame(win, frame, "the frame the seek bar selected");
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
    Video* video = test_video_scene_dry(win, "video10.mkv");
    if (!video) return;

    window_set_size(win, 500, 300);
    video_set_playing(video, false);
    video_seek(video, 5 * kFrameMs);
    expect(test_video_wait_seek(video, 5 * kFrameMs, 900), "the start position never landed");
    test_input_pump(win);
    test_expect_flat_frame(win, 5, "the frame the video was parked on");

    for (int frame = 6; frame <= kVideoFrames - 1; ++frame) {
        step_key(win, video, VK_OEM_PERIOD);
        expect(video_position_ms(video) == frame * kFrameMs,
               "next frame moved the position to %d ms", video_position_ms(video));
        test_expect_flat_frame(win, frame, "the frame next frame showed");
    }

    /* Past the last frame the position stops at the end of the file. */
    step_key(win, video, VK_OEM_PERIOD);
    expect(video_position_ms(video) == kVideoMs, "stepping past the end moved to %d ms",
           video_position_ms(video));

    for (int frame = kVideoFrames - 1; frame >= 0; --frame) {
        step_key(win, video, VK_OEM_COMMA);
        expect(video_position_ms(video) == frame * kFrameMs,
               "previous frame moved the position to %d ms", video_position_ms(video));
        test_expect_flat_frame(win, frame, "the frame previous frame showed");
    }

    step_key(win, video, VK_OEM_COMMA);
    expect(video_position_ms(video) == 0, "stepping before the start moved to %d ms",
           video_position_ms(video));
    test_expect_flat_frame(win, 0, "the first frame");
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
        Video* video = test_video_scene_dry(win, containers[i].name);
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
    Video* video = test_video_scene_dry(win, "video10.mkv");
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
    test_expect_flat_frame(win, 1, "the frame the step of a playing video showed");

    /* A step of an already paused video changes nothing but the position. */
    test_ui_send_key(win, VK_OEM_COMMA);           /* previous frame */
    expect(!video_playing(video), "stepping a paused video started playback");
    expect(video_position_ms(video) == 0, "the step back moved to %d ms",
           video_position_ms(video));
    expect(test_video_wait_seek(video, 0, 900), "the stepped frame never landed");
    test_input_pump(win);
    test_expect_flat_frame(win, 0, "the frame the step back showed");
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
    gle_warnif(SelectObject(dc, render_text_font(window_render(win))) == HGDI_ERROR);
    bool ok = GetTextExtentPoint32W(dc, text, (int)wcslen(text), &ext);
    gle_warnif(!DeleteDC(dc));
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
    test_expect_flat_frame(win, 0, "the first frame of the video");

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
    Video* video = test_video_scene(win, "video_100s.mkv");
    if (!video) return;

    /* Playback is stopped, so every position read below is exact. */
    video_set_playing(video, false);
    test_video_settle(win);

    const int total = video_duration_ms(video);
    int back_before    = test_input_command_exec_count(win, CMD_SEEK_BACK);
    int forward_before = test_input_command_exec_count(win, CMD_SEEK_FORWARD);

    test_ui_send_key(win, 'L');
    expect(test_video_wait_seek(video, 10000, 900), "the forward seek decoded nothing: %s",
           video_error(video));
    expect(video_position_ms(video) == 10000, "the ten-second forward seek landed at %d ms",
           video_position_ms(video));
    test_video_settle(win);
    expect(test_ui_bar_seek_position(window_bar(win)) == 10000,
           "the seek bar reads %d after the forward jump",
           test_ui_bar_seek_position(window_bar(win)));
    test_expect_flat_frame(win, 100, "the frame the forward seek selected");

    test_ui_send_key(win, 'J');
    expect(test_video_wait_frames(video, 1, 900), "the seek back decoded nothing: %s",
           video_error(video));
    expect(video_position_ms(video) == 0, "the seek back landed at %d ms",
           video_position_ms(video));
    test_video_settle(win);
    test_expect_flat_frame(win, 0, "the frame the seek back selected");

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
    expect(test_input_command_exec_count(win, CMD_SEEK_BACK)    == back_before + 1,
           "the 'j' key ran %d seek-back commands",
           test_input_command_exec_count(win, CMD_SEEK_BACK) - back_before);
    expect(test_input_command_exec_count(win, CMD_SEEK_FORWARD) == forward_before + 3,
           "the 'l' key ran %d seek-forward commands",
           test_input_command_exec_count(win, CMD_SEEK_FORWARD) - forward_before);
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
const Test phase13_controls_tests[] = {    INTEGRATION_TEST("T13.14", "a seek bar past the 16-bit thumb field keeps its position", t13_14_seek_bar_beyond_16_bits),
    INTEGRATION_TEST("T13.15", "the frame step keys move a video one frame at a time", t13_15_frame_step),
    INTEGRATION_TEST("T13.16", "the volume control belongs to the media on screen",    t13_16_volume_follows_the_media),
    INTEGRATION_TEST("T13.17", "every container routed to FFmpeg opens and publishes its geometry", t13_17_containers_route_to_ffmpeg),
    INTEGRATION_TEST("T13.18", "a frame step pauses a playing video",                  t13_18_step_pauses_playing),
    INTEGRATION_TEST("T13.19", "a decoding video keeps the picture, then its first frame", t13_19_a_decoding_video_keeps_the_picture),
    INTEGRATION_TEST("T13.20", "the seek keys jump a video by the configured seconds", t13_20_seek_keys_jump),
    INTEGRATION_TEST("T13.21", "a video whose FFmpeg module is missing names it",      t13_21_ffmpeg_dll_missing),
    TEST_TABLE_END
};
