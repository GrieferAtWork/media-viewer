#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase7_controls.h"

#include <commctrl.h>

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../anim.h"
#include "../loaderthread.h"
#include "../ui_bar.h"
#include "../ui_menu.h"
#include "../input.h"
#include "../config.h"
#include "../vieworder.h"
#include "../transform.h"
#include "../util.h"
#include "../stubs.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

/* --------------------------------------------------------------------------
 * Phase 7, the input half: what a click, a double-click and a stray release do,
 * the media-specific controls, the seek/volume bars and the play state. The bar
 * layout and its buttons are in test_phase7_bar.c, the pad gestures in
 * test_phase7_touchpad.c.
 * -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T7.15 */

/* A single click on the media plays or pauses it; on a still image the command is
 * not possible, so the click runs nothing. A right click opens the menu. */
static void t7_15_click_and_right_click(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_seed8_png();
    test_p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 800, 300);

    expect(!ui_bar_playable(window_bar(win)), "a still image is treated as playable");
    int play_before = test_input_command_exec_count(win, CMD_PLAY_PAUSE);
    int clicks_before = test_input_click_count(win);
    int drags_before = test_input_drag_count(win);
    bool playing_before = ui_bar_playing(window_bar(win));

    test_ui_mouse_click(win, 400, 100);
    ui_invalidate(window_render(win));
    expect(test_input_click_count(win) == clicks_before + 1, "the click was not counted");
    expect(test_input_drag_count(win) == drags_before, "a click without movement counted as a drag");
    expect(test_input_command_exec_count(win, CMD_PLAY_PAUSE) == play_before,
           "a click on a still image dispatched play/pause");
    expect(ui_bar_playing(window_bar(win)) == playing_before,
           "clicking a still image changed its playing state from %s to %s",
           playing_before ? "playing" : "paused", ui_bar_playing(window_bar(win)) ? "playing" : "paused");

    /* Animated media: the same click pauses and then resumes. */
    Frame* g = test_scene(win, "anim4.gif", 800, 300);
    test_frame_free(g);
    ui_invalidate(window_render(win));
    expect(ui_bar_playable(window_bar(win)), "animated media is not playable");
    test_ui_mouse_click(win, 400, 100);
    ui_invalidate(window_render(win));
    expect(!ui_bar_playing(window_bar(win)), "clicking a playing animation did not pause it");
    test_ui_mouse_click(win, 400, 100);
    ui_invalidate(window_render(win));
    expect(ui_bar_playing(window_bar(win)), "the second click did not resume playback");

    int menus_before = test_ui_menu_show_count(window_menu(win));
    test_ui_mouse_right_click(win, 400, 100);
    expect(test_ui_menu_show_count(window_menu(win)) == menus_before + 1, "the right click did not open the menu");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.16 */

/* A menu item performs the same command as the key bound to it. */
static void t7_16_menu_equals_key(Window* win)
{
    require_fixture_seed16_png();
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "never");
    Frame* f = test_scene(win, "seed16.png", 300, 300);

    int parent = 0, zoom_out_at = 0;
    expect(test_p7_menu_spot(win, CMD_ZOOM_OUT, &parent, &zoom_out_at),
           "the menu has no \"Zoom out\" entry");

    long long n, d;
    test_reset_view_zoom(render_media(window_render(win)));
    test_ui_send_key(win, VK_OEM_MINUS);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    long long key_n = n, key_d = d;

    /* Same starting zoom, other route: the menu instead of the key. */
    test_reset_view_zoom(render_media(window_render(win)));
    ui_invalidate(window_render(win));
    test_ui_menu_invoke_at(window_menu(win), parent, zoom_out_at);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == key_n && d == key_d,
           "the menu zooms to %lld/%lld where the key zoomed to %lld/%lld",
           n, d, key_n, key_d);

    /* "Open in default program" reaches the stubbed open path with the current file. */
    int open_parent = 0, open_at = 0;
    expect(test_p7_menu_spot(win, CMD_OPEN_EXTERNALLY, &open_parent, &open_at),
           "the menu has no \"Open in default program\" entry");
    test_ui_menu_invoke_at(window_menu(win), open_parent, open_at);
    expect(test_last_open() && strcmp(test_last_open(), media_current_path(render_media(window_render(win)))) == 0,
           "\"Open in default program\" opened \"%s\" instead of \"%s\"",
           test_last_open() ? test_last_open() : "",
           media_current_path(render_media(window_render(win))) ? media_current_path(render_media(window_render(win))) : "");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.17 */

/* Every control the band displays sits inside the band, left to right, without
 * overlapping its neighbour or spilling out of the client area. */
