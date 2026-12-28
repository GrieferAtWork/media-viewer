#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase7_controls.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../media_overlay.h"
#include "../loaderthread.h"
#include "../ui_bar.h"
#include "../ui_menu.h"
#include "../icons.h"
#include "../icon_ids.h"
#include "../input.h"
#include "../config.h"
#include "../vieworder.h"
#include "../transform.h"
#include "../util.h"
#include "../stubs.h"
#include "../menu_layout.h"

#include <stdlib.h>
#include <string.h>
#include <commctrl.h>

/* --------------------------------------------------------------------------
 * Phase 7's right-click menu: what the `menu-items` layout puts on it, where
 * each entry sits, which of them the current state greys, and what invoking one
 * does.
 * -------------------------------------------------------------------------- */

/* The entry carrying `cmd`, wherever it sits: invoke/enable/label helpers that
 * hide the position. */
static bool menu_present(Window* win, Command cmd)
{
    int parent = 0, index = 0;
    return test_p7_menu_spot(win, cmd, &parent, &index);
}

static bool menu_enabled(Window* win, Command cmd)
{
    int parent = 0, index = 0;
    if (!test_p7_menu_spot(win, cmd, &parent, &index)) return false;
    return test_ui_menu_item_enabled_at(window_menu(win), parent, index);
}

static bool menu_invoke(Window* win, Command cmd)
{
    int parent = 0, index = 0;
    if (!test_p7_menu_spot(win, cmd, &parent, &index)) return false;
    return test_ui_menu_invoke_at(window_menu(win), parent, index);
}

static const char* menu_label(Window* win, Command cmd)
{
    int parent = 0, index = 0;
    if (!test_p7_menu_spot(win, cmd, &parent, &index)) return "";
    return test_ui_menu_item_text_at(window_menu(win), parent, index);
}

/* -------------------------------------------------------------- T7.11 */

/* The default layout: the order written in `menu-items`, separators and
 * sub-menus included. Entries marked `?` disappear when the media on screen
 * cannot carry them; the media-only actions that are not marked stay, greyed.
 * Every command has a name and a label, so a layout can list any of them. */
static void t7_11_menu_items(Window* win)
{
    require_fixture_seed8_png();
    require_fixture_video_av_mkv();
    Config* cfg = window_config(win);
    UIMenu* m = window_menu(win);

    static const char* top_labels[] = {
        "Previous", "Next", "Enter fullscreen",
        "Zoom: fit / fill / 100%", "Pan", "",
        "Show in Explorer", "Open in default program", "Copy filename", "Copy reference", "",
        "Reload", "Rename file", "Move to trash", "",
        "Settings...", "Close"
    };
    const int top_n = (int)countof(top_labels);

    /* A still image outside fullscreen: Play / pause, mute and Exit fullscreen
     * are optional and the state cannot carry them, so they are left out. */
    Frame* still = test_scene(win, "seed8.png", 400, 300);
    test_frame_free(still);

    int items = test_ui_menu_item_count(m);
    expect(items == top_n, "a still image has %d top-level entries, expected %d", items, top_n);

    for (int i = 0; i < items; ++i)
        expect(strcmp(test_ui_menu_item_text(m, i), top_labels[i]) == 0,
               "top-level entry %d reads \"%s\", expected \"%s\"",
               i, test_ui_menu_item_text(m, i), top_labels[i]);

    expect(test_ui_menu_item_spacer(m, 5), "entry 5 is not a separator");
    expect(test_ui_menu_item_spacer(m, 10), "entry 10 is not a separator");
    expect(test_ui_menu_item_spacer(m, 14), "entry 14 is not a separator");
    expect(!test_ui_menu_item_spacer(m, 0), "Previous is a separator");

    expect(test_p7_menu_index_of(win, CMD_PLAY_PAUSE) < 0, "a still image offers Play / pause");
    expect(test_p7_menu_index_of(win, CMD_VOLUME_MUTE) < 0, "a still image offers mute");
    expect(test_p7_menu_index_of(win, CMD_EXIT_FULLSCREEN) < 0, "outside fullscreen offers Exit fullscreen");
    expect(test_ui_menu_submenu_count(m, 3) == 8, "the zoom entry has %d sub-entries",
           test_ui_menu_submenu_count(m, 3));
    expect(test_ui_menu_submenu_count(m, 4) == 4, "the Pan entry has %d sub-entries",
           test_ui_menu_submenu_count(m, 4));
    expect(!test_ui_menu_item_has_submenu(m, 0), "Previous has no sub-menu");

    /* The Pan entry carries no command: it only groups the four pan actions. */
    expect(test_ui_menu_item_command(m, 4) == CMD_NONE, "the Pan entry carries command %d",
           (int)test_ui_menu_item_command(m, 4));
    expect(test_ui_menu_item_icon_at(m, -1, 4) == CMD_ICON_PAN,
           "the Pan entry uses glyph %d, expected %d",
           test_ui_menu_item_icon_at(m, -1, 4), CMD_ICON_PAN);

    /* A video with a sound track: the media-gated entries and their sub-menus. */
    Frame* movie = test_scene(win, "video_av.mkv", 400, 300);
    test_frame_free(movie);

    items = test_ui_menu_item_count(m);
    expect(items == top_n + 2, "a video with audio has %d top-level entries, expected %d",
           items, top_n + 2);
    expect(test_ui_menu_submenu_count(m, 0) == 5, "the Play / pause entry has %d sub-entries",
           test_ui_menu_submenu_count(m, 0));
    expect(test_ui_menu_submenu_count(m, 1) == 3, "the mute entry has %d sub-entries",
           test_ui_menu_submenu_count(m, 1));

    /* The sub-menu lists the playback action the state calls for: the other one
     * is greyed and therefore left out. */
    bool running = ui_bar_playing(window_bar(win));
    expect(menu_present(win, running ? CMD_PAUSE : CMD_PLAY),
           "the Play / pause sub-menu offers neither Play nor Pause");
    expect(!menu_present(win, running ? CMD_PLAY : CMD_PAUSE),
           "the Play / pause sub-menu lists an action the state cannot take");
    expect(test_ui_menu_item_command_at(m, 0, 0) == (running ? CMD_PAUSE : CMD_PLAY),
           "the first sub-entry of Play / pause is command %d",
           (int)test_ui_menu_item_command_at(m, 0, 0));
    expect(test_ui_menu_item_command_at(m, 0, 1) == CMD_SEEK_BACK,
           "the second sub-entry of Play / pause is command %d",
           (int)test_ui_menu_item_command_at(m, 0, 1));
    expect(test_ui_menu_item_command_at(m, 1, 2) == CMD_VOLUME_DOWN,
           "the last sub-entry of mute is command %d",
           (int)test_ui_menu_item_command_at(m, 1, 2));

    /* Every command the layout lists is reachable, whatever its depth. */
    static const Command listed[] = {
        CMD_PREV, CMD_NEXT, CMD_ENTER_FULLSCREEN,
        CMD_ZOOM_CYCLE, CMD_ZOOM_IN, CMD_ZOOM_OUT, CMD_ZOOM_AUTO, CMD_ZOOM_FIT,
        CMD_ZOOM_FILL, CMD_ZOOM_HUNDRED, CMD_PAN_LEFT, CMD_PAN_RIGHT, CMD_PAN_UP,
        CMD_PAN_DOWN, CMD_SHOW_IN_EXPLORER, CMD_OPEN_EXTERNALLY, CMD_COPY_FILENAME,
        CMD_COPY_REFERENCE, CMD_RELOAD, CMD_RENAME, CMD_MOVE_TO_TRASH, CMD_SETTINGS,
        CMD_CLOSE_APP
    };
    for (size_t i = 0; i < countof(listed); ++i)
        expect(menu_present(win, listed[i]), "the menu is missing command %d", (int)listed[i]);

    /* An optional entry follows the state: fullscreen swaps the two. */
    window_set_fullscreen(win, true);
    expect(menu_present(win, CMD_EXIT_FULLSCREEN), "inside fullscreen the menu has no Exit fullscreen");
    expect(!menu_present(win, CMD_ENTER_FULLSCREEN), "inside fullscreen the menu offers Enter fullscreen");
    window_set_fullscreen(win, false);

    /* Commands the layout does not list are not on the menu. */
    expect(!menu_present(win, CMD_TOGGLE_FULLSCREEN), "the menu carries the fullscreen toggle");
    expect(!menu_present(win, CMD_ABOUT), "the menu carries About");
    expect(!menu_present(win, CMD_RENAME_CONFIRM), "the rename popup's buttons are on the menu");

    /* Every command can be listed: it has a menu name and a label. */
    for (Command cmd = 1; cmd < CMD_COUNT; ++cmd) {
        expect(menu_command_name(cmd) != NULL, "command %d has no menu name", (int)cmd);
        expect(ui_menu_label(cmd) != NULL, "command %d has no menu label", (int)cmd);
        expect(menu_command_from_name(menu_command_name(cmd)) == cmd,
               "the name \"%s\" does not resolve back to command %d",
               menu_command_name(cmd), (int)cmd);
    }

    /* Dropping all triggers of an action leaves its entry on the menu. */
    expect(test_config_binding_count(cfg, CMD_SETTINGS) > 0, "bind-settings has no default triggers");
    config_set(cfg, "bind-settings", "none");
    expect(menu_present(win, CMD_SETTINGS), "an unbound action left the menu");
    config_set(cfg, "bind-settings", "ctrl+p");

}

