#include "../definc.h"
//
#include "../watch.h"

#include "test_core.h"
#include "fixtures.h"
#include "test_phase12.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../split.h"
#include "../vieworder.h"
#include "../transform.h"
#include "../input.h"
#include "../config.h"
#include "../util.h"

#include <string.h>

/* --------------------------------------------------------------------------
   Phase 12a: change monitoring.

     - every media item on screen is registered with the watch of the directory
       its file sits in;
     - rewriting a watched file reloads the unit, keeping zoom and pan;
     - deleting it moves the cursor to the next live entry;
     - navigating registers the new file: inside an already watched directory the
       watch is kept and only its filter grows, a new directory gets its own
       watch, and a watch ends with its last registration;
     - `watch-changes` off registers nothing and reloads nothing;
     - a named pipe engages no watch.
   -------------------------------------------------------------------------- */

/* Put `path` alone in the view order, show it and let its decode come to rest. */
static void settle(Window* win)
{
    expect(test_render_wait_idle(window_render(win), 2000), "the pipeline never came to rest");
    render_apply_stages(window_render(win));   /* what the loaders published is on the pipeline */
}

static void show_one(Window* win, const char* path)
{
    const char* one[1] = { path };
    vo_seed(window_view_order(win), one, 1, path);
    render_show(window_render(win), path);
    settle(win);
    ui_invalidate(window_render(win));
}

/* Seed the order with `paths` and start on the first one. */
static void show_two(Window* win, const char** paths)
{
    vo_seed(window_view_order(win), paths, 2, paths[0]);
    render_show(window_render(win), paths[0]);
    settle(win);
    ui_invalidate(window_render(win));
}

/* A registration a test adds and removes without acting on it. */
static void ignored_notice(void* cookie, WatchAction action, const char* path)
{
    (void)cookie; (void)action; (void)path;
}

/* -------------------------------------------------------------- T12.1 */

/* The watched file is rewritten with a known new colour: the watch notices it,
   the unit reloads and the pixels on screen are the new ones. */
static void t12_1_written_file_reloads(Window* win)
{
    /* The watched file is a private copy: its directory belongs to this test
       alone, so no other test can produce a change event on it. */
    char* name  = test_private_name("watch16.png");
    const unsigned int seed_before = 21, seed_after = 97;

    expect(fixture_write_png(name, 16, 16, seed_before), "the fixture could not be written");
    char* path = fixture_path(name);
    show_one(win, path);

    ChangeWatchManager* mgr = window_change_manager(win);
    expect(test_watch_count(mgr) == 1, "showing the file armed no watch");

    int reloads = test_input_command_exec_count(win, CMD_RELOAD);

    Frame* f = test_open_scene(win, 400, 300);
    int er, eg, eb, ea;
    fixture_expected_pixel(seed_before, 5, 7, &er, &eg, &eb, &ea);
    MediaRect shown = test_display_rect(win);
    expect_region_is(f, shown.x0 + 5, shown.y0 + 7, shown.x0 + 5, shown.y0 + 7,
                     er, eg, eb, 255, "the file as it was first read");

    expect(fixture_write_png(name, 16, 16, seed_after), "the fixture could not be rewritten");
    expect(watch_manager_wait_reload(mgr, path, 2000), "the watch never saw the rewrite");
    test_input_pump(win);
    expect(test_input_command_exec_count(win, CMD_RELOAD) > reloads,
           "the change ran no Reload command");

    test_split_wait_loaded(render_split(window_render(win)));
    ui_invalidate(window_render(win));

    Media* item = render_media(window_render(win));
    expect(item != NULL, "the reload dropped the item");
    int w = 0, h = 0;
    test_media_image_size(item, &w, &h);
    expect(w == 16 && h == 16, "the reloaded file decodes to %dx%d, expected 16x16", w, h);

    test_frame_free(f);
    f = test_open_scene(win, 400, 300);
    fixture_expected_pixel(seed_after, 5, 7, &er, &eg, &eb, &ea);
    shown = test_display_rect(win);
    expect_region_is(f, shown.x0 + 5, shown.y0 + 7, shown.x0 + 5, shown.y0 + 7,
                     er, eg, eb, 255, "the file after the reload");

    free(path);
    free(name);
    test_close_scene(win, f);
}

