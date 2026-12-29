#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase7_controls.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../anim.h"
#include "../ui_bar.h"
#include "../ui_menu.h"
#include "../input.h"
#include "../config.h"
#include "../util.h"
#include "../vieworder.h"

#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * Phase 7, the bindings: how a trigger reaches a command. Keys carry modifiers,
 * mouse gestures carry an area, and one command can have several triggers.
 * -------------------------------------------------------------------------- */

static void bar_always(Window* win)
{
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "always");
    ui_invalidate(window_render(win));
}

static bool bound_key(Command cmd, int vk, int mods)
{
    Config* cfg = app_config(test_app());
    for (int i = 0; i < test_config_binding_count(cfg, cmd); ++i) {
        const Binding* b = test_config_binding(cfg, cmd, i);
        if (b && b->kind == TRIG_KEY && b->code == vk && b->mods == mods) return true;
    }
    return false;
}

static bool bound_gesture(Command cmd, int gesture, int area)
{
    Config* cfg = app_config(test_app());
    for (int i = 0; i < test_config_binding_count(cfg, cmd); ++i) {
        const Binding* b = test_config_binding(cfg, cmd, i);
        if (b && b->kind == TRIG_MOUSE && b->code == gesture && b->area == area) return true;
    }
    return false;
}

/* -------------------------------------------------------------- T7.105 */

/* The multimedia keys are plain key codes: they run the commands the config
 * binds them to, exactly like any other key. */
static void t7_105_multimedia_keys(Window* win)
{
    require_fixture_anim4_gif();
    Config* cfg = window_config(win);
    bar_always(win);
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    static const struct { int vk; Command cmd; } keys[] = {
        { VK_MEDIA_PLAY_PAUSE, CMD_PLAY_PAUSE },
        { VK_MEDIA_NEXT_TRACK, CMD_NEXT       },
        { VK_MEDIA_PREV_TRACK, CMD_PREV       },
        { VK_VOLUME_MUTE,      CMD_VOLUME_MUTE},
        { VK_VOLUME_UP,        CMD_VOLUME_UP  },
        { VK_VOLUME_DOWN,      CMD_VOLUME_DOWN},
    };

    for (size_t i = 0; i != countof(keys); ++i) {
        expect(bound_key(keys[i].cmd, keys[i].vk, 0),
               "no command is bound to key code %d", keys[i].vk);

        int before = test_input_command_exec_count(win, keys[i].cmd);
        test_ui_send_key(win, keys[i].vk);
        expect(test_input_command_exec_count(win, keys[i].cmd) == before + 1,
               "key code %d ran command %d %d times",
               keys[i].vk, (int)keys[i].cmd,
               test_input_command_exec_count(win, keys[i].cmd) - before);
    }

    /* A multimedia key with no trigger on it runs nothing. */
    config_set(cfg, "bind-play-pause", "space");
    int before = test_input_command_exec_count(win, CMD_PLAY_PAUSE);
    test_ui_send_key(win, VK_MEDIA_PLAY_PAUSE);
    expect(test_input_command_exec_count(win, CMD_PLAY_PAUSE) == before,
           "media_play_pause still ran play/pause after being unbound");
    config_set(cfg, "bind-play-pause", "space, left_click_on_display, media_play_pause");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.55 */

/* The mouse back and forward buttons navigate, in the display area as well as in
 * the control-bar band: they are bound to the "anywhere" area. */
static void t7_55_mouse_back_and_forward(Window* win)
{
    require_fixture_seed8_png();
    require_fixture_seed64_png();
    require_fixture_seed16_png();
    bar_always(win);
    Frame* f = test_scene(win, "seed8.png", 600, 400);
    ui_invalidate(window_render(win));

    /* Back/forward navigate: the order has to hold a neighbour on each side of
     * the cursor for those commands to run at all. */
    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed64.png");
    char* c = fixture_path("seed16.png");
    const char* order[3] = { a, b, c };
    vo_seed(window_view_order(win), order, 3, b);
    free(a);
    free(b);
    free(c);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int band_top = test_band_top(win);
    expect(band_top > 0, "the bar is visible but has no band");

    int prev_before = test_input_command_exec_count(win, CMD_PREV);
    int next_before = test_input_command_exec_count(win, CMD_NEXT);

    test_ui_mouse_back_click(win, 8, band_top + 2);        /* inside the band */
    test_ui_mouse_forward_click(win, cw / 2, band_top / 2); /* on the media */

    expect(test_input_command_exec_count(win, CMD_PREV) == prev_before + 1,
           "the mouse back button did not run prev");
    expect(test_input_command_exec_count(win, CMD_NEXT) == next_before + 1,
           "the mouse forward button did not run next");

    /* The arrow keys keep working beside them. */
    test_ui_send_key(win, VK_LEFT);
    test_ui_send_key(win, VK_RIGHT);
    expect(test_input_command_exec_count(win, CMD_PREV) == prev_before + 2 &&
           test_input_command_exec_count(win, CMD_NEXT) == next_before + 2,
           "the arrows stopped running prev/next");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.56 */

/* A gesture bound "_on_display" fires only above the control-bar band; the same
 * gesture without the suffix fires everywhere. */
static void t7_56_gesture_area(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    bar_always(win);
    Frame* f = test_scene(win, "seed8.png", 600, 400);
    ui_invalidate(window_render(win));

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int band_top = test_band_top(win);

    config_set(cfg, "bind-explorer", "mouse_forward_on_display");
    expect(bound_gesture(CMD_SHOW_IN_EXPLORER, GEST_FORWARD_BUTTON, AREA_DISPLAY),
           "bind-explorer lost its media-restricted trigger");

    int before = test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER);
    test_ui_mouse_forward_click(win, 8, band_top + 2);
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == before,
           "a forward click inside the band ran the media-only trigger");

    test_ui_mouse_forward_click(win, cw / 2, band_top / 2);
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == before + 1,
           "a forward click on the media did not run the trigger");

    /* The same trigger without the suffix covers the band too. */
    config_set(cfg, "bind-explorer", "mouse_forward");
    test_ui_mouse_forward_click(win, 8, band_top + 2);
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == before + 2,
           "the unrestricted forward click ignored the band");

    config_set(cfg, "bind-explorer", "u");
    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.57 */

