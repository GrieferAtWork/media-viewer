#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase10.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../ui_bar.h"
#include "../input.h"
#include "../config.h"
#include "../vieworder.h"
#include "../util.h"
#include "../stubs.h"

#include <stdio.h>
#include <string.h>

/* --------------------------------------------------------------------------
   Phase 10: the view order Explorer shows.

   The order is filled in entry by entry and frozen when the enumeration is
   done. In the self-test the enumeration walks an injected list instead of a
   live Explorer view, so every assertion is deterministic.
   -------------------------------------------------------------------------- */

static void p10_write_order_files(void)
{
    fixture_write_raw("order.exe", "MZ\0\0", 4);
    fixture_write_png("order.png", 8, 8, 11);
    fixture_write_raw("order.mp4", "\0\0\0\0ftyp", 8);
    fixture_write_txt("order.txt", "notes");
}

/* --------------------------------------------------------------- T10.1 */

/* The pattern decides which names join the order: '*' is any run of
   characters, '?' exactly one, and the match is case-insensitive. */
static void t10_1_pattern_filter(void)
{
    p10_write_order_files();
    config_set("view-order-pattern", "*.png;*.txt");

    expect(vo_name_matches("Order.PNG"),  "an admitted name was rejected");
    expect(vo_name_matches("order.txt"),  "an admitted name was rejected");
    expect(!vo_name_matches("order.exe"), "a name outside the pattern was accepted");
    expect(!vo_name_matches("order.mp4"), "a name outside the pattern was accepted");

    config_set("view-order-pattern", "Seed?.png");
    expect(vo_name_matches("seed8.png"), "Seed?.png does not match seed8.png");
    expect(!vo_name_matches("seed88.png"), "Seed?.png matches a longer name");

    config_reset();
}

/* --------------------------------------------------------------- T10.2 */

/* Entries arrive one at a time, and Prev/Next answer for the entries that are
   there: a list of one has no neighbour, an index past the end is not resolved. */
static void t10_2_lazy_growth(void)
{
    p10_write_order_files();
    config_set("view-order-pattern", "*.png;*.txt");
    config_set("control-bar-visibility", "always");

    char* png = fixture_path("order.png");
    char* txt = fixture_path("order.txt");
    char* mp4 = fixture_path("order.mp4");

    vo_rebuild_start();
    expect(vo_count() == 0, "the rebuild did not empty the order");
    expect(!vo_has_prev() && !vo_has_next(), "an empty order has neighbours");
    expect(!vo_is_resolved(0), "an empty order has a resolved entry");

    expect(vo_append(png) == 0, "the first entry was not appended");
    vo_set_index(0);
    expect(!vo_has_next() && !vo_has_prev(), "a single entry has a neighbour");
    ui_invalidate();
    expect(!ui_bar_control_enabled(SLOT_NEXT), "Next is enabled with only one entry");

    expect(vo_append(txt) == 1, "the second entry was not appended");
    expect(vo_has_next() && vo_has_prev(), "two entries have no neighbour");
    expect(vo_is_resolved(1), "an appended entry is not resolved");
    expect(!vo_is_resolved(2), "an index past the end reports as resolved");
    expect(!vo_wait_resolved(2, 0), "an index past the end became resolved");
    ui_invalidate();
    expect(ui_bar_control_enabled(SLOT_NEXT) && ui_bar_control_enabled(SLOT_PREV),
           "the bar's controls are disabled while neighbours exist");

    vo_shutdown();
    config_reset();
    free(png); free(txt); free(mp4);
}

/* --------------------------------------------------------------- T10.3 */

/* The enumeration runs on its own thread, filters by the pattern, and once it
   is complete the order is frozen. */
static void t10_3_frozen_snapshot(void)
{
    p10_write_order_files();
    config_set("view-order-pattern", "*.png;*.txt");

    char* png = fixture_path("order.png");
    char* txt = fixture_path("order.txt");
    char* exe = fixture_path("order.exe");

    const char* source[3] = { png, txt, exe };
    vo_set_test_source(source, 3);

    const char* alone[1] = { png };
    vo_seed(alone, 1, png);
    expect(vo_start(png, NULL), "the view-order thread did not start");
    expect(vo_wait_complete(1000), "the enumeration did not finish");

    int count = vo_count();
    expect(count == 2, "the order holds %d entries, expected 2", count);
    expect(vo_index() == 0, "the cursor is not on the launched file");
    expect(vo_find(png) == 0, "the launched file is not the first entry");
    expect(vo_find(txt) == 1, "the second admitted file is missing");
    expect(vo_find(exe) < 0, "a filtered file joined the order");

    expect(vo_append(exe) < 0, "a frozen order accepted an entry");
    expect(vo_count() == count, "the frozen order changed");

    vo_shutdown();
    config_reset();
    free(png); free(txt); free(exe);
}

/* --------------------------------------------------------------- T10.8 */

/* The launched file's extension is not in the pattern: it is still in the
   order, at the position its view holds. */
static void t10_8_filtered_initial_file(void)
{
    p10_write_order_files();
    config_set("view-order-pattern", "*.png");

    char* png = fixture_path("order.png");
    char* txt = fixture_path("order.txt");
    char* mp4 = fixture_path("order.mp4");

    const char* source[3] = { txt, png, mp4 };
    vo_set_test_source(source, 3);

    const char* alone[1] = { txt };
    vo_seed(alone, 1, txt);
    expect(vo_start(txt, NULL), "the view-order thread did not start");
    expect(vo_wait_complete(1000), "the enumeration did not finish");

    expect(vo_count() == 2, "the order holds %d entries, expected 2", vo_count());
    expect(vo_find(txt) >= 0, "the filtered launched file is missing from the order");
    expect(vo_index() == vo_find(txt), "the cursor is not on the launched file");
    expect(vo_find(png) >= 0, "the admitted file is missing from the order");
    expect(vo_find(mp4) < 0, "a filtered file joined the order");

    vo_shutdown();
    config_reset();
    free(png); free(txt); free(mp4);
}