/* -------------------------------------------------------------- T12.2 */

/* One directory watch is live and it holds the file on screen. */
static void t12_2_one_watch_per_window(Window* win)
{
    expect(test_private_copy("seed64.png"), "the private copy could not be made: %s",
           util_last_error());
    char* path = test_private_path("seed64.png");
    show_one(win, path);

    ChangeWatchManager* mgr = window_change_manager(win);
    char* parent = heap_parent_dir(path);

    expect(test_watch_count(mgr) == 1, "%d watches are live, expected 1", test_watch_count(mgr));
    expect(test_watch_registration_count(mgr) == 1, "%d files are registered, expected 1",
           test_watch_registration_count(mgr));

    ChangeWatch* watch = test_watch_of_directory(mgr, parent);
    expect(watch != NULL, "no watch reads \"%s\"", parent ? parent : "(none)");
    expect(watch && strcmp(watch->_dirname, parent) == 0,
           "the watch reads \"%s\", not \"%s\"",
           watch ? watch->_dirname : "(none)", parent ? parent : "(none)");

    free(parent);
    free(path);
    test_close_scene(win, test_open_scene(win, 400, 300));
}

/* -------------------------------------------------------------- T12.3 */

/* A split unit reads both of its files at once, so both directories it spans hold
   a live watch. Rewriting either side reloads the unit. */
static void t12_3_split_unit_watches_both_directories(Window* win)
{
    char* media_name = test_private_name("watch_nav_a.png");
    char* text_name  = test_private_name("watchsub\\watch_nav_a.txt");
    char* priv_dir   = test_private_dir();

    char* sub = test_private_path("watchsub");
    wchar_t* sub_w = wide_from_utf8(sub);
    expect(CreateDirectoryW(sub_w, NULL) || GetLastError() == ERROR_ALREADY_EXISTS,
           "the fixture subdirectory could not be created");
    free(sub_w);

    expect(fixture_write_png(media_name, 12, 12, 3), "the media fixture could not be written");
    expect(fixture_write_txt(text_name, "the description of the picture"),
           "the description fixture could not be written");

    char* media = fixture_path(media_name);
    char* text  = fixture_path(text_name);
    const char* order[2] = { media, text };
    vo_seed(window_view_order(win), order, 2, media);
    render_show(window_render(win), media);
    expect(test_render_wait_idle(window_render(win), 2000), "the unit never came up");
    ui_invalidate(window_render(win));

    expect(split_side_a(render_split(window_render(win))) != NULL, "the unit has no media side");
    expect(split_side_b(render_split(window_render(win))) != NULL, "the unit has no description side");

    ChangeWatchManager* mgr = window_change_manager(win);
    expect(test_watch_count(mgr) == 2, "%d watches are live for a two-directory unit, expected 2",
           test_watch_count(mgr));
    expect(test_watch_of_directory(mgr, priv_dir) != NULL,
           "no watch reads the test's own directory");
    expect(test_watch_of_directory(mgr, sub) != NULL, "no watch reads \"%s\"", sub);

    int reloads = test_input_command_exec_count(win, CMD_RELOAD);
    expect(fixture_write_png(media_name, 12, 12, 5), "the media fixture could not be rewritten");
    expect(watch_manager_wait_reload(mgr, media, 2000), "the watch never saw the media rewrite");
    test_input_pump(win);
    test_render_wait_idle(window_render(win), 2000);
    ui_invalidate(window_render(win));

    Frame* f = test_frame_capture(win, window_render(win));
    int er, eg, eb, ea;
    fixture_expected_pixel(5, 3, 4, &er, &eg, &eb, &ea);
    MediaRect shown = test_display_rect(win);
    expect_region_is(f, shown.x0 + 3, shown.y0 + 4, shown.x0 + 3, shown.y0 + 4,
                     er, eg, eb, 255, "the media side still holds the old pixels");
    test_frame_free(f);

    expect(test_input_command_exec_count(win, CMD_RELOAD) > reloads,
           "the media rewrite ran no Reload command");

    reloads = test_input_command_exec_count(win, CMD_RELOAD);
    expect(fixture_write_txt(text_name, "the description, rewritten"),
           "the description fixture could not be rewritten");
    expect(watch_manager_wait_reload(mgr, text, 2000), "the watch never saw the description rewrite");
    test_input_pump(win);
    expect(test_input_command_exec_count(win, CMD_RELOAD) > reloads,
           "the description rewrite ran no Reload command");

    free(media);
    free(text);
    free(sub);
    free(media_name);
    free(text_name);
    free(priv_dir);
    test_close_scene(win, test_open_scene(win, 400, 300));
}