/* Right-click opens the context menu only while no command is bound to it. Once
 * a command takes the gesture, the menu stays closed. */
static void t7_57_bound_gesture_replaces_the_menu(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "seed8.png", 600, 400);
    ui_invalidate(window_render(win));

    int menus_before = test_ui_menu_show_count(window_menu(win));
    int zoom_before  = test_input_command_exec_count(win, CMD_ZOOM_OUT);
    test_ui_mouse_right_click(win, 300, 100);
    expect(test_ui_menu_show_count(window_menu(win)) == menus_before + 1, "the right click did not open the menu");
    expect(test_input_command_exec_count(win, CMD_ZOOM_OUT) == zoom_before,
           "an unbound right click ran a command");

    config_set(cfg, "bind-zoom-out", "minus, right_click");
    menus_before = test_ui_menu_show_count(window_menu(win));
    zoom_before  = test_input_command_exec_count(win, CMD_ZOOM_OUT);
    test_ui_mouse_right_click(win, 300, 100);
    expect(test_ui_menu_show_count(window_menu(win)) == menus_before,
           "a bound right click still opened the menu");
    expect(test_input_command_exec_count(win, CMD_ZOOM_OUT) == zoom_before + 1,
           "the bound right click did not run zoom-out");

    config_set(cfg, "bind-zoom-out", "minus");
    test_ui_mouse_right_click(win, 300, 100);
    expect(test_ui_menu_show_count(window_menu(win)) == menus_before + 1,
           "the menu did not come back after the gesture was unbound");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.58 */

