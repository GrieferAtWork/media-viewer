#include "../application_windows.h"
#include "../definc.h"
//

#include "test_phase8_anim.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_gif.h"
#include "fixtures_apng.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <commctrl.h>

#include "../anim.h"
#include "../config.h"
#include "../image.h"
#include "../loader.h"
#include "../media.h"
#include "../mediatype.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../util.h"
#include "../window.h"

/* --------------------------------------------------------------------------
 * Playback of the animation on screen: how a frame boundary moves the frame, what pause stops,
 * where a finite run ends, how many pixel buffers a streamed decode holds, how
 * the seek bar picks a frame and which controls animated media alone gets.

 * anim4.gif: four flat 8x8 frames, palette indices 17, 33, 51, 67, held
 * 100, 200, 300 and 400 ms, looping forever.
 * -------------------------------------------------------------------------- */

static const int kAnim4Delay[4] = { 100, 200, 300, 400 };
static const int kAnim4Color[4] = { 17, 33, 51, 67 };

/* The frame the pump reaches after one boundary of the current hold time. */
static const int kAnim4Next[4]  = { 1, 2, 3, 0 };

/* A capture taken after a frame move: the composite is up to date. */
static Frame* play_capture(Window* win)
{
    Render* r = window_render(win);
    render_poll(r);              /* the frame due at this boundary lands */
    ui_invalidate(r);
    return test_frame_capture(win, r);
}

/* The pump runs on the loader thread: a frame is on screen once it has settled.
 * The wait blocks on the pump's quiet event, never on a delay. */
static void play_settle(Window* win)
{
    expect(test_anim_wait_quiet(media_anim(render_media(window_render(win))), 2000),
           "the playback pump did not settle");
}

/* The media rectangle is one flat colour: the palette index `index`. */
static void expect_flat_on_screen(Window* win, const Frame* f, int index, const char* what)
{
    MediaRect r = test_display_rect(win);
    int er, eg, eb;
    fixture_gif_color(index, &er, &eg, &eb);
    expect_region_is(f, r.x0, r.y0, r.x1 - 1, r.y1 - 1, pixel_bgra_of(eb, eg, er, 255), "%s", what);
}

/* The colour the media background paints at a screen position: the solid
 * colour, or the checkerboard tile that position falls in. */
static color_bgr test_media_bg_at(Window* win, int screen_x, int screen_y)
{
    const Config* cfg = window_config(win);
    color_bgr base = cfg->media_bg;

    int tile = dpi_scale(cfg->checker_tile, window_dpi(win));
    if (cfg->media_bg_mode != MEDIA_BG_CHECKERBOARD || tile <= 0) return base;

    if (((screen_x / tile + screen_y / tile) & 1) == 0) return base;

    int b = color_bgr_getb(base) + 64 <= 255 ? color_bgr_getb(base) + 64
                                             : color_bgr_getb(base) - 64;
    int g = color_bgr_getg(base) + 64 <= 255 ? color_bgr_getg(base) + 64
                                             : color_bgr_getg(base) - 64;
    int r = color_bgr_getr(base) + 64 <= 255 ? color_bgr_getr(base) + 64
                                             : color_bgr_getr(base) - 64;
    return color_bgr_of(b, g, r);
}

/* ------------------------------------------------ T8.1 the frame count reaches
 * playback from the handler */

static void t8_1_frame_count(Window* win)
{
    require_fixture_anim4_gif();
    static const ApngFrameSpec six[6] = {
        { 0, 0, 6, 6,  1, 255, 20, 0, 0, 0 },
        { 0, 0, 6, 6,  9, 255, 20, 0, 0, 0 },
        { 0, 0, 6, 6, 17, 255, 20, 0, 0, 0 },
        { 0, 0, 6, 6, 25, 255, 20, 0, 0, 0 },
        { 0, 0, 6, 6, 33, 255, 20, 0, 0, 0 },
        { 0, 0, 6, 6, 41, 255, 20, 0, 0, 0 }
    };
    char* play6 = test_private_name("play6.png");   /* written by this test alone */
    expect(fixture_write_apng(play6, 6, 6, 0, six, 6, false),
           "the six-frame APNG could not be written");

    Frame* f = test_scene(win, play6, 400, 300);
    expect(media_is_animated(render_media(window_render(win))), "a six-frame APNG is not animated");
    expect(anim_active(media_anim(render_media(window_render(win)))), "playback did not take over the animation");
    expect(test_anim_frame_count(media_anim(render_media(window_render(win)))) == 6, "playback counts %d frames; the file has 6",
           test_anim_frame_count(media_anim(render_media(window_render(win)))));
    expect(test_media_frame_count(render_media(window_render(win))) == 6, "the media model counts %d frames", test_media_frame_count(render_media(window_render(win))));
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "frame %d is on screen at the start", test_anim_frame_index(media_anim(render_media(window_render(win)))));
    expect(test_ui_bar_seek_position(window_bar(win)) == 0, "the seek bar starts at %d", test_ui_bar_seek_position(window_bar(win)));
    test_frame_free(f);

    /* A streamed GIF: the count comes from walking the file at open. */
    f = test_scene(win, "anim4.gif", 400, 300);
    expect(test_anim_frame_count(media_anim(render_media(window_render(win)))) == 4, "the streamed GIF counts %d frames", test_anim_frame_count(media_anim(render_media(window_render(win)))));
    expect(test_anim_streaming(media_anim(render_media(window_render(win)))), "a seekable GIF is not streamed");
    test_frame_free(f);
    free(play6);
}

/* -------------------------------------- T8.2 the frame boundary drives frames */

static void t8_2_frame_boundaries(Window* win)
{
    require_fixture_anim4_gif();
    Frame* f = test_scene(win, "anim4.gif", 400, 300);
    expect(anim_playing(media_anim(render_media(window_render(win)))), "autoplay did not start playback");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "frame %d is on screen instead of frame 0",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));

    for (int i = 0; i < 4; ++i) {
        expect(test_anim_frame_delay(media_anim(render_media(window_render(win)))) == kAnim4Delay[i], "frame %d is held %d ms",
               i, test_anim_frame_delay(media_anim(render_media(window_render(win)))));
        expect(anim_frame_delay_ms(media_anim(render_media(window_render(win)))) == kAnim4Delay[i],
               "the UI thread is told frame %d is held %d ms", i,
               anim_frame_delay_ms(media_anim(render_media(window_render(win)))));

        anim_tick(media_anim(render_media(window_render(win))), kAnim4Delay[i]);
        play_settle(win);
        expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == kAnim4Next[i],
               "a %d ms boundary at frame %d landed on frame %d", kAnim4Delay[i], i,
               test_anim_frame_index(media_anim(render_media(window_render(win)))));

        Frame* g = play_capture(win);
        expect_flat_on_screen(win, g, kAnim4Color[kAnim4Next[i]], "the frame the boundary reached");
        test_frame_free(g);
    }

    /* Ticks shorter than the hold time accumulate before they move a frame. */
    anim_tick(media_anim(render_media(window_render(win))), 50);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "a 50 ms tick moved the frame to %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));
    anim_tick(media_anim(render_media(window_render(win))), 50);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 1, "the two accumulated ticks landed on frame %d",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));

    test_frame_free(f);
}