static void t7_17_controls_fit_the_band(Window* win)
{
    require_fixture_seed64_png();
    test_p7_bar_always();
    Frame* f = test_scene(win, "seed64.png", 800, 600);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int band_top = test_band_top(win);
    expect(band_top >= 0, "the bar is visible but has no band");

    int prev_right = -1;
    int shown = 0;

    for (BarSlot i = 0; i < SLOT_COUNT; ++i) {
        int x, y, w, h;
        if (!test_ui_bar_control_geometry(window_bar(win), i, &x, &y, &w, &h)) continue;

        ++shown;
        expect(x >= 0 && y >= band_top && x + w <= cw && y + h <= ch,
               "band control %d occupies (%d,%d)-(%d,%d) outside the band at row %d",
               i, x, y, x + w, y + h, band_top);
        expect(w > 0 && h > 0, "band control %d has size %dx%d", i, w, h);
        expect(x > prev_right, "band control %d starts at %d, inside its neighbour ending at %d",
               i, x, prev_right);
        prev_right = x + w;
    }

    expect(shown > 0, "not one control was laid out in the band");
    expect(shown == test_p7_shown_bar_controls(win),
           "%d controls are laid out but %d are flagged visible", shown, test_p7_shown_bar_controls(win));

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.18 */

/* A window too narrow for the whole bar shrinks the buttons, and when even the
 * smallest button will not fit, drops the controls at the end of the band. */
static void t7_18_narrow_window(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    /* Logical sizes: the band and its controls scale with the DPI together, so
     * which controls fit is the same on every display. 130 logical px leave
     * room for three buttons at the minimum width and nothing more. */
    Frame* f = test_scene_logical(win, "seed8.png", 130, 120);

    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PREV), "the narrow bar dropped Prev");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_NEXT), "the narrow bar dropped Next");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_FULLSCREEN), "the narrow bar dropped the fullscreen button");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMOUT), "the narrow bar kept a zoom button that does not fit");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMIN), "the narrow bar kept a zoom button that does not fit");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMFIT), "the narrow bar kept a zoom button that does not fit");

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int x, y, w, h;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_PREV, &x, &y, &w, &h), "Prev has no geometry");
    expect(x + w <= cw && y + h <= ch,
           "Prev occupies (%d,%d)-(%d,%d) inside a %dx%d client area", x, y, x + w, y + h, cw, ch);
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_NEXT, &x, &y, &w, &h), "Next has no geometry");
    expect(x + w <= cw, "Next is drawn %d px past a %d px wide client area", x + w, cw);

    /* A wider window brings the dropped controls back. */
    test_window_set_size_logical(win, 600, 120);
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMFIT), "the zoom control did not return when the bar grew wider");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMOUT), "Zoom-out did not return with the wider band");

    /* The commands behind the dropped controls still work from the keyboard. */
    config_set(cfg, "zoom-step", "1");
    test_window_set_size_logical(win, 130, 120);
    ui_invalidate(window_render(win));
    test_reset_view_zoom(render_media(window_render(win)));
    long long n, d;
    test_ui_send_key(win, VK_OEM_PLUS);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 2 && d == 1, "zoom-in still works without its button: %lld/%lld", n, d);

    test_ui_send_key(win, VK_F11);
    expect(window_is_fullscreen(win), "the fullscreen key still works without its button");
    test_ui_send_key(win, VK_ESCAPE);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.19 */

/* The seek and volume controls are real track bars: their thumb and range are
 * set on the control itself, not only in the bar's own state. */
static void t7_19_seek_and_volume(Window* win)
{
    require_fixture_video_av_mkv();
    test_p7_bar_always();
    Frame* f = test_scene(win, "video_av.mkv", 800, 300);

    ui_bar_set_seek_range(window_bar(win), 0, 100);
    ui_bar_set_seek(window_bar(win), 40);
    ui_bar_set_volume(window_bar(win), 75);
    ui_invalidate(window_render(win));

    HWND seek = ui_bar_control(window_bar(win), SLOT_SEEK);
    HWND vol  = ui_bar_control(window_bar(win), SLOT_VOLUME);
    expect(seek != NULL && vol != NULL, "the seek/volume controls do not exist");

    expect((app_GetWindowLongPtrW(test_app(), seek, GWL_STYLE) & WS_VISIBLE) != 0,
           "the seek bar is not shown for animated media");
    expect((app_GetWindowLongPtrW(test_app(), vol, GWL_STYLE) & WS_VISIBLE) != 0,
           "the volume bar is not shown for media with audio");

    expect(test_ui_bar_seek_position(window_bar(win)) == 40, "the seek position is %d, expected 40",
           test_ui_bar_seek_position(window_bar(win)));
    expect((int)app_SendMessageW(test_app(), seek, TBM_GETPOS, 0, 0) == 40,
           "the seek control reports a thumb at %d", (int)app_SendMessageW(test_app(), seek, TBM_GETPOS, 0, 0));

    expect(ui_bar_volume(window_bar(win)) == 75, "the volume is %d, expected 75", ui_bar_volume(window_bar(win)));
    expect((int)app_SendMessageW(test_app(), vol, TBM_GETPOS, 0, 0) == 75,
           "the volume control reports a thumb at %d", (int)app_SendMessageW(test_app(), vol, TBM_GETPOS, 0, 0));

    /* Out-of-range values are clamped to the range. */
    ui_bar_set_seek(window_bar(win), 150);
    expect(test_ui_bar_seek_position(window_bar(win)) == 100, "a seek past the end landed at %d",
           test_ui_bar_seek_position(window_bar(win)));
    ui_bar_set_volume(window_bar(win), -5);
    expect(ui_bar_volume(window_bar(win)) == 0, "a negative volume landed at %d", ui_bar_volume(window_bar(win)));

    /* A pointer press anywhere on the track pulls the thumb to that spot. */
    int vx, vy, vw, vh;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_VOLUME, &vx, &vy, &vw, &vh), "the volume bar has no geometry");
    RECT vc;
    app_SendMessageW(test_app(), vol, TBM_GETCHANNELRECT, 0, (LPARAM)&vc);

    ui_bar_set_volume(window_bar(win), 50);
    gle_warnif(!app_PostMessageW(test_app(), vol, WM_LBUTTONDOWN, 0, MAKELONG(vc.left + 2, vh / 2)));
    gle_warnif(!app_PostMessageW(test_app(), vol, WM_LBUTTONUP,   0, MAKELONG(vc.left + 2, vh / 2)));
    test_input_pump(win);
    expect(ui_bar_volume(window_bar(win)) < 30, "a press at the left end of the track set the volume to %d",
           ui_bar_volume(window_bar(win)));

    ui_bar_set_volume(window_bar(win), 50);
    gle_warnif(!app_PostMessageW(test_app(), vol, WM_LBUTTONDOWN, 0, MAKELONG(vc.right - 2, vh / 2)));
    gle_warnif(!app_PostMessageW(test_app(), vol, WM_LBUTTONUP,   0, MAKELONG(vc.right - 2, vh / 2)));
    test_input_pump(win);
    expect(ui_bar_volume(window_bar(win)) > 70, "a press at the right end of the track set the volume to %d",
           ui_bar_volume(window_bar(win)));

    /* A reversed range is normalised: the bar and the control keep the same
     * thumb position instead of disagreeing about it. */
    ui_bar_set_seek_range(window_bar(win), 100, 0);
    ui_bar_set_seek(window_bar(win), 30);
    expect(test_ui_bar_seek_position(window_bar(win)) == 30, "a reversed range put the seek at %d",
           test_ui_bar_seek_position(window_bar(win)));
    expect((int)app_SendMessageW(test_app(), seek, TBM_GETPOS, 0, 0) == 30,
           "the seek thumb is at %d after a reversed range",
           (int)app_SendMessageW(test_app(), seek, TBM_GETPOS, 0, 0));

    /* A wider range with a thumb that has not moved is still a change, and the
     * control's own range follows the bar's. */
    ui_bar_set_seek_range(window_bar(win), 0, 200);
    int rmin = (int)app_SendMessageW(test_app(), seek, TBM_GETRANGEMIN, 0, 0);
    int rmax = (int)app_SendMessageW(test_app(), seek, TBM_GETRANGEMAX, 0, 0);
    expect(rmin == 0 && rmax == 200, "the seek control's range is %d..%d, expected 0..200",
           rmin, rmax);
    expect((int)app_SendMessageW(test_app(), seek, TBM_GETPOS, 0, 0) == 30,
           "the wider range moved the thumb to %d", (int)app_SendMessageW(test_app(), seek, TBM_GETPOS, 0, 0));

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.20 */