/* A binding matches only with exactly the modifiers it names: 'w' pans up, and
 * Ctrl+w does not. */
static void t7_58_modifier_bindings(Window* win)
{
    require_fixture_anim4_gif();
    Config* cfg = window_config(win);
    bar_always(win);
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    expect(bound_key(CMD_ZOOM_IN, VK_OEM_PLUS, 0), "zoom-in is not bound to plus");
    expect(!bound_key(CMD_ZOOM_IN, VK_OEM_PLUS, KEY_MOD_SHIFT),
           "zoom-in is also bound to shift+plus");

    int zoom_before = test_input_command_exec_count(win, CMD_ZOOM_IN);
    test_ui_send_key_combo(win, VK_OEM_PLUS, KEY_MOD_SHIFT);
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == zoom_before,
           "shift+plus ran the plain 'plus' binding");
    expect(test_input_modifier_state(win) == 0, "the injected shift key is still held");

    test_ui_send_key_combo(win, VK_OEM_PLUS, 0);
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == zoom_before + 1,
           "plus without modifiers did not zoom in");

    /* A command bound to a modifier combination does not answer the bare key. */
    expect(bound_key(CMD_SETTINGS, 'P', KEY_MOD_CTRL), "settings is not bound to ctrl+p");
    int settings_before = test_input_command_exec_count(win, CMD_SETTINGS);
    test_ui_send_key(win, 'P');
    expect(test_input_command_exec_count(win, CMD_SETTINGS) == settings_before,
           "the bare 'p' ran the ctrl+p binding");
    test_ui_send_key_combo(win, 'P', KEY_MOD_CTRL);
    expect(test_input_command_exec_count(win, CMD_SETTINGS) == settings_before + 1,
           "ctrl+p did not open settings");

    /* Two triggers on one command: both run it. */
    config_set(cfg, "bind-mute", "m, volume_mute");
    int mute_before = test_input_command_exec_count(win, CMD_VOLUME_MUTE);
    test_ui_send_key(win, 'M');
    test_ui_send_key(win, VK_VOLUME_MUTE);
    expect(test_input_command_exec_count(win, CMD_VOLUME_MUTE) == mute_before + 2,
           "the two mute triggers ran %d commands",
           test_input_command_exec_count(win, CMD_VOLUME_MUTE) - mute_before);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.59 */

/* The frame steps are bound to ',' and '.' - the OEM key codes a keyboard
 * sends for those characters. */
static void t7_59_frame_step_keys(Window* win)
{
    require_fixture_anim4_gif();
    Config* cfg = window_config(win);
    bar_always(win);
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    expect(bound_key(CMD_PREV_FRAME, VK_OEM_COMMA, 0), "prev-frame is not bound to comma");
    expect(bound_key(CMD_NEXT_FRAME, VK_OEM_PERIOD, 0), "next-frame is not bound to period");

    anim_set_playing(media_anim(render_media(window_render(win))), false);
    ui_invalidate(window_render(win));

    int prev_before = test_input_command_exec_count(win, CMD_PREV_FRAME);
    int next_before = test_input_command_exec_count(win, CMD_NEXT_FRAME);

    /* Each step is settled before the next one, so the steps accumulate. */
    test_ui_send_key(win, VK_OEM_COMMA);
    expect(test_anim_wait_quiet(media_anim(render_media(window_render(win))), 2000), "the step back did not settle");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 3, "the comma key moved the frame to %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));

    test_ui_send_key(win, VK_OEM_PERIOD);
    expect(test_anim_wait_quiet(media_anim(render_media(window_render(win))), 2000), "the first step forward did not settle");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "the period key wrapped to frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));

    test_ui_send_key(win, VK_OEM_PERIOD);
    expect(test_anim_wait_quiet(media_anim(render_media(window_render(win))), 2000), "the second step forward did not settle");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 1, "the period key moved to frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));

    test_ui_send_key(win, VK_OEM_COMMA);
    expect(test_anim_wait_quiet(media_anim(render_media(window_render(win))), 2000), "the last step did not settle");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "wrapping back landed on frame %d", test_anim_frame_index(media_anim(render_media(window_render(win)))));

    expect(test_input_command_exec_count(win, CMD_PREV_FRAME) == prev_before + 2,
           "the comma key stepped %d frames back",
           test_input_command_exec_count(win, CMD_PREV_FRAME) - prev_before);
    expect(test_input_command_exec_count(win, CMD_NEXT_FRAME) == next_before + 2,
           "the period key stepped %d frames forward",
           test_input_command_exec_count(win, CMD_NEXT_FRAME) - next_before);

    /* 'none' removes the triggers entirely: the keys then do nothing. */
    config_set(cfg, "bind-next-frame", "none");
    next_before = test_input_command_exec_count(win, CMD_NEXT_FRAME);
    test_ui_send_key(win, VK_OEM_PERIOD);
    expect(test_input_command_exec_count(win, CMD_NEXT_FRAME) == next_before,
           "period still stepped after the binding was removed");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.60 */