/* ----------------------------------------- T8.3 pause stops the frames */

static void t8_3_pause_stops_the_frames(Window* win)
{
    test_bar_on(win);
    require_fixture_anim4_gif();
    Frame* f = test_scene(win, "anim4.gif", 400, 300);
    expect(anim_playing(media_anim(render_media(window_render(win)))), "the animation is not running to pause");

    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PLAYPAUSE)),
           "the Play/Pause control could not be clicked");
    play_settle(win);
    expect(!anim_playing(media_anim(render_media(window_render(win)))), "the animation still reports itself as playing");
    expect(!anim_playing(media_anim(render_media(window_render(win)))), "pause left playback running");
    expect(ui_bar_playing(window_bar(win)) == false, "the band still says the media is playing");

    int before = test_anim_frame_index(media_anim(render_media(window_render(win))));
    Frame* a = play_capture(win);
    Frame* b = play_capture(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == before, "the paused animation moved to frame %d",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));
    MediaRect r = test_display_rect(win);
    expect_region_like(a, r.x0, r.y0, r.x1 - 1, r.y1 - 1, b, r.x0, r.y0, 0,
                       "the paused capture changed the picture");
    test_frame_free(a);
    test_frame_free(b);

    /* Play starts playback again. */
    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PLAYPAUSE)),
           "the Play control could not be clicked");
    expect(anim_playing(media_anim(render_media(window_render(win)))), "Play did not restart playback");
    anim_tick(media_anim(render_media(window_render(win))), 100);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 1, "the restarted run is at frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));

    test_frame_free(f);
}

/* --------------------------------------------- T8.4 looping and its end */

static void t8_4_loop_and_no_loop(Window* win)
{
    test_bar_on(win);
    require_fixture_anim4_gif();
    require_fixture_anim_loop3_gif();
    require_fixture_anim_once_gif();
    Config* cfg = window_config(win);
    /* anim_once.gif: two frames, 250 ms each, no Netscape extension. */
    test_config_set_bool(cfg, "loop_animations", false);
    Frame* f = test_scene(win, "anim_once.gif", 400, 300);
    expect(test_anim_frame_count(media_anim(render_media(window_render(win)))) == 2, "anim_once.gif has %d frames", test_anim_frame_count(media_anim(render_media(window_render(win)))));

    anim_tick(media_anim(render_media(window_render(win))), 250);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 1, "the first tick landed on frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));
    anim_tick(media_anim(render_media(window_render(win))), 250);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 1, "with looping off the run wrapped to frame %d",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));
    expect(!anim_playing(media_anim(render_media(window_render(win)))), "a finished run still reports itself as playing");
    expect(!anim_playing(media_anim(render_media(window_render(win)))), "a finished run is still playing");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 1, "the finished animation moved to frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));

    Frame* g = play_capture(win);
    expect_flat_on_screen(win, g, 33, "the last frame of a finished run");
    test_frame_free(g);

    /* Pressing Play starts the run over from frame 0. */
    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PLAYPAUSE)),
           "Play could not be clicked after the run ended");
    expect(anim_playing(media_anim(render_media(window_render(win)))), "Play did not restart playback");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "Play restarted at frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));
    test_frame_free(f);

    /* A declared number of passes plays exactly that many and stops. */
    test_config_set_bool(cfg, "loop_animations", true);
    f = test_scene(win, "anim_loop3.gif", 400, 300);     /* 3 frames, 100 ms, loops 3 */
    expect(test_media_loops(render_media(window_render(win))) == 3, "anim_loop3.gif declares %d loops", test_media_loops(render_media(window_render(win))));
    for (int i = 0; i < 9; ++i) anim_tick(media_anim(render_media(window_render(win))), 100);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 2, "three passes of three frames end on frame %d",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));
    expect(!anim_playing(media_anim(render_media(window_render(win)))) && !anim_playing(media_anim(render_media(window_render(win)))), "the third pass did not stop playback");
    test_frame_free(f);

    /* A file with no loop limit never finishes. */
    f = test_scene(win, "anim4.gif", 400, 300);
    for (int i = 0; i < 40; ++i) anim_tick(media_anim(render_media(window_render(win))), 100);
    play_settle(win);
    expect(anim_playing(media_anim(render_media(window_render(win)))), "a forever loop stopped after 4 seconds");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "4000 ms of anim4.gif is frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));
    test_frame_free(f);
}

/* ------------------------------------------ T8.5 streamed frames in memory */

static void t8_5_streaming_residency(Window* win)
{
    require_fixture_anim4_gif();
    Config* cfg = window_config(win);
    long long baseline;

    test_media_clear(render_media(window_render(win)));
    baseline = test_image_live_buffers();
    Frame* f = test_scene(win, "anim4.gif", 400, 300);
    expect(test_anim_streaming(media_anim(render_media(window_render(win)))), "a seekable animation on a streamable file is not streamed");

    for (int i = 0; i < 100; ++i) anim_tick(media_anim(render_media(window_render(win))), 10);   /* one pass over four frames */
    play_settle(win);

    long long held = test_image_live_buffers() - baseline;
    expect(held <= 4, "100 advances of a streamed animation hold %d pixel buffers",
           (int)held);
    expect(held == 4, "a streamed GIF holds %d buffers: the context's frame 0, its canvas, "
                      "the frame on screen and the pump's slot", (int)held);
    expect(test_anim_playback_buffers(media_anim(render_media(window_render(win)))) == 2, "playback accounts for %d resident frames",
           test_anim_playback_buffers(media_anim(render_media(window_render(win)))));
    test_frame_free(f);

    /* Full mode: every frame is its own buffer, and the count is the file's. */
    test_config_set_bool(cfg, "stream-animations", false);
    test_media_clear(render_media(window_render(win)));
    baseline = test_image_live_buffers();
    f = test_scene(win, "anim4.gif", 400, 300);
    expect(!test_anim_streaming(media_anim(render_media(window_render(win)))), "stream-animations=false still streamed the file");
    expect(test_anim_playback_buffers(media_anim(render_media(window_render(win)))) == 1, "a full load cached %d frames before a frame was read",
           test_anim_playback_buffers(media_anim(render_media(window_render(win)))));

    for (int i = 0; i < 100; ++i) anim_tick(media_anim(render_media(window_render(win))), 10);   /* the pump fills the cache */
    play_settle(win);

    expect(test_anim_playback_buffers(media_anim(render_media(window_render(win)))) == 4, "a full load accounts for %d resident frames",
           test_anim_playback_buffers(media_anim(render_media(window_render(win)))));
    long long full = test_image_live_buffers() - baseline;
    expect(full == 4, "a full load of four frames holds %d pixel buffers", (int)full);

    for (int i = 0; i < 100; ++i) anim_tick(media_anim(render_media(window_render(win))), 10);
    play_settle(win);
    expect(test_image_live_buffers() - baseline == 4,
           "100 advances of a full load hold %d pixel buffers",
           (int)(test_image_live_buffers() - baseline));
    test_frame_free(f);
}