/* -------------------------------------------------------------- T7.27 */

/* The keyless menu actions do something: Volume up/down step the thumb, mute
 * silences it, and each entry is dispatched as its own command. */
static void t7_27_menu_volume_actions(Window* win)
{
    require_fixture_video_av_mkv();
    test_p7_bar_always();
    Frame* f = test_scene(win, "video_av.mkv", 800, 300);

    ui_invalidate(window_render(win));

    expect(menu_present(win, CMD_VOLUME_UP) && menu_present(win, CMD_VOLUME_DOWN) &&
           menu_present(win, CMD_VOLUME_MUTE), "the menu is missing a volume entry");

    int before = test_input_command_exec_count(win, CMD_VOLUME_UP);
    ui_bar_set_volume(window_bar(win), 40);

    expect(menu_invoke(win, CMD_VOLUME_UP), "the Volume up entry could not be invoked");   /* 40 -> 50 */
    expect(ui_bar_volume(window_bar(win)) == 50, "Volume up from 40 gave %d", ui_bar_volume(window_bar(win)));
    expect(test_input_command_exec_count(win, CMD_VOLUME_UP) == before + 1,
           "the Volume up entry did not dispatch its command");

    expect(menu_invoke(win, CMD_VOLUME_DOWN), "the Volume down entry could not be invoked");
    expect(menu_invoke(win, CMD_VOLUME_DOWN), "the Volume down entry could not be invoked");
    expect(ui_bar_volume(window_bar(win)) == 30, "two Volume down steps from 50 gave %d",
           ui_bar_volume(window_bar(win)));

    /* Steps stop at the top of the range instead of overshooting it. */
    for (int i = 0; i < 12; ++i) menu_invoke(win, CMD_VOLUME_UP);
    expect(ui_bar_volume(window_bar(win)) == 100, "Volume up ended at %d, not 100", ui_bar_volume(window_bar(win)));

    expect(menu_invoke(win, CMD_VOLUME_MUTE), "the mute entry could not be invoked");
    expect(test_ui_bar_volume_muted(window_bar(win)), "the mute entry did not mute");
    expect(ui_bar_effective_volume(window_bar(win)) == 0, "mute left the effective volume at %d",
           ui_bar_effective_volume(window_bar(win)));
    expect(ui_bar_volume(window_bar(win)) == 100, "mute moved the slider to %d", ui_bar_volume(window_bar(win)));

    /* Adjusting the level while muted lifts the override. */
    ui_bar_set_volume(window_bar(win), 40);
    expect(!test_ui_bar_volume_muted(window_bar(win)), "a level change left the media muted");
    expect(ui_bar_effective_volume(window_bar(win)) == 40, "the new level reads %d",
           ui_bar_effective_volume(window_bar(win)));

    menu_invoke(win, CMD_VOLUME_MUTE);                       /* muted again, level 40 kept */
    expect(ui_bar_effective_volume(window_bar(win)) == 0, "the second mute gave %d",
           ui_bar_effective_volume(window_bar(win)));
    menu_invoke(win, CMD_VOLUME_MUTE);                       /* the level comes back */
    expect(!test_ui_bar_volume_muted(window_bar(win)), "the second mute did not unmute");
    expect(ui_bar_effective_volume(window_bar(win)) == 40, "unmute gave %d",
           ui_bar_effective_volume(window_bar(win)));

    /* The track bar's own thumb follows the bar's model. */
    HWND vol = ui_bar_control(window_bar(win), SLOT_VOLUME);
    expect(vol != NULL, "the volume control is gone");
    expect((int)app_SendMessageW(test_app(), vol, TBM_GETPOS, 0, 0) == 40,
           "the volume control reports a thumb at %d",
           (int)app_SendMessageW(test_app(), vol, TBM_GETPOS, 0, 0));

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.45 */

/* An entry the current state cannot carry stays on the menu greyed - unless it
 * carries `?`, in which case it is left out. Invoking a greyed entry dispatches
 * nothing. */
static void t7_45_unusable_menu_entries_are_greyed(Window* win)
{
    require_fixture_notes_txt();
    require_fixture_seed16_png();
    require_fixture_seed64_png();
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    test_p7_bar_always();

    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed16.png");
    char* c = fixture_path("seed64.png");
    const char* order[3] = { a, b, c };

    Frame* f = test_scene(win, "seed8.png", 600, 400);
    vo_seed(window_view_order(win), order, 3, a);
    config_set(cfg, "loop-vieworder", "false");
    ui_invalidate(window_render(win));

    expect(menu_present(win, CMD_PREV) && menu_present(win, CMD_NEXT),
           "the menu is missing a navigation entry");

    /* Outside fullscreen: "Exit fullscreen" carries `?`, so it is not offered. */
    expect(!window_is_fullscreen(win), "the scene starts in fullscreen");
    expect(!menu_present(win, CMD_EXIT_FULLSCREEN), "Exit fullscreen is offered outside fullscreen");

    /* Outside fullscreen "Enter fullscreen" is offered and usable. */
    expect(menu_present(win, CMD_ENTER_FULLSCREEN), "Enter fullscreen is missing outside fullscreen");
    expect(menu_enabled(win, CMD_ENTER_FULLSCREEN), "the Enter fullscreen entry is greyed");
    expect(menu_invoke(win, CMD_ENTER_FULLSCREEN), "the Enter fullscreen entry could not be invoked");
    expect(window_is_fullscreen(win), "the Enter fullscreen entry did not enter fullscreen");

    /* Inside fullscreen the roles swap: "Enter fullscreen" is gone and "Exit
     * fullscreen" appears. The toggle is not in the layout at all. */
    expect(!menu_present(win, CMD_ENTER_FULLSCREEN), "Enter fullscreen is offered inside fullscreen");
    expect(menu_present(win, CMD_EXIT_FULLSCREEN), "Exit fullscreen is missing inside fullscreen");
    expect(!menu_present(win, CMD_TOGGLE_FULLSCREEN), "the menu carries the fullscreen toggle");
    expect(menu_invoke(win, CMD_EXIT_FULLSCREEN), "the Exit fullscreen entry could not be invoked");
    expect(!window_is_fullscreen(win), "the Exit fullscreen entry did not leave fullscreen");

    /* Neighbours: the first item with looping off has no previous one, and Prev
     * is not marked `?`, so it stays on the menu greyed. */
    vo_set_index(window_view_order(win), 0);
    ui_invalidate(window_render(win));

    int prev_at = test_p7_menu_index_of(win, CMD_PREV);
    expect(prev_at >= 0, "the menu has no Prev entry");
    expect(!test_ui_menu_item_enabled(window_menu(win), prev_at),
           "Prev is enabled at the first item with looping off");
    expect(!test_ui_menu_invoke(window_menu(win), prev_at), "the greyed Prev entry was invoked");
    expect(vo_index(window_view_order(win)) == 0, "the greyed Prev moved the view-order to %d",
           vo_index(window_view_order(win)));

    int next_at = test_p7_menu_index_of(win, CMD_NEXT);
    expect(test_ui_menu_item_enabled(window_menu(win), next_at),
           "Next is greyed although a second item exists");
    expect(test_ui_menu_invoke(window_menu(win), next_at), "the Next entry could not be invoked");
    expect(vo_index(window_view_order(win)) == 1, "Next moved the view-order to %d, expected 1",
           vo_index(window_view_order(win)));
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000),
           "navigation to the second item never finished");

    /* Turning looping on makes Prev usable again without a reload. */
    config_set(cfg, "loop-vieworder", "true");
    ui_invalidate(window_render(win));
    expect(test_ui_menu_item_enabled(window_menu(win), prev_at), "loop-vieworder=true did not enable Prev");
    expect(test_ui_menu_invoke(window_menu(win), prev_at), "the enabled Prev entry could not be invoked");
    expect(vo_index(window_view_order(win)) == 0, "looping from the second item landed on %d",
           vo_index(window_view_order(win)));

    /* Pure text has no zoom: the zoom entry and its whole sub-menu stay, greyed. */
    char* txt = fixture_path("notes.txt");
    test_render_load(window_render(win), txt);
    free(txt);
    ui_invalidate(window_render(win));

    long long zn = 0, zd = 0;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);

    int zoom_at = -1;
    expect(test_ui_menu_header_of(window_menu(win), CMD_ZOOM_CYCLE, &zoom_at),
           "the menu has no zoom entry for a text file");
    expect(!test_ui_menu_item_enabled(window_menu(win), zoom_at),
           "the zoom entry \"%s\" is enabled for a text file",
           test_ui_menu_item_text(window_menu(win), zoom_at));

    static const Command zoom_cmds[] = { CMD_ZOOM_AUTO, CMD_ZOOM_FIT, CMD_ZOOM_FILL,
                                         CMD_ZOOM_HUNDRED, CMD_ZOOM_IN, CMD_ZOOM_OUT };
    for (size_t i = 0; i < countof(zoom_cmds); ++i) {
        expect(menu_present(win, zoom_cmds[i]), "the sub-menu lost command %d", (int)zoom_cmds[i]);
        expect(!menu_enabled(win, zoom_cmds[i]), "the zoom sub-entry \"%s\" is usable for text",
               menu_label(win, zoom_cmds[i]));
        expect(!menu_invoke(win, zoom_cmds[i]), "the greyed zoom sub-entry \"%s\" was invoked",
               menu_label(win, zoom_cmds[i]));
    }

    long long zn_after = 0, zd_after = 0;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn_after, &zd_after);
    expect(zn_after == zn && zd_after == zd,
           "the greyed zoom entries changed the zoom to %lld/%lld", zn_after, zd_after);

    free(a); free(b); free(c);
    window_set_fullscreen(win, false);
    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.47 */