/* The middle mouse button is a gesture like the others: it can be bound. */
static void t7_60_middle_click(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    bar_always(win);
    Frame* f = test_scene(win, "seed8.png", 600, 400);
    ui_invalidate(window_render(win));

    config_set(cfg, "bind-zoom-cycle", "o, middle_click_on_display");
    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int band_top = test_band_top(win);

    int before = test_input_command_exec_count(win, CMD_ZOOM_CYCLE);
    test_ui_mouse_middle_click(win, 8, band_top + 2);
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == before,
           "a middle click inside the band ran the media-only trigger");

    test_ui_mouse_middle_click(win, cw / 2, band_top / 2);
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == before + 1,
           "a middle click on the media did not cycle the zoom");

    /* 'o' still works beside it. */
    test_ui_send_key(win, 'O');
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == before + 2,
           "the middle-click binding displaced the 'o' key");

    config_set(cfg, "bind-zoom-cycle", "o");
    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.61 */

/* Ctrl+w closes the window and everything hanging off it; the object itself
 * lives until window_destroy(). */
static void t7_61_close_app(void)
{
    require_fixture_seed8_png();
    Window* win = window_create(test_app(), NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    bar_always(win);
    Frame* f = test_scene(win, "seed8.png", 600, 400);
    ui_invalidate(window_render(win));

    expect(window_handle(win) != NULL, "the close test has no window");
    expect(bound_key(CMD_CLOSE_APP, 'W', KEY_MOD_CTRL), "close-app is not bound to ctrl+w");

    int pan_before   = test_input_command_exec_count(win, CMD_PAN_UP);
    int close_before = test_input_command_exec_count(win, CMD_CLOSE_APP);

    test_ui_send_key(win, 'W');
    expect(test_input_command_exec_count(win, CMD_PAN_UP) == pan_before + 1,
           "the plain 'w' stopped panning");
    expect(test_input_command_exec_count(win, CMD_CLOSE_APP) == close_before,
           "the bare 'w' ran the ctrl+w binding");

    test_ui_send_key_combo(win, 'W', KEY_MOD_CTRL);
    expect(test_input_command_exec_count(win, CMD_CLOSE_APP) == close_before + 1,
           "ctrl+w did not run the close command");
    expect(window_handle(win) == NULL, "the close request left the window open");

    /* The closed object is finished: a new window carries the teardown. */
    window_destroy(win);
    expect(win = window_create(test_app(), NULL), "a second window could not be created: %s",
           util_last_error());
    bar_always(win);

    test_frame_free(f);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.62 */

/* A mixed trigger list survives a write/read cycle in canonical form, and an
 * unusable trigger leaves the list untouched. */
static void t7_62_binding_round_trip(void)
{
    Config* cfg = app_config(test_app());
    test_config_here("t7-62.ini");

    config_set(cfg, "bind-next", "right, mouse_forward_on_display, shift+n, media_next");
    expect(test_config_binding_count(cfg, CMD_NEXT) == 4,
           "bind-next carries %d triggers", test_config_binding_count(cfg, CMD_NEXT));

    char* text = test_config_value_text(cfg, "bind-next");
    expect(text && strcmp(text, "right, mouse_forward_on_display, shift+n, media_next") == 0,
           "bind-next serialises as '%s'", text ? text : "");
    free(text);

    config_save(cfg);
    expect(config_load_file(cfg, config_path(cfg)), "the written config did not reload");

    expect(test_config_binding_count(cfg, CMD_NEXT) == 4,
           "the reloaded bind-next carries %d triggers", test_config_binding_count(cfg, CMD_NEXT));
    expect(bound_gesture(CMD_NEXT, GEST_FORWARD_BUTTON, AREA_DISPLAY),
           "the reloaded list lost the media-restricted gesture");
    expect(bound_key(CMD_NEXT, 'N', KEY_MOD_SHIFT), "the reloaded list lost shift+n");

    /* More triggers than the table holds are refused. */
    expect(!config_set(cfg, "bind-next", "a, b, c, d, e, f, g, h, i"),
           "a list of 9 triggers was accepted");
    expect(test_config_binding_count(cfg, CMD_NEXT) == 4,
           "the rejected list changed bind-next to %d triggers",
           test_config_binding_count(cfg, CMD_NEXT));
    expect(test_config_warning_count(cfg) >= 1, "the oversized list produced no warning");
}

/* -------------------------------------------------------------- T7.85 */

/* Explorer answers 'u'; 'l' is the seek-forward key now, so it runs nothing for
 * Explorer. The seek pair and the 'k' alias are bound by default. */
static void t7_85_explorer_and_seek_keys(Window* win)
{
    require_fixture_seed8_png();
    bar_always(win);
    Frame* f = test_scene(win, "seed8.png", 600, 400);
    ui_invalidate(window_render(win));

    expect(bound_key(CMD_SHOW_IN_EXPLORER, 'U', 0), "explorer is not bound to u");
    expect(!bound_key(CMD_SHOW_IN_EXPLORER, 'L', 0), "explorer is still bound to l");
    expect(bound_key(CMD_SEEK_BACK, 'J', 0), "seek-back is not bound to j");
    expect(bound_key(CMD_SEEK_FORWARD, 'L', 0), "seek-forward is not bound to l");
    expect(bound_key(CMD_PLAY_PAUSE, 'K', 0), "play/pause is not bound to k");

    int explorer_before = test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER);
    test_ui_send_key(win, 'L');
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == explorer_before,
           "'l' still reveals the file in Explorer");

    test_ui_send_key(win, 'U');
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == explorer_before + 1,
           "'u' did not run the explorer command");

    /* A still image cannot seek: the seek keys run their commands but do nothing. */
    int seek_before = test_input_command_exec_count(win, CMD_SEEK_FORWARD);
    test_ui_send_key(win, 'L');
    expect(test_input_command_exec_count(win, CMD_SEEK_FORWARD) == seek_before + 1,
           "'l' did not run the seek-forward command");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.86 */