/* --------------------------------------------------------------- T10.4 */

/* A file deleted while the order is walked is stepped over: navigation lands
   on the next entry whose file is still there. */
static void t10_4_gone_sibling(void)
{
    char* a = fixture_path("gone-a.png");
    char* b = fixture_path("gone-b.png");   /* removed during the test */
    char* c = fixture_path("gone-c.png");
    fixture_write_png("gone-a.png", 8, 8, 21);
    fixture_write_png("gone-b.png", 8, 8, 22);
    fixture_write_png("gone-c.png", 8, 8, 23);

    const char* order[3] = { a, b, c };
    vo_seed(order, 3, a);

    wchar_t* wb = wide_from_utf8(b);
    expect(wb && DeleteFileW(wb), "the test could not delete the sibling");
    free(wb);

    expect(vo_index() == 0, "the cursor is not at the start of the order");
    const char* landed = vo_move(+1);
    expect(landed && strcmp(landed, c) == 0,
           "navigation landed on '%s' instead of the file that is still there",
           landed ? landed : "(null)");
    expect(!vo_is_resolved(1), "the deleted entry still counts as resolved");
    expect(vo_index() == 2, "the cursor did not move to the live entry");

    vo_shutdown();
    free(a); free(b); free(c);
}

/* --------------------------------------------------------------- T10.5 */

/* With looping off the ends have no neighbour; with looping on they wrap. */
static void t10_5_loop_config(void)
{
    char* a = fixture_path("loop-a.png");
    char* b = fixture_path("loop-b.png");
    char* c = fixture_path("loop-c.png");
    fixture_write_png("loop-a.png", 8, 8, 31);
    fixture_write_png("loop-b.png", 8, 8, 32);
    fixture_write_png("loop-c.png", 8, 8, 33);

    const char* order[3] = { a, b, c };

    config_set("loop-vieworder", "false");
    config_set("control-bar-visibility", "always");
    vo_seed(order, 3, c);
    ui_invalidate();
    expect(vo_index() == 2, "the cursor is not on the last entry");
    expect(vo_has_prev() && !vo_has_next(), "the last entry reports a next neighbour");
    expect(ui_bar_control_enabled(SLOT_PREV) && !ui_bar_control_enabled(SLOT_NEXT),
           "the bar's Next is enabled where there is none");
    expect(vo_move(+1) == NULL, "stepping past the end moved anyway");

    vo_seed(order, 3, a);
    expect(!vo_has_prev() && vo_has_next(), "the first entry reports a previous neighbour");
    expect(vo_move(-1) == NULL, "stepping before the start moved anyway");

    config_set("loop-vieworder", "true");
    vo_seed(order, 3, c);
    expect(vo_has_next(), "with looping on the last entry has no next neighbour");
    expect(strcmp(vo_move(+1), a) == 0, "the last entry did not wrap to the first");

    vo_shutdown();
    config_reset();
    free(a); free(b); free(c);
}

/* --------------------------------------------------------------- T10.6 */

/* L names the file the current item is; there is no Explorer view in the
   self-test, so no window is remembered. */
static void t10_6_show_in_explorer(void)
{
    char* a = fixture_path("explorer-a.png");
    char* b = fixture_path("explorer-b.png");
    fixture_write_png("explorer-a.png", 8, 8, 41);
    fixture_write_png("explorer-b.png", 8, 8, 42);

    const char* order[2] = { a, b };
    vo_seed(order, 2, a);
    vo_set_origin(NULL);

    media_load_request(a);
    expect(media_wait_loaded(1000), "the media never finished loading");
    ui_invalidate();

    expect(vo_origin_window() == NULL, "the self-test remembers an Explorer window");

    test_press(CMD_SHOW_IN_EXPLORER, 1);
    expect(test_last_explorer() && strcmp(test_last_explorer(), a) == 0,
           "'show in explorer' recorded '%s' instead of the current file",
           test_last_explorer() ? test_last_explorer() : "(null)");

    vo_shutdown();
    free(a); free(b);
}

/* --------------------------------------------------------------- T10.7 */

/* The enumeration thread exits once the order is complete; with no Explorer
   context the launched file stands alone. */
static void t10_7_thread_exits(void)
{
    char* a = fixture_path("exit-a.png");
    fixture_write_png("exit-a.png", 8, 8, 51);

    vo_clear();
    expect(vo_start(a, NULL), "the view-order thread did not start");
    expect(!vo_thread_exited(), "the thread exited before the order was built");
    expect(vo_wait_complete(1000), "the enumeration did not finish");
    expect(vo_thread_exited(), "the enumeration thread is still running");
    expect(vo_count() == 1, "a file with no context is not alone in the order");

    vo_shutdown();
    free(a);
}

const Test phase10_tests[] = {
    { "T10.1", "view-order pattern filters names",            t10_1_pattern_filter },
    { "T10.2", "the order grows entry by entry",              t10_2_lazy_growth },
    { "T10.3", "the snapshot is frozen when complete",        t10_3_frozen_snapshot },
    { "T10.4", "a deleted sibling is skipped",                t10_4_gone_sibling },
    { "T10.5", "loop on/off at the ends of the order",        t10_5_loop_config },
    { "T10.6", "show in explorer names the file",             t10_6_show_in_explorer },
    { "T10.7", "the enumeration thread exits",                t10_7_thread_exits },
    { "T10.8", "the launched file is always in the order",    t10_8_filtered_initial_file },
    { NULL, NULL, NULL }
};