/* Pan and zoom need media that actually shows something: with nothing loaded, or
 * with a file whose decode failed and whose error text stands in place of the
 * media, those entries are greyed and the band's zoom buttons are disabled.
 * "Open in default program", "Show in Explorer", "Rename file" and
 * "Copy filename" need only the file, so they are greyed only when there is no
 * file at all. */
static void t7_47_menu_entries_need_viewable_media(Window* win)
{
    require_fixture_seed8_png();
    require_fixture_truncated_png();
    test_p7_bar_always();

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
        expect(menu_present(win, cmds[i]), "the menu has no entry for command %d", (int)cmds[i]);
        expect(menu_enabled(win, cmds[i]), "the entry \"%s\" is greyed although media is on screen",
               menu_label(win, cmds[i]));
        expect(menu_invoke(win, cmds[i]), "the entry \"%s\" could not be invoked",
               menu_label(win, cmds[i]));
    }
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_ZOOMFIT),
           "the zoom button is disabled with media loaded");

    test_media_clear(render_media(window_render(win)));
    ui_invalidate(window_render(win));

    for (size_t i = 0; i < n; ++i) {
        expect(menu_present(win, cmds[i]), "the menu lost the entry for command %d", (int)cmds[i]);
        expect(!menu_enabled(win, cmds[i]), "the entry \"%s\" is enabled with no media loaded",
               menu_label(win, cmds[i]));

        int ran = test_input_command_exec_count(win, cmds[i]);
        expect(!menu_invoke(win, cmds[i]), "the greyed entry \"%s\" was invoked",
               menu_label(win, cmds[i]));
        expect(test_input_command_exec_count(win, cmds[i]) == ran,
               "the greyed entry \"%s\" ran %d commands", menu_label(win, cmds[i]),
               test_input_command_exec_count(win, cmds[i]) - ran);
    }

    expect(test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMFIT),
           "the zoom button vanished with no media loaded");
    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_ZOOMFIT),
           "the zoom button is enabled with no media loaded");
    expect(ui_bar_command_for_id(window_bar(win), UI_BAR_CONTROL_ID(SLOT_ZOOMIN)) == CMD_NONE,
           "the disabled zoom-in control carries command %d",
           ui_bar_command_for_id(window_bar(win), UI_BAR_CONTROL_ID(SLOT_ZOOMIN)));

    test_render_load(window_render(win), a);
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "the reload never finished");
    ui_invalidate(window_render(win));

    for (size_t i = 0; i < n; ++i)
        expect(menu_enabled(win, cmds[i]), "the entry \"%s\" stayed greyed after the reload",
               menu_label(win, cmds[i]));
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_ZOOMFIT),
           "the zoom button stayed disabled after the reload");

    /* A file whose decode failed: its error text stands in place of the media. */
    char* bad = fixture_path("truncated.png");
    test_render_load(window_render(win), bad);
    ui_invalidate(window_render(win));
    expect(media_error_text(render_media(window_render(win)))[0],
           "the broken file did not produce an error view");

    for (size_t i = 0; i < n; ++i) {
        Command cmd = cmds[i];
        bool usable = (cmd == CMD_OPEN_EXTERNALLY ||
                       cmd == CMD_SHOW_IN_EXPLORER ||
                       cmd == CMD_RENAME ||
                       cmd == CMD_COPY_FILENAME ||
                       cmd == CMD_COPY_REFERENCE ||
                       cmd == CMD_MOVE_TO_TRASH);

        expect(menu_enabled(win, cmd) == usable,
               "the entry \"%s\" is %s for a file displayed as an error",
               menu_label(win, cmd), usable ? "enabled" : "greyed");

        int ran = test_input_command_exec_count(win, cmd);
        bool invoked = menu_invoke(win, cmd);
        expect(invoked == usable, "invoking the entry \"%s\" returned %d",
               menu_label(win, cmd), invoked ? 1 : 0);
        expect(test_input_command_exec_count(win, cmd) - ran == (usable ? 1 : 0),
               "the entry \"%s\" ran %d commands", menu_label(win, cmd),
               test_input_command_exec_count(win, cmd) - ran);
    }

    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_ZOOMFIT),
           "the zoom button is live for a failed load");
    expect(test_media_open_button(media_overlay(render_media(window_render(win)))) &&
           app_IsWindowEnabled(test_app(), test_media_open_button(media_overlay(render_media(window_render(win))))),
           "the error view's Open Externally control is unusable");

    free(bad);
    free(a);
    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.102 */

