#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase7.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../media_overlay.h"
#include "../loaderthread.h"
#include "../ui_bar.h"
#include "../ui_menu.h"
#include "../icons.h"
#include "../input.h"
#include "../config.h"
#include "../vieworder.h"
#include "../transform.h"
#include "../util.h"
#include "../stubs.h"

#include <stdlib.h>
#include <string.h>
#include <commctrl.h>

/* --------------------------------------------------------------------------
   Phase 7's right-click menu: which entries it carries, which of them the
   current state greys, and what invoking one does.
   -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T7.11 */

/* Every command with a label is on the menu; the media-gated ones (play/pause,
   the frame steps, the volume trio) only when the media on screen can use them.
   A command whose triggers are all removed stays on the menu if the media
   supports the action. The zoom rules and "Enter fullscreen" carry no binding:
   the menu is their only trigger. */
static void t7_11_menu_items(Window* win)
{
    static const Command bound[] = {
        CMD_PREV, CMD_NEXT, CMD_TOGGLE_FULLSCREEN, CMD_EXIT_FULLSCREEN, CMD_RENAME,
        CMD_SHOW_IN_EXPLORER, CMD_ZOOM_CYCLE, CMD_ZOOM_IN, CMD_ZOOM_OUT,
        CMD_PAN_LEFT, CMD_PAN_RIGHT, CMD_PAN_UP, CMD_PAN_DOWN,
        CMD_SETTINGS, CMD_OPEN_EXTERNALLY, CMD_RELOAD, CMD_COPY_FILENAME, CMD_COPY_REFERENCE,
        CMD_MOVE_TO_TRASH, CMD_CLOSE_APP
    };
    static const Command unbound[] = {
        CMD_ENTER_FULLSCREEN, CMD_ZOOM_AUTO, CMD_ZOOM_FIT, CMD_ZOOM_FILL, CMD_ZOOM_HUNDRED
    };
    static const Command gated[] = {
        CMD_PLAY_PAUSE, CMD_PREV_FRAME, CMD_NEXT_FRAME,
        CMD_SEEK_BACK, CMD_SEEK_FORWARD,
        CMD_VOLUME_UP, CMD_VOLUME_DOWN, CMD_VOLUME_MUTE
    };
    const int bound_n   = (int)countof(bound);
    const int unbound_n = (int)countof(unbound);
    const int gated_n   = (int)countof(gated);

    for (size_t i = 0; i != bound_n; ++i)
        expect(test_config_binding_count(bound[i]) > 0,
               "command %d has no default binding", (int)bound[i]);

    Frame* still = test_scene(win, "seed8.png", 400, 300);
    test_frame_free(still);
    int items = test_ui_menu_item_count(window_menu(win));
    expect(items == bound_n + unbound_n,
           "a still image without audio has %d menu entries, expected %d",
           items, bound_n + unbound_n);

    for (size_t i = 0; i != bound_n; ++i)
        expect(p7_menu_index_of(win, bound[i]) >= 0,
               "the menu is missing command %d", (int)bound[i]);
    for (size_t i = 0; i != unbound_n; ++i)
        expect(p7_menu_index_of(win, unbound[i]) >= 0,
               "the menu is missing command %d", (int)unbound[i]);
    for (size_t i = 0; i != gated_n; ++i)
        expect(p7_menu_index_of(win, gated[i]) < 0,
               "a still image offers the media-only command %d", (int)gated[i]);

    expect(p7_menu_index_of(win, CMD_RENAME_CONFIRM) < 0,
           "the rename popup's buttons are on the context menu");
    expect(p7_menu_index_of(win, CMD_RENAME_CANCEL)  < 0,
           "the rename popup's buttons are on the context menu");

    /* A video with a sound track: play/pause, the frame steps and the three
       volume entries. */
    Frame* movie = test_scene(win, "video_av.mkv", 400, 300);
    test_frame_free(movie);
    items = test_ui_menu_item_count(window_menu(win));
    expect(items == bound_n + unbound_n + gated_n,
           "with animation and audio the menu has %d entries, expected %d",
           items, bound_n + unbound_n + gated_n);

    expect(p7_menu_index_of(win, CMD_PLAY_PAUSE)    >= 0, "a playing video has no Play/pause entry");
    expect(p7_menu_index_of(win, CMD_PREV_FRAME)    >= 0, "a video has no Previous frame entry");
    expect(p7_menu_index_of(win, CMD_NEXT_FRAME)    >= 0, "a video has no Next frame entry");
    expect(p7_menu_index_of(win, CMD_VOLUME_UP)     >= 0, "media with audio has no Volume up entry");
    expect(p7_menu_index_of(win, CMD_VOLUME_DOWN)   >= 0, "media with audio has no Volume down entry");
    expect(p7_menu_index_of(win, CMD_VOLUME_MUTE)   >= 0, "media with audio has no mute entry");

    /* Every command with a label and a trigger is reachable through the menu. */
    for (Command cmd = 1; cmd < CMD_COUNT; ++cmd) {
        if (!ui_menu_label(cmd)) continue;           /* commands the menu never lists */
        if (test_config_binding_count(cmd) == 0) continue;
        expect(p7_menu_index_of(win, cmd) >= 0,
               "the menu has no entry for command %d", cmd);
    }

    /* Dropping all triggers of an action does not remove it from the menu. */
    config_set("bind-settings", "none");
    expect(test_config_binding_count(CMD_SETTINGS) == 0,
           "bind-settings still reports %d triggers", test_config_binding_count(CMD_SETTINGS));
    expect(p7_menu_index_of(win, CMD_SETTINGS) >= 0, "an unbound action left the menu");
    config_set("bind-settings", "ctrl+p");

    int open_at = p7_menu_index_of(win, CMD_OPEN_EXTERNALLY);
    expect(open_at >= 0, "the menu offers no \"Open in default program\" entry");
    expect(strcmp(test_ui_menu_item_text(window_menu(win), open_at), "Open in default program") == 0,
           "that entry reads \"%s\"", test_ui_menu_item_text(window_menu(win), open_at));

    /* Every entry has text, maps to a real command, and appears exactly once. */
    for (int i = 0; i < items; ++i) {
        expect(test_ui_menu_item_text(window_menu(win), i)[0] != 0, "menu item %d has no text", i);
        Command cmd = test_ui_menu_item_command(window_menu(win), i);
        expect(cmd != CMD_NONE, "menu item %d carries no command", i);
        expect(p7_menu_index_of(win, cmd) == i, "command %d is on the menu twice", cmd);
    }

    test_close_scene(win, NULL);
}

