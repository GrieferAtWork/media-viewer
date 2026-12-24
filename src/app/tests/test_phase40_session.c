#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase40_session.h"
#include "test_phase15_settings.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../split.h"
#include "../vieworder.h"
#include "../config.h"
#include "../session.h"
#include "../stubs.h"
#include "../util.h"
#include "../dialog/ui_settings.h"

#include <stdio.h>
#include <string.h>

/* --------------------------------------------------------------------------
   Phase 40: the session a reboot relaunch restores.

   The process registers itself with the restart manager at start, naming the
   session file its id carries. At the end of the session the window writes that
   file: its geometry, the media on screen, the whole view order. The next
   process reads it with --restore-session= and deletes it.
   -------------------------------------------------------------------------- */

static bool file_exists(const char* path)
{
    wchar_t* w = wide_from_utf8(path);
    bool ok = w && GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES;
    free(w);
    return ok;
}

/* --------------------------------------------------------------- T40.1 */

/* The session file name: <temp>\media-viewer-session-<pid>.bin. */
static void t40_1_session_filename(void)
{
    char* temp = heap_temp_path();
    char* name = heap_session_filename();
    expect(temp != NULL, "heap_temp_path() returned nothing");
    expect(name != NULL, "heap_session_filename() returned nothing");

    char* want = heap_format("media-viewer-session-%lu.bin",
                             (unsigned long)GetCurrentProcessId());
    expect(temp && name && strncmp(name, temp, strlen(temp)) == 0,
           "the session path '%s' is not inside the temp directory", name ? name : "(null)");
    expect(name && want && strcmp(name + strlen(temp), want) == 0,
           "the session file name is '%s', expected '%s'", name ? name : "(null)", want);

    free(temp); free(name); free(want);
}

/* --------------------------------------------------------------- T40.2 */

/* Everything a session carries comes back byte for byte: the geometry, the
   media on screen and the order in full. */
static void t40_2_session_round_trip(Window* win)
{
    char* a = test_private_path("s40-a.png");
    char* b = test_private_path("s40-b.png");
    char* c = test_private_path("s40-c.png");
    test_write_png("s40-a.png", 8, 8, 40);
    test_write_png("s40-b.png", 8, 8, 41);
    test_write_png("s40-c.png", 8, 8, 42);

    const char* order[3] = { a, b, c };
    vo_seed(window_view_order(win), order, 3, b);
    render_show(window_render(win), b);
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000),
           "the media never finished loading");

    int x, y, w, h;
    bool maximized;
    window_session_geometry(win, &x, &y, &maximized, &w, &h);
    expect(w > 0 && h > 0, "a restored-size window reports a client area of %dx%d", w, h);

    char* path = test_private_path("session.bin");
    expect(session_write(win, path), "the session file could not be written: %s",
           util_last_error());

    char* raw = heap_read_file(path, NULL);
    expect(raw != NULL, "the session file cannot be read back");
    expect(raw && memcmp(raw, "MVS1", 4) == 0, "the session file has no magic header");

    SessionSnapshot snap;
    expect(session_read(path, &snap, false), "the session file was not accepted");
    expect(snap.maximized == maximized, "the show state is %d, expected %d",
          snap.maximized, maximized);
    expect(snap.x == x && snap.y == y, "the origin is (%d,%d), expected (%d,%d)",
          snap.x, snap.y, x, y);
    expect(snap.client_w == w && snap.client_h == h, "the client size is %dx%d, expected %dx%d",
          snap.client_w, snap.client_h, w, h);
    expect(snap.shown && strcmp(snap.shown, b) == 0, "the shown media is \"%s\", expected \"%s\"",
          snap.shown ? snap.shown : "(none)", b);
    expect(snap.description == NULL, "a single file carries a description");
    expect(snap.order_count == 3, "the session holds %d order entries", snap.order_count);
    expect(snap.order && strcmp(snap.order[0], a) == 0 &&
           strcmp(snap.order[1], b) == 0 && strcmp(snap.order[2], c) == 0,
           "the order is not the one that was written");

    session_fini(&snap);
    free(a); free(b); free(c); free(path); free(raw);
}