/* The frame entries are on the menu only for animated media, are clickable
 * there, carry their own glyphs and dispatch their own commands. */
static void t7_102_menu_frame_entries(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_media100x50_ppm();
    test_p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 600, 400);
    ui_invalidate(window_render(win));
    expect(!menu_present(win, CMD_PREV_FRAME), "a still image has a Previous frame entry");
    expect(!menu_present(win, CMD_NEXT_FRAME), "a still image has a Next frame entry");

    Frame* g = test_scene(win, "anim4.gif", 600, 400);
    test_frame_free(g);
    ui_invalidate(window_render(win));

    int parent = 0, at = 0;
    expect(test_p7_menu_spot(win, CMD_PREV_FRAME, &parent, &at) && parent == 0,
           "the Previous frame entry is not in the Play / pause sub-menu");
    expect(test_p7_menu_spot(win, CMD_NEXT_FRAME, &parent, &at) && parent == 0,
           "the Next frame entry is not in the Play / pause sub-menu");

    expect(strcmp(menu_label(win, CMD_PREV_FRAME), "Previous frame") == 0,
           "the frame entry reads \"%s\"", menu_label(win, CMD_PREV_FRAME));
    expect(strcmp(menu_label(win, CMD_NEXT_FRAME), "Next frame") == 0,
           "the frame entry reads \"%s\"", menu_label(win, CMD_NEXT_FRAME));

    unsigned char mask[64 * 64];
    expect(test_icon_mask(CMD_PREV_FRAME, 32, mask), "the Previous frame entry has no glyph");
    expect(test_icon_mask(CMD_NEXT_FRAME, 32, mask), "the Next frame entry has no glyph");
    int prev_parent = 0, prev_index = 0;
    expect(test_p7_menu_spot(win, CMD_PREV_FRAME, &prev_parent, &prev_index),
           "the Previous frame entry is gone");
    expect(test_ui_menu_item_icon_at(window_menu(win), prev_parent, prev_index) == CMD_ICON_PREV_FRAME,
           "the frame entry's glyph is %d",
           test_ui_menu_item_icon_at(window_menu(win), prev_parent, prev_index));

    expect(menu_enabled(win, CMD_PREV_FRAME) && menu_enabled(win, CMD_NEXT_FRAME),
           "a frame entry is greyed for animated media");

    int prev_before = test_input_command_exec_count(win, CMD_PREV_FRAME);
    int next_before = test_input_command_exec_count(win, CMD_NEXT_FRAME);
    expect(menu_invoke(win, CMD_PREV_FRAME), "the Previous frame entry could not be invoked");
    expect(menu_invoke(win, CMD_NEXT_FRAME), "the Next frame entry could not be invoked");
    expect(test_input_command_exec_count(win, CMD_PREV_FRAME) == prev_before + 1,
           "the Previous frame entry ran %d commands",
           test_input_command_exec_count(win, CMD_PREV_FRAME) - prev_before);
    expect(test_input_command_exec_count(win, CMD_NEXT_FRAME) == next_before + 1,
           "the Next frame entry ran %d commands",
           test_input_command_exec_count(win, CMD_NEXT_FRAME) - next_before);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.103 */

/* "Copy filename" puts the absolute path of the file on screen onto the
 * clipboard. With no file it is on the menu but greyed, and invoking it copies
 * nothing. */