/* -------------------------------------------------------------- T7.27 */

/* The keyless menu actions do something: Volume up/down step the thumb, mute
   silences it, and each entry is dispatched as its own command. */
static void t7_27_menu_volume_actions(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "video_av.mkv", 800, 300);

    ui_invalidate(window_render(win));

    int up   = p7_menu_index_of(win, CMD_VOLUME_UP);
    int down = p7_menu_index_of(win, CMD_VOLUME_DOWN);
    int mute = p7_menu_index_of(win, CMD_VOLUME_MUTE);
    expect(up >= 0 && down >= 0 && mute >= 0, "the menu is missing a volume entry");

    int before = test_input_command_exec_count(CMD_VOLUME_UP);
    ui_bar_set_volume(window_bar(win), 40);

    test_ui_menu_invoke(window_menu(win), up);                     /* 40 -> 50 */
    expect(ui_bar_volume(window_bar(win)) == 50, "Volume up from 40 gave %d", ui_bar_volume(window_bar(win)));
    expect(test_input_command_exec_count(CMD_VOLUME_UP) == before + 1,
           "the Volume up entry did not dispatch its command");

    test_ui_menu_invoke(window_menu(win), down);                   /* 50 -> 40 */
    test_ui_menu_invoke(window_menu(win), down);                   /* 40 -> 30 */
    expect(ui_bar_volume(window_bar(win)) == 30, "two Volume down steps from 50 gave %d",
           ui_bar_volume(window_bar(win)));

    /* Steps stop at the top of the range instead of overshooting it. */
    for (int i = 0; i < 12; ++i) test_ui_menu_invoke(window_menu(win), up);
    expect(ui_bar_volume(window_bar(win)) == 100, "Volume up ended at %d, not 100", ui_bar_volume(window_bar(win)));

    test_ui_menu_invoke(window_menu(win), mute);
    expect(test_ui_bar_volume_muted(window_bar(win)), "the mute entry did not mute");
    expect(ui_bar_effective_volume(window_bar(win)) == 0, "mute left the effective volume at %d",
           ui_bar_effective_volume(window_bar(win)));
    expect(ui_bar_volume(window_bar(win)) == 100, "mute moved the slider to %d", ui_bar_volume(window_bar(win)));

    /* Adjusting the level while muted lifts the override. */
    ui_bar_set_volume(window_bar(win), 40);
    expect(!test_ui_bar_volume_muted(window_bar(win)), "a level change left the media muted");
    expect(ui_bar_effective_volume(window_bar(win)) == 40, "the new level reads %d",
           ui_bar_effective_volume(window_bar(win)));

    test_ui_menu_invoke(window_menu(win), mute);                       /* muted again, level 40 kept */
    expect(ui_bar_effective_volume(window_bar(win)) == 0, "the second mute gave %d",
           ui_bar_effective_volume(window_bar(win)));
    test_ui_menu_invoke(window_menu(win), mute);                       /* the level comes back */
    expect(!test_ui_bar_volume_muted(window_bar(win)), "the second mute did not unmute");
    expect(ui_bar_effective_volume(window_bar(win)) == 40, "unmute gave %d", ui_bar_effective_volume(window_bar(win)));

    /* The track bar's own thumb follows the bar's model. */
    HWND vol = ui_bar_control(window_bar(win), SLOT_VOLUME);
    expect(vol != NULL, "the volume control is gone");
    expect((int)SendMessageW(vol, TBM_GETPOS, 0, 0) == 40,
           "the volume control reports a thumb at %d",
           (int)SendMessageW(vol, TBM_GETPOS, 0, 0));

    test_close_scene(win, f);
}