/* ---------------------------------------- T8.6 playback starts before the file
 * is read to the end */

static void t8_6_first_frame_early(Window* win)
{
    Config* cfg = window_config(win);
    /* Frame 1's compressed data stops after 8 pixels: the file cannot be read
     * to the end, yet frame 0 is decodable. */
    static const GifFrameSpec frames[2] = {
        { 0, 0, 8, 8, 17, 10, 0, -1, 0, 0, 0, 0 },
        { 0, 0, 8, 8, 33, 10, 0, -1, 0, 0, 0, 8 }
    };
    char* late = test_private_name("late_break.gif");   /* written by this test alone */
    expect(fixture_write_gif_frames(late, 8, 8, 0, frames, 2, false),
           "late_break.gif could not be written");

    test_config_set_bool(cfg, "stream-animations", false);   /* frames are cached one by one */

    Frame* f = test_open_scene(win, 400, 300);
    char* path = fixture_path(late);
    render_show(window_render(win), path);
    free(path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader, "the pipeline was not created: %s", util_last_error());
    if (!loader) return;

    expect(test_loader_wait_first_frame(loader, 1000), "frame 0 of late_break.gif was never ready");
    expect(test_loader_first_frame(loader), "the loader does not report its first frame");

    expect(test_loader_wait_terminal(loader, 1000), "the decode never reached a terminal state");
    expect(test_loader_status(loader) == LOADER_LOADED,
           "a file whose second frame is broken ended as %d", (int)test_loader_status(loader));
    /* The stage is harvested by the nudge the loader posts, so the wait for the
     * pipeline to come to rest is what proves the stage was handed over. */
    expect(test_render_wait_idle(window_render(win), 2000), "the pipeline never came to rest");
    render_apply_stages(window_render(win));

    expect(media_has_pixels(render_media(window_render(win))), "frame 0 of the broken file is not on screen");
    expect(anim_active(media_anim(render_media(window_render(win)))) && anim_playing(media_anim(render_media(window_render(win)))), "playback did not start on frame 0");
    expect(test_anim_playback_buffers(media_anim(render_media(window_render(win)))) == 1, "playback holds %d frames before a frame is read",
           test_anim_playback_buffers(media_anim(render_media(window_render(win)))));

    /* The pump runs into the broken frame: the run stops, the frame stays. */
    anim_tick(media_anim(render_media(window_render(win))), 100);
    play_settle(win);
    expect(!anim_playing(media_anim(render_media(window_render(win)))), "playback kept running past the unreadable frame");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "the broken frame moved the screen to frame %d",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));

    Frame* g = play_capture(win);
    expect_flat_on_screen(win, g, 17, "the frame left on screen when the run stopped");
    test_frame_free(g);

    test_frame_free(f);
    free(late);
}

/* ------------------------------------------- T8.7 the seek bar picks a frame */

static void t8_7_seek_bar_selects_the_frame(Window* win)
{
    test_bar_on(win);
    require_fixture_anim4_gif();
    Frame* f = test_scene(win, "anim4.gif", 400, 300);
    HWND bar = ui_bar_control(window_bar(win), SLOT_SEEK);
    expect(bar, "there is no seek control for an animation");
    if (!bar) { test_frame_free(f); return; }
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "the seek control is hidden for an animation");

    int lo = (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMIN, 0, 0);
    int hi = (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMAX, 0, 0);
    expect(lo == 0 && hi == 3, "the seek bar spans %d..%d for a four-frame animation", lo, hi);

    /* Playback is stopped: the thumb alone decides the frame. */
    anim_set_playing(media_anim(render_media(window_render(win))), false);

    static const int pick[4] = { 2, 0, 3, 1 };
    for (int i = 0; i < 4; ++i) {
        app_SendMessageW(test_app(), bar, TBM_SETPOS, TRUE, (LPARAM)pick[i]);
        gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL,
                                 MAKEWPARAM(TB_THUMBPOSITION, pick[i]), (LPARAM)bar));
        test_input_pump(win);
        play_settle(win);

        expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == pick[i], "the thumb at %d selected frame %d",
               pick[i], test_anim_frame_index(media_anim(render_media(window_render(win)))));
        expect(test_ui_bar_seek_position(window_bar(win)) == pick[i], "the bar reports position %d",
               test_ui_bar_seek_position(window_bar(win)));

        Frame* g = play_capture(win);
        expect_flat_on_screen(win, g, kAnim4Color[pick[i]], "the frame the seek bar selected");
        test_frame_free(g);
    }

    /* The arrow keys reach the track bar: it moves its own thumb and reports the
     * position it settled on. */
    for (int i = 0; i < 3; ++i) {
        gle_warnif(!app_PostMessageW(test_app(), bar, WM_KEYDOWN, VK_RIGHT, 0));
        gle_warnif(!app_PostMessageW(test_app(), bar, WM_KEYUP,   VK_RIGHT, 0));
        test_input_pump(win);
        play_settle(win);
    }
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 3, "three right steps from frame 1 landed on frame %d",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));
    gle_warnif(!app_PostMessageW(test_app(), bar, WM_KEYDOWN, VK_RIGHT, 0));
    gle_warnif(!app_PostMessageW(test_app(), bar, WM_KEYUP,   VK_RIGHT, 0));
    test_input_pump(win);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 3, "a right step past the end moved to frame %d",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));
    gle_warnif(!app_PostMessageW(test_app(), bar, WM_KEYDOWN, VK_LEFT, 0));
    gle_warnif(!app_PostMessageW(test_app(), bar, WM_KEYUP,   VK_LEFT, 0));
    test_input_pump(win);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 2, "a left step from the last frame went to frame %d",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));

    test_frame_free(f);
}

/* ----------------------------------------- T8.8 transparent GIF pixels */