/* -------------------------------------------------------------- T12.4 */

/* With `watch-changes` off nothing is registered, so writing the file on screen
   produces no reload. Switching monitoring on registers it again. */
static void t12_4_monitoring_off(Window* win)
{
    Config* cfg = app_config(test_app());
    char* name = test_private_name("watch_off.png");
    const unsigned int seed_before = 3, seed_after = 41;

    config_set(cfg, "watch-changes", "false");
    expect(cfg->watch_changes == false, "the config did not take watch-changes=false");

    expect(fixture_write_png(name, 8, 8, seed_before), "the fixture could not be written");
    char* path = fixture_path(name);
    show_one(win, path);

    ChangeWatchManager* mgr = window_change_manager(win);
    expect(test_watch_count(mgr) == 0, "%d watches are live with monitoring off, expected 0",
           test_watch_count(mgr));

    int reloads = test_input_command_exec_count(win, CMD_RELOAD);
    expect(fixture_write_png(name, 8, 8, seed_after), "the fixture could not be rewritten");
    expect(!watch_manager_wait_reload(mgr, path, 300), "a watch reported a change with monitoring off");
    expect(test_input_command_exec_count(win, CMD_RELOAD) == reloads,
           "the rewrite ran %d Reload commands", test_input_command_exec_count(win, CMD_RELOAD) - reloads);

    Frame* f = test_open_scene(win, 400, 300);
    int er, eg, eb, ea;
    fixture_expected_pixel(seed_before, 3, 4, &er, &eg, &eb, &ea);
    MediaRect shown = test_display_rect(win);
    expect_region_is(f, shown.x0 + 3, shown.y0 + 4, shown.x0 + 3, shown.y0 + 4,
                     er, eg, eb, 255, "the file still shows what was read before the rewrite");

    config_set(cfg, "watch-changes", "true");
    test_press(win, CMD_RELOAD, 1);
    expect(test_watch_count(mgr) == 1, "switching monitoring on registered no file");

    free(path);
    free(name);
    test_close_scene(win, f);
}

/* -------------------------------------------------------------- T12.5 */

/* The watched file is deleted: the entry stops being navigable, the cursor steps
   to the next live one, and nothing crashes. */
static void t12_5_delete_moves_to_next(Window* win)
{
    char* gone_name  = test_private_name("watch_gone.png");
    char* other_name = test_private_name("watch_live.png");

    expect(fixture_write_png(gone_name, 8, 8, 12), "the first fixture could not be written");
    expect(fixture_write_png(other_name, 8, 8, 13), "the second fixture could not be written");

    char* gone  = fixture_path(gone_name);
    char* other = fixture_path(other_name);

    const char* order[2] = { gone, other };
    show_two(win, order);

    ChangeWatchManager* mgr = window_change_manager(win);

    wchar_t* gone_w = wide_from_utf8(gone);
    bool deleted = DeleteFileW(gone_w);
    char* why = win_error_text(GetLastError());
    expect(deleted, "the fixture could not be deleted (error %s)", why);
    free(why);
    free(gone_w);
    expect(watch_manager_wait_reload(mgr, gone, 2000), "the watch never saw the file go away");
    test_input_pump(win);

    /* The stepped-to unit decodes asynchronously: its pane keeps the backdrop of
       the deleted file until its own pixels are in. */
    test_split_wait_loaded(render_split(window_render(win)));
    ui_invalidate(window_render(win));

    MediaSplit* unit = render_split(window_render(win));
    expect(strcmp(split_item_path(unit), other) == 0,
           "the cursor stayed on \"%s\"", split_item_path(unit) ? split_item_path(unit) : "(none)");
    expect(strcmp(split_side_a_path(unit), other) == 0, "the media pane still holds the deleted file");

    expect(render_step(window_render(win), +1) == NULL, "the deleted entry is still navigable");
    expect(vo_find(window_view_order(win), gone) < 0 ||
           !vo_is_resolved(window_view_order(win), vo_find(window_view_order(win), gone)),
           "the deleted entry is still live in the order");

    Frame* f = test_open_scene(win, 400, 300);
    int er, eg, eb, ea;
    fixture_expected_pixel(13, 2, 3, &er, &eg, &eb, &ea);
    MediaRect shown = test_display_rect(win);
    expect(shown.x1 > shown.x0 && shown.y1 > shown.y0, "the next item is not displayed");
    expect_region_is(f, shown.x0 + 2, shown.y0 + 3, shown.x0 + 2, shown.y0 + 3,
                     er, eg, eb, 255, "the item the cursor moved to");

    free(gone);
    free(other);
    free(gone_name);
    free(other_name);
    test_close_scene(win, f);
}