/* -------------------------------------------------------------- T7.45 */

/* An entry the current state cannot carry stays on the menu greyed: no
   view-order neighbour, no fullscreen to leave, no zoomable media. Invoking a
   greyed entry dispatches nothing. */
static void t7_45_unusable_menu_entries_are_greyed(Window* win)
{
    p7_bar_always();

    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed16.png");
    char* c = fixture_path("seed64.png");
    const char* order[3] = { a, b, c };

    Frame* f = test_scene(win, "seed8.png", 600, 400);
    vo_seed(window_view_order(win), order, 3, a);
    config_set("loop-vieworder", "false");
    ui_invalidate(window_render(win));

    int prev_at  = p7_menu_index_of(win, CMD_PREV);
    int next_at  = p7_menu_index_of(win, CMD_NEXT);
    int toggle_at = p7_menu_index_of(win, CMD_TOGGLE_FULLSCREEN);
    int enter_at  = p7_menu_index_of(win, CMD_ENTER_FULLSCREEN);
    int exit_at  = p7_menu_index_of(win, CMD_EXIT_FULLSCREEN);
    expect(prev_at >= 0 && next_at >= 0 && toggle_at >= 0 && enter_at >= 0 && exit_at >= 0,
           "the menu is missing a navigation entry");

    /* Outside fullscreen: "Exit fullscreen" is there, but cannot be used. */
    expect(!window_is_fullscreen(win), "the scene starts in fullscreen");
    expect(!test_ui_menu_item_enabled(window_menu(win), exit_at),
           "Exit fullscreen is enabled although the window is not fullscreen");
    int exit_before = test_input_command_exec_count(CMD_EXIT_FULLSCREEN);
    expect(!test_ui_menu_invoke(window_menu(win), exit_at), "the greyed Exit fullscreen entry was invoked");
    expect(test_input_command_exec_count(CMD_EXIT_FULLSCREEN) == exit_before,
           "the greyed entry ran %d commands",
           test_input_command_exec_count(CMD_EXIT_FULLSCREEN) - exit_before);
    expect(!window_is_fullscreen(win), "the greyed entry changed the fullscreen state");

    /* Outside fullscreen both the toggle and "Enter fullscreen" are usable, and
       each of them enters fullscreen. */
    expect(test_ui_menu_item_enabled(window_menu(win), toggle_at), "the Fullscreen entry is greyed");
    expect(test_ui_menu_item_enabled(window_menu(win), enter_at), "the Enter fullscreen entry is greyed");
    expect(test_ui_menu_invoke(window_menu(win), enter_at), "the Enter fullscreen entry could not be invoked");
    expect(window_is_fullscreen(win), "the Enter fullscreen entry did not enter fullscreen");
    expect(test_ui_menu_invoke(window_menu(win), toggle_at), "the Fullscreen entry could not be invoked");
    expect(!window_is_fullscreen(win), "the Fullscreen entry did not leave fullscreen");

    /* Inside fullscreen the toggle is still usable, "Enter fullscreen" is not. */
    expect(test_ui_menu_invoke(window_menu(win), toggle_at), "the Fullscreen entry could not be invoked");
    expect(window_is_fullscreen(win), "the Fullscreen entry did not enter fullscreen");
    expect(!test_ui_menu_item_enabled(window_menu(win), enter_at),
          "Enter fullscreen is enabled although the window is fullscreen");
    int enter_before = test_input_command_exec_count(CMD_ENTER_FULLSCREEN);
    expect(!test_ui_menu_invoke(window_menu(win), enter_at), "the greyed Enter fullscreen entry was invoked");
    expect(test_input_command_exec_count(CMD_ENTER_FULLSCREEN) == enter_before,
           "the greyed Enter fullscreen entry ran %d commands",
           test_input_command_exec_count(CMD_ENTER_FULLSCREEN) - enter_before);
    expect(window_is_fullscreen(win), "the greyed Enter fullscreen entry left fullscreen");

    /* Inside fullscreen the exit entry is usable and leaves it. */
    expect(test_ui_menu_item_enabled(window_menu(win), exit_at), "Exit fullscreen is greyed inside fullscreen");
    expect(test_ui_menu_invoke(window_menu(win), exit_at), "the Exit fullscreen entry could not be invoked");
    expect(test_input_command_exec_count(CMD_EXIT_FULLSCREEN) == exit_before + 1,
           "the Exit fullscreen entry ran %d commands",
           test_input_command_exec_count(CMD_EXIT_FULLSCREEN) - exit_before);
    expect(!window_is_fullscreen(win), "Exit fullscreen stayed fullscreen");
    expect(!test_ui_menu_item_enabled(window_menu(win), exit_at), "Exit fullscreen is enabled after leaving fullscreen");

    /* Neighbours: the first item with looping off has no previous one. */
    vo_set_index(window_view_order(win), 0);
    ui_invalidate(window_render(win));
    expect(!test_ui_menu_item_enabled(window_menu(win), prev_at), "Prev is enabled at the first item with looping off");
    expect(!test_ui_menu_invoke(window_menu(win), prev_at), "the greyed Prev entry was invoked");
    expect(vo_index(window_view_order(win)) == 0, "the greyed Prev moved the view-order to %d", vo_index(window_view_order(win)));

    expect(test_ui_menu_item_enabled(window_menu(win), next_at), "Next is greyed although a second item exists");
    expect(test_ui_menu_invoke(window_menu(win), next_at), "the Next entry could not be invoked");
    expect(vo_index(window_view_order(win)) == 1, "Next moved the view-order to %d, expected 1", vo_index(window_view_order(win)));
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "navigation to the second item never finished");

    /* Turning looping on makes Prev usable again without a reload. */
    config_set("loop-vieworder", "true");
    ui_invalidate(window_render(win));
    expect(test_ui_menu_item_enabled(window_menu(win), prev_at), "loop-vieworder=true did not enable Prev");
    expect(test_ui_menu_invoke(window_menu(win), prev_at), "the enabled Prev entry could not be invoked");
    expect(vo_index(window_view_order(win)) == 0, "looping from the second item landed on %d", vo_index(window_view_order(win)));

    /* Pure text has no zoom: the zoom entries stay, greyed. */
    char* txt = fixture_path("notes.txt");
    test_render_load(window_render(win), txt);
    free(txt);
    ui_invalidate(window_render(win));

    long long zn = 0, zd = 0;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
    static const Command zoom_cmds[] = { CMD_ZOOM_CYCLE, CMD_ZOOM_AUTO, CMD_ZOOM_FIT,
                                         CMD_ZOOM_FILL, CMD_ZOOM_HUNDRED,
                                         CMD_ZOOM_IN, CMD_ZOOM_OUT };
    for (size_t i = 0; i < countof(zoom_cmds); ++i) {
        int at = p7_menu_index_of(win, zoom_cmds[i]);
        expect(at >= 0, "the menu has no entry for command %d", (int)zoom_cmds[i]);
        expect(!test_ui_menu_item_enabled(window_menu(win), at),
              "the zoom entry \"%s\" is enabled for a text file",
              test_ui_menu_item_text(window_menu(win), at));
        expect(!test_ui_menu_invoke(window_menu(win), at), "the greyed zoom entry was invoked");
    }
    long long zn_after = 0, zd_after = 0;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn_after, &zd_after);
    expect(zn_after == zn && zd_after == zd,
           "the greyed zoom entries changed the zoom to %lld/%lld", zn_after, zd_after);

    free(a); free(b); free(c);
    window_set_fullscreen(win, false);
    test_close_scene(win, f);
}