/* The play/pause button reads what the media is doing, and clicking it flips
 * that state. */
static void t7_20_play_pause_button(Window* win)
{
    require_fixture_anim4_gif();
    const Config* cfg = window_config(win);
    test_p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 800, 300);
    ui_invalidate(window_render(win));

    expect(ui_bar_playing(window_bar(win)) == cfg->autoplay,
           "a freshly loaded animation is %s, autoplay says %s",
           ui_bar_playing(window_bar(win)) ? "playing" : "paused",
           cfg->autoplay ? "on" : "off");

    char* label = test_p7_control_text(win, SLOT_PLAYPAUSE);
    expect(strcmp(label, cfg->autoplay ? "Pause" : "Play") == 0,
           "the play/pause button reads \"%s\" while the media is %s",
           label, ui_bar_playing(window_bar(win)) ? "playing" : "paused");
    free(label);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PLAYPAUSE));
    ui_invalidate(window_render(win));
    expect(!ui_bar_playing(window_bar(win)), "clicking Pause did not pause");
    label = test_p7_control_text(win, SLOT_PLAYPAUSE);
    expect(strcmp(label, "Play") == 0, "after pausing the button reads \"%s\"", label);
    free(label);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PLAYPAUSE));
    ui_invalidate(window_render(win));
    expect(ui_bar_playing(window_bar(win)), "clicking Play did not resume");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.21 */

/* Showing the entry the pipeline already holds reloads it: both sides are built
 * from the start, and the play state comes from the autoplay config again. */
static void t7_21_reload_of_the_same_entry_restarts_playback(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_apng4_png();
    const Config* cfg = window_config(win);
    test_p7_bar_always();
    test_window_set_size_logical(win, 800, 600);
    char* path = fixture_path("anim4.gif");
    render_show(window_render(win), path);
    free(path);

    expect(render_media(window_render(win)) != NULL, "the pipeline was not created: %s", util_last_error());
    expect(test_render_wait_idle(window_render(win), 2000), "the animation never came to rest");
    ui_invalidate(window_render(win));   /* the composite pass is what hands the decode over */
    expect(anim_active(media_anim(render_media(window_render(win)))), "the animation did not open");
    expect(ui_bar_playing(window_bar(win)) == cfg->autoplay,
           "a fresh animation is %s, autoplay is %s",
           ui_bar_playing(window_bar(win)) ? "playing" : "paused", cfg->autoplay ? "on" : "off");

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PLAYPAUSE));
    expect(!ui_bar_playing(window_bar(win)), "the pause was not recorded");

    /* The same entry shown again: the pipeline is rebuilt and the state starts over. */
    path = fixture_path("anim4.gif");
    render_show(window_render(win), path);
    free(path);
    expect(render_media(window_render(win)) != NULL, "the item lost its pipeline");
    expect(test_render_wait_idle(window_render(win), 2000), "the reload never came to rest");
    ui_invalidate(window_render(win));
    expect(anim_active(media_anim(render_media(window_render(win)))), "the reloaded animation did not open");
    expect(ui_bar_playing(window_bar(win)) == cfg->autoplay,
           "reloading the entry left it %s; the state comes from autoplay (%s)",
           ui_bar_playing(window_bar(win)) ? "playing" : "paused", cfg->autoplay ? "on" : "off");

    /* A different file restarts it the same way. */
    char* other = fixture_path("apng4.png");
    test_render_load(window_render(win), other);
    free(other);
    ui_invalidate(window_render(win));
    expect(ui_bar_playing(window_bar(win)) == cfg->autoplay,
           "a new file did not restart play/pause from the autoplay config");

    test_frame_free(test_frame_capture(win, window_render(win)));
}

