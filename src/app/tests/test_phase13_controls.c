#include "../application_windows.h"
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
#include "../anim.h"
#include "../dynlib/ffmpeg.h"
#include "../image.h"
#include "../input.h"
#include "../loaderthread.h"
#include "../split.h"
#include "../ui_bar.h"
#include "../config.h"
#include "../stubs.h"
#include "../util.h"

/* --------------------------------------------------------------------------
 * Phase 13, the controls around a video: the seek bar, the frame step and seek
 * keys, the volume slot, the containers FFmpeg is routed to, the loading overlay
 * and the modules beside the exe. doc/video.md.
 * -------------------------------------------------------------------------- */

/* ---------------- T13.14 a click past the 16-bit thumb field seeks there ---- */

/* WM_HSCROLL carries the thumb position in the high word of wParam: 16 bits.
 * A thumb beyond 65535 comes back truncated, so the seek has to read the
 * position the track bar itself holds. */
enum { kWideFrames = 1000, kWideFrameMs = 100, kWideMs = 1000 * 100 };

static void seek_bar_click(Window* win, int percent)
{
    HWND seek = ui_bar_control(window_bar(win), SLOT_SEEK);
    int bx, by, bw, bh;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_SEEK, &bx, &by, &bw, &bh),
           "the seek bar has no geometry");
    app_SendMessageW(test_app(), seek, TBM_SETPOS, TRUE, (LPARAM)0);
    app_SendMessageW(test_app(), seek, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(bw * percent / 100, bh / 2));
    test_input_pump(win);
}