/* -------------------------------------------------------------- T7.47 */

/* Pan and zoom need media that actually shows something: with nothing loaded, or
   with a file whose decode failed and whose error text stands in place of the
   media, those entries are greyed and the band's zoom buttons are disabled.
   "Open in default program", "Show in Explorer", "Rename file" and
   "Copy filename" need only the file, so they are greyed only when there is no
   file at all. */
static void t7_47_menu_entries_need_viewable_media(Window* win)
{
    p7_bar_always();

    char* a = fixture_path("seed8.png");
    const char* order[1] = { a };

    Frame* f = test_scene(win, "seed8.png", 600, 400);
    vo_seed(window_view_order(win), order, 1, a);
    ui_invalidate(window_render(win));

    static const Command cmds[] = { CMD_PAN_LEFT, CMD_PAN_RIGHT, CMD_PAN_UP,
                                    CMD_PAN_DOWN, CMD_ZOOM_CYCLE, CMD_ZOOM_IN,
                                    CMD_ZOOM_OUT, CMD_OPEN_EXTERNALLY,
                                    CMD_SHOW_IN_EXPLORER, CMD_RENAME,
                                    CMD_COPY_FILENAME, CMD_COPY_REFERENCE,
                                    CMD_MOVE_TO_TRASH };
    const size_t n = countof(cmds);

    for (size_t i = 0; i < n; ++i) {
        int at = p7_menu_index_of(win, cmds[i]);
        expect(at >= 0, "the menu has no entry for command %d", (int)cmds[i]);
        expect(test_ui_menu_item_enabled(window_menu(win), at),
               "the entry \"%s\" is greyed although media is on screen",
               test_ui_menu_item_text(window_menu(win), at));
        expect(test_ui_menu_invoke(window_menu(win), at), "the entry \"%s\" could not be invoked",
               test_ui_menu_item_text(window_menu(win), at));
    }
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_ZOOMFIT), "the zoom button is disabled with media loaded");

    test_media_clear(render_media(window_render(win)));
    ui_invalidate(window_render(win));

    for (size_t i = 0; i < n; ++i) {
        int at = p7_menu_index_of(win, cmds[i]);
        expect(at >= 0, "the menu lost the entry for command %d", (int)cmds[i]);
        expect(!test_ui_menu_item_enabled(window_menu(win), at),
               "the entry \"%s\" is enabled with no media loaded", test_ui_menu_item_text(window_menu(win), at));

        int ran = test_input_command_exec_count(cmds[i]);
        expect(!test_ui_menu_invoke(window_menu(win), at), "the greyed entry \"%s\" was invoked", test_ui_menu_item_text(window_menu(win), at));
        expect(test_input_command_exec_count(cmds[i]) == ran,
               "the greyed entry \"%s\" ran %d commands", test_ui_menu_item_text(window_menu(win), at),
               test_input_command_exec_count(cmds[i]) - ran);
    }

    expect(test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMFIT), "the zoom button vanished with no media loaded");
    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_ZOOMFIT), "the zoom button is enabled with no media loaded");
    expect(ui_bar_command_for_id(window_bar(win), UI_BAR_CONTROL_ID(SLOT_ZOOMIN)) == CMD_NONE,
           "the disabled zoom-in control carries command %d",
           ui_bar_command_for_id(window_bar(win), UI_BAR_CONTROL_ID(SLOT_ZOOMIN)));

    test_render_load(window_render(win), a);
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "the reload never finished");
    ui_invalidate(window_render(win));

    for (size_t i = 0; i < n; ++i) {
        int at = p7_menu_index_of(win, cmds[i]);
        expect(test_ui_menu_item_enabled(window_menu(win), at), "the entry \"%s\" stayed greyed after the reload",
               test_ui_menu_item_text(window_menu(win), at));
    }
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_ZOOMFIT), "the zoom button stayed disabled after the reload");

    /* A file whose decode failed: its error text stands in place of the media. */
    char* bad = fixture_path("truncated.png");
    test_render_load(window_render(win), bad);
    ui_invalidate(window_render(win));
    expect(media_error_text(render_media(window_render(win)))[0], "the broken file did not produce an error view");

    for (size_t i = 0; i < n; ++i) {
        Command cmd = cmds[i];
        int at = p7_menu_index_of(win, cmd);
        bool usable = (cmd == CMD_OPEN_EXTERNALLY ||
                       cmd == CMD_SHOW_IN_EXPLORER ||
                       cmd == CMD_RENAME ||
                       cmd == CMD_COPY_FILENAME ||
                       cmd == CMD_COPY_REFERENCE ||
                       cmd == CMD_MOVE_TO_TRASH);

        expect(test_ui_menu_item_enabled(window_menu(win), at) == usable,
               "the entry \"%s\" is %s for a file displayed as an error",
               test_ui_menu_item_text(window_menu(win), at), usable ? "greyed" : "enabled");

        int ran = test_input_command_exec_count(cmd);
        bool invoked = test_ui_menu_invoke(window_menu(win), at);
        expect(invoked == usable, "invoking the entry \"%s\" returned %d",
               test_ui_menu_item_text(window_menu(win), at), invoked ? 1 : 0);
        expect(test_input_command_exec_count(cmd) - ran == (usable ? 1 : 0),
               "the entry \"%s\" ran %d commands", test_ui_menu_item_text(window_menu(win), at),
               test_input_command_exec_count(cmd) - ran);
    }

    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_ZOOMFIT), "the zoom button is live for a failed load");
    expect(test_media_open_button(media_overlay(render_media(window_render(win)))) && IsWindowEnabled(test_media_open_button(media_overlay(render_media(window_render(win))))),
           "the error view's Open Externally control is unusable");

    free(bad);
    free(a);
    test_close_scene(win, f);
}