/* --------------------------------------------------------------- T40.3 */

/* A split unit is recorded as a pair: the media pane and the description beside
   it. */
static void t40_3_session_records_the_pair(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    require_fixture_seed8_bmp();

    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");
    char* other = fixture_path("seed8.bmp");
    const char* order[3] = { media, text, other };

    window_set_size(win, 800, 600);
    vo_seed(window_view_order(win), order, 3, media);
    render_show(window_render(win), media);
    expect(test_render_wait_idle(window_render(win), 2000), "the pair never came up");
    expect(split_active(render_split(window_render(win))), "the pair is not split");

    char* path = test_private_path("pair-session.bin");
    expect(session_write(win, path), "the session could not be written");

    SessionSnapshot snap;
    expect(session_read(path, &snap, false), "the pair session was not accepted");
    expect(snap.shown && strcmp(snap.shown, media) == 0,
           "the media pane of the session is \"%s\", expected \"%s\"",
           snap.shown ? snap.shown : "(none)", media);
    expect(snap.description && strcmp(snap.description, text) == 0,
           "the description of the session is \"%s\", expected \"%s\"",
           snap.description ? snap.description : "(none)", text);

    session_fini(&snap);
    free(media); free(text); free(other); free(path);
}

/* --------------------------------------------------------------- T40.4 */

/* Reading a session back into a fresh window: the order is the one the session
   carried, closed, and the media on screen is the one the session showed. */
static void t40_4_restore_seeds_order_and_media(Window* win)
{
    char* a = test_private_path("s40-r1.png");
    char* b = test_private_path("s40-r2.png");
    char* c = test_private_path("s40-r3.png");
    test_write_png("s40-r1.png", 8, 8, 60);
    test_write_png("s40-r2.png", 8, 8, 61);
    test_write_png("s40-r3.png", 8, 8, 62);

    char* path = test_private_path("restore.bin");
    const char* order[3] = { a, b, c };
    vo_seed(window_view_order(win), order, 3, c);
    render_show(window_render(win), c);
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000),
           "the media never finished loading");
    expect(session_write(win, path), "the session could not be written");

    /* A window with nothing in it: the session fills it. */
    test_vo_clear(window_view_order(win));
    test_media_clear(render_media(window_render(win)));
    expect(vo_count(window_view_order(win)) == 0, "the order was not emptied");

    SessionSnapshot snap;
    expect(session_read(path, &snap, false), "the session was not accepted");
    expect(session_restore(win, &snap), "the session was not restored");
    expect(test_vo_wait_complete(window_view_order(win), 1000), "the restored order is not closed");
    expect(vo_count(window_view_order(win)) == 3, "the restored order holds %d entries",
           vo_count(window_view_order(win)));
    expect(strcmp(vo_current_path(window_view_order(win)), c) == 0,
           "the restored cursor is on \"%s\", expected \"%s\"",
           vo_current_path(window_view_order(win)), c);
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000),
           "the restored media never finished loading");
    expect(strcmp(media_current_path(render_media(window_render(win))), c) == 0,
           "the window shows \"%s\", expected \"%s\"",
           media_current_path(render_media(window_render(win))), c);

    session_fini(&snap);
    free(a); free(b); free(c); free(path);
}

/* --------------------------------------------------------------- T40.5 */

/* The session end writes the session file. It registers nothing: the restart
   was armed when the process started. */