/* -------------------------------------------------------------- T12.6 */

/* An automatic reload - a save can report the same file several times - keeps the
   zoom and the pan the user set. */
static void t12_6_reload_keeps_zoom_and_pan(Window* win)
{
    char* name = test_private_name("watch_zoom.png");

    expect(fixture_write_png(name, 64, 64, 7), "the fixture could not be written");
    char* path = fixture_path(name);
    show_one(win, path);

    test_press(win, CMD_ZOOM_IN, 3);       /* zoom-step 0.1 -> 1.1^3 */
    test_press(win, CMD_PAN_RIGHT, 2);
    test_press(win, CMD_PAN_DOWN, 1);

    Media* item = render_media(window_render(win));
    expect(item != NULL, "no media item on screen");
    long long zn0, zd0;
    transform_zoom_rational(media_view(item), &zn0, &zd0);
    ZoomMode mode0 = transform_mode(media_view(item));
    MediaRect rect0 = test_display_rect(win);

    int reloads = test_input_command_exec_count(win, CMD_RELOAD);

    expect(fixture_write_png(name, 64, 64, 19), "the fixture could not be rewritten");
    expect(watch_manager_wait_reload(window_change_manager(win), path, 2000),
           "the watch never saw the rewrite");
    test_input_pump(win);
    test_split_wait_loaded(render_split(window_render(win)));
    ui_invalidate(window_render(win));

    /* One save reports several changes - the truncation, the size, each write -
       so the reload may run more than once. */
    expect(test_input_command_exec_count(win, CMD_RELOAD) > reloads,
           "the rewrite ran no Reload command");

    Media* reloaded = render_media(window_render(win));
    expect(reloaded != NULL, "the reload dropped the item");

    long long zn1, zd1;
    transform_zoom_rational(media_view(reloaded), &zn1, &zd1);
    expect(zn0 == zn1 && zd0 == zd1, "the zoom changed from %lld/%lld to %lld/%lld",
           zn0, zd0, zn1, zd1);
    expect(transform_mode(media_view(reloaded)) == mode0,
           "the zoom rule changed from %d to %d", (int)mode0,
           (int)transform_mode(media_view(reloaded)));

    MediaRect rect1 = test_display_rect(win);
    expect(rect1.x0 == rect0.x0 && rect1.y0 == rect0.y0 &&
           rect1.x1 == rect0.x1 && rect1.y1 == rect0.y1,
           "the media moved from [%d,%d]-[%d,%d] to [%d,%d]-[%d,%d]",
           rect0.x0, rect0.y0, rect0.x1, rect0.y1, rect1.x0, rect1.y0, rect1.x1, rect1.y1);

    free(path);
    free(name);
    test_close_scene(win, test_open_scene(win, 400, 300));
}

/* -------------------------------------------------------------- T12.7 */