/* -------------------------------------------------------------- T7.22 */

/* What the bar cannot use dispatches nothing: a disabled or dropped control is
 * not a command, so even the WM_COMMAND its button would send has no effect. */
static void t7_22_unusable_controls_dispatch_nothing(Window* win)
{
    require_fixture_seed16_png();
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 800, 600);

    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed16.png");
    const char* order[2] = { a, b };
    vo_seed(window_view_order(win), order, 2, a);      /* at the first item: no neighbour before it */
    free(a); free(b);

    int prev_id = UI_BAR_CONTROL_ID(SLOT_PREV);

    config_set(cfg, "loop-vieworder", "false");
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PREV), "Prev is not on the band");
    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_PREV), "Prev is enabled with no neighbour");
    expect(ui_bar_command_for_id(window_bar(win), prev_id) == CMD_NONE,
           "a disabled Prev still carries command %d",
           ui_bar_command_for_id(window_bar(win), prev_id));

    /* The very message the button would send: nothing happens. */
    int prev_moves = test_input_command_exec_count(win, CMD_PREV);
    gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_COMMAND, MAKEWPARAM(prev_id, BN_CLICKED), 0));
    test_input_pump(win);
    expect(test_input_command_exec_count(win, CMD_PREV) == prev_moves,
           "the disabled Prev control still dispatched a navigation");

    /* Re-enabled: it carries its command again. */
    config_set(cfg, "loop-vieworder", "true");
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_PREV), "Prev stayed disabled with looping on");
    expect(ui_bar_command_for_id(window_bar(win), prev_id) == CMD_PREV,
           "an enabled Prev carries command %d", ui_bar_command_for_id(window_bar(win), prev_id));

    /* A control dropped from a narrow band carries none either. */
    test_window_set_size_logical(win, 130, 120);
    ui_invalidate(window_render(win));
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMOUT), "the narrow band kept Zoom-out");
    expect(ui_bar_command_for_id(window_bar(win), UI_BAR_CONTROL_ID(SLOT_ZOOMOUT)) == CMD_NONE,
           "a dropped Zoom-out still carries command %d",
           ui_bar_command_for_id(window_bar(win), UI_BAR_CONTROL_ID(SLOT_ZOOMOUT)));

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.23 */

/* The system reports a double-click as press, release, double-click, release: the
 * double-click runs the double-click gesture and stands for the second press, so
 * its release is a click too. A double-click on the media toggles fullscreen and
 * runs play/pause twice, leaving the play state as it was. */
static void t7_23_double_click_is_fullscreen_only(Window* win)
{
    require_fixture_anim4_gif();
    test_p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    bool fullscreen_before = window_is_fullscreen(win);
    bool playing_before    = ui_bar_playing(window_bar(win));
    int play_pause_before  = test_input_command_exec_count(win, CMD_PLAY_PAUSE);
    int fullscreen_cmd_before = test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN);

    test_ui_mouse_double_click(win, 300, 100);   /* press, release, double-click, release */

    expect(window_is_fullscreen(win) != fullscreen_before,
           "the double-click did not toggle fullscreen");
    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == fullscreen_cmd_before + 1,
           "the double-click ran fullscreen %d times, expected once",
           test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) - fullscreen_cmd_before);
    expect(test_input_command_exec_count(win, CMD_PLAY_PAUSE) - play_pause_before == 2,
           "the double-click ran play/pause %d times, expected twice (one per release)",
           test_input_command_exec_count(win, CMD_PLAY_PAUSE) - play_pause_before);
    expect(ui_bar_playing(window_bar(win)) == playing_before,
           "a double-click left the media %s; it was %s",
           ui_bar_playing(window_bar(win)) ? "playing" : "paused",
           playing_before ? "playing" : "paused");

    test_ui_send_key(win, VK_ESCAPE);
    expect(window_is_fullscreen(win) == fullscreen_before, "ESC did not restore the window");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.24 */

/* The control-bar band is UI: a click inside it is not a click on the media and
 * does not play or pause anything. */