static void t8_8_gif_transparency(Window* win)
{
    require_fixture_transparent_gif();
    Config* cfg = window_config(win);
    /* transparent.gif: rows 0 and 4 carry the frame's transparent index. */
    config_set(cfg, "media-background-mode", "solid");
    test_config_set_colour(cfg, "media-background", color_bgr_of(56, 34, 12));

    Frame* f = test_scene(win, "transparent.gif", 400, 300);
    MediaRect r = test_display_rect(win);
    expect(r.x1 - r.x0 == 6 && r.y1 - r.y0 == 6, "the 6x6 media occupies %dx%d screen pixels",
           r.x1 - r.x0, r.y1 - r.y0);

    expect_region_is(f, r.x0, r.y0,     r.x1 - 1, r.y0,     pixel_bgra_of(56, 34, 12, 255),
                     "the transparent row shows the media background");
    expect_region_is(f, r.x0, r.y0 + 4, r.x1 - 1, r.y0 + 4, pixel_bgra_of(56, 34, 12, 255),
                     "the second transparent row shows the media background");

    int er, eg, eb;
    fixture_gif_color(1, &er, &eg, &eb);
    expect_region_is(f, r.x0, r.y0 + 1, r.x1 - 1, r.y0 + 1, pixel_bgra_of(eb, eg, er, 255),
                     "a painted row shows the frame colour");
    test_frame_free(f);

    /* The default checkerboard: every transparent pixel takes the colour of the
     * tile its screen position falls in. */
    test_config_set_int(cfg, "checker-tile", 4);
    Frame* g = test_scene(win, "transparent.gif", 400, 300);
    r = test_display_rect(win);
    for (int y = 0; y < 6; ++y) {
        for (int x = 0; x < 6; ++x) {
            pixel_bgra px = test_frame_px(g, r.x0 + x, r.y0 + y);
            if (px == 0) {
                expect(false, "the pixel (%d,%d) is outside the capture", r.x0 + x, r.y0 + y);
                break;
            }
            if (y % 4 != 0) continue;
            color_bgr want = test_media_bg_at(win, r.x0 + x, r.y0 + y);
            expect_region_close(g, r.x0 + x, r.y0 + y, r.x0 + x, r.y0 + y,
                                color_bgr_aspixel(want, 255), 0,
                                "the transparent gif pixel at (%d,%d)",
                                r.x0 + x, r.y0 + y);
        }
    }
    test_frame_free(g);
}

/* --------------------------------------------- T8.10 autoplay */

static void t8_10_autoplay_config(Window* win)
{
    test_bar_on(win);
    require_fixture_anim4_gif();
    Config* cfg = window_config(win);
    test_config_set_bool(cfg, "autoplay", false);
    Frame* f = test_scene(win, "anim4.gif", 400, 300);

    expect(!anim_playing(media_anim(render_media(window_render(win)))), "autoplay=false started playing anyway");
    expect(!anim_playing(media_anim(render_media(window_render(win)))), "autoplay=false started playback");
    expect(ui_bar_playing(window_bar(win)) == false, "the band says the media is playing");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "frame %d is on screen instead of frame 0",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));
    expect_flat_on_screen(win, f, 17, "frame 0 of an animation paused at open");
    expect(test_ui_bar_seek_position(window_bar(win)) == 0, "the seek bar starts at %d", test_ui_bar_seek_position(window_bar(win)));

    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "a paused animation advanced to frame %d",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));

    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PLAYPAUSE)), "Play could not be clicked");
    expect(anim_playing(media_anim(render_media(window_render(win)))), "Play did not start playback");
    anim_tick(media_anim(render_media(window_render(win))), 100);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 1, "the restarted run started at frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));
    test_frame_free(f);
    test_config_reset(cfg);
    test_config_gpu_off(cfg); /* the video pane is d3d11 by default */

    /* The default: autoplay on. */
    expect(cfg->autoplay, "autoplay defaults to false");
    Frame* g = test_scene(win, "anim4.gif", 400, 300);
    expect(anim_playing(media_anim(render_media(window_render(win)))), "autoplay=true did not start playback");
    expect(ui_bar_playing(window_bar(win)), "the band does not say Pause for a playing animation");
    test_frame_free(g);
}

/* ------------------------------------- T8.11a APNG versus a still PNG */

static void t8_11a_apng_vs_still_png(Window* win)
{
    require_fixture_apng4_png();
    require_fixture_png_interlaced_png();
    Frame* f = test_scene(win, "apng4.png", 400, 300);
    expect(media_is_animated(render_media(window_render(win))), "apng4.png is not recognised as animated");
    expect(anim_active(media_anim(render_media(window_render(win)))) && test_anim_frame_count(media_anim(render_media(window_render(win)))) == 4, "playback sees %d frames",
           test_anim_frame_count(media_anim(render_media(window_render(win)))));
    expect(anim_playing(media_anim(render_media(window_render(win)))), "a playing APNG is not playing");
    test_frame_free(f);

    /* The same container without acTL: no playback, no play controls. */
    Frame* g = test_scene(win, "png_interlaced.png", 400, 300);
    expect(!media_is_animated(render_media(window_render(win))), "a PNG with no acTL is treated as animated");
    expect(media_anim(render_media(window_render(win))) == NULL, "playback opened for a still PNG");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "Play/Pause is shown for a still PNG");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "the seek bar is shown for a still PNG");
    test_frame_free(g);
}

/* ------------------------------------ T8.11b animated GIF versus a still GIF */

static void t8_11b_animated_gif_vs_still_gif(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_interlaced_gif();
    Frame* f = test_scene(win, "anim4.gif", 400, 300);
    expect(media_is_animated(render_media(window_render(win))), "anim4.gif is not recognised as animated");
    expect(anim_active(media_anim(render_media(window_render(win)))) && test_anim_frame_count(media_anim(render_media(window_render(win)))) == 4, "playback sees %d frames",
           test_anim_frame_count(media_anim(render_media(window_render(win)))));
    expect(anim_playing(media_anim(render_media(window_render(win)))), "a playing GIF is not playing");
    test_frame_free(f);

    /* interlaced.gif has one frame: it is a still image. */
    Frame* g = test_scene(win, "interlaced.gif", 400, 300);
    expect(!media_is_animated(render_media(window_render(win))), "a one-frame GIF is treated as animated");
    expect(media_anim(render_media(window_render(win))) == NULL, "playback opened for a one-frame GIF");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "Play/Pause is shown for a one-frame GIF");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "the seek bar is shown for a one-frame GIF");
    test_frame_free(g);
}

/* ------------------------------- T8.12 Play/Pause and seek only for animation */

static void t8_12_play_pause_only_for_animation(Window* win)
{
    require_fixture_apng4_png();
    require_fixture_notes_txt();
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    /* The band is up regardless of the media, so the missing controls are the
     * media's doing, not the bar's visibility rule. */
    config_set(cfg, "control-bar-visibility", "always");

    Frame* f = test_scene(win, "seed8.png", 400, 300);
    expect(ui_bar_is_visible(window_bar(win)), "the band is hidden with visibility=always");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_FULLSCREEN), "the band lost its Fullscreen button");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "Play/Pause exists for a still image");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "the seek bar exists for a still image");
    expect(!test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PLAYPAUSE)),
           "a hidden Play/Pause control answered a click");
    test_frame_free(f);

    Frame* g = test_scene(win, "notes.txt", 400, 300);
    expect(media_kind(render_media(window_render(win))) == KIND_TEXT, "notes.txt is kind %d, not text", (int)media_kind(render_media(window_render(win))));
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "Play/Pause exists for a text file");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "the seek bar exists for a text file");
    test_frame_free(g);

    Frame* h = test_scene(win, "apng4.png", 400, 300);
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "an APNG has no Play/Pause button");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "an APNG has no seek bar");
    test_frame_free(h);
}