static void t7_103_menu_copy_filename(Window* win)
{
    require_fixture_seed8_png();
    test_p7_bar_always();

    char* a = fixture_path("seed8.png");
    const char* order[1] = { a };

    Frame* f = test_scene(win, "seed8.png", 600, 400);
    vo_seed(window_view_order(win), order, 1, a);
    ui_invalidate(window_render(win));

    expect(menu_present(win, CMD_COPY_FILENAME), "the menu has no \"Copy filename\" entry");
    expect(strcmp(menu_label(win, CMD_COPY_FILENAME), "Copy filename") == 0,
           "the entry reads \"%s\"", menu_label(win, CMD_COPY_FILENAME));

    unsigned char mask[64 * 64];
    expect(test_icon_mask(CMD_COPY_FILENAME, 32, mask), "the \"Copy filename\" entry has no glyph");

    expect(menu_enabled(win, CMD_COPY_FILENAME), "the entry is greyed with a file on screen");

    int before = test_input_command_exec_count(win, CMD_COPY_FILENAME);
    expect(menu_invoke(win, CMD_COPY_FILENAME), "the entry could not be invoked");
    expect(test_input_command_exec_count(win, CMD_COPY_FILENAME) == before + 1,
           "the entry ran %d commands", test_input_command_exec_count(win, CMD_COPY_FILENAME) - before);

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
    expect(menu_present(win, CMD_COPY_FILENAME), "the menu lost the \"Copy filename\" entry");
    expect(!menu_enabled(win, CMD_COPY_FILENAME), "the entry is enabled with no file loaded");
    expect(!menu_invoke(win, CMD_COPY_FILENAME), "the greyed entry was invoked");

    free(a);
    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.104 */

/* Mute is a soft override: the slider keeps the level, the media is silent, and
 * any level change unmutes. Unmuting restores the level that was there before. */
static void t7_104_mute_is_a_soft_override(Window* win)
{
    require_fixture_video_av_mkv();
    test_p7_bar_always();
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
    expect((int)app_SendMessageW(test_app(), vol, TBM_GETPOS, 0, 0) == 60,
           "the muted slider reports a thumb at %d", (int)app_SendMessageW(test_app(), vol, TBM_GETPOS, 0, 0));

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

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.65 */

/* A menu is an object: two instances at once hold their own shortcut menu, their
 * own show count and their own entries, and emptying one leaves the other
 * intact. */
static void t7_65_menu_instances_are_independent(Window* win)
{
    require_fixture_video_av_mkv();
    HWND hwnd = window_handle(win);
    expect(hwnd != NULL, "there is no window to own a menu");

    test_media_clear(render_media(window_render(win)));
    ui_invalidate(window_render(win));
    int empty = test_ui_menu_item_count(window_menu(win));

    UIMenu a;
    UIMenu b;
    ui_menu_init(&a, win);
    ui_menu_init(&b, win);
    expect(ui_menu_handle(&a) != ui_menu_handle(&b), "both menus hold the same HMENU");

    ui_menu_show(&a, 10, 10);
    expect(test_ui_menu_show_count(&a) == 1, "menu A counted %d openings", test_ui_menu_show_count(&a));
    expect(test_ui_menu_show_count(&b) == 0, "menu B counted %d openings", test_ui_menu_show_count(&b));

    /* Both follow the state of the media on screen. */
    Frame* f = test_scene(win, "video_av.mkv", 400, 300);
    int with_media = test_ui_menu_item_count(&a);
    expect(with_media == test_ui_menu_item_count(&b), "the two menus hold %d and %d entries",
           with_media, test_ui_menu_item_count(&b));
    expect(with_media > empty, "a video with audio did not change the entry count");
    test_frame_free(f);

    int owned = test_ui_menu_item_count(window_menu(win));
    ui_menu_fini(&a);
    expect(test_ui_menu_item_count(window_menu(win)) == owned,
           "the window's menu changed when another one was emptied");

    ui_menu_show(&b, 10, 10);
    expect(test_ui_menu_show_count(&b) == 1, "menu B counted %d openings", test_ui_menu_show_count(&b));
    ui_menu_fini(&b);
    expect(test_ui_menu_item_count(window_menu(win)) == owned,
           "the window's menu lost entries with the other menus gone");
}

/* -------------------------------------------------------------- T7.92 */

/* Each zoom-rule entry runs its own rule and carries the mark of the rule in
 * effect: exactly one of the four is marked, and a custom level marks none. */
static void t7_92_zoom_rule_entries_set_and_mark_the_rule(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 600, 400);

    static const Command rules[] = { CMD_ZOOM_AUTO, CMD_ZOOM_FIT, CMD_ZOOM_FILL, CMD_ZOOM_HUNDRED };
    static const ZoomMode modes[] = { ZOOM_AUTO_FIT, ZOOM_FIT, ZOOM_FILL, ZOOM_HUNDRED };
    const size_t n = countof(rules);

    int zoom_at = -1;
    expect(test_ui_menu_header_of(window_menu(win), CMD_ZOOM_CYCLE, &zoom_at),
           "the menu has no zoom entry");
    expect(test_ui_menu_item_has_submenu(window_menu(win), zoom_at), "the zoom entry has no sub-menu");

    for (size_t i = 0; i < n; ++i) {
        expect(menu_present(win, rules[i]), "the sub-menu has no entry for command %d", (int)rules[i]);
        expect(menu_enabled(win, rules[i]), "the zoom entry \"%s\" is greyed with media on screen",
               menu_label(win, rules[i]));
        expect(menu_invoke(win, rules[i]), "the entry \"%s\" could not be invoked", menu_label(win, rules[i]));

        ZoomMode mode = transform_mode(media_view(render_media(window_render(win))));
        expect(mode == modes[i], "the entry \"%s\" ends in rule %d, expected %d",
               menu_label(win, rules[i]), (int)mode, (int)modes[i]);

        int marked = 0;
        for (size_t j = 0; j < n; ++j) {
            int parent = 0, at = 0;
            if (test_p7_menu_spot(win, rules[j], &parent, &at) &&
                test_ui_menu_item_active_at(window_menu(win), parent, at))
                ++marked;
        }
        expect(marked == 1, "%d of the four zoom entries are marked while rule %d is in effect",
               marked, (int)rules[i]);
    }

    /* A level of its own marks none of them. */
    config_set(cfg, "zoom-step", "0.5");
    expect(menu_invoke(win, CMD_ZOOM_HUNDRED), "the 100% entry could not be invoked");
    expect(menu_invoke(win, CMD_ZOOM_IN), "the zoom-in entry could not be invoked");
    ZoomMode custom = transform_mode(media_view(render_media(window_render(win))));
    expect(custom == ZOOM_CUSTOM, "a zoom step left rule %d", (int)custom);
    for (size_t j = 0; j < n; ++j) {
        int parent = 0, at = 0;
        if (test_p7_menu_spot(win, rules[j], &parent, &at))
            expect(!test_ui_menu_item_active_at(window_menu(win), parent, at),
                   "the entry \"%s\" is marked under a custom level", menu_label(win, rules[j]));
    }
    config_set(cfg, "zoom-step", "0.1");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.94 */

/* The layout is the config: reordering moves entries, `-` inserts a separator,
 * `:{...}` nests a sub-menu that opens on hover, a quoted label carries no
 * command, `?` hides an entry the state cannot use, and an unusable layout is
 * rejected with a warning while the old one stays. */
static void t7_94_menu_layout_config(Window* win)
{
    Config* cfg = window_config(win);
    test_p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 600, 400);
    ui_invalidate(window_render(win));

    UIMenu* m = window_menu(win);

    /* Only the entries the layout names. */
    expect(config_set(cfg, "menu-items", "next, prev, -"), "a short layout was rejected");
    int items = test_ui_menu_item_count(m);
    expect(items == 3, "the layout gives %d entries, expected 3", items);
    expect(strcmp(test_ui_menu_item_text(m, 0), "Next") == 0, "the first entry reads \"%s\"",
           test_ui_menu_item_text(m, 0));
    expect(strcmp(test_ui_menu_item_text(m, 1), "Previous") == 0, "the second entry reads \"%s\"",
           test_ui_menu_item_text(m, 1));
    expect(test_ui_menu_item_spacer(m, 2), "the third entry is not a separator");
    expect(!menu_present(win, CMD_SETTINGS), "an entry outside the layout is on the menu");

    /* Reordering puts Next before Previous, and the entries keep their commands. */
    expect(test_p7_menu_index_of(win, CMD_NEXT) == 0, "Next is not first");
    expect(test_p7_menu_index_of(win, CMD_PREV) == 1, "Previous is not second");

    /* A sub-menu nested inside another one: the header repeats itself as the
     * first item of its own sub-menu, where a click can run it. */
    expect(config_set(cfg, "menu-items", "prev:{prev, next, settings:{settings, close}}"),
           "a nested layout was rejected");
    int prev_at = -1;
    expect(test_ui_menu_header_of(m, CMD_PREV, &prev_at), "the layout has no Previous header");
    expect(test_ui_menu_item_has_submenu(m, prev_at), "the header has no sub-menu");
    expect(test_ui_menu_submenu_count(m, prev_at) == 3, "the sub-menu has %d entries",
           test_ui_menu_submenu_count(m, prev_at));
    expect(test_ui_menu_item_command_at(m, prev_at, 0) == CMD_PREV,
           "the first sub-entry is command %d", (int)test_ui_menu_item_command_at(m, prev_at, 0));
    expect(test_ui_menu_item_command_at(m, prev_at, 1) == CMD_NEXT,
           "the second sub-entry is command %d", (int)test_ui_menu_item_command_at(m, prev_at, 1));
    expect(test_ui_menu_item_command_at(m, prev_at, 2) == CMD_SETTINGS,
           "the third sub-entry is command %d", (int)test_ui_menu_item_command_at(m, prev_at, 2));
    expect(test_ui_menu_item_has_submenu_at(m, prev_at, 2), "the nested entry has no sub-menu");
    expect(test_ui_menu_submenu_count_at(m, prev_at, 2) == 2,
           "the nested sub-menu has %d entries", test_ui_menu_submenu_count_at(m, prev_at, 2));
    expect(test_ui_menu_submenu_count_at(m, prev_at, 2) == 2 &&
           test_ui_menu_item_command_at(m, prev_at, 2) == CMD_SETTINGS,
           "the nested sub-menu does not start with its own header command",
           (int)test_ui_menu_item_command_at(m, prev_at, 2));

    /* A label-only entry with a glyph runs nothing when clicked. */
    expect(config_set(cfg, "menu-items", "36.\"Pan\":{pan_left}, reload"), "a label entry was rejected");
    int pan_at = -1;
    for (int i = 0; i < test_ui_menu_item_count(m); ++i)
        if (test_ui_menu_item_command(m, i) == CMD_NONE && !test_ui_menu_item_spacer(m, i)) pan_at = i;
    expect(pan_at >= 0, "the layout has no label-only entry");
    expect(test_ui_menu_item_icon_at(m, -1, pan_at) == CMD_ICON_PAN,
           "the label entry has glyph %d", test_ui_menu_item_icon_at(m, -1, pan_at));
    /* A header entry sends no command of its own: the system hands it the
     * sub-menu handle as its id, so clicking it only opens the sub-menu. */
    int pan_runs = test_input_command_exec_count(win, CMD_PAN_LEFT);
    expect(!test_ui_menu_invoke_at(m, -1, pan_at), "the header entry was invoked as a command");
    expect(test_input_command_exec_count(win, CMD_PAN_LEFT) == pan_runs, "the header entry panned the media");

    /* `?` hides an entry the state cannot carry; without it the entry stays greyed. */
    config_set(cfg, "menu-items", "exit_fullscreen?, enter_fullscreen");
    expect(!menu_present(win, CMD_EXIT_FULLSCREEN), "an optional entry showed outside fullscreen");
    expect(menu_present(win, CMD_ENTER_FULLSCREEN), "the unmarked entry is missing");

    /* An unparseable layout is refused and the previous one is kept. */
    int kept = test_ui_menu_item_count(m);
    int warnings_before = test_config_warning_count(cfg);
    expect(!config_set(cfg, "menu-items", "prev, banana"), "an unknown command was accepted");
    expect(test_config_warning_count(cfg) > warnings_before, "the bad layout produced no warning");
    expect(test_ui_menu_item_count(m) == kept, "the rejected layout changed the menu to %d entries",
           test_ui_menu_item_count(m));

    expect(!config_set(cfg, "menu-items", "prev:{next"), "an unclosed sub-menu was accepted");
    expect(!config_set(cfg, "menu-items", "prev:next"), "a sub-menu without braces was accepted");
    expect(!config_set(cfg, "menu-items", "prev,{next}"), "a sub-menu without ':' was accepted");
    expect(!config_set(cfg, "menu-items", "999.\"Ghost\""), "an unknown glyph id was accepted");
    expect(!config_set(cfg, "menu-items", ""), "an empty layout was accepted");
    expect(!config_set(cfg, "menu-items", "\"\""), "an empty label was accepted");
    expect(!config_set(cfg, "menu-items", "-:{next}"), "a separator was given a sub-menu");
    expect(test_ui_menu_item_count(m) == kept, "the rejected layouts changed the menu to %d entries",
           test_ui_menu_item_count(m));
    expect(!config_set(cfg, "menu-items", "prev,, next"), "an empty item was accepted");
    expect(!config_set(cfg, "menu-items", "next extra"), "two items without a separator were accepted");

    /* A label with no glyph is a plain label-only entry. */
    expect(config_set(cfg, "menu-items", "\"Divider\", next"), "a label-only entry was rejected");
    expect(test_ui_menu_item_count(m) == 2, "the label layout gives %d entries",
           test_ui_menu_item_count(m));
    expect(test_ui_menu_item_command(m, 0) == CMD_NONE, "the label entry carries command %d",
           (int)test_ui_menu_item_command(m, 0));
    expect(strcmp(test_ui_menu_item_text(m, 0), "Divider") == 0, "the label reads \"%s\"",
           test_ui_menu_item_text(m, 0));

    /* Restore the built-in layout. */
    config_set(cfg, "menu-items", test_config_default_text("menu-items"));
    expect(test_ui_menu_item_count(m) == 17, "the default layout gives %d entries",
           test_ui_menu_item_count(m));

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.95 */

/* An entry with a key binding shows it in a second column; the column follows
 * the binding config and is absent for the keyless entries and for separators. */
/* The binding column of the entry carrying `cmd`, heap string, NULL when there
 * is none. */
static char* menu_shortcut(Window* win, Command cmd)
{
    int parent = 0, index = 0;
    if (!test_p7_menu_spot(win, cmd, &parent, &index)) return NULL;
    return test_ui_menu_item_shortcut_at(window_menu(win), parent, index);
}

/* The measured width of the entry at (parent, index). */
static int menu_width_at(Window* win, int parent, int index)
{
    UIMenu* m = window_menu(win);
    test_ui_menu_item_count(m);                    /* rebuild: the popup follows the layout */

    MEASUREITEMSTRUCT mis;
    memset(&mis, 0, sizeof(mis));
    mis.CtlType = ODT_MENU;
    mis.itemID  = (UINT)test_ui_menu_item_id(m, parent, index);
    ui_menu_measure_item(m, &mis);
    return (int)mis.itemWidth;
}

/* The measured width of the entry carrying `cmd`. */
static int menu_width(Window* win, Command cmd)
{
    int parent = 0, index = 0;
    if (!test_p7_menu_spot(win, cmd, &parent, &index)) return 0;
    return menu_width_at(win, parent, index);
}

static void t7_95_menu_entries_show_their_bindings(Window* win)
{
    Config* cfg = window_config(win);
    test_p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 600, 400);
    ui_invalidate(window_render(win));

    UIMenu* m = window_menu(win);

    char* next_key = menu_shortcut(win, CMD_NEXT);
    expect(next_key != NULL, "the Next entry shows no binding");
    expect(strstr(next_key, "Right") != NULL, "the Next entry shows the binding \"%s\"", next_key);
    free(next_key);

    /* A mouse gesture is not a key: it is not shown. */
    config_set(cfg, "bind-next", "mouse_forward");
    char* gesture = menu_shortcut(win, CMD_NEXT);
    expect(gesture == NULL, "the Next entry still shows the binding \"%s\"", gesture ? gesture : "(null)");
    free(gesture);

    /* Several key triggers are listed together. */
    config_set(cfg, "bind-next", "right, j");
    char* two = menu_shortcut(win, CMD_NEXT);
    expect(two && strcmp(two, "Right, J") == 0, "the Next entry shows \"%s\"",
           two ? two : "(null)");
    free(two);

    /* A modifier is spelled out, titlecased. */
    config_set(cfg, "bind-copy-filename", "ctrl+w");
    char* copy_key = menu_shortcut(win, CMD_COPY_FILENAME);
    expect(copy_key && strcmp(copy_key, "Ctrl+W") == 0, "the Copy filename entry shows \"%s\"",
           copy_key ? copy_key : "(null)");
    free(copy_key);

    /* A chained trigger capitalises every part of it. */
    config_set(cfg, "bind-copy-filename", "ctrl+shift+f11");
    char* chain = menu_shortcut(win, CMD_COPY_FILENAME);
    expect(chain && strcmp(chain, "Ctrl+Shift+F11") == 0, "the Copy filename entry shows \"%s\"",
           chain ? chain : "(null)");
    free(chain);

    /* An entry with no key trigger and a separator carry no column. */
    config_set(cfg, "bind-copy-filename", "none");
    char* unbound = menu_shortcut(win, CMD_COPY_FILENAME);
    expect(unbound == NULL, "an unbound entry shows the binding \"%s\"", unbound ? unbound : "(null)");
    free(unbound);

    int spacer_at = -1;
    for (int i = 0; i < test_ui_menu_item_count(m); ++i)
        if (test_ui_menu_item_spacer(m, i)) { spacer_at = i; break; }
    expect(spacer_at >= 0, "the default layout has no separator");
    expect(test_ui_menu_item_shortcut_at(m, -1, spacer_at) == NULL, "a separator carries a column");

    /* The column makes the entry wider. */
    int without = menu_width(win, CMD_COPY_FILENAME);
    config_set(cfg, "bind-copy-filename", "ctrl+c");
    int with = menu_width(win, CMD_COPY_FILENAME);
    expect(with > without, "the binding column left the width at %d px (label alone %d px)",
           with, without);

    /* An entry that opens a sub-menu leaves room for the system's arrow, so the
     * column moves left instead of running under it. */
    config_set(cfg, "menu-items", "copy_filename");
    int plain = menu_width_at(win, -1, 0);
    config_set(cfg, "menu-items", "copy_filename:{next}");
    int nested = menu_width_at(win, -1, 0);
    expect(nested == plain + (int)dpi_scale(MENU_ARROW_LOGICAL, window_dpi(win)),
           "the sub-menu header is %d px wide, the plain entry %d px", nested, plain);

    config_set(cfg, "menu-items", test_config_default_text("menu-items"));
    config_set(cfg, "bind-next", "right");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.96 */

/* The keyboard menu key opens the context menu: a key trigger like any other,
 * so it can be rebound or taken away. */
static void t7_96_menu_key_opens_the_menu(Window* win)
{
    Config* cfg = window_config(win);
    test_p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 600, 400);
    ui_invalidate(window_render(win));

    expect(test_config_binding_count(cfg, CMD_OPEN_MENU) == 1,
           "the menu key has %d triggers", test_config_binding_count(cfg, CMD_OPEN_MENU));

    int before = test_ui_menu_show_count(window_menu(win));
    test_ui_send_key(win, VK_APPS);
    expect(test_ui_menu_show_count(window_menu(win)) == before + 1,
           "the menu key did not open the menu");

    /* Rebinding moves it: the bare key stops working, the new one takes over. */
    config_set(cfg, "bind-open-menu", "f9");
    before = test_ui_menu_show_count(window_menu(win));
    test_ui_send_key(win, VK_APPS);
    expect(test_ui_menu_show_count(window_menu(win)) == before,
           "the menu key still opened the menu after being rebound");
    test_ui_send_key(win, VK_F9);
    expect(test_ui_menu_show_count(window_menu(win)) == before + 1,
           "the rebound key did not open the menu");

    /* 'none' leaves the key with no effect. */
    config_set(cfg, "bind-open-menu", "none");
    before = test_ui_menu_show_count(window_menu(win));
    test_ui_send_key(win, VK_APPS);
    test_ui_send_key(win, VK_F9);
    expect(test_ui_menu_show_count(window_menu(win)) == before,
           "an unbound menu key still opened the menu");

    /* The right click keeps opening it regardless. */
    test_ui_mouse_right_click(win, 100, 100);
    expect(test_ui_menu_show_count(window_menu(win)) == before + 1,
           "the right click stopped opening the menu");

    config_set(cfg, "bind-open-menu", test_config_default_text("bind-open-menu"));
    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.97 */

/* An entry written with a sub-menu is a header: clicking it opens the sub-menu
 * and runs nothing. A command header is written again as the first item of its
 * own sub-menu; a layout that does not write it again leaves the command
 * unreachable there. A label-only header has no command to write. */
static void t7_97_a_header_runs_its_command_as_the_first_sub_entry(Window* win)
{
    Config* cfg = window_config(win);
    test_p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 600, 400);
    ui_invalidate(window_render(win));

    UIMenu* m = window_menu(win);
    expect(config_set(cfg, "menu-items", "zoom_cycle:{zoom_cycle, zoom_in, zoom_out}"),
           "the header layout was rejected");

    int header = -1;
    expect(test_ui_menu_header_of(m, CMD_ZOOM_CYCLE, &header), "the layout has no zoom header");
    expect(test_ui_menu_submenu_count(m, header) == 3, "the header's sub-menu has %d entries",
           test_ui_menu_submenu_count(m, header));
    expect(test_ui_menu_item_command_at(m, header, 0) == CMD_ZOOM_CYCLE,
           "the first sub-entry is command %d", (int)test_ui_menu_item_command_at(m, header, 0));
    expect(strcmp(test_ui_menu_item_text_at(m, header, 0), "Zoom: fit / fill / 100%") == 0,
           "the first sub-entry reads \"%s\"", test_ui_menu_item_text_at(m, header, 0));

    /* The header's id is the sub-menu handle, so a click on it posts no command. */
    UINT_PTR header_id = test_ui_menu_item_id(m, -1, header);
    expect(header_id != (UINT_PTR)(MENU_COMMAND_BASE + CMD_ZOOM_CYCLE),
           "the header entry carries the command id %u", (unsigned)header_id);
    int before = test_input_command_exec_count(win, CMD_ZOOM_CYCLE);
    expect(!test_ui_menu_invoke_at(m, -1, header), "the header entry was invoked as a command");
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == before, "the header entry cycled the zoom");

    /* The entry inside the sub-menu runs it. */
    expect(test_ui_menu_invoke_at(m, header, 0), "the first sub-entry could not be invoked");
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == before + 1,
           "the first sub-entry did not dispatch its command");

    /* Without the repeated entry the header's command is nowhere in the sub-menu. */
    expect(config_set(cfg, "menu-items", "zoom_cycle:{zoom_in, zoom_out}"),
           "the short header layout was rejected");
    expect(test_ui_menu_item_count(m) == 1, "the short layout gives %d top-level entries",
           test_ui_menu_item_count(m));
    expect(test_ui_menu_submenu_count(m, header) == 2,
           "an unrepeated header's sub-menu has %d entries", test_ui_menu_submenu_count(m, header));
    expect(!menu_present(win, CMD_ZOOM_CYCLE), "the menu offers zoom cycling under an unrepeated header");

    /* A label-only header repeats nothing. */
    expect(config_set(cfg, "menu-items", "36.\"Pan\":{pan_left, pan_right}"), "the label header was rejected");
    int pan = -1;
    for (int i = 0; i < test_ui_menu_item_count(m); ++i)
        if (test_ui_menu_item_has_submenu(m, i)) { pan = i; break; }
    expect(pan >= 0, "the layout has no header");
    expect(test_ui_menu_item_command(m, pan) == CMD_NONE, "the label header carries command %d",
           (int)test_ui_menu_item_command(m, pan));
    expect(test_ui_menu_submenu_count(m, pan) == 2, "the label header's sub-menu has %d entries",
           test_ui_menu_submenu_count(m, pan));

    config_set(cfg, "menu-items", test_config_default_text("menu-items"));
    test_frame_free(f);
}