static void t7_24_band_click_is_not_a_media_click(Window* win)
{
    require_fixture_anim4_gif();
    test_p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int band_top = test_band_top(win);
    expect(band_top > 0, "the bar is visible but has no band");

    int before = test_input_command_exec_count(win, CMD_PLAY_PAUSE);
    test_ui_mouse_click(win, cw - 2, band_top + 2);
    expect(test_input_command_exec_count(win, CMD_PLAY_PAUSE) == before,
           "a click inside the band played/paused the media");

    /* The same gesture above the band does. */
    test_ui_mouse_click(win, cw / 2, band_top / 2);
    expect(test_input_command_exec_count(win, CMD_PLAY_PAUSE) == before + 1,
           "a click on the media did not play/pause");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.25 */

/* A release with no press ends nothing: it is not counted as a click and
 * dispatches no command. */
static void t7_25_release_without_press(Window* win)
{
    require_fixture_anim4_gif();
    test_p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    int clicks_before  = test_input_click_count(win);
    int play_pause     = test_input_command_exec_count(win, CMD_PLAY_PAUSE);
    bool playing        = ui_bar_playing(window_bar(win));

    test_ui_mouse_up(win, 300, 100);
    expect(test_input_click_count(win) == clicks_before,
           "a release with no press counted as %d click(s)",
           test_input_click_count(win) - clicks_before);
    expect(test_input_command_exec_count(win, CMD_PLAY_PAUSE) == play_pause,
           "a release with no press played/paused the media");
    expect(ui_bar_playing(window_bar(win)) == playing, "a release with no press changed the playing state");

    /* A press that does come first makes the release a click. */
    test_ui_mouse_down(win, 300, 100);
    test_ui_mouse_up(win, 300, 100);
    expect(test_input_click_count(win) == clicks_before + 1,
           "press+release counted %d clicks", test_input_click_count(win) - clicks_before);
    expect(test_input_command_exec_count(win, CMD_PLAY_PAUSE) == play_pause + 1,
           "press+release did not dispatch play/pause");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.26 */

/* A bar control takes the keyboard focus when it is clicked. The dispatch hands
 * it back to the window, so the keyboard shortcuts keep working after any bar
 * interaction. */
static void t7_26_focus_returns_to_the_window_after_a_bar_click(Window* win)
{
    require_fixture_seed8_png();
    test_p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 800, 600);

    HWND fullscreen = ui_bar_control(window_bar(win), SLOT_FULLSCREEN);
    expect(fullscreen != NULL, "the fullscreen control does not exist");

    gle_warnif(!app_SetFocus(test_app(), fullscreen));            /* what a real click does */
    expect(app_GetFocus(test_app()) == fullscreen, "the control did not take the focus");

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN));
    ui_invalidate(window_render(win));
    expect(app_GetFocus(test_app()) == window_handle(win),
           "the focus stayed on the bar control: keys would never reach the window");

    /* The window has the focus again, so a shortcut still runs. */
    int before = test_input_command_exec_count(win, CMD_ZOOM_CYCLE);
    test_ui_send_key(win, 'O');
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == before + 1,
           "the zoom shortcut did not run after a bar click");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.29 */

/* `pan-invert` flips the direction the pan commands move the media: with it on,
 * a pan command moves the media the way its name says instead of steering the
 * view in that direction. */
static void t7_29_pan_invert(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    config_set(cfg, "zoom-step", "0.5");    /* one press = 4 px of an 8 px media */

    static const struct { Command cmd; int dx, dy; const char* name; } pans[] = {
        { CMD_PAN_LEFT,  4,  0, "pan-left" },
        { CMD_PAN_RIGHT, -4,  0, "pan-right" },
        { CMD_PAN_UP,    0,  4, "pan-up" },
        { CMD_PAN_DOWN,  0, -4, "pan-down" },
    };

    for (int invert = 0; invert < 2; ++invert) {
        config_set(cfg, "pan-invert", invert ? "true" : "false");

        for (size_t i = 0; i < countof(pans); ++i) {
            Transform* view = media_view(render_media(window_render(win)));
            test_reset_view_zoom(render_media(window_render(win)));
            transform_set_mode(view, ZOOM_HUNDRED);
            ui_invalidate(window_render(win));

            MediaRect before = test_display_rect(win);
            test_press(win, pans[i].cmd, 1);
            MediaRect after = test_display_rect(win);

            int want_x = invert ? -pans[i].dx : pans[i].dx;
            int want_y = invert ? -pans[i].dy : pans[i].dy;
            expect(after.x0 - before.x0 == want_x && after.y0 - before.y0 == want_y,
                  "pan-invert=%s: %s moves the media by (%d,%d), got (%d,%d)",
                  invert ? "true" : "false", pans[i].name, want_x, want_y,
                  after.x0 - before.x0, after.y0 - before.y0);
        }
    }

    config_set(cfg, "pan-invert", "false");
    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.50 */

/* A real double-click reaches a bar button as press, release, double-click,
 * release. Each release clicks - the presses do not - so the command runs
 * twice, on the two releases. */
static void t7_50_bar_button_double_click_runs_twice(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    window_set_fullscreen(win, false);
    Frame* f = test_scene(win, "seed8.png", 800, 600);
    config_set(cfg, "zoom-step", "0.1");
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    test_input_pump(win);          /* the composite lays the band out */

    HWND btn = ui_bar_control(window_bar(win), SLOT_ZOOMIN);
    expect(btn != NULL, "the Zoom-in control does not exist");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMIN), "the Zoom-in control is not in the band");

    int before = test_input_command_exec_count(win, CMD_ZOOM_IN);

    gle_warnif(!app_PostMessageW(test_app(), btn, WM_LBUTTONDOWN,   0, 0)); test_input_pump(win);
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == before,
           "the first press ran the command");

    gle_warnif(!app_PostMessageW(test_app(), btn, WM_LBUTTONUP,     0, 0)); test_input_pump(win);
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == before + 1,
           "the first release did not run the command");

    gle_warnif(!app_PostMessageW(test_app(), btn, WM_LBUTTONDBLCLK, 0, 0)); test_input_pump(win);
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == before + 1,
           "the second press ran the command");

    gle_warnif(!app_PostMessageW(test_app(), btn, WM_LBUTTONUP,     0, 0)); test_input_pump(win);
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == before + 2,
           "the second release did not run the command");

    long long zn = 0, zd = 0;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
    expect(zn == 121 && zd == 100, "the double-click zoomed to %lld/%lld, expected 121/100",
           zn, zd);

    /* A control dropped from a narrow band answers nothing, double-click included. */
    test_window_set_size_logical(win, 130, 120);
    ui_invalidate(window_render(win));
    test_input_pump(win);
    int zoom_out_before = test_input_command_exec_count(win, CMD_ZOOM_OUT);
    gle_warnif(!app_PostMessageW(test_app(), ui_bar_control(window_bar(win), SLOT_ZOOMOUT), WM_LBUTTONDBLCLK, 0, 0));
    test_input_pump(win);
    expect(test_input_command_exec_count(win, CMD_ZOOM_OUT) == zoom_out_before,
           "a dropped Zoom-out still answered a double-click");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.51 */