/* -------------------------------------------------------------- T8.18 */

/* A double-click on the media stands for a second press as well as the
 * double-click gesture, so its release is a click: play/pause runs twice and a
 * playing animation keeps playing. */
static void t8_18_double_click_keeps_the_media_playing(Window* win)
{
    require_fixture_anim4_gif();
    test_bar_on(win);
    Frame* f = test_scene(win, "anim4.gif", 400, 300);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    Anim* anim = media_anim(render_media(window_render(win)));
    expect(anim != NULL, "the fixture is not an animation");
    expect(anim_playing(anim), "autoplay did not start the animation");

    MediaRect view = test_display_rect(win);
    int x = (view.x0 + view.x1) / 2;
    int y = (view.y0 + view.y1) / 2;

    bool fullscreen_before = window_is_fullscreen(win);
    int pause_before = test_input_command_exec_count(win, CMD_PLAY_PAUSE);
    int full_before  = test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN);
    int frame_before = test_anim_frame_index(anim);

    test_ui_mouse_double_click(win, x, y);

    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == full_before + 1,
           "the double-click ran fullscreen %d times",
           test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) - full_before);
    expect(window_is_fullscreen(win) != fullscreen_before,
           "the double-click left fullscreen as it was");

    expect(test_input_command_exec_count(win, CMD_PLAY_PAUSE) - pause_before == 2,
           "the double-click ran play/pause %d times, expected twice",
           test_input_command_exec_count(win, CMD_PLAY_PAUSE) - pause_before);
    expect(anim_playing(anim), "the double-click left the animation paused");

    /* Frames still advance: the run moves on after the double-click. */
    anim_tick(anim, 100);
    play_settle(win);
    expect(test_anim_frame_index(anim) != frame_before,
           "the animation stayed on frame %d after the double-click",
           test_anim_frame_index(anim));

    test_ui_send_key(win, VK_ESCAPE);
    test_frame_free(f);
}

/* --------------------------------------------------------------------------
 * A handle that cannot be re-wound: the bytes of a fixture pushed through a
 * named pipe. The feeding thread connects when the app opens the pipe.
 * -------------------------------------------------------------------------- */

typedef struct PipeFeed {
    HANDLE          server;     /* [0..1] [owned] closed by the feeder thread */
    unsigned char*  data;       /* [0..len] the fixture bytes to feed */
    size_t          len;
    size_t          written;
} PipeFeed;

static DWORD WINAPI pipe_feed_thread(void* arg)
{
    PipeFeed* f = (PipeFeed*)arg;

    ConnectNamedPipe(f->server, NULL);        /* waits for the reader to connect */

    size_t off = 0;
    while (off < f->len) {
        DWORD written = 0;
        if (!WriteFile(f->server, f->data + off, (DWORD)(f->len - off), &written, NULL) ||
            written == 0) break;
        off += written;
    }
    f->written = off;
    gle_warnif(!CloseHandle(f->server));
    return 0;
}

/* Returns the pipe path, or NULL. `feed` and `feed_thread` are released by the
 * caller after the decode has run. */
static char* pipe_stream_of(const char* fixture, const char* pipe_name,
                            PipeFeed* feed, HANDLE* feed_thread)
{
    feed->server = NULL; feed->data = NULL; feed->len = 0; feed->written = 0;
    *feed_thread = NULL;

    char* src = fixture_path(fixture);
    size_t len = 0;
    char* data = heap_read_file(src, &len);
    free(src);
    if (!data) return NULL;
    if (len == 0) { free(data); util_set_error("the fixture is empty"); return NULL; }

    char* path = heap_format("\\\\.\\pipe\\%s", pipe_name);
    HANDLE h = CreateNamedPipeA(path, PIPE_ACCESS_OUTBOUND, PIPE_TYPE_BYTE,
                                PIPE_UNLIMITED_INSTANCES, 65536, 0, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        free(data);
        free(path);
        char* why = win_error_text(GetLastError());
        util_set_error("CreateNamedPipe failed with %s", why);
        free(why);
        return NULL;
    }

    feed->server = h;
    feed->data   = (unsigned char*)data;
    feed->len    = len;

    *feed_thread = CreateThread(NULL, 0, pipe_feed_thread, feed, 0, NULL);
    if (!*feed_thread) {
        gle_warnif(!CloseHandle(h));
        feed->server = NULL;
        free(data);
        free(path);
        util_set_error("the pipe feeder could not start");
        return NULL;
    }
    return path;
}

/* The feeder is done once the decode has read the stream. */
static void pipe_feed_finish(PipeFeed* feed, HANDLE thread)
{
    if (thread) {
        gle_warnif(WaitForSingleObject(thread, 2000) == WAIT_FAILED);
        gle_warnif(!CloseHandle(thread));
    }
    free(feed->data);
    feed->data = NULL;
}

/* --------------------------------- T8.9 a handle that cannot be re-wound */

static void t8_9_non_seekable_fallback(Window* win)
{
    require_fixture_anim4_gif();
    PipeFeed feed;
    HANDLE feed_thread = NULL;
    char* path = pipe_stream_of("anim4.gif", "mv-seekless", &feed, &feed_thread);
    expect(path, "the pipe stream could not be set up: %s", util_last_error());
    if (!path) return;

    test_media_clear(render_media(window_render(win)));
    long long baseline = test_image_live_buffers();

    Frame* f = test_open_scene(win, 400, 300);
    bool loaded = test_render_load(window_render(win), path);
    pipe_feed_finish(&feed, feed_thread);
    free(path);

    expect(feed.written == feed.len, "the pipe delivered %d of %d bytes",
           (int)feed.written, (int)feed.len);
    expect(loaded, "the pipe stream did not decode: %s", media_error_text(render_media(window_render(win))));

    expect(media_is_animated(render_media(window_render(win))), "the pipe GIF is not recognised as animated");
    expect(anim_active(media_anim(render_media(window_render(win)))), "the pipe animation did not open");
    expect(!test_anim_streaming(media_anim(render_media(window_render(win)))), "a handle that cannot be re-wound is streamed anyway");

    /* Frames are read as time passes: one pass fills the cache. */
    for (int i = 0; i < 100; ++i) anim_tick(media_anim(render_media(window_render(win))), 10);
    play_settle(win);

    expect(test_anim_frame_count(media_anim(render_media(window_render(win)))) == 4, "the pump found %d frames", test_anim_frame_count(media_anim(render_media(window_render(win)))));
    expect(test_anim_playback_buffers(media_anim(render_media(window_render(win)))) == 4, "the fallback cache holds %d frames",
           test_anim_playback_buffers(media_anim(render_media(window_render(win)))));
    expect(anim_playing(media_anim(render_media(window_render(win)))), "the animation does not play");

    long long held = test_image_live_buffers() - baseline;
    expect(held == 4, "a non-seekable animation holds %d pixel buffers", (int)held);

    anim_tick(media_anim(render_media(window_render(win))), 100);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 1, "the run is at frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));
    Frame* g = play_capture(win);
    expect_flat_on_screen(win, g, 33, "the second frame of the cached GIF");
    anim_tick(media_anim(render_media(window_render(win))), 200);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 2, "the run is at frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));
    test_frame_free(g);

    test_frame_free(f);
}