static void t40_5_session_end_writes_the_session(Window* win)
{
    test_config_here("t40-5.ini");
    char* path = test_private_path("end-session.bin");
    app_set_session_file(window_app(win), path);

    char* a = test_private_path("end-a.png");
    char* b = test_private_path("end-b.png");
    test_write_png("end-a.png", 8, 8, 70);
    test_write_png("end-b.png", 8, 8, 71);

    const char* order[2] = { a, b };
    vo_seed(window_view_order(win), order, 2, a);
    render_show(window_render(win), a);
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000),
           "the media never finished loading");

    if (file_exists(path)) {
        wchar_t* w = wide_from_utf8(path);
        if (w) { gle_warnif(!DeleteFileW(w)); free(w); }
    }

    int before = test_restart_count();
    expect(app_SendMessageW(test_app(), window_handle(win), WM_QUERYENDSESSION, 0, 0) != 0,
           "the window did not answer the session-end query");
    expect(test_restart_count() == before, "the session end registered a restart");

    expect(file_exists(path), "the session end wrote no session file");

    SessionSnapshot snap;
    expect(session_read(path, &snap, true), "the written session was not accepted");
    expect(snap.order_count == 2 && strcmp(snap.order[0], a) == 0 &&
           strcmp(snap.order[1], b) == 0, "the session holds a different order");
    expect(snap.shown && strcmp(snap.shown, a) == 0, "the session shows the wrong media");
    session_fini(&snap);

    /* Reading it with delete_after leaves nothing behind. */
    expect(!file_exists(path), "the session file survived being read");

    vo_shutdown(window_view_order(win));
    free(a); free(b); free(path);
}

/* --------------------------------------------------------------- T40.6 */

/* With the switch off, the session end writes no session file at all. */
static void t40_6_no_session_when_off(Window* win)
{
    test_config_here("t40-6.ini");
    char* path = test_private_path("off-session.bin");
    app_set_session_file(window_app(win), path);

    Config* cfg = window_config(win);
    config_set(cfg, "reopen-after-restart", "false");

    char* a = test_private_path("off-a.png");
    test_write_png("off-a.png", 8, 8, 72);
    const char* order[1] = { a };
    vo_seed(window_view_order(win), order, 1, a);
    render_show(window_render(win), a);

    if (file_exists(path)) {
        wchar_t* w = wide_from_utf8(path);
        if (w) { gle_warnif(!DeleteFileW(w)); free(w); }
    }

    app_SendMessageW(test_app(), window_handle(win), WM_QUERYENDSESSION, 0, 0);
    expect(!file_exists(path), "a session file was written with the switch off");

    vo_shutdown(window_view_order(win));
    free(a); free(path);
}

/* --------------------------------------------------------------- T40.7 */

/* The settings dialog arms the restart when the switch is turned on and drops
   the registration when it is turned off. */
static void t40_7_settings_toggle_arms_restart(void)
{
    SettingsWindow* s = test_settings_open();
    test_settings_tab(s, "general");

    expect(test_settings_set_text(s, "reopen-after-restart", "false"),
           "the settings window refused reopen-after-restart=false");
    test_settings_click(s, "apply");
    expect(test_unregister_count() == 1, "turning the switch off did not unregister the restart");
    expect(!test_restart_armed(), "the restart stayed armed");

    expect(test_settings_set_text(s, "reopen-after-restart", "true"),
           "the settings window refused reopen-after-restart=true");
    test_settings_click(s, "apply");
    expect(test_restart_count() == 1, "turning the switch on did not register a restart");
    expect(test_restart_armed(), "the restart is not armed after it was registered");

    const char* command = test_last_restart_command();
    expect(command != NULL, "no restart command was recorded");
    expect(strstr(command, "--restore-session=") != NULL,
           "the restart command is \"%s\", which names no session file", command);
    expect(strstr(command, "media-viewer-session-") != NULL,
           "the restart command is \"%s\", which names no session file name", command);

    settings_window_close(s);
}

/* --------------------------------------------------------------- T40.8 */

/* A config change that is only the window's placement or size is not written at
   the session end: that geometry lives in the session file. */
static void t40_8_geometry_only_is_not_saved(Window* win)
{
    Config* cfg = window_config(win);
    test_config_here("t40-8.ini");

    /* The harness's own defaults leave the model dirty; writing them first gives
       a clean starting point. */
    expect(config_save(cfg), "the config could not be written");
    expect(!test_config_dirty(cfg), "saving left the config dirty");

    config_note_window_placement(cfg, 120, 90, false);
    config_note_window_size(cfg, 640, 480);
    expect(test_config_dirty(cfg), "the geometry notes left the config clean");
    expect(test_config_dirty_window_only(cfg), "the geometry notes are not window-only");

    char* text = config_serialize(cfg);
    expect(text && strstr(text, "window-x=120") != NULL, "the placement is not in the text");
    free(text);

    expect(!config_save_at_session_end(cfg), "a geometry-only change was written at the session end");

    text = config_serialize(cfg);
    expect(text && strstr(text, "window-x=120") != NULL,
           "the session end changed the model it did not write");
    free(text);
}