static void t13_14_seek_bar_beyond_16_bits(Window* win)
{
    test_bar_on(win);
    require_fixture_video_100s_mkv();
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
    expect((int)app_SendMessageW(test_app(), seek, TBM_GETRANGEMAX, 0, 0) == kWideMs,
           "the seek bar spans 0..%d, not 0..%d", (int)app_SendMessageW(test_app(), seek, TBM_GETRANGEMAX, 0, 0), kWideMs);

    static const int percent[] = { 20, 90, 50, 100 };
    for (int i = 0; i < (int)countof(percent); ++i) {
        seek_bar_click(win, percent[i]);

        int thumb = (int)app_SendMessageW(test_app(), seek, TBM_GETPOS, 0, 0);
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
 * render_poll here - a paused video has no frame boundary, so the picture can
 * only change through the nudge the decoder posts. */
static void step_key(Window* win, Video* video, int vk)
{
    test_ui_send_key(win, vk);
    expect(test_video_wait_seek(video, video_position_ms(video), 900),
           "the stepped position never landed a frame");
    test_input_pump(win);
}

static void t13_15_frame_step(Window* win)
{
    require_fixture_video10_mkv();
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
 * control with it, and a later item with sound brings it back. */
static void t13_16_volume_follows_the_media(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_seed8_png();
    require_fixture_video_av_mkv();
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "always");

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
 * comes to rest and publishes its geometry. */
static void t13_17_containers_route_to_ffmpeg(Window* win)
{
    require_fixture_container_m2ts();
    require_fixture_container_m4v();
    require_fixture_container_mpg();
    require_fixture_container_ogv();
    require_fixture_container_ts();
    require_fixture_container_webm();
    require_fixture_container_wmv();
    static const struct { const char* name; MediaFormat want; } containers[] = {
        { "container.webm", FMT_MKV },
        { "container.m4v",  FMT_MP4 },
        { "container.wmv",  FMT_ASF },
        { "container.mpg",  FMT_MPEG },
        { "container.m2ts", FMT_MPEGTS },
        { "container.ts",   FMT_MPEGTS },
        { "container.ogv",  FMT_OGG }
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
 * is the one the nudge paints and no frame boundary follows. */
static void t13_18_step_pauses_playing(Window* win)
{
    require_fixture_video10_mkv();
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

/* The display area: the client rect beside the control band. */
static void video_display_area(Window* win, int* w, int* bottom)
{
    BarAreas areas;
    test_client_areas(win, &areas);
    *w = areas.display.right - areas.display.left;
    *bottom = areas.display.bottom;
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

/* The container stage carries numbers, not pixels: the pane keeps painting the

 * /* The container stage carries numbers, not pixels: the pane keeps painting the
 * item before it, the loading text appears over that picture, and the first
 * decoded frame takes the pane. */
static void t13_19_a_decoding_video_keeps_the_picture(Window* win)
{
    require_fixture_seed64_png();
    require_fixture_video_av_mkv();
    Config* cfg = window_config(win);
    Render* r = window_render(win);
    config_set(cfg, "video-decode-ahead", "60000");   /* the whole fixture decodes */

    char* picture = fixture_path("seed64.png");
    char* video   = fixture_path("video_av.mkv");

    window_set_size(win, 800, 600);
    expect(test_render_load(r, picture), "seed64.png never came up: %s", util_last_error());
    ui_invalidate(r);
    Media* held = render_media(r);
    expect(held != NULL && media_has_pixels(held), "the picture is not on screen");

    test_loader_hold_upcoming(true);   /* the decode stops at its first unit of work */
    render_show(r, video);
    Media* item   = split_side_a(render_split(r));
    LoaderThread* loader = media_loader(item);
    expect(item != NULL, "the video produced no item: %s", util_last_error());
    expect(loader != NULL, "the video item has no loader: %s", util_last_error());
    if (!item || !loader) { free(picture); free(video); return; }

    /* Nothing of the video has reached the screen yet, so the pane still shows
     * the picture it replaced and names the file it is working on. */
    expect(!media_item_present(item), "the video counts as shown with no frame and no thumbnail");
    expect(render_media(r) == held, "the pane dropped the picture the video replaced");
    expect(strcmp(test_render_status_text(r), "video_av.mkv") == 0,
           "the empty display area reads \"%s\"", test_render_status_text(r));

    Frame* before = test_frame_capture(win, r);

    /* The decode passes the overlay mark: the text is painted over the picture. */
    expect(test_loader_wait_overlay(loader, 2000), "the video decode never armed the loading text");
    expect(media_overlay_wanted(item), "the loading text is not wanted for the decoding video");
    ui_invalidate(r);
    Frame* during = test_frame_capture(win, r);

    int area_w = 0, area_h = 0, cx = 0, cy = 0;
    video_display_area(win, &area_w, &area_h);
    expect(loading_cell(win, area_w, area_h, &cx, &cy), "the loading text cannot be measured");
    expect(render_media(r) == held, "the picture was dropped before the video had a frame");
    expect_region_colour_count(during, cx, cy, cx + 100, cy + 40,
                               color_bgr_aspixel(app_config(test_app())->text_fg, 255),
                               6, 1, 1000000,
                               "no loading text appeared over the picture");

    /* The first frame lands: it is the media, the backdrop is let go, the text is gone. */
    test_loader_release(loader);
    expect(test_loader_wait_terminal(loader, 8000), "the video decode never came to rest");
    render_poll(r);
    ui_invalidate(r);
    expect(media_item_present(item), "the video with a frame on screen is not counted as shown");
    expect(render_media(r) == item, "the pane still shows the picture the video replaced");
    expect(!media_overlay_wanted(item), "the loading text stayed once the video is on screen");
    test_expect_flat_frame(win, 0, "the first frame of the video");

    test_frame_free(before);
    test_frame_free(during);
    config_set(cfg, "video-decode-ahead", "250");
    free(picture);
    free(video);
}

/* ------------- T13.20 the seek keys jump by the configured step ------------ */

/* 'l' moves forward seek-step-seconds, 'j' back; a jump past either end of the
 * run stops at that end. The step is a config value, not a constant. */
static void t13_20_seek_keys_jump(Window* win)
{
    require_fixture_video_100s_mkv();
    Config* cfg = window_config(win);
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
    config_set(cfg, "seek-step-seconds", "2.5");
    test_ui_send_key(win, 'L');
    expect(video_position_ms(video) == 2500, "the 2.5-second step landed at %d ms",
           video_position_ms(video));

    /* A step past the end of the run clamps to its last millisecond. */
    config_set(cfg, "seek-step-seconds", "3600");
    test_ui_send_key(win, 'L');
    expect(video_position_ms(video) == total, "the jump past the end landed at %d of %d ms",
           video_position_ms(video), total);

    config_set(cfg, "seek-step-seconds", "10");
    expect(test_input_command_exec_count(win, CMD_SEEK_BACK)    == back_before + 1,
           "the 'j' key ran %d seek-back commands",
           test_input_command_exec_count(win, CMD_SEEK_BACK) - back_before);
    expect(test_input_command_exec_count(win, CMD_SEEK_FORWARD) == forward_before + 3,
           "the 'l' key ran %d seek-forward commands",
           test_input_command_exec_count(win, CMD_SEEK_FORWARD) - forward_before);
}

/* ---------------- T13.38 one click on the seek bar seeks once ------------- */

/* The press that grabs the thumb reports TB_THUMBTRACK at the position the thumb
 * already holds. Seeking on it is a second seek for the same click: the grab and
 * the pointer's move each count as one. */
static void t13_38_track_click_seeks_once(Window* win)
{
    test_bar_on(win);
    require_fixture_anim4_gif();
    Frame* f = test_scene(win, "anim4.gif", 800, 300);

    HWND seek = ui_bar_control(window_bar(win), SLOT_SEEK);
    expect(seek != NULL, "an animation has no seek control");
    if (!seek) { test_frame_free(f); return; }

    int bx, by, bw, bh;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_SEEK, &bx, &by, &bw, &bh),
           "the seek bar has no geometry");

    Media* item = render_media(window_render(win));
    Anim*  anim = media_anim(item);
    expect(anim != NULL, "anim4.gif has no playback");
    if (!anim) { test_frame_free(f); return; }

    anim_set_playing(anim, false);
    test_input_pump(win);

    /* The thumb sits at the near end of the bar: frame 0. */
    app_SendMessageW(test_app(), seek, TBM_SETPOS, TRUE, (LPARAM)0);

    int seeks = test_media_seek_count(item);

    /* A press on the thumb: the grab reports frame 0, the pointer never moves. */
    RECT thumb;
    app_SendMessageW(test_app(), seek, TBM_GETTHUMBRECT, 0, (LPARAM)&thumb);
    int cx = thumb.left + (thumb.right - thumb.left) / 2;
    app_SendMessageW(test_app(), seek, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(cx, bh / 2));

    expect(test_media_seek_count(item) == seeks,
           "grabbing the thumb at frame 0 ran %d seeks", test_media_seek_count(item) - seeks);
    expect(test_anim_wait_quiet(anim, 2000), "the playback pump did not settle");
    expect(test_anim_frame_index(anim) == 0, "grabbing the thumb moved the run to frame %d",
           test_anim_frame_index(anim));

    /* A press on the bare track: the thumb jumps to the pointer, and that is the
     * only seek. */
    app_SendMessageW(test_app(), seek, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(bw * 3 / 4, bh / 2));

    int landed = (int)app_SendMessageW(test_app(), seek, TBM_GETPOS, 0, 0);
    expect(landed > 0, "the click at %d%% of the bar left the thumb at %d", 75, landed);
    expect(test_media_seek_count(item) == seeks + 1,
           "one click on the bar ran %d seeks", test_media_seek_count(item) - seeks);
    expect(test_anim_wait_quiet(anim, 2000), "the playback pump did not settle");
    expect(test_anim_frame_index(anim) == landed,
           "the click that put the thumb at %d left the run on frame %d", landed,
           test_anim_frame_index(anim));
    expect(!anim_playing(anim), "the drag of the thumb left the run playing");

    test_frame_free(f);
}

const Test phase13_controls_tests[] = {
    INTEGRATION_TEST("T13.14", "a seek bar past the 16-bit thumb field keeps its position", t13_14_seek_bar_beyond_16_bits),
    INTEGRATION_TEST("T13.15", "the frame step keys move a video one frame at a time", t13_15_frame_step),
    INTEGRATION_TEST("T13.16", "the volume control belongs to the media on screen",    t13_16_volume_follows_the_media),
    INTEGRATION_TEST("T13.17", "every container routed to FFmpeg opens and publishes its geometry", t13_17_containers_route_to_ffmpeg),
    INTEGRATION_TEST("T13.18", "a frame step pauses a playing video",                  t13_18_step_pauses_playing),
    INTEGRATION_TEST("T13.19", "a decoding video keeps the picture, then its first frame", t13_19_a_decoding_video_keeps_the_picture),
    INTEGRATION_TEST("T13.20", "the seek keys jump a video by the configured seconds", t13_20_seek_keys_jump),
    INTEGRATION_TEST("T13.38", "one click on the seek bar seeks the run once", t13_38_track_click_seeks_once),
    TEST_TABLE_END
};