/* --------------------------- T8.13 streaming is off when the file cannot seek */

static void t8_13_streaming_disabled_if_not_seekable(void)
{
    require_fixture_anim4_gif();
    Config* cfg = app_config(test_app());
    PipeFeed feed;
    HANDLE feed_thread = NULL;
    char* path = pipe_stream_of("anim4.gif", "mv-streamcheck", &feed, &feed_thread);
    expect(path, "the pipe stream could not be set up: %s", util_last_error());
    if (!path) return;

    MediaStage stage;
    memset(&stage, 0, sizeof(stage));
    bool ok = test_loader_decode_now(cfg, path, &stage);
    pipe_feed_finish(&feed, feed_thread);
    free(path);

    expect(feed.written == feed.len, "the pipe delivered %d of %d bytes",
           (int)feed.written, (int)feed.len);
    expect(ok, "the pipe decode failed: %s", stage.error ? stage.error : util_last_error());

    expect(loader_is_animated(stage.loader), "the pipe handler is not an animated one");
    expect(!stage.info.can_seek, "the pipe handle reported a re-windable stream");
    expect(stage.ctx != NULL, "a decode that cannot seek left no context for the frame cache");
    expect(stage.keep_frames, "a non-seekable decode did not ask for a frame cache");
    loader_clear_stage(&stage);

    /* The same file on a re-windable handle keeps the streamed context. */
    char* file = fixture_path("anim4.gif");
    MediaStage good;
    memset(&good, 0, sizeof(good));
    expect(test_loader_decode_now(cfg, file, &good), "the file decode failed: %s",
           good.error ? good.error : util_last_error());
    free(file);

    expect(good.info.can_seek, "a regular file is not reported as seekable");
    expect(good.ctx != NULL, "a streamed animation has no open context");
    expect(!good.keep_frames, "a seekable decode did not stream its frames");
    loader_clear_stage(&good);
}

/* ----------------------------------- T8.14 a thumb drag holds the frame still */

static void t8_14_drag_holds_and_restores(Window* win)
{
    test_bar_on(win);
    require_fixture_anim4_gif();
    Frame* f = test_scene(win, "anim4.gif", 800, 300);
    HWND   bar = ui_bar_control(window_bar(win), SLOT_SEEK);
    expect(bar, "there is no seek control for an animation");
    if (!bar) { test_frame_free(f); return; }

    /* The bar spans every frame the moment the animation is open. */
    int lo = (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMIN, 0, 0);
    int hi = (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMAX, 0, 0);
    expect(lo == 0 && hi == 3, "the seek bar spans %d..%d for a four-frame animation", lo, hi);

    expect(anim_playing(media_anim(render_media(window_render(win)))), "autoplay did not start the animation");

    /* The thumb is grabbed: playback goes quiet while it is held. The control
     * carries the thumb the drag is at; the request only names the gesture. */
    app_SendMessageW(test_app(), bar, TBM_SETPOS, TRUE, (LPARAM)2);
    gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL, MAKEWPARAM(TB_THUMBTRACK, 2), (LPARAM)bar));
    test_input_pump(win);
    play_settle(win);
    expect(!anim_playing(media_anim(render_media(window_render(win)))), "holding the thumb did not pause the animation");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 2, "the held thumb shows frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));

    /* Still held: the thumb moves on, the animation stays paused. */
    app_SendMessageW(test_app(), bar, TBM_SETPOS, TRUE, (LPARAM)0);
    gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL, MAKEWPARAM(TB_THUMBTRACK, 0), (LPARAM)bar));
    test_input_pump(win);
    play_settle(win);
    expect(!anim_playing(media_anim(render_media(window_render(win)))), "the animation ran while the thumb was held");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "the dragged thumb moved to frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));

    /* Released: the play state from before the grab is back. */
    gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL, MAKEWPARAM(TB_ENDTRACK, 0), (LPARAM)bar));
    test_input_pump(win);
    expect(anim_playing(media_anim(render_media(window_render(win)))), "the release did not resume playback");
    expect(window_handle(win) == app_GetFocus(test_app()), "the window did not take the focus back");

    /* A drag of an already paused animation leaves it paused. */
    anim_set_playing(media_anim(render_media(window_render(win))), false);
    test_input_pump(win);
    app_SendMessageW(test_app(), bar, TBM_SETPOS, TRUE, (LPARAM)3);
    gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL, MAKEWPARAM(TB_THUMBTRACK, 3), (LPARAM)bar));
    test_input_pump(win);
    play_settle(win);
    gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL, MAKEWPARAM(TB_ENDTRACK, 3), (LPARAM)bar));
    test_input_pump(win);
    expect(!anim_playing(media_anim(render_media(window_render(win)))), "a drag of a paused animation started it");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 3, "the drag left frame %d on screen", test_anim_frame_index(media_anim(render_media(window_render(win)))));

    /* Home and End are applied by the control; the frame follows it. */
    gle_warnif(!app_PostMessageW(test_app(), bar, WM_KEYDOWN, VK_HOME, 0));
    gle_warnif(!app_PostMessageW(test_app(), bar, WM_KEYUP,   VK_HOME, 0));
    test_input_pump(win);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "Home moved the frame to %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));

    gle_warnif(!app_PostMessageW(test_app(), bar, WM_KEYDOWN, VK_END, 0));
    gle_warnif(!app_PostMessageW(test_app(), bar, WM_KEYUP,   VK_END, 0));
    test_input_pump(win);
    play_settle(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 3, "End moved the frame to %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));

    /* A press anywhere on the track pulls the thumb to that spot. */
    int gx, gy, gw, gh;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_SEEK, &gx, &gy, &gw, &gh), "the seek bar has no geometry");
    RECT chan;
    app_SendMessageW(test_app(), bar, TBM_GETCHANNELRECT, 0, (LPARAM)&chan);
    const int xs[3] = { chan.left + 1, chan.left + (chan.right - chan.left) / 2, gw - 2 };

    int landed[3];
    for (int i = 0; i < 3; ++i) {
        anim_set_playing(media_anim(render_media(window_render(win))), true);
        test_input_pump(win);
        gle_warnif(!app_PostMessageW(test_app(), bar, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(xs[i], gh / 2)));
        gle_warnif(!app_PostMessageW(test_app(), bar, WM_LBUTTONUP,   0,          MAKELONG(xs[i], gh / 2)));
        test_input_pump(win);
        play_settle(win);
        landed[i] = test_anim_frame_index(media_anim(render_media(window_render(win))));
    }
    expect(landed[0] == 0 && landed[1] > 0 && landed[1] < hi && landed[2] == hi,
           "presses at %d, %d and %d on the track landed on frames %d, %d and %d",
           xs[0], xs[1], xs[2], landed[0], landed[1], landed[2]);
    expect(anim_playing(media_anim(render_media(window_render(win)))), "the release after a press left the animation paused");

    test_frame_free(f);
}