/* --------------------------------------------------------------- T40.9 */

/* When something else changed too, the config is written - with the geometry as
   it was read from the file, not as the window stands now. */
static void t40_9_other_change_keeps_loaded_geometry(Window* win)
{
    Config* cfg = window_config(win);
    test_config_here("t40-9.ini");

    config_note_window_placement(cfg, 100, 200, false);
    config_note_window_size(cfg, 800, 600);
    config_set(cfg, "autoplay", "true");
    expect(config_save(cfg), "the config could not be written");

    /* Re-reading it makes 100,200 the geometry the model knows from its file. */
    expect(config_load_file(cfg, config_path(cfg)), "the config could not be read back");

    config_note_window_placement(cfg, 500, 600, true);
    config_note_window_size(cfg, 1000, 900);
    config_set(cfg, "autoplay", "false");
    expect(!test_config_dirty_window_only(cfg), "only the geometry changed");

    expect(config_save_at_session_end(cfg), "the session end wrote nothing");

    char* text = heap_read_file(config_path(cfg), NULL);
    expect(text != NULL, "the config file is gone");
    expect(text && strstr(text, "autoplay=false") != NULL, "the config holds no new key");
    expect(text && strstr(text, "window-x=100") != NULL,
           "the saved config holds window-x of the live window, not the loaded one");
    expect(text && strstr(text, "window-x=500") == NULL,
           "the live placement was written to the config");
    free(text);
}

/* --------------------------------------------------------------- T40.10 */

/* A file that is not a session is refused, and a session cut short is refused
   too - the file is deleted either way when asked. */
static void t40_10_foreign_and_truncated_files(void)
{
    SessionSnapshot snap;

    char* junk = test_private_path("junk.bin");
    test_write_raw("junk.bin", "This is not a session file.\n", 23);
    expect(!session_read(junk, &snap, true), "a foreign file was taken as a session");
    expect(!file_exists(junk), "a refused file was left behind");
    free(junk);

    char* cut = test_private_path("cut.bin");
    Buf b; buf_init(&b);
    buf_append(&b, "MVS1", 4);
    char* partial = buf_take(&b);
    expect(heap_write_file(cut, partial, 4), "the truncated file could not be written");
    free(partial);

    expect(!session_read(cut, &snap, true), "a session with no body was accepted");
    expect(!file_exists(cut), "the truncated file was left behind");
    free(cut);

    char* missing = test_private_path("no-session.bin");
    expect(!session_read(missing, &snap, false), "a file that is not there was accepted");
    free(missing);
}

const Test phase40_session_tests[] = {
    UNIT_TEST("T40.1","the session file name carries this process's id",    t40_1_session_filename),
    INTEGRATION_TEST("T40.2","a session round-trips geometry, media and order", t40_2_session_round_trip),
    INTEGRATION_TEST("T40.3","a split unit is recorded as a pair",            t40_3_session_records_the_pair),
    INTEGRATION_TEST("T40.4","restoring fills the order and shows the media", t40_4_restore_seeds_order_and_media),
    INTEGRATION_TEST("T40.5","the session end writes the session file",  t40_5_session_end_writes_the_session),
    INTEGRATION_TEST("T40.6","no session file when the switch is off",   t40_6_no_session_when_off),
    UNIT_TEST("T40.7","the settings dialog arms and disarms the restart", t40_7_settings_toggle_arms_restart),
    INTEGRATION_TEST("T40.8","a geometry-only change is not saved at session end",
                                                            t40_8_geometry_only_is_not_saved),
    INTEGRATION_TEST("T40.9","a saved config keeps the geometry it read",     t40_9_other_change_keeps_loaded_geometry),
    UNIT_TEST("T40.10","a foreign or truncated session is refused",           t40_10_foreign_and_truncated_files),
    TEST_TABLE_END
};