/* ------------------------------------------------------ registration */

/* -------------------------------------------------------------- T7.100 */

/* The sub-menu's playback entry is the one the state calls for, invoking it
 * takes that action, and the entry swaps as the state flips. */
static void t7_100_play_pause_entries_take_the_action_they_name(Window* win)
{
    require_fixture_anim4_gif();
    test_p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    ui_bar_set_playing(window_bar(win), false);
    expect(!ui_bar_playing(window_bar(win)), "the animation is running although it was stopped");

    expect(menu_present(win, CMD_PLAY) && !menu_present(win, CMD_PAUSE),
           "a stopped media offers %s instead of Play",
           menu_present(win, CMD_PAUSE) ? "Pause" : "nothing");

    int before = test_input_command_exec_count(win, CMD_PLAY);
    expect(menu_invoke(win, CMD_PLAY), "the Play entry could not be invoked");
    expect(test_input_command_exec_count(win, CMD_PLAY) == before + 1,
           "the Play entry ran %d commands", test_input_command_exec_count(win, CMD_PLAY) - before);
    expect(ui_bar_playing(window_bar(win)), "Play did not start the run");

    expect(menu_present(win, CMD_PAUSE) && !menu_present(win, CMD_PLAY),
           "a running media offers %s instead of Pause",
           menu_present(win, CMD_PLAY) ? "Play" : "nothing");

    before = test_input_command_exec_count(win, CMD_PAUSE);
    expect(menu_invoke(win, CMD_PAUSE), "the Pause entry could not be invoked");
    expect(test_input_command_exec_count(win, CMD_PAUSE) == before + 1,
           "the Pause entry ran %d commands", test_input_command_exec_count(win, CMD_PAUSE) - before);
    expect(!ui_bar_playing(window_bar(win)), "Pause did not stop the run");

    /* Play on a media that already runs changes nothing. */
    menu_invoke(win, CMD_PLAY);
    menu_invoke(win, CMD_PLAY);
    expect(ui_bar_playing(window_bar(win)), "repeated Play stopped the run");

    config_set(window_config(win), "menu-items", test_config_default_text("menu-items"));
    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.108 */

/* The entries that are one half of a combined command carry that command's keys:
 * Enter fullscreen and Exit fullscreen list the toggle's triggers, Play and Pause
 * list the play/pause triggers. */
static void t7_108_half_entries_show_the_combined_keys(Window* win)
{
    Config* cfg = window_config(win);
    require_fixture_anim4_gif();
    test_p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    config_set(cfg, "bind-fullscreen", "f11, f, double_click_on_display");
    config_set(cfg, "bind-exit-fullscreen", "esc");
    config_set(cfg, "bind-play-pause", "space, k");

    expect(!window_is_fullscreen(win), "the window starts in fullscreen");

    char* enter = menu_shortcut(win, CMD_ENTER_FULLSCREEN);
    expect(enter && strcmp(enter, "F11, F") == 0,
           "the Enter fullscreen entry shows \"%s\"", enter ? enter : "(null)");
    free(enter);

    window_set_fullscreen(win, true);
    char* exit = menu_shortcut(win, CMD_EXIT_FULLSCREEN);
    expect(exit && strcmp(exit, "Esc, F11, F") == 0,
           "the Exit fullscreen entry shows \"%s\"", exit ? exit : "(null)");
    free(exit);
    window_set_fullscreen(win, false);

    ui_bar_set_playing(window_bar(win), false);
    char* play = menu_shortcut(win, CMD_PLAY);
    expect(play && strcmp(play, "Space, K") == 0,
           "the Play entry shows \"%s\"", play ? play : "(null)");
    free(play);

    menu_invoke(win, CMD_PLAY);
    expect(ui_bar_playing(window_bar(win)), "Play did not start the run");

    char* pause = menu_shortcut(win, CMD_PAUSE);
    expect(pause && strcmp(pause, "Space, K") == 0,
           "the Pause entry shows \"%s\"", pause ? pause : "(null)");
    free(pause);

    /* Keys taken away from the combined command: no column. */
    config_set(cfg, "bind-play-pause", "none");
    char* unbound = menu_shortcut(win, CMD_PAUSE);
    expect(unbound == NULL, "the Pause entry still shows \"%s\"", unbound ? unbound : "(null)");
    free(unbound);

    config_set(cfg, "menu-items", test_config_default_text("menu-items"));
    test_frame_free(f);
}

const Test phase7_menu_tests[] = {
    INTEGRATION_TEST("T7.11", "the default layout orders the menu, hides the media-gated entries, and nests sub-menus", t7_11_menu_items),
    INTEGRATION_TEST("T7.27", "the menu's volume entries step the level and mute the media", t7_27_menu_volume_actions),
    REAL_INTEGRATION_TEST("T7.45", "menu entries the current state cannot use are greyed or hidden", t7_45_unusable_menu_entries_are_greyed),
    INTEGRATION_TEST("T7.47", "pan/zoom need viewable media, Explorer/open-external/rename/copy-filename a file", t7_47_menu_entries_need_viewable_media),
    INTEGRATION_TEST("T7.102", "the frame entries exist for animated media and dispatch their commands", t7_102_menu_frame_entries),
    INTEGRATION_TEST("T7.103", "Copy filename puts the current file's absolute path on the clipboard", t7_103_menu_copy_filename),
    INTEGRATION_TEST("T7.104", "mute is a soft override over the volume level", t7_104_mute_is_a_soft_override),
    INTEGRATION_TEST("T7.65", "two menus created at once are separate objects", t7_65_menu_instances_are_independent),
    INTEGRATION_TEST("T7.92", "the zoom-rule entries set their rule and mark the one in effect", t7_92_zoom_rule_entries_set_and_mark_the_rule),
    INTEGRATION_TEST("T7.94", "the menu-items layout orders entries, nests sub-menus, and rejects bad text", t7_94_menu_layout_config),
    INTEGRATION_TEST("T7.95", "menu entries show their key bindings in a second column", t7_95_menu_entries_show_their_bindings),
    INTEGRATION_TEST("T7.96", "the keyboard menu key opens the context menu", t7_96_menu_key_opens_the_menu),
    INTEGRATION_TEST("T7.97", "a header runs nothing; only the layout-written repeat inside it does", t7_97_a_header_runs_its_command_as_the_first_sub_entry),
    INTEGRATION_TEST("T7.100", "the Play and Pause entries take the action they name", t7_100_play_pause_entries_take_the_action_they_name),
    INTEGRATION_TEST("T7.108", "the fullscreen and play/pause halves list the combined command's keys", t7_108_half_entries_show_the_combined_keys),
    TEST_TABLE_END,
};