/* ---------------- T8.15 a handle that cannot be re-wound: the stb formats */

static void t8_15_pipe_fed_stb_image(void)
{
    require_fixture_seed8_bmp();
    require_fixture_seed8_pgm();
    require_fixture_seed8_tga();
    Config* cfg = app_config(test_app());
    static const char* fixtures[] = { "seed8.bmp", "seed8.tga", "seed8.pgm" };

    for (int i = 0; i < 3; ++i) {
        PipeFeed feed;
        HANDLE feed_thread = NULL;
        char* pipe = pipe_stream_of(fixtures[i], "mv-stbpipe", &feed, &feed_thread);
        expect(pipe, "the pipe stream for %s could not be set up: %s",
               fixtures[i], util_last_error());
        if (!pipe) return;

        MediaStage piped;
        memset(&piped, 0, sizeof(piped));
        bool ok = test_loader_decode_now(cfg, pipe, &piped);
        pipe_feed_finish(&feed, feed_thread);
        free(pipe);

        expect(feed.written == feed.len, "%s through the pipe delivered %d of %d bytes",
               fixtures[i], (int)feed.written, (int)feed.len);
        expect(ok, "%s through a pipe did not decode: %s",
               fixtures[i], piped.error ? piped.error : util_last_error());
        if (!ok) { loader_clear_stage(&piped); continue; }
        expect(!piped.info.can_seek, "a pipe handle claims to be re-windable");
        expect(piped.pixels.w == 8 && piped.pixels.h == 8,
               "the piped %s came out as %dx%d", fixtures[i],
               piped.pixels.w, piped.pixels.h);

        char* file = fixture_path(fixtures[i]);
        MediaStage direct;
        memset(&direct, 0, sizeof(direct));
        expect(test_loader_decode_now(cfg, file, &direct), "the file decode of %s failed: %s",
               fixtures[i], direct.error ? direct.error : util_last_error());
        free(file);

        expect(direct.pixels.w == piped.pixels.w && direct.pixels.h == piped.pixels.h,
               "%s decodes to different sizes from the pipe and from the file",
               fixtures[i]);
        expect_images_like(&direct.pixels, &piped.pixels, 0,
                           "%s: the pipe decode differs from the file decode",
                           fixtures[i]);

        loader_clear_stage(&piped);
        loader_clear_stage(&direct);
    }
}

/* --------------------------- T8.78 only the frame boundary takes a frame */

static void t8_78_repaint_takes_no_frame(Window* win)
{
    require_fixture_anim4_gif();
    Frame*  f    = test_scene(win, "anim4.gif", 400, 300);
    Render* r    = window_render(win);
    Anim*   anim = media_anim(render_media(r));

    /* One hold of time has passed, so the pump has frame 1 in its delivery slot.
     * A repaint alone must not take it: the screen keeps frame 0. */
    anim_tick(anim, kAnim4Delay[0]);
    expect(test_anim_wait_delivered(anim, 2000), "the pump produced no frame");

    ui_invalidate(r);
    Frame* a = test_frame_capture(win, r);
    expect_flat_on_screen(win, a, kAnim4Color[0], "a repaint took the waiting frame");
    test_frame_free(a);

    /* The frame boundary is what takes it. */
    expect(render_poll(r), "the boundary took no frame");
    ui_invalidate(r);
    Frame* b = test_frame_capture(win, r);
    expect_flat_on_screen(win, b, kAnim4Color[1], "the frame the boundary took");
    test_frame_free(b);

    test_frame_free(f);
}

/* ---------------- T8.79 a frame leaves the backdrop beside the media rect */

static void t8_79_a_frame_leaves_the_backdrop(Window* win)
{
    require_fixture_anim4_gif();
    Config* cfg = window_config(win);
    Frame*  f    = test_scene(win, "anim4.gif", 400, 300);
    Render* r    = window_render(win);
    Media*  item = render_media(r);
    Anim*   anim = media_anim(item);

    test_config_set_colour(cfg, "display-background", color_bgr_of(0x33, 0x22, 0x11));
    play_settle(win);
    ui_invalidate(r);

    MediaRect rect = test_display_rect(win);
    expect(rect.x1 > rect.x0 && rect.x0 > 8,
           "anim4.gif leaves no background beside its rect to tint (rect %d,%d..%d,%d)",
           rect.x0, rect.y0, rect.x1, rect.y1);

    /* Mark the background beside the rect by hand. */
    test_frame_paint(r, 0, 0, 8, 6, color_bgr_of(0xFF, 0x00, 0xFF));

    /* A frame boundary paints inside the rect only: the mark is still there. */
    anim_tick(anim, kAnim4Delay[0]);
    play_settle(win);
    Frame* a = play_capture(win);
    expect_region_is(a, 0, 0, 7, 5, pixel_bgra_of(0xFF, 0x00, 0xFF, 255),
                     "the frame composite repainted the backdrop beside the media rect");
    test_frame_free(a);

    /* A pan moves the rect: the backdrop is painted again and the mark is gone. */
    transform_pan(media_view(item), 40, 0, false);
    play_settle(win);
    Frame* b = play_capture(win);
    expect_region_is(b, 0, 0, 7, 5, pixel_bgra_of(0x33, 0x22, 0x11, 255),
                     "the pan did not repaint the backdrop beside the media rect");
    test_frame_free(b);

    test_frame_free(f);
}

/* ------------------ T8.16 a frame step of a paused animation lands on screen */

/* A paused item has no frame boundary: the nudge the pump posts is what repaints
 * with the frame it produced, so the test never calls render_poll itself. */