/* The seek keys jump along the run by seek-step-seconds: an animation lands on
 * the frame that covers that time, and a jump past either end stays at it. */
static void t7_86_seek_keys_step_an_animation(Window* win)
{
    require_fixture_slow75_gif();
    Config* cfg = window_config(win);
    bar_always(win);
    Frame* f = test_scene(win, "slow75.gif", 600, 400);
    ui_invalidate(window_render(win));

    Anim* anim = media_anim(render_media(window_render(win)));
    expect(anim != NULL, "slow75.gif carries no playback object");
    if (!anim) { test_frame_free(f); return; }

    anim_set_playing(anim, false);
    expect(test_anim_wait_quiet(anim, 2000), "the animation did not come to rest");
    expect(test_anim_frame_index(anim) == 0, "the animation starts at frame %d",
           test_anim_frame_index(anim));

    int back_before    = test_input_command_exec_count(win, CMD_SEEK_BACK);
    int forward_before = test_input_command_exec_count(win, CMD_SEEK_FORWARD);

    /* Nothing lies before the first frame. */
    test_ui_send_key(win, 'J');
    expect(test_anim_wait_quiet(anim, 2000), "the seek back did not settle");
    expect(test_anim_frame_index(anim) == 0, "the seek back landed on frame %d",
           test_anim_frame_index(anim));

    /* One frame per second: the default ten-second step is ten frames. */
    test_ui_send_key(win, 'L');
    expect(test_anim_wait_quiet(anim, 2000), "the forward seek did not settle");
    expect(test_anim_frame_index(anim) == 10, "the ten-second step landed on frame %d",
           test_anim_frame_index(anim));
    expect(test_ui_bar_seek_position(window_bar(win)) == 10,
           "the seek bar reads %d after the step", test_ui_bar_seek_position(window_bar(win)));

    test_ui_send_key(win, 'J');
    expect(test_anim_wait_quiet(anim, 2000), "the second seek back did not settle");
    expect(test_anim_frame_index(anim) == 0, "the seek back landed on frame %d",
           test_anim_frame_index(anim));

    /* The step is a config value, and a jump past the end stops at the last frame. */
    config_set(cfg, "seek-step-seconds", "3");
    test_ui_send_key(win, 'L');
    expect(test_anim_wait_quiet(anim, 2000), "the three-second step did not settle");
    expect(test_anim_frame_index(anim) == 3, "a three-second step landed on frame %d",
           test_anim_frame_index(anim));

    config_set(cfg, "seek-step-seconds", "3600");
    test_ui_send_key(win, 'L');
    expect(test_anim_wait_quiet(anim, 2000), "the oversized step did not settle");
    expect(test_anim_frame_index(anim) == 74, "a jump past the end landed on frame %d",
           test_anim_frame_index(anim));

    expect(test_input_command_exec_count(win, CMD_SEEK_BACK)    == back_before + 2,
           "'j' ran %d seek-back commands",
           test_input_command_exec_count(win, CMD_SEEK_BACK) - back_before);
    expect(test_input_command_exec_count(win, CMD_SEEK_FORWARD) == forward_before + 3,
           "'l' ran %d seek-forward commands",
           test_input_command_exec_count(win, CMD_SEEK_FORWARD) - forward_before);

    config_set(cfg, "seek-step-seconds", "10");
    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.87 */

/* "_on_split_divider" limits a gesture to the split separator and is written back
 * as it was read; an unknown suffix is not a trigger. */
static void t7_87_separator_gesture_area(void)
{
    Config* cfg = app_config(test_app());
    config_set(cfg, "bind-auto-separator", "double_click_on_split_divider, f12");
    expect(test_config_warning_count(cfg) == 0, "the separator trigger list produced %d warnings",
           test_config_warning_count(cfg));
    expect(bound_gesture(CMD_AUTO_SEPARATOR, GEST_DOUBLE_CLICK, AREA_SEPARATOR),
           "the double click is not bound to the separator area");
    expect(bound_key(CMD_AUTO_SEPARATOR, VK_F12, 0), "f12 was not read as a key trigger");

    char* text = test_config_value_text(cfg, "bind-auto-separator");
    expect(text && strcmp(text, "double_click_on_split_divider, f12") == 0,
           "the list reads back as \"%s\"", text ? text : "(none)");
    free(text);

    expect(!config_set(cfg, "bind-auto-separator", "double_click_on_divider"),
           "a gesture with an unknown suffix was accepted");
    expect(test_config_warning_count(cfg) == 1, "the rejected trigger produced %d warnings",
           test_config_warning_count(cfg));

    config_set(cfg, "bind-auto-separator", "double_click_on_split_divider");
    test_config_clear_warnings(cfg);
}

/* -------------------------------------------------------------- T7.109 */

/* The most specific area whose command can run takes the gesture: a click in the
 * first quarter of the display runs the quarter binding and nothing above it, a
 * click elsewhere on the display runs the display binding, and only a click in the
 * band - which is neither display area - reaches the "anywhere" trigger. */
static void t7_109_specific_area_wins(Window* win)
{
    require_fixture_seed8_png();
    bar_always(win);
    Frame* f = test_scene(win, "seed8.png", 800, 600);
    ui_invalidate(window_render(win));

    Config* cfg = window_config(win);
    config_set(cfg, "bind-zoom-cycle", "left_click_on_display_left_quarter");
    config_set(cfg, "bind-explorer",   "left_click");

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int band_top = test_band_top(win);
    int y = band_top / 2;

    int zoom_before = test_input_command_exec_count(win, CMD_ZOOM_CYCLE);
    int pause_before = test_input_command_exec_count(win, CMD_PLAY_PAUSE);
    int explorer_before = test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER);

    test_ui_mouse_click(win, 1, y);
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == zoom_before + 1,
           "the click in the first quarter ran no quarter binding");
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == explorer_before,
           "the quarter click also ran the anywhere binding");

    /* The display area has its own binding (the default play/pause click), so the
     * general "anywhere" one is skipped. */
    test_ui_mouse_click(win, cw / 2, y);
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == zoom_before + 1,
           "the click in the middle ran the quarter binding");
    expect(test_input_command_exec_count(win, CMD_PLAY_PAUSE) == pause_before + 1,
           "the click in the middle ran no display binding");
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == explorer_before,
           "the click in the middle also ran the anywhere binding");

    /* The band is neither of the display areas: only the general trigger answers it. */
    explorer_before = test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER);
    pause_before = test_input_command_exec_count(win, CMD_PLAY_PAUSE);
    test_ui_mouse_click(win, cw / 2, band_top + 2);
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == explorer_before + 1,
           "the click inside the band ran no binding");
    expect(test_input_command_exec_count(win, CMD_PLAY_PAUSE) == pause_before,
           "the click inside the band ran the display binding");

    config_set(cfg, "bind-explorer", "u");
    config_set(cfg, "bind-zoom-cycle", "o");
    test_frame_free(f);
}