/* The middle button held on the media turns the pointer's height into a zoom
 * dial: up zooms in, down zooms out, one middle-zoom-step of the zoom per screen
 * pixel, held about the point the press landed on. A sideways move does nothing,
 * and the release ends the mode. */
static void t7_51_middle_button_zoom(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "never");
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);
    config_set(cfg, "middle-zoom-step", "0.04");   /* 25 px of travel doubles the zoom */

    Transform* view = media_view(render_media(window_render(win)));
    transform_set_mode(view, ZOOM_HUNDRED);   /* the 100x50 media at (50,75)-(150,125) */
    ui_invalidate(window_render(win));

    /* The press fixes the zoom anchor: client (80,90) is media pixel (30,15). */
    test_ui_mouse_middle_down(win, 80, 90);
    expect(test_input_middle_zoom(win), "the middle press on the media did not open the zoom mode");

    test_ui_mouse_move(win, 80, 65);
    long long n, d;
    transform_zoom_rational(view, &n, &d);
    expect(n == 2 && d == 1, "25 px up zoomed to %lld/%lld, expected 2/1", n, d);

    MediaRect r = test_display_rect(win);
    expect(r.x0 == 20 && r.y0 == 60 && r.dw == 200 && r.dh == 100,
          "zooming about the press point (80,90) gives (%d,%d)-(%d,%d), expected (20,60)-(220,160)",
          r.x0, r.y0, r.x1, r.y1);

    /* A sideways move carries no zoom and does not move the anchor. */
    test_ui_mouse_move(win, 150, 65);
    transform_zoom_rational(view, &n, &d);
    expect(n == 2 && d == 1, "a horizontal move zoomed to %lld/%lld", n, d);
    MediaRect held = test_display_rect(win);
    expect(held.x0 == 20 && held.y0 == 60, "a sideways move shifted the media to (%d,%d)",
          held.x0, held.y0);

    /* 12 px down: the zoom drops by 12/25 of itself, still about (80,90). */
    test_ui_mouse_move(win, 150, 77);
    transform_zoom_rational(view, &n, &d);
    expect(n == 26 && d == 25, "12 px down zoomed to %lld/%lld, expected 26/25", n, d);
    r = test_display_rect(win);
    expect(r.x0 == 49 && r.y0 == 74 && r.dw == 104 && r.dh == 52,
          "the anchor stayed where the press landed: (%d,%d)-(%d,%d), expected (49,74)-(153,126)",
          r.x0, r.y0, r.x1, r.y1);

    /* The release closes the mode: the pointer keeps moving, nothing zooms. */
    test_ui_mouse_middle_up(win, 150, 77);
    expect(!test_input_middle_zoom(win), "the middle release left the zoom mode open");
    expect(app_GetCapture(test_app()) == NULL, "the middle release left the mouse captured");

    test_ui_mouse_move(win, 100, 20);
    transform_zoom_rational(view, &n, &d);
    expect(n == 26 && d == 25, "a move after the release zoomed to %lld/%lld", n, d);

    /* The press itself zooms nothing: the dial starts where it was pressed. */
    test_ui_mouse_middle_down(win, 100, 100);
    transform_zoom_rational(view, &n, &d);
    expect(n == 26 && d == 25, "the press alone zoomed to %lld/%lld", n, d);
    test_ui_mouse_middle_up(win, 100, 100);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.52 */

/* While the zoom mode is in effect the pointer is the vertical resize arrow. A
 * press inside the control-bar band is UI: it opens no mode and takes no
 * capture, and the pointer stays the window's arrow. The hold shares the mouse
 * capture with a left drag, and lets go of it when both are over; a capture the
 * system takes away ends the mode. */