/* A named pipe is no file in a directory: registering one arms nothing. */
static void t12_7_named_pipe_arms_nothing(void)
{
    HANDLE pipe = CreateNamedPipeW(L"\\\\.\\pipe\\mv-watch-pipe", PIPE_ACCESS_INBOUND,
                                   PIPE_TYPE_BYTE | PIPE_READMODE_BYTE, 1, 0, 0, 0, NULL);
    char* why = win_error_text(GetLastError());
    expect(pipe != INVALID_HANDLE_VALUE, "the named pipe could not be created (error %s)", why);
    free(why);
    if (pipe == INVALID_HANDLE_VALUE) return;

    ChangeWatchManager mgr;
    expect(watch_manager_init(&mgr), "the watch manager could not be built: %s",
           util_last_error());
    char* path = heap_format("\\\\.\\pipe\\mv-watch-pipe");
    WatchHandle* handle = watch_manager_add(&mgr, path, ignored_notice, NULL);

    expect(handle == NULL, "a watch was armed on the pipe \"%s\"", path);
    expect(test_watch_count(&mgr) == 0, "%d watches are live for a pipe, expected 0",
           test_watch_count(&mgr));
    expect(!watch_manager_wait_reload(&mgr, path, 200), "the pipe reported a change");

    watch_manager_fini(&mgr);
    free(path);
    gle_warnif(!CloseHandle(pipe));
}

/* -------------------------------------------------------------- T12.8 */

/* Inside the directory that is already watched, the watch is kept: only its set of
   file names grows. A different directory gets its own watch. */
static void t12_8_same_directory_reuses_the_watch(Window* win)
{
    /* The file the cursor leaves stays live in the prev cache: without it the
       backdrop is released as soon as the new side has pixels, and the watch of
       the directory would end with it. */
    test_config_set_int(window_config(win), "preload-prev-count", 1);

    char* first_name  = test_private_name("watch_same_a.png");
    char* other_name  = test_private_name("watch_same_c.png");
    char* sub_name    = test_private_name("watchsub/watch_same_b.png");
    char* priv_dir    = test_private_dir();

    char* sub_dir = test_private_path("watchsub");
    wchar_t* sub_dir_w = wide_from_utf8(sub_dir);
    expect(CreateDirectoryW(sub_dir_w, NULL) || GetLastError() == ERROR_ALREADY_EXISTS,
           "the fixture subdirectory could not be created");
    free(sub_dir_w);

    expect(fixture_write_png(first_name, 12, 12, 31), "the first fixture could not be written");
    expect(fixture_write_png(other_name, 12, 12, 32), "the second fixture could not be written");
    expect(fixture_write_png(sub_name, 12, 12, 33), "the subdirectory fixture could not be written");

    char* first   = fixture_path(first_name);
    char* other   = fixture_path(other_name);
    char* sub_file = fixture_path(sub_name);

    const char* order[2] = { first, other };
    show_two(win, order);

    ChangeWatchManager* mgr = window_change_manager(win);
    ChangeWatch* before = test_watch_of_directory(mgr, priv_dir);
    expect(before != NULL, "no watch reads \"%s\"", priv_dir);
    HANDLE thread_before = before ? before->_thread : NULL;

    test_press(win, CMD_NEXT, 1);
    settle(win);

    ChangeWatch* same_dir = test_watch_of_directory(mgr, priv_dir);
    expect(same_dir == before, "the watch of \"%s\" was rebuilt for a file in it",
           priv_dir);
    expect(same_dir && same_dir->_thread == thread_before, "the watch thread was restarted");
    expect(test_watch_count(mgr) == 1, "%d watches are live for one directory, expected 1",
           test_watch_count(mgr));
    expect(watch_registration_count(same_dir) == 2, "%d files are registered in one directory, "
                                                "expected 2", watch_registration_count(same_dir));

    /* A directory the pipeline has nothing in yet gets its own watch. */
    render_show(window_render(win), sub_file);
    settle(win);

    char* sub_of_file = heap_parent_dir(sub_file);

    expect(test_watch_count(mgr) == 2, "%d watches are live for two directories, expected 2",
           test_watch_count(mgr));
    ChangeWatch* sub_watch = test_watch_of_directory(mgr, sub_of_file);
    expect(sub_watch != NULL, "no watch reads \"%s\"", sub_of_file);
    expect(sub_watch != same_dir, "the subdirectory shares the watch of its parent");
    expect(sub_watch && sub_watch->_thread != thread_before, "the two directories share a thread");

    free(first);
    free(other);
    free(sub_file);
    free(sub_dir);
    free(sub_of_file);
    free(first_name);
    free(other_name);
    free(sub_name);
    free(priv_dir);
    test_close_scene(win, test_open_scene(win, 400, 300));
}