const Test phase7_binding_tests[] = {
    INTEGRATION_TEST("T7.105", "the multimedia keys run their commands",                t7_105_multimedia_keys),
    INTEGRATION_TEST("T7.55", "the mouse back and forward buttons navigate",           t7_55_mouse_back_and_forward),
    INTEGRATION_TEST("T7.56", "a media-only gesture ignores clicks in the band",       t7_56_gesture_area),
    INTEGRATION_TEST("T7.57", "a bound right click replaces the context menu",         t7_57_bound_gesture_replaces_the_menu),
    INTEGRATION_TEST("T7.58", "bindings match their modifiers exactly",                t7_58_modifier_bindings),
    INTEGRATION_TEST("T7.59", "the frame steps are bound to ',' and '.'",              t7_59_frame_step_keys),
    INTEGRATION_TEST("T7.60", "the middle mouse button can be bound",                  t7_60_middle_click),
    UNIT_TEST("T7.61", "ctrl+w closes the window",                              t7_61_close_app),
    UNIT_TEST("T7.62", "trigger lists survive a write/read cycle",              t7_62_binding_round_trip),
    INTEGRATION_TEST("T7.85", "Explorer answers 'u' and the seek keys are bound", t7_85_explorer_and_seek_keys),
    INTEGRATION_TEST("T7.86", "the seek keys step an animation by the configured seconds", t7_86_seek_keys_step_an_animation),
    UNIT_TEST("T7.87", "the split-divider gesture area",                          t7_87_separator_gesture_area),
    INTEGRATION_TEST("T7.109", "the most specific area that can run takes the gesture", t7_109_specific_area_wins),
    TEST_TABLE_END
};