/* -------------------------------------------------------------- T7.51 */

/* The frame entries are on the menu only for animated media, are clickable
   there, carry their own glyphs and dispatch their own commands. */
static void t7_51_menu_frame_entries(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 600, 400);
    ui_invalidate(window_render(win));
    expect(p7_menu_index_of(win, CMD_PREV_FRAME) < 0, "a still image has a Previous frame entry");
    expect(p7_menu_index_of(win, CMD_NEXT_FRAME) < 0, "a still image has a Next frame entry");

    Frame* g = test_scene(win, "anim4.gif", 600, 400);
    test_frame_free(g);
    ui_invalidate(window_render(win));
    int prev_at = p7_menu_index_of(win, CMD_PREV_FRAME);
    int next_at = p7_menu_index_of(win, CMD_NEXT_FRAME);
    expect(prev_at >= 0 && next_at >= 0, "animated media has no frame entry");

    expect(strcmp(test_ui_menu_item_text(window_menu(win), prev_at), "Previous frame") == 0,
           "the frame entry reads \"%s\"", test_ui_menu_item_text(window_menu(win), prev_at));
    expect(strcmp(test_ui_menu_item_text(window_menu(win), next_at), "Next frame") == 0,
           "the frame entry reads \"%s\"", test_ui_menu_item_text(window_menu(win), next_at));

    unsigned char mask[64 * 64];
    expect(test_icon_mask(CMD_PREV_FRAME, 32, mask), "the Previous frame entry has no glyph");
    expect(test_icon_mask(CMD_NEXT_FRAME, 32, mask), "the Next frame entry has no glyph");

    expect(test_ui_menu_item_enabled(window_menu(win), prev_at) && test_ui_menu_item_enabled(window_menu(win), next_at),
           "a frame entry is greyed for animated media");

    int prev_before = test_input_command_exec_count(CMD_PREV_FRAME);
    int next_before = test_input_command_exec_count(CMD_NEXT_FRAME);
    expect(test_ui_menu_invoke(window_menu(win), prev_at), "the Previous frame entry could not be invoked");
    expect(test_ui_menu_invoke(window_menu(win), next_at), "the Next frame entry could not be invoked");
    expect(test_input_command_exec_count(CMD_PREV_FRAME) == prev_before + 1,
           "the Previous frame entry ran %d commands",
           test_input_command_exec_count(CMD_PREV_FRAME) - prev_before);
    expect(test_input_command_exec_count(CMD_NEXT_FRAME) == next_before + 1,
           "the Next frame entry ran %d commands",
           test_input_command_exec_count(CMD_NEXT_FRAME) - next_before);

    test_close_scene(win, f);
}