static void t7_52_middle_zoom_pointer(Window* win)
{
    require_fixture_media100x50_ppm();
    test_p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 600, 400);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int band_top = test_band_top(win);
    expect(band_top > 0, "the bar is visible but has no band");

    HCURSOR arrow = LoadCursor(NULL, IDC_ARROW);
    HCURSOR zoom  = LoadCursor(NULL, IDC_SIZENS);
    gle_warnif(!arrow);
    gle_warnif(!zoom);

    expect(input_cursor_at(win, cw / 2, band_top / 2) == arrow,
           "the pointer over the media is not the arrow");

    test_ui_mouse_middle_down(win, cw / 2, band_top / 2);
    expect(test_input_middle_zoom(win), "the middle press on the media did not open the zoom mode");
    expect(input_cursor_at(win, cw / 2, band_top / 2) == zoom,
          "the held middle button does not show the vertical zoom arrow");
    expect(input_cursor_at(win, cw - 2, band_top + 2) == zoom,
          "the zoom mode follows the pointer into the band");

    /* WM_SETCURSOR is never delivered while the mouse is captured, so the press
     * installs the pointer shape itself. */
    SetCursor(input_cursor_at(win, cw / 2, band_top / 2));
    POINT p;
    if (GetCursorPos(&p)) expect(GetCursor() == zoom, "the middle hold left the pointer as something else");

    test_ui_mouse_middle_up(win, cw / 2, band_top / 2);
    expect(!test_input_middle_zoom(win), "the release did not close the zoom mode");
    expect(input_cursor_at(win, cw / 2, band_top / 2) == arrow, "the pointer kept the zoom arrow after the release");
    expect(app_GetCapture(test_app()) == NULL, "the release left the mouse captured");

    /* A press inside the band: no mode, no capture, no pointer change. */
    test_ui_mouse_middle_down(win, cw - 2, band_top + 2);
    expect(!test_input_middle_zoom(win), "a middle press inside the band opened the zoom mode");
    expect(app_GetCapture(test_app()) == NULL, "a middle press inside the band took the mouse capture");
    expect(input_cursor_at(win, cw - 2, band_top + 2) == arrow, "the pointer inside the band changed shape");
    test_ui_mouse_middle_up(win, cw - 2, band_top + 2);

    /* A left drag and the zoom hold share the capture: the drag's release hands
     * it back only once the hold has ended. */
    test_ui_mouse_down(win, cw / 2, band_top / 2);
    test_ui_mouse_middle_down(win, cw / 2, band_top / 2);
    test_ui_mouse_up(win, cw / 2, band_top / 2);
    expect(app_GetCapture(test_app()) == window_handle(win),
          "the drag's release dropped the capture the zoom hold still needs");
    test_ui_mouse_middle_up(win, cw / 2, band_top / 2);
    expect(app_GetCapture(test_app()) == NULL, "the capture stayed after the hold and the drag both ended");

    /* A lost capture ends the mode: the pointer stops zooming. */
    test_ui_mouse_middle_down(win, cw / 2, band_top / 2);
    gle_warnif(!app_ReleaseCapture(test_app()));   /* the capture is taken away */
    test_input_pump(win);
    expect(!test_input_middle_zoom(win), "a lost capture left the zoom mode open");
    expect(input_cursor_at(win, cw / 2, band_top / 2) == arrow, "the lost capture kept the zoom pointer");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.53 */

/* A fullscreen toggle moves the window under a pointer that is still held down,
 * and the system reports the pointer's new client position as a WM_MOUSEMOVE.
 * That move is not a drag: the media does not pan and the release is still a
 * click. */
static void t7_53_fullscreen_toggle_under_a_held_press(Window* win)
{
    require_fixture_anim4_gif();
    test_p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int band_top = test_band_top(win);
    expect(band_top > 0, "the bar is visible but has no band");

    const int px = cw / 2, py = band_top / 2;      /* a point on the media */
    POINT phys = { px, py };                       /* the pointer's screen spot */
    gle_warnif(!app_ClientToScreen(test_app(), window_handle(win), &phys));

    int clicks_before = test_input_click_count(win);
    int drags_before  = test_input_drag_count(win);
    int play_pause    = test_input_command_exec_count(win, CMD_PLAY_PAUSE);

    test_ui_mouse_down(win, px, py);
    window_set_fullscreen(win, true);

    /* The position the system's move carries: the same screen spot, seen from
     * the client area the window now has. */
    POINT moved = phys;
    gle_warnif(!app_ScreenToClient(test_app(), window_handle(win), &moved));

    MediaRect before;
    transform_rect(media_view(render_media(window_render(win))), &before);

    test_ui_mouse_move(win, moved.x, moved.y);
    expect(!test_input_drag_active(win), "the move the toggle injected started a drag");

    MediaRect after;
    transform_rect(media_view(render_media(window_render(win))), &after);
    expect(after.x0 == before.x0 && after.y0 == before.y0 && after.x1 == after.x1 && after.y1 == before.y1,
           "the injected move panned the media from (%d,%d)-(%d,%d) to (%d,%d)-(%d,%d)",
           before.x0, before.y0, before.x1, before.y1, after.x0, after.y0, after.x1, after.y1);

    test_ui_mouse_up(win, moved.x, moved.y);
    expect(test_input_drag_count(win) == drags_before, "the press counted as %d drag(s)",
           test_input_drag_count(win) - drags_before);
    expect(test_input_click_count(win) == clicks_before + 1,
           "the release after the toggle counted %d clicks",
           test_input_click_count(win) - clicks_before);
    expect(test_input_command_exec_count(win, CMD_PLAY_PAUSE) == play_pause + 1,
           "the release after the toggle did not run play/pause");

    /* The same on the way out of fullscreen. */
    int cw2 = 0, ch2 = 0;
    window_get_client_size(win, &cw2, &ch2);
    POINT phys2 = { cw2 / 2, ch2 / 2 };
    gle_warnif(!app_ClientToScreen(test_app(), window_handle(win), &phys2));

    test_ui_mouse_down(win, phys2.x, phys2.y);
    window_set_fullscreen(win, false);

    moved = phys2;
    gle_warnif(!app_ScreenToClient(test_app(), window_handle(win), &moved));

    test_ui_mouse_move(win, moved.x, moved.y);
    expect(!test_input_drag_active(win), "the move the restore injected started a drag");
    test_ui_mouse_up(win, moved.x, moved.y);

    expect(test_input_drag_count(win) == drags_before, "the restore counted %d drag(s)",
           test_input_drag_count(win) - drags_before);
    expect(test_input_click_count(win) == clicks_before + 2,
           "the two toggles counted %d clicks so far", test_input_click_count(win) - clicks_before);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.54 */

/* The double-click message stands for the second press of the pair: the press
 * handling runs first, so the gesture runs while that press is still held. A
 * fullscreen toggle started by the gesture then re-anchors the press, and the
 * move the system injects for the window that just moved under the pointer is
 * neither a drag nor a pan. */
static void t7_54_double_click_press_is_held_for_its_gesture(Window* win)
{
    require_fixture_anim4_gif();
    test_p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int band_top = test_band_top(win);
    const int px = cw / 2, py = band_top / 2;

    POINT phys = { px, py };                       /* the pointer's screen spot */
    gle_warnif(!app_ClientToScreen(test_app(), window_handle(win), &phys));

    bool fullscreen_before = window_is_fullscreen(win);
    int clicks_before      = test_input_click_count(win);
    int drags_before       = test_input_drag_count(win);
    int play_pause         = test_input_command_exec_count(win, CMD_PLAY_PAUSE);
    int fullscreen_cmd     = test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN);

    /* The messages one double-click really is, in the order they arrive: press,
     * release, second press, then the release that closes the second press. */
    test_ui_mouse_down(win, px, py);
    test_ui_mouse_up(win, px, py);
    gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_LBUTTONDBLCLK, 0, MAKELONG(px, py)));
    test_input_pump(win);

    expect(window_is_fullscreen(win) != fullscreen_before, "the double-click did not toggle fullscreen");
    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == fullscreen_cmd + 1,
           "the double-click ran fullscreen %d times, expected once",
           test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) - fullscreen_cmd);

    /* Where the pointer still sits, seen from the window the toggle produced. */
    POINT moved = phys;
    gle_warnif(!app_ScreenToClient(test_app(), window_handle(win), &moved));

    expect(test_input_drag_start_x(win) == moved.x && test_input_drag_start_y(win) == moved.y,
           "the press the double-click stands for is not anchored to the window it ran in "
           "(anchor %d,%d, pointer %d,%d)",
           test_input_drag_start_x(win), test_input_drag_start_y(win), moved.x, moved.y);

    MediaRect before;
    transform_rect(media_view(render_media(window_render(win))), &before);

    /* The move the system delivers for the window moving under the held pointer. */
    test_ui_mouse_move(win, moved.x, moved.y);
    expect(!test_input_drag_active(win), "the move the toggle injected started a drag");

    MediaRect after;
    transform_rect(media_view(render_media(window_render(win))), &after);
    expect(after.x0 == before.x0 && after.y0 == before.y0 && after.x1 == after.x1 && after.y1 == before.y1,
           "the injected move panned the media from (%d,%d)-(%d,%d) to (%d,%d)-(%d,%d)",
           before.x0, before.y0, before.x1, before.y1, after.x0, after.y0, after.x1, after.y1);

    test_ui_mouse_up(win, moved.x, moved.y);
    expect(test_input_drag_count(win) == drags_before, "the double-click counted %d drag(s)",
           test_input_drag_count(win) - drags_before);
    expect(test_input_click_count(win) == clicks_before + 2,
           "the double-click counted %d clicks, expected two (one per release)",
           test_input_click_count(win) - clicks_before);
    expect(test_input_command_exec_count(win, CMD_PLAY_PAUSE) == play_pause + 2,
           "the double-click ran play/pause %d times, expected twice",
           test_input_command_exec_count(win, CMD_PLAY_PAUSE) - play_pause);

    test_frame_free(f);
}