static void t8_16_paused_step_lands(Window* win)
{
    require_fixture_anim4_gif();
    Frame* f = test_scene(win, "anim4.gif", 800, 300);
    Anim* anim = media_anim(render_media(window_render(win)));

    play_settle(win);                              /* the load pass has read the whole file */
    anim_set_playing(anim, false);
    anim_seek(anim, 0);
    play_settle(win);
    test_input_pump(win);
    expect(test_anim_frame_index(anim) == 0, "the animation sits on frame %d",
           test_anim_frame_index(anim));

    test_ui_send_key(win, VK_OEM_PERIOD);          /* next frame */
    play_settle(win);
    test_input_pump(win);
    expect(test_anim_frame_index(anim) == 1, "the step key moved to frame %d",
           test_anim_frame_index(anim));
    Frame* g = test_frame_capture(win, window_render(win));
    expect_flat_on_screen(win, g, kAnim4Color[1], "the frame the step key showed");
    test_frame_free(g);

    test_ui_send_key(win, VK_OEM_COMMA);           /* previous frame */
    play_settle(win);
    test_input_pump(win);
    expect(test_anim_frame_index(anim) == 0, "the step back moved to frame %d",
           test_anim_frame_index(anim));
    g = test_frame_capture(win, window_render(win));
    expect_flat_on_screen(win, g, kAnim4Color[0], "the frame the step back showed");
    test_frame_free(g);

    test_frame_free(f);
}

/* ------------------ T8.17 a frame step pauses a playing animation */

/* The step is a manual move: playback stops with it, so the frame it asked for
 * is the one that stays. */
static void t8_17_step_pauses_playing(Window* win)
{
    require_fixture_anim4_gif();
    Frame* f = test_scene(win, "anim4.gif", 800, 300);
    Anim*  anim = media_anim(render_media(window_render(win)));

    play_settle(win);
    expect(anim_playing(anim), "autoplay did not start playback");
    expect(test_anim_frame_index(anim) == 0, "the animation sits on frame %d",
           test_anim_frame_index(anim));

    test_ui_send_key(win, VK_OEM_PERIOD);          /* next frame */
    play_settle(win);
    test_input_pump(win);
    expect(!anim_playing(anim), "the frame step left the animation playing");
    expect(!ui_bar_playing(window_bar(win)), "the band still says the animation is playing");
    expect(test_anim_frame_index(anim) == 1, "the step moved to frame %d",
           test_anim_frame_index(anim));
    Frame* g = test_frame_capture(win, window_render(win));
    expect_flat_on_screen(win, g, kAnim4Color[1], "the frame the step of a playing animation showed");
    test_frame_free(g);

    /* A step of an item that is already paused changes nothing but the frame. */
    test_ui_send_key(win, VK_OEM_COMMA);           /* previous frame */
    play_settle(win);
    test_input_pump(win);
    expect(!anim_playing(anim), "stepping a paused animation started playback");
    expect(test_anim_frame_index(anim) == 0, "the step back moved to frame %d",
           test_anim_frame_index(anim));

    /* Play carries on from the frame the last step landed on. */
    ui_bar_toggle_play_pause(window_bar(win));
    expect(anim_playing(anim), "Play did not resume the stepped animation");
    play_settle(win);
    test_input_pump(win);
    expect(test_anim_frame_index(anim) == 0, "Play restarted at frame %d",
           test_anim_frame_index(anim));

    test_frame_free(f);
}

/* ---------------- T8.81 a GIF whose delays say nothing holds its frames */

static void t8_81_a_useless_delay_holds_frames_on_screen(Window* win)
{
    require_fixture_zero_delay_gif();
    Frame* f = test_scene(win, "zero_delay.gif", 400, 300);
    Anim* anim = media_anim(render_media(window_render(win)));

    expect(anim_playing(anim), "autoplay did not start playback");
    expect(test_anim_frame_delay(anim) == 100, "the frame declared 0 centiseconds and is held %d ms",
           test_anim_frame_delay(anim));

    anim_tick(anim, 99);
    play_settle(win);
    expect(test_anim_frame_index(anim) == 0, "99 ms of dwell moved the frame to %d",
           test_anim_frame_index(anim));

    anim_tick(anim, 1);
    play_settle(win);
    Frame* g = play_capture(win);
    expect(test_anim_frame_index(anim) == 1, "the 100 ms boundary landed on frame %d",
           test_anim_frame_index(anim));
    expect_flat_on_screen(win, g, 33, "the frame the boundary reached");
    test_frame_free(g);

    test_frame_free(f);
}

const Test phase8_play_tests[] = {
    INTEGRATION_TEST("T8.1",  "the frame count reaches playback",                t8_1_frame_count),
    INTEGRATION_TEST("T8.2",  "a frame boundary moves the frame and the pixels follow", t8_2_frame_boundaries),
    INTEGRATION_TEST("T8.3",  "pause stops the frames and the band follows",   t8_3_pause_stops_the_frames),
    INTEGRATION_TEST("T8.4",  "looping ends a run; Play restarts it",            t8_4_loop_and_no_loop),
    INTEGRATION_TEST("T8.5", "streamed frames stay bounded, full ones are N", t8_5_streaming_residency),
    INTEGRATION_TEST("T8.6",  "playback starts before the file is read to the end", t8_6_first_frame_early),
    INTEGRATION_TEST("T8.7",  "the seek bar selects the frame it is set to",     t8_7_seek_bar_selects_the_frame),
    INTEGRATION_TEST("T8.8",  "transparent GIF pixels show the media background",t8_8_gif_transparency),
    INTEGRATION_TEST("T8.9",  "a handle that cannot seek preloads every frame",  t8_9_non_seekable_fallback),
    INTEGRATION_TEST("T8.10", "autoplay=false opens paused on frame 0",          t8_10_autoplay_config),
    INTEGRATION_TEST("T8.11a","an APNG plays, a still PNG does not",             t8_11a_apng_vs_still_png),
    INTEGRATION_TEST("T8.11b","a multi-frame GIF plays, a one-frame GIF does not",t8_11b_animated_gif_vs_still_gif),
    REAL_INTEGRATION_TEST("T8.12", "Play/Pause and seek exist only for animation",    t8_12_play_pause_only_for_animation),
    INTEGRATION_TEST("T8.18", "a double-click on the media keeps it playing",     t8_18_double_click_keeps_the_media_playing),
    UNIT_TEST("T8.13", "streaming is off when the handle cannot be re-wound", t8_13_streaming_disabled_if_not_seekable),
    INTEGRATION_TEST("T8.14", "a thumb drag pauses the frame and the release resumes it", t8_14_drag_holds_and_restores),
    UNIT_TEST("T8.15", "a handle that cannot be re-wound decodes the stb formats", t8_15_pipe_fed_stb_image),
    INTEGRATION_TEST("T8.16", "a frame step of a paused animation lands on the screen", t8_16_paused_step_lands),
    INTEGRATION_TEST("T8.17", "a frame step pauses a playing animation",                t8_17_step_pauses_playing),
    INTEGRATION_TEST("T8.78", "a repaint takes no frame, the boundary does",      t8_78_repaint_takes_no_frame),
    INTEGRATION_TEST("T8.79", "a frame composite paints nothing beside the media rect", t8_79_a_frame_leaves_the_backdrop),
    INTEGRATION_TEST("T8.81", "a GIF with a delay too small to time anything holds its frames", t8_81_a_useless_delay_holds_frames_on_screen),
    TEST_TABLE_END
};