/* -------------------------------------------------------------- T7.52 */

/* "Copy filename" puts the absolute path of the file on screen onto the
   clipboard. With no file it is on the menu but greyed, and invoking it copies
   nothing. */
static void t7_52_menu_copy_filename(Window* win)
{
    p7_bar_always();

    char* a = fixture_path("seed8.png");
    const char* order[1] = { a };

    Frame* f = test_scene(win, "seed8.png", 600, 400);
    vo_seed(window_view_order(win), order, 1, a);
    ui_invalidate(window_render(win));

    int at = p7_menu_index_of(win, CMD_COPY_FILENAME);
    expect(at >= 0, "the menu has no \"Copy filename\" entry");
    expect(strcmp(test_ui_menu_item_text(window_menu(win), at), "Copy filename") == 0,
           "the entry reads \"%s\"", test_ui_menu_item_text(window_menu(win), at));

    unsigned char mask[64 * 64];
    expect(test_icon_mask(CMD_COPY_FILENAME, 32, mask),
           "the \"Copy filename\" entry has no glyph");

    expect(test_ui_menu_item_enabled(window_menu(win), at), "the entry is greyed with a file on screen");

    int before = test_input_command_exec_count(CMD_COPY_FILENAME);
    expect(test_ui_menu_invoke(window_menu(win), at), "the entry could not be invoked");
    expect(test_input_command_exec_count(CMD_COPY_FILENAME) == before + 1,
           "the entry ran %d commands",
           test_input_command_exec_count(CMD_COPY_FILENAME) - before);

    const char* copied = test_last_clipboard();
    char* want = heap_absolute_path(media_current_path(render_media(window_render(win))));
    expect(copied && copied[0], "nothing reached the clipboard");
    expect(want && strcmp(copied, want) == 0,
           "the clipboard holds \"%s\", expected the absolute path \"%s\"",
           copied ? copied : "(null)", want ? want : "(null)");
    free(want);

    /* No media on screen: the entry stays, but is greyed and does nothing. */
    test_media_clear(render_media(window_render(win)));
    ui_invalidate(window_render(win));
    at = p7_menu_index_of(win, CMD_COPY_FILENAME);
    expect(at >= 0, "the menu lost the \"Copy filename\" entry");
    expect(!test_ui_menu_item_enabled(window_menu(win), at), "the entry is enabled with no file loaded");
    expect(!test_ui_menu_invoke(window_menu(win), at), "the greyed entry was invoked");

    free(a);
    test_close_scene(win, f);
}