/* ------------------------------------------------------ registration */

const Test phase7_input_tests[] = {
    INTEGRATION_TEST("T7.15", "click plays/pauses, right-click opens the menu", t7_15_click_and_right_click),
    INTEGRATION_TEST("T7.16", "a menu item runs the same command as the key", t7_16_menu_equals_key),
    INTEGRATION_TEST("T7.17", "controls are laid out inside the band", t7_17_controls_fit_the_band),
    INTEGRATION_TEST("T7.18", "a narrow window drops what does not fit", t7_18_narrow_window),
    INTEGRATION_TEST("T7.19", "seek and volume are real track bars", t7_19_seek_and_volume),
    INTEGRATION_TEST("T7.20", "the play/pause button mirrors the playing state", t7_20_play_pause_button),
    INTEGRATION_TEST("T7.21", "a reload of the entry on screen restarts playback", t7_21_reload_of_the_same_entry_restarts_playback),
    INTEGRATION_TEST("T7.22", "a disabled or dropped control dispatches nothing", t7_22_unusable_controls_dispatch_nothing),
    INTEGRATION_TEST("T7.23", "the press/double-click/release pair only toggles fullscreen", t7_23_double_click_is_fullscreen_only),
    INTEGRATION_TEST("T7.24", "a click inside the band is not a click on the media", t7_24_band_click_is_not_a_media_click),
    INTEGRATION_TEST("T7.25", "a release without a press is not a click", t7_25_release_without_press),
    INTEGRATION_TEST("T7.26", "a bar click returns the focus to the window", t7_26_focus_returns_to_the_window_after_a_bar_click),
    INTEGRATION_TEST("T7.29", "pan-invert reverses the direction the pan commands move the media", t7_29_pan_invert),
    INTEGRATION_TEST("T7.50", "a double-click on a bar button runs its command twice", t7_50_bar_button_double_click_runs_twice),
    INTEGRATION_TEST("T7.51", "the middle button zooms with the pointer's vertical movement", t7_51_middle_button_zoom),
    INTEGRATION_TEST("T7.52", "the middle-button zoom pointer, the band and the capture", t7_52_middle_zoom_pointer),
    INTEGRATION_TEST("T7.53", "a fullscreen toggle under a held press neither pans nor drags", t7_53_fullscreen_toggle_under_a_held_press),
    INTEGRATION_TEST("T7.54", "the press a double-click stands for is held when its gesture runs", t7_54_double_click_press_is_held_for_its_gesture),
    TEST_TABLE_END,
};