/* -------------------------------------------------------------- T12.9 */

/* The same file can be registered twice, and a watch ends with its last
   registration: emptying the pipeline ends it, showing a file arms it again. */
static void t12_9_watch_ends_with_its_last_registration(Window* win)
{
    char* name     = test_private_name("watch_last.png");
    char* priv_dir = test_private_dir();
    expect(fixture_write_png(name, 8, 8, 51), "the fixture could not be written");

    char* path = fixture_path(name);
    show_one(win, path);

    ChangeWatchManager* mgr = window_change_manager(win);
    ChangeWatch* watch = test_watch_of_directory(mgr, priv_dir);
    expect(watch != NULL, "no watch reads \"%s\"", priv_dir);

    WatchHandle* extra = watch_manager_add(mgr, path, ignored_notice, NULL);
    expect(extra != NULL, "the same file could not be registered twice");
    expect(watch_registration_count(watch) == 2, "%d registrations for one file, expected 2",
           watch_registration_count(watch));
    expect(test_watch_count(mgr) == 1, "a second registration of one file built a second watch");
    watch_manager_remove(mgr, extra);
    expect(watch_registration_count(watch) == 1, "%d registrations are left, expected 1",
           watch_registration_count(watch));

    render_clear_display(window_render(win));
    ui_invalidate(window_render(win));
    expect(test_watch_count(mgr) == 0, "%d watches are live with nothing on screen, expected 0",
           test_watch_count(mgr));
    expect(test_watch_of_directory(mgr, priv_dir) == NULL,
           "the watch of \"%s\" outlived its last file", priv_dir);

    /* Arming again builds a fresh watch, which sees a change. */
    show_one(win, path);
    ChangeWatch* rebuilt = test_watch_of_directory(mgr, priv_dir);
    expect(rebuilt != NULL, "showing the file again armed no watch");
    expect(watch_registration_count(rebuilt) == 1, "%d registrations after re-arming, expected 1",
           watch_registration_count(rebuilt));
    expect(fixture_write_png(name, 8, 8, 52), "the fixture could not be rewritten");
    expect(watch_manager_wait_reload(mgr, path, 2000), "the rebuilt watch saw nothing");

    free(path);
    free(name);
    free(priv_dir);
    test_close_scene(win, test_open_scene(win, 400, 300));
}

const Test phase12_watch_tests[] = {
    INTEGRATION_TEST("T12.1", "a rewritten file reloads the unit on screen",      t12_1_written_file_reloads),
    INTEGRATION_TEST("T12.2", "one live watch, on the media file and its directory", t12_2_one_watch_per_window),
    INTEGRATION_TEST("T12.3", "a split unit spanning two directories watches both", t12_3_split_unit_watches_both_directories),
    INTEGRATION_TEST("T12.4", "watch-changes off arms nothing and reloads nothing", t12_4_monitoring_off),
    INTEGRATION_TEST("T12.5", "a deleted file steps the cursor to the next one",  t12_5_delete_moves_to_next),
    INTEGRATION_TEST("T12.6", "an automatic reload keeps zoom and pan",           t12_6_reload_keeps_zoom_and_pan),
    UNIT_TEST("T12.7", "a named pipe is watched by nothing",               t12_7_named_pipe_arms_nothing),
    INTEGRATION_TEST("T12.8", "a directory keeps its watch when only the file changes", t12_8_same_directory_reuses_the_watch),
    INTEGRATION_TEST("T12.9", "a watch ends with its last registration",          t12_9_watch_ends_with_its_last_registration),
    TEST_TABLE_END
};