/* -------------------------------------------------------------- T7.53 */

/* Mute is a soft override: the slider keeps the level, the media is silent, and
   any level change unmutes. Unmuting restores the level that was there before. */
static void t7_53_mute_is_a_soft_override(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "video_av.mkv", 800, 300);
    ui_invalidate(window_render(win));

    ui_bar_set_volume(window_bar(win), 60);
    expect(!test_ui_bar_volume_muted(window_bar(win)), "the media starts muted");
    expect(ui_bar_effective_volume(window_bar(win)) == 60, "unmuted, the volume is %d",
           ui_bar_effective_volume(window_bar(win)));

    ui_bar_toggle_mute(window_bar(win));
    expect(test_ui_bar_volume_muted(window_bar(win)), "the first mute did not mute");
    expect(ui_bar_effective_volume(window_bar(win)) == 0, "muted, the volume is %d",
           ui_bar_effective_volume(window_bar(win)));
    expect(ui_bar_volume(window_bar(win)) == 60, "the slider shows %d while muted", ui_bar_volume(window_bar(win)));

    HWND vol = ui_bar_control(window_bar(win), SLOT_VOLUME);
    expect(vol != NULL, "the volume control is gone");
    expect((int)SendMessageW(vol, TBM_GETPOS, 0, 0) == 60,
           "the muted slider reports a thumb at %d",
           (int)SendMessageW(vol, TBM_GETPOS, 0, 0));

    /* Stepping the volume while muted lifts the override. */
    ui_bar_volume_step(window_bar(win), UI_BAR_VOLUME_STEP);
    expect(!test_ui_bar_volume_muted(window_bar(win)), "a volume step left the media muted");
    expect(ui_bar_volume(window_bar(win)) == 70, "a step from 60 gave %d", ui_bar_volume(window_bar(win)));
    expect(ui_bar_effective_volume(window_bar(win)) == 70, "the stepped volume is %d",
           ui_bar_effective_volume(window_bar(win)));

    /* Muting again and unmuting restores that level. */
    ui_bar_toggle_mute(window_bar(win));
    expect(ui_bar_effective_volume(window_bar(win)) == 0, "the second mute gave %d",
           ui_bar_effective_volume(window_bar(win)));
    ui_bar_toggle_mute(window_bar(win));
    expect(!test_ui_bar_volume_muted(window_bar(win)), "the second mute did not unmute");
    expect(ui_bar_effective_volume(window_bar(win)) == 70, "unmuting gave %d",
           ui_bar_effective_volume(window_bar(win)));

    test_close_scene(win, f);
}

/* -------------------------------------------------------------- T7.65 */

/* A menu is an object: two instances at once hold their own shortcut menu, their
   own show count and their own entries, and emptying one leaves the other
   intact. */
static void t7_65_menu_instances_are_independent(Window* win)
{
    HWND hwnd = window_handle(win);
    expect(hwnd != NULL, "there is no window to own a menu");

    int owned = test_ui_menu_item_count(window_menu(win));

    UIMenu a;
    UIMenu b;
    ui_menu_init(&a, win);
    ui_menu_init(&b, win);
    expect(ui_menu_handle(&a) != ui_menu_handle(&b), "both menus hold the same HMENU");

    ui_menu_show(&a, 10, 10);
    expect(test_ui_menu_show_count(&a) == 1, "menu A counted %d openings",
           test_ui_menu_show_count(&a));
    expect(test_ui_menu_show_count(&b) == 0, "menu B counted %d openings",
           test_ui_menu_show_count(&b));

    /* Both follow the state of the media on screen. */
    Frame* f = test_scene(win, "seed8.png", 400, 300);
    int with_media = test_ui_menu_item_count(&a);
    expect(with_media == test_ui_menu_item_count(&b),
          "the two menus hold %d and %d entries", with_media,
          test_ui_menu_item_count(&b));
    test_close_scene(win, f);

    ui_menu_fini(&a);
    expect(test_ui_menu_item_count(window_menu(win)) == owned,
          "the window's menu changed when another one was emptied");

    ui_menu_show(&b, 10, 10);
    expect(test_ui_menu_show_count(&b) == 1, "menu B counted %d openings",
           test_ui_menu_show_count(&b));
    ui_menu_fini(&b);
    expect(test_ui_menu_item_count(window_menu(win)) == owned,
           "the window's menu lost entries with the other menus gone");
}

/* -------------------------------------------------------------- T7.92 */

/* Each zoom-rule entry runs its own rule and carries the mark of the rule in
   effect: exactly one of the four is marked, and a custom level marks none. */
static void t7_92_zoom_rule_entries_set_and_mark_the_rule(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 600, 400);

    static const Command rules[] = { CMD_ZOOM_AUTO, CMD_ZOOM_FIT, CMD_ZOOM_FILL, CMD_ZOOM_HUNDRED };
    static const ZoomMode modes[] = { ZOOM_AUTO_FIT, ZOOM_FIT, ZOOM_FILL, ZOOM_HUNDRED };
    const size_t n = countof(rules);

    for (size_t i = 0; i < n; ++i) {
        int at = p7_menu_index_of(win, rules[i]);
        expect(at >= 0, "the menu has no entry for command %d", (int)rules[i]);
        expect(test_ui_menu_item_enabled(window_menu(win), at),
               "the zoom entry \"%s\" is greyed with media on screen",
               test_ui_menu_item_text(window_menu(win), at));

        expect(test_ui_menu_invoke(window_menu(win), at), "the entry \"%s\" could not be invoked",
               test_ui_menu_item_text(window_menu(win), at));

        ZoomMode mode = transform_mode(media_view(render_media(window_render(win))));
        expect(mode == modes[i], "the entry \"%s\" ends in rule %d, expected %d",
               test_ui_menu_item_text(window_menu(win), at), (int)mode, (int)modes[i]);

        int marked = 0;
        for (size_t j = 0; j < n; ++j)
            if (test_ui_menu_item_active(window_menu(win), p7_menu_index_of(win, rules[j]))) ++marked;
        expect(marked == 1, "%d of the four zoom entries are marked while rule %d is in effect",
               marked, (int)rules[i]);
    }

    /* A level of its own marks none of them. */
    config_set("zoom-step", "0.5");
    expect(test_ui_menu_invoke(window_menu(win), p7_menu_index_of(win, CMD_ZOOM_HUNDRED)),
           "the 100% entry could not be invoked");
    expect(test_ui_menu_invoke(window_menu(win), p7_menu_index_of(win, CMD_ZOOM_IN)),
           "the zoom-in entry could not be invoked");
    ZoomMode custom = transform_mode(media_view(render_media(window_render(win))));
    expect(custom == ZOOM_CUSTOM, "a zoom step left rule %d", (int)custom);
    for (size_t j = 0; j < n; ++j)
        expect(!test_ui_menu_item_active(window_menu(win), p7_menu_index_of(win, rules[j])),
               "the entry \"%s\" is marked under a custom level",
               test_ui_menu_item_text(window_menu(win), p7_menu_index_of(win, rules[j])));
    config_set("zoom-step", "0.1");

    test_close_scene(win, f);
}

/* ------------------------------------------------------ registration */

const Test phase7_menu_tests[] = {
    INTEGRATION_TEST("T7.11", "menu entries mirror the keyboard bindings and the media's actions", t7_11_menu_items),
    INTEGRATION_TEST("T7.27", "the menu's volume entries step the level and mute the media", t7_27_menu_volume_actions),
    INTEGRATION_TEST("T7.45", "menu entries the current state cannot use are greyed", t7_45_unusable_menu_entries_are_greyed),
    INTEGRATION_TEST("T7.47", "pan/zoom need viewable media, Explorer/open-external/rename/copy-filename a file", t7_47_menu_entries_need_viewable_media),
    INTEGRATION_TEST("T7.51", "the frame entries exist for animated media and dispatch their commands", t7_51_menu_frame_entries),
    INTEGRATION_TEST("T7.52", "Copy filename puts the current file's absolute path on the clipboard", t7_52_menu_copy_filename),
    INTEGRATION_TEST("T7.53", "mute is a soft override over the volume level", t7_53_mute_is_a_soft_override),
    INTEGRATION_TEST("T7.65", "two menus created at once are separate objects", t7_65_menu_instances_are_independent),
    INTEGRATION_TEST("T7.92", "the zoom-rule entries set their rule and mark the one in effect", t7_92_zoom_rule_entries_set_and_mark_the_rule),
    TEST_TABLE_END,
};
