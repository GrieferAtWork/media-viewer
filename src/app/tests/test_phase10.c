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
#include "../cli.h"
#include "../stubs.h"

#include <stdio.h>
#include <string.h>

/* --------------------------------------------------------------------------
   Phase 10: the view order Explorer shows.

   The order is filled in entry by entry and closed when the enumeration is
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
}

/* --------------------------------------------------------------- T10.2 */

/* Entries arrive one at a time, and Prev/Next answer for the entries that are
   there: a list of one has no neighbour, an index past the end is not resolved,
   and an end only wraps once the order is complete. */
static void t10_2_lazy_growth_body(Window* win)
{
    p10_write_order_files();
    config_set("view-order-pattern", "*.png;*.txt");
    config_set("control-bar-visibility", "always");

    char* png = fixture_path("order.png");
    char* txt = fixture_path("order.txt");
    char* mp4 = fixture_path("order.mp4");

    vo_rebuild_start(window_view_order(win));
    expect(vo_count(window_view_order(win)) == 0, "the rebuild did not empty the order");
    expect(!vo_has_prev(window_view_order(win)) && !vo_has_next(window_view_order(win)), "an empty order has neighbours");
    expect(!test_vo_is_resolved(window_view_order(win), 0), "an empty order has a resolved entry");

    expect(vo_append(window_view_order(win), png) == 0, "the first entry was not appended");
    vo_set_index(window_view_order(win), 0);
    expect(!vo_has_next(window_view_order(win)) && !vo_has_prev(window_view_order(win)), "a single entry has a neighbour");
    ui_invalidate(window_render(win));
    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT), "Next is enabled with only one entry");

    expect(vo_append(window_view_order(win), txt) == 1, "the second entry was not appended");
    expect(vo_has_next(window_view_order(win)), "the entry after the cursor is not a neighbour");
    expect(!vo_has_prev(window_view_order(win)), "an incomplete order wraps onto its end");
    expect(test_vo_is_resolved(window_view_order(win), 1), "an appended entry is not resolved");
    expect(!test_vo_is_resolved(window_view_order(win), 2), "an index past the end reports as resolved");
    expect(!test_vo_wait_resolved(window_view_order(win), 2, 0), "an index past the end became resolved");
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT) && !test_ui_bar_control_enabled(window_bar(win), SLOT_PREV),
           "the bar's controls do not match the neighbours");

    vo_freeze(window_view_order(win));
    expect(vo_has_prev(window_view_order(win)), "the first entry has no wrapped neighbour when complete");

    vo_shutdown(window_view_order(win));
    free(png); free(txt); free(mp4);
}

static void t10_2_lazy_growth(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_2_lazy_growth_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.3 */

/* The enumeration runs on its own thread, filters by the pattern, and once it
   is complete the order is closed. */
static void t10_3_closed_order_body(Window* win)
{
    p10_write_order_files();
    config_set("view-order-pattern", "*.png;*.txt");

    char* png = fixture_path("order.png");
    char* txt = fixture_path("order.txt");
    char* exe = fixture_path("order.exe");

    const char* source[3] = { png, txt, exe };

    const char* alone[1] = { png };
    vo_seed(window_view_order(win), alone, 1, png);

    /* The launched file is remembered in absolute form, however it is spelled:
       the entries the enumeration appends are resolved paths. */
    char* spelled = heap_join_path(selftest_media_dir(), ".\\order.png");
    expect(vo_start(window_view_order(win), spelled, NULL, source, 3), "the view-order thread did not start");
    expect(test_vo_wait_complete(window_view_order(win), 1000), "the enumeration did not finish");

    int count = vo_count(window_view_order(win));
    expect(count == 2, "the order holds %d entries, expected 2", count);
    expect(test_vo_index(window_view_order(win)) == 0, "the cursor is not on the launched file");
    expect(vo_find(window_view_order(win), png) == 0, "the launched file is not the first entry");
    expect(vo_find(window_view_order(win), txt) == 1, "the second admitted file is missing");
    expect(vo_find(window_view_order(win), exe) < 0, "a filtered file joined the order");

    expect(vo_append(window_view_order(win), exe) < 0, "a closed order accepted an entry");
    expect(vo_count(window_view_order(win)) == count, "the closed order changed");

    vo_shutdown(window_view_order(win));
    free(png); free(txt); free(exe); free(spelled);
}

static void t10_3_closed_order(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_3_closed_order_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.8 */

/* The launched file's extension is not in the pattern: it is still in the
   order, at the position its view holds. */
static void t10_8_filtered_initial_file_body(Window* win)
{
    p10_write_order_files();
    config_set("view-order-pattern", "*.png");

    char* png = fixture_path("order.png");
    char* txt = fixture_path("order.txt");
    char* mp4 = fixture_path("order.mp4");

    const char* source[3] = { txt, png, mp4 };

    const char* alone[1] = { txt };
    vo_seed(window_view_order(win), alone, 1, txt);
    expect(vo_start(window_view_order(win), txt, NULL, source, 3), "the view-order thread did not start");
    expect(test_vo_wait_complete(window_view_order(win), 1000), "the enumeration did not finish");

    expect(vo_count(window_view_order(win)) == 2, "the order holds %d entries, expected 2", vo_count(window_view_order(win)));
    expect(vo_find(window_view_order(win), txt) >= 0, "the filtered launched file is missing from the order");
    expect(test_vo_index(window_view_order(win)) == vo_find(window_view_order(win), txt), "the cursor is not on the launched file");
    expect(vo_find(window_view_order(win), png) >= 0, "the admitted file is missing from the order");
    expect(vo_find(window_view_order(win), mp4) < 0, "a filtered file joined the order");

    vo_shutdown(window_view_order(win));
    free(png); free(txt); free(mp4);
}

static void t10_8_filtered_initial_file(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_8_filtered_initial_file_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.4 */

/* A file deleted while the order is walked is stepped over: navigation lands
   on the next entry whose file is still there. */
static void t10_4_gone_sibling_body(Window* win)
{
    char* a = fixture_path("gone-a.png");
    char* b = fixture_path("gone-b.png");   /* removed during the test */
    char* c = fixture_path("gone-c.png");
    fixture_write_png("gone-a.png", 8, 8, 21);
    fixture_write_png("gone-b.png", 8, 8, 22);
    fixture_write_png("gone-c.png", 8, 8, 23);

    const char* order[3] = { a, b, c };
    vo_seed(window_view_order(win), order, 3, a);

    wchar_t* wb = wide_from_utf8(b);
    expect(wb && DeleteFileW(wb), "the test could not delete the sibling");
    free(wb);

    expect(test_vo_index(window_view_order(win)) == 0, "the cursor is not at the start of the order");
    const char* landed = vo_move(window_view_order(win), +1);
    expect(landed && strcmp(landed, c) == 0,
           "navigation landed on '%s' instead of the file that is still there",
           landed ? landed : "(null)");
    expect(!test_vo_is_resolved(window_view_order(win), 1), "the deleted entry still counts as resolved");
    expect(test_vo_index(window_view_order(win)) == 2, "the cursor did not move to the live entry");

    vo_shutdown(window_view_order(win));
    free(a); free(b); free(c);
}

static void t10_4_gone_sibling(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_4_gone_sibling_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.5 */

/* With looping off the ends have no neighbour; with looping on they wrap. */
static void t10_5_loop_config_body(Window* win)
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
    vo_seed(window_view_order(win), order, 3, c);
    ui_invalidate(window_render(win));
    expect(test_vo_index(window_view_order(win)) == 2, "the cursor is not on the last entry");
    expect(vo_has_prev(window_view_order(win)) && !vo_has_next(window_view_order(win)), "the last entry reports a next neighbour");
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_PREV) && !test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT),
           "the bar's Next is enabled where there is none");
    expect(vo_move(window_view_order(win), +1) == NULL, "stepping past the end moved anyway");

    vo_seed(window_view_order(win), order, 3, a);
    expect(!vo_has_prev(window_view_order(win)) && vo_has_next(window_view_order(win)), "the first entry reports a previous neighbour");
    expect(vo_move(window_view_order(win), -1) == NULL, "stepping before the start moved anyway");

    config_set("loop-vieworder", "true");
    vo_seed(window_view_order(win), order, 3, c);
    expect(vo_has_next(window_view_order(win)), "with looping on the last entry has no next neighbour");
    expect(strcmp(vo_move(window_view_order(win), +1), a) == 0, "the last entry did not wrap to the first");

    vo_shutdown(window_view_order(win));
    free(a); free(b); free(c);
}

static void t10_5_loop_config(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_5_loop_config_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.6 */

/* L names the file the current item is; there is no Explorer view in the
   self-test, so no window is remembered. */
static void t10_6_show_in_explorer_body(Window* win)
{
    char* a = fixture_path("explorer-a.png");
    char* b = fixture_path("explorer-b.png");
    fixture_write_png("explorer-a.png", 8, 8, 41);
    fixture_write_png("explorer-b.png", 8, 8, 42);

    const char* order[2] = { a, b };
    vo_seed(window_view_order(win), order, 2, a);
    vo_set_origin(window_view_order(win), NULL);

    render_show(window_render(win), a);
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "the media never finished loading");
    ui_invalidate(window_render(win));

    expect(vo_origin_window(window_view_order(win)) == NULL, "the self-test remembers an Explorer window");

    test_press(win, CMD_SHOW_IN_EXPLORER, 1);
    expect(test_last_explorer() && strcmp(test_last_explorer(), a) == 0,
           "'show in explorer' recorded '%s' instead of the current file",
           test_last_explorer() ? test_last_explorer() : "(null)");

    vo_shutdown(window_view_order(win));
    free(a); free(b);
}

static void t10_6_show_in_explorer(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_6_show_in_explorer_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.7 */

/* The enumeration thread exits once the order is complete; with no Explorer
   context the launched file stands alone. */
static void t10_7_thread_exits_body(Window* win)
{
    char* a = fixture_path("exit-a.png");
    char* other = fixture_path("exit-other.png");
    fixture_write_png("exit-a.png", 8, 8, 51);
    fixture_write_png("exit-other.png", 8, 8, 52);

    /* A complete seeded order: whatever ends up in the list came from the thread,
       not from vo_start. */
    const char* seeded[1] = { other };
    vo_seed(window_view_order(win), seeded, 1, other);

    expect(vo_start(window_view_order(win), a, NULL, NULL, 0), "the view-order thread did not start");
    expect(test_vo_wait_complete(window_view_order(win), 1000), "the enumeration did not finish");
    expect(test_vo_thread_exited(window_view_order(win)), "the enumeration thread is still running");

    int count = vo_count(window_view_order(win));
    expect(count == 1, "a file with no context is not alone in the order (%d)", count);
    expect(vo_current_path(window_view_order(win)) && strcmp(vo_current_path(window_view_order(win)), a) == 0,
           "the order does not hold the launched file");
    expect(vo_find(window_view_order(win), other) < 0, "the seeded entry survived the enumeration");

    vo_shutdown(window_view_order(win));
    free(a); free(other);
}

static void t10_7_thread_exits(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_7_thread_exits_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.9 */

/* Neighbours show up as the order grows: the launched file's own neighbour is
   enough for Prev/Next, and only the wrapped ends wait for the whole order. */
static void t10_9_neighbours_while_growing_body(Window* win)
{
    char* a = fixture_path("grow-a.png");
    char* b = fixture_path("grow-b.png");   /* the launched file */
    char* c = fixture_path("grow-c.png");
    fixture_write_png("grow-a.png", 8, 8, 61);
    fixture_write_png("grow-b.png", 8, 8, 62);
    fixture_write_png("grow-c.png", 8, 8, 63);

    config_set("control-bar-visibility", "always");

    vo_rebuild_start(window_view_order(win));
    vo_append(window_view_order(win), a);
    vo_append(window_view_order(win), b);
    vo_set_index(window_view_order(win), 1);

    expect(vo_has_prev(window_view_order(win)), "the file before the launched one is not a neighbour");
    expect(!vo_has_next(window_view_order(win)), "the newest entry reports a next neighbour");
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_PREV) && !test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT),
           "the bar does not match the growing order");

    vo_append(window_view_order(win), c);
    expect(vo_has_next(window_view_order(win)), "the entry after the newest one is not a neighbour");

    /* The ends: the first entry has no previous neighbour until the far end
       of the order is known. */
    vo_set_index(window_view_order(win), 0);
    expect(!vo_has_prev(window_view_order(win)), "the first entry steps back before the order is done");
    vo_freeze(window_view_order(win));
    expect(vo_has_prev(window_view_order(win)), "the first entry does not wrap once the order is complete");

    vo_set_index(window_view_order(win), 2);
    expect(vo_has_next(window_view_order(win)), "the last entry does not wrap once the order is complete");

    config_set("loop-vieworder", "false");
    vo_set_index(window_view_order(win), 0);
    expect(!vo_has_prev(window_view_order(win)), "looping off still wraps to the end");
    vo_set_index(window_view_order(win), 2);
    expect(!vo_has_next(window_view_order(win)), "looping off still wraps to the start");

    vo_shutdown(window_view_order(win));
    free(a); free(b); free(c);
}

static void t10_9_neighbours_while_growing(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_9_neighbours_while_growing_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.10 */

/* With the window gone there is nothing to fill an order for: the walk through
   Explorer's windows and item lists stops at once. */
static void t10_10_close_stops_enumeration_body(Window* win)
{
    const char* source[64];
    for (int i = 0; i < 64; ++i) source[i] = heap_format("close-%d.png", i);

    char* a = fixture_path("close-0.png");
    fixture_write_png("close-0.png", 8, 8, 71);

    window_request_close(win);
    test_input_pump(win);
    expect(window_handle(win) == NULL, "the window did not close");

    /* The walk belongs to a window: here it runs on an order of its own while
       the viewer is gone. */
    ViewOrder order;
    vieworder_init(&order, win);
    expect(vo_start(&order, a, NULL, source, 64),
           "the view-order thread did not start");
    for (int i = 0; i < 64; ++i) free((void*)source[i]);

    expect(test_vo_wait_complete(&order, 1000), "the enumeration did not finish");
    expect(vo_count(&order) == 0, "the order was filled after the window was gone");
    expect(test_vo_thread_exited(&order), "the enumeration thread is still running");
    vieworder_fini(&order);

    free(a);
}

static void t10_10_close_stops_enumeration(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_10_close_stops_enumeration_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.11 */

/* A seed file's lines are the order: every line becomes an entry verbatim -
   no filtering, no path resolution, no rewriting - and the seeded order is
   closed. */
static void t10_11_seed_file_verbatim_body(Window* win)
{
    char* a = fixture_path("seed-a.png");
    char* b = fixture_path("seed b.png");          /* a space in the name */
    fixture_write_png("seed-a.png", 8, 8, 91);
    fixture_write_png("seed b.png", 8, 8, 92);

    char* seed = fixture_path("vo-seed.txt");
    char* text = heap_format("%s\n%s\nC:\\a\\..\\b.png\n\n", a, b);   /* blank line: no path */
    expect(heap_write_file(seed, text, strlen(text)), "could not write the seed file: %s",
           util_last_error());
    free(text);

    expect(vo_seed_from_file(window_view_order(win), seed, b, false), "the seed file was not read: %s",
           util_last_error());

    expect(vo_count(window_view_order(win)) == 3, "the seed file produced %d entries, expected 3", vo_count(window_view_order(win)));
    expect(vo_find(window_view_order(win), a) == 0, "the first seed line is missing from the order");
    expect(vo_find(window_view_order(win), b) == 1, "the second seed line is missing from the order");
    expect(vo_find(window_view_order(win), "C:\\a\\..\\b.png") == 2, "a seed line was normalised or dropped");
    expect(strcmp(vo_current_path(window_view_order(win)), b) == 0, "the cursor is not on the launched file");
    expect(test_vo_is_complete(window_view_order(win)), "a seeded order is not closed");
    expect(vo_append(window_view_order(win), "extra.png") < 0, "the seeded order accepted an entry");

    /* With an initial file that is not in the file, the cursor starts at the
       first entry. */
    expect(vo_seed_from_file(window_view_order(win), seed, "C:\\nowhere.png", false), "the seed file was not read again");
    expect(test_vo_index(window_view_order(win)) == 0, "the cursor is not at the start of the order");
    expect(vo_seed_from_file(window_view_order(win), seed, a, false) && test_vo_index(window_view_order(win)) == 0, "the cursor did not land on the launched file");

    /* A file that is not there is not read. */
    char* missing = fixture_path("no-such-seed.txt");
    expect(!vo_seed_from_file(window_view_order(win), missing, a, false), "a missing seed file reported success");
    expect(!vo_seed_from_file(window_view_order(win), NULL, a, false), "no seed file reported success");

    vo_shutdown(window_view_order(win));
    free(a); free(b); free(seed); free(missing);
}

static void t10_11_seed_file_verbatim(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_11_seed_file_verbatim_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.12 */

/* CRLF line endings, a last line with no terminator, and the file being gone
   once it has been read in full. */
static void t10_12_seed_file_crlf_and_delete_body(Window* win)
{
    char* a = fixture_path("seed2-a.png");
    fixture_write_png("seed2-a.png", 8, 8, 93);

    char* seed = fixture_path("vo-seed2.txt");
    char* text = heap_format("%s\r\nD:\\gone.png", a);      /* CRLF, no final newline */
    expect(heap_write_file(seed, text, strlen(text)), "could not write the seed file");
    free(text);

    expect(vo_seed_from_file(window_view_order(win), seed, a, true), "the seed file was not read");
    expect(vo_count(window_view_order(win)) == 2, "the seed file produced %d entries, expected 2", vo_count(window_view_order(win)));
    expect(strcmp(vo_current_path(window_view_order(win)), a) == 0, "the carriage return is part of the first entry");
    expect(vo_find(window_view_order(win), "D:\\gone.png") == 1, "the last line was not read");

    wchar_t* w = wide_from_utf8(seed);
    expect(w && GetFileAttributesW(w) == INVALID_FILE_ATTRIBUTES,
           "the seed file survived being read");
    free(w);

    /* Reading a file that is gone reports failure. */
    expect(!vo_seed_from_file(window_view_order(win), seed, a, true), "a deleted seed file was read again");

    vo_shutdown(window_view_order(win));
    free(a); free(seed);
}

static void t10_12_seed_file_crlf_and_delete(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_12_seed_file_crlf_and_delete_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.13 */

/* The seed file is written from the order as it stands: an order that is still
   being populated is not waited for and keeps growing after the write. */
static void t10_13_seed_file_written_now_body(Window* win)
{
    char* a = fixture_path("wseed-a.png");
    char* b = fixture_path("wseed-b.png");
    char* c = fixture_path("wseed-c.png");
    fixture_write_png("wseed-a.png", 8, 8, 94);
    fixture_write_png("wseed-b.png", 8, 8, 95);
    fixture_write_png("wseed-c.png", 8, 8, 96);

    char* seed = fixture_path("vo-seed3.txt");

    vo_rebuild_start(window_view_order(win));
    vo_append(window_view_order(win), a);
    vo_append(window_view_order(win), b);

    expect(vo_write_seed_file(window_view_order(win), seed), "the seed file was not written: %s", util_last_error());
    expect(!test_vo_is_complete(window_view_order(win)), "writing a seed file closed the order");

    char* text = heap_read_file(seed, NULL);
    char* want = heap_format("%s\n%s\n", a, b);
    expect(text && strcmp(text, want) == 0, "the seed file holds '%s', expected '%s'",
           text ? text : "(null)", want);
    free(text); free(want);

    /* The order is still open: it grows, and a later write holds the new entry. */
    expect(vo_append(window_view_order(win), c) == 2, "the open order stopped growing");
    expect(vo_write_seed_file(window_view_order(win), seed), "the second write failed");
    text = heap_read_file(seed, NULL);
    want = heap_format("%s\n%s\n%s\n", a, b, c);
    expect(text && strcmp(text, want) == 0, "the rewritten seed file is wrong");
    free(text); free(want);

    /* An empty order writes an empty file. */
    vo_rebuild_start(window_view_order(win));
    size_t len = 0;
    expect(vo_write_seed_file(window_view_order(win), seed), "an empty order could not be written");
    text = heap_read_file(seed, &len);
    expect(len == 0, "an empty order wrote %lu bytes", (unsigned long)len);
    free(text);

    expect(!vo_write_seed_file(window_view_order(win), NULL), "no path given still wrote something");

    vo_shutdown(window_view_order(win));
    free(a); free(b); free(c); free(seed);
}

static void t10_13_seed_file_written_now(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_13_seed_file_written_now_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.14 */

/* heap_temp_path() and heap_vo_seed_filename():
   <temp>\image-viewer-seed-<pid>.txt */
static void t10_14_seed_filename(void)
{
    char* temp = heap_temp_path();
    expect(temp && temp[0], "heap_temp_path() returned nothing");
    expect(temp && temp[strlen(temp) - 1] == '\\', "the temp path does not end in a separator");

    wchar_t* wtemp = temp ? wide_from_utf8(temp) : NULL;
    expect(wtemp && GetFileAttributesW(wtemp) != INVALID_FILE_ATTRIBUTES,
           "the temp path is not a directory");
    free(wtemp);

    char* name = heap_vo_seed_filename();
    char* want = heap_format("image-viewer-seed-%lu.txt", (unsigned long)GetCurrentProcessId());
    expect(name != NULL, "heap_vo_seed_filename() returned nothing");
    expect(temp && name && strncmp(name, temp, strlen(temp)) == 0,
           "the seed path '%s' is not inside the temp directory", name ? name : "(null)");
    expect(name && strcmp(name + strlen(temp), want) == 0,
           "the seed file name is '%s', expected '%s'", name ? name : "(null)", want);

    free(temp); free(name); free(want);
}

/* --------------------------------------------------------------- T10.15 */

/* --vo-seed=<file> and --vo-seed-and-delete=<file> on the command line, plus
   --verbose and the auto-enable by --only/--phase. The parser runs quietly
   here: its usage text would end up in the report. */
static void t10_15_cli_arguments(void)
{
    char* argv[] = { "image-viewer.exe", "C:\\pic.png", "--vo-seed=order.txt", "--selftest" };
    CliOptions o;
    expect(cli_parse(4, argv, &o, true), "a valid command line was rejected");
    expect(o.selftest, "--selftest was not recognised");
    expect(o.initial_file && strcmp(o.initial_file, "C:\\pic.png") == 0,
           "the file argument was lost");
    expect(o.vo_seed_file && strcmp(o.vo_seed_file, "order.txt") == 0,
           "--vo-seed= did not give the seed file");
    expect(!o.vo_seed_delete, "--vo-seed= asks for the file to be deleted");
    cli_free(&o);

    char* argv2[] = { "image-viewer.exe", "--vo-seed-and-delete=order.txt", "C:\\pic.png" };
    expect(cli_parse(3, argv2, &o, true), "a valid command line was rejected");
    expect(o.vo_seed_file && strcmp(o.vo_seed_file, "order.txt") == 0,
           "--vo-seed-and-delete= did not give the seed file");
    expect(o.vo_seed_delete, "--vo-seed-and-delete= does not delete the seed file");
    expect(!o.selftest, "--selftest was set without being asked for");
    cli_free(&o);

    /* An operand-less form is an unknown option; an empty one a usage error. */
    char* argv3[] = { "image-viewer.exe", "--vo-seed" };
    expect(!cli_parse(2, argv3, &o, true), "--vo-seed without '=' was accepted");
    char* argv4[] = { "image-viewer.exe", "--vo-seed-and-delete=" };
    expect(!cli_parse(2, argv4, &o, true), "an empty seed file name was accepted");
    char* argv5[] = { "image-viewer.exe", "--only" };
    expect(!cli_parse(2, argv5, &o, true), "--only without an id was accepted");
    cli_free(&o);

    char* argv6[] = { "image-viewer.exe", "--selftest" };
    expect(cli_parse(2, argv6, &o, true), "a plain self-test run was rejected");
    expect(!o.verbose, "the report prints PASS lines without --verbose");
    cli_free(&o);

    char* argv7[] = { "image-viewer.exe", "--selftest", "--verbose" };
    expect(cli_parse(3, argv7, &o, true), "--verbose was rejected");
    expect(o.verbose, "--verbose was not recognised");
    cli_free(&o);

    char* argv8[] = { "image-viewer.exe", "--selftest", "--only", "T0.1" };
    expect(cli_parse(4, argv8, &o, true), "--only with an id was rejected");
    expect(o.verbose, "--only does not imply --verbose");
    cli_free(&o);

    char* argv9[] = { "image-viewer.exe", "--selftest", "--phase", "2" };
    expect(cli_parse(4, argv9, &o, true), "--phase with a number was rejected");
    expect(o.phase == 2, "--phase 2 did not set the phase");
    expect(o.verbose, "--phase does not imply --verbose");
    cli_free(&o);
}

/* --------------------------------------------------------------- T10.16 */

/* WM_QUERYENDSESSION registers the restart and writes the order to the seed
   file the restarted process will read; with the config off, nothing is
   registered. */
static void t10_16_query_end_session_body(Window* win)
{
    char* a = fixture_path("end-a.png");
    char* b = fixture_path("end-b.png");
    fixture_write_png("end-a.png", 8, 8, 101);
    fixture_write_png("end-b.png", 8, 8, 102);

    const char* order[2] = { a, b };
    vo_seed(window_view_order(win), order, 2, b);

    HWND hwnd = window_handle(win);
    expect(hwnd != NULL, "the self-test has no window to query");

    int before = test_restart_count();
    SendMessageW(hwnd, WM_QUERYENDSESSION, 0, 0);
    expect(test_restart_count() == before + 1, "the session-end query registered no restart");

    char* seed = heap_vo_seed_filename();
    char* want = heap_format("\"--vo-seed-and-delete=%s\" \"%s\"", seed, b);
    expect(test_last_restart_command() && strcmp(test_last_restart_command(), want) == 0,
           "the restart command is '%s', expected '%s'",
           test_last_restart_command() ? test_last_restart_command() : "(null)", want);

    /* The seed file holds the order, one path per line, in order. */
    char* text = heap_read_file(seed, NULL);
    char* want_text = heap_format("%s\n%s\n", a, b);
    expect(text && strcmp(text, want_text) == 0,
           "the seed file holds '%s', expected '%s'", text ? text : "(null)", want_text);
    free(text); free(want_text);

    /* Reading it back gives the identical order, and --vo-seed-and-delete
       removes the file with it. */
    expect(vo_seed_from_file(window_view_order(win), seed, b, true), "the seed file did not restore the order");
    expect(vo_count(window_view_order(win)) == 2 && vo_find(window_view_order(win), a) == 0 && vo_find(window_view_order(win), b) == 1,
          "the restored order is not the one that was written");
    expect(strcmp(vo_current_path(window_view_order(win)), b) == 0, "the restored cursor is not on the file");
    expect(test_vo_is_complete(window_view_order(win)), "the restored order is not closed");

    wchar_t* w = wide_from_utf8(seed);
    expect(w && GetFileAttributesW(w) == INVALID_FILE_ATTRIBUTES,
           "the seed file was not deleted when it was read");
    free(w);

    /* With the config off the query answers, but registers nothing. */
    config_set("reopen-after-restart", "false");
    before = test_restart_count();
    SendMessageW(hwnd, WM_QUERYENDSESSION, 0, 0);
    expect(test_restart_count() == before, "a restart was registered with the config off");

    vo_shutdown(window_view_order(win));
    free(a); free(b); free(seed); free(want);
}

static void t10_16_query_end_session(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_16_query_end_session_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.17 */

/* An order with no entries has nothing to seed: the restart command names only
   the file on screen and no seed file is written. */
static void t10_17_empty_order_seeds_nothing_body(Window* win)
{
    char* a = fixture_path("end-empty.png");
    fixture_write_png("end-empty.png", 8, 8, 103);

    test_vo_clear(window_view_order(win));
    test_media_clear(render_media(window_render(win)));
    render_show(window_render(win), a);
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "the media never finished loading");
    expect(render_poll(window_render(win)), "the loaded media was not applied");

    char* seed = heap_vo_seed_filename();
    wchar_t* w = wide_from_utf8(seed);
    if (w) { DeleteFileW(w); free(w); }

    int before = test_restart_count();
    SendMessageW(window_handle(win), WM_QUERYENDSESSION, 0, 0);
    expect(test_restart_count() == before + 1, "an empty order registered no restart");

    char* want = heap_format("\"%s\"", a);
    expect(test_last_restart_command() && strcmp(test_last_restart_command(), want) == 0,
           "the restart command is '%s', expected '%s'",
           test_last_restart_command() ? test_last_restart_command() : "(null)", want);

    w = wide_from_utf8(seed);
    expect(w && GetFileAttributesW(w) == INVALID_FILE_ATTRIBUTES,
           "an empty order wrote a seed file");
    free(w);

    vo_shutdown(window_view_order(win));
    free(a); free(seed); free(want);
}

static void t10_17_empty_order_seeds_nothing(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_17_empty_order_seeds_nothing_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.18 */

/* A changed configuration is written to its file when the session ends. */
static void t10_18_config_saved_at_session_end_body(Window* win)
{
    config_set("autoplay", "false");
    expect(test_config_dirty(), "config_set did not mark the config dirty");

    SendMessageW(window_handle(win), WM_QUERYENDSESSION, 0, 0);
    expect(!test_config_dirty(), "the session end left the config unsaved");

    char* text = heap_read_file(config_path(), NULL);
    expect(text && strstr(text, "autoplay=false") != NULL,
           "the saved config does not hold autoplay=false");
    free(text);

    /* A clean config writes nothing. */
    wchar_t* w = wide_from_utf8(config_path());
    expect(w && GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES,
           "the config file disappeared");
    free(w);
}

static void t10_18_config_saved_at_session_end(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_18_config_saved_at_session_end_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T10.19 */

/* A description file only pairs when it is in the order, so every item of the
   default split-text-pattern has to be a name the view-order filter admits. */
static void t10_19_text_patterns_are_admitted_by_the_filter(void)
{
    const char* texts = config()->split_text_pattern;
    const char* order = config()->view_order_pattern;

    for (const char* item = texts; *item; ) {
        while (*item == ' ' || *item == '\t') ++item;
        const char* end = item;
        while (*end && *end != ';') ++end;
        while (end > item && (end[-1] == ' ' || end[-1] == '\t')) --end;

        char* name = heap_dup_n(item, (size_t)(end - item));
        expect(name && name[0], "an empty item in the pattern \"%s\"", texts);
        expect(name_matches_patterns(order, name),
               "\"%s\" is a description pattern the view-order filter rejects", name);
        free(name);

        item = (*end == ';') ? end + 1 : end;
    }

    /* The concrete case: a markdown description is enumerated. */
    expect(vo_name_matches("holiday.md"), "the default filter rejects holiday.md");
}

/* --------------------------------------------------------------- T10.20 */

/* An order is an object: two of them hold their own lists and cursors, and one
   can be filled by a walk while the other stays untouched. */
static void t10_20_two_orders_are_independent_body(Window* win)
{
    ViewOrder first, second;
    expect(vieworder_init(&first, win), "the first order could not be prepared");
    expect(vieworder_init(&second, win), "the second order could not be prepared");

    fixture_write_png("two-a.png", 8, 8, 12);
    fixture_write_png("two-b.png", 8, 8, 13);
    char* a = fixture_path("two-a.png");
    char* b = fixture_path("two-b.png");

    const char* one[2]   = { a, b };
    const char* walked[2] = { b, a };

    expect(vo_seed(&first, one, 2, b) == 1, "the first order was not seeded");
    expect(vo_start(&second, a, NULL, walked, 2), "the second order's walk did not start");
    expect(test_vo_wait_complete(&second, 1000), "the second order's walk did not finish");

    expect(vo_count(&first) == 2, "the first order holds %d entries", vo_count(&first));
    expect(vo_count(&second) == 2, "the second order holds %d entries", vo_count(&second));
    expect(test_vo_index(&first) == 1, "the first order's cursor moved");
    expect(test_vo_index(&second) == vo_find(&second, a),
           "the second order's cursor is not on the launched file");

    ViewOrder open;
    vieworder_init(&open, win);
    expect(vo_append(&open, a) == 0, "a new order did not take an entry");
    expect(vo_append(&open, b) == 1, "the new order did not grow");
    expect(vo_count(&first) == 2 && vo_count(&second) == 2,
           "another order changed with the new one");
    vieworder_fini(&open);

    vieworder_fini(&first);
    vieworder_fini(&second);
    free(a); free(b);
}

static void t10_20_two_orders_are_independent(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t10_20_two_orders_are_independent_body(win);
    window_destroy(win);
}

const Test phase10_tests[] = {
    { "T10.1", "view-order pattern filters names",            t10_1_pattern_filter },
    { "T10.2", "the order grows entry by entry",              t10_2_lazy_growth },
    { "T10.3", "the order closes when it is complete",       t10_3_closed_order },
    { "T10.4", "a deleted sibling is skipped",                t10_4_gone_sibling },
    { "T10.5", "loop on/off at the ends of the order",        t10_5_loop_config },
    { "T10.6", "show in explorer names the file",             t10_6_show_in_explorer },
    { "T10.7", "the enumeration thread exits",                t10_7_thread_exits },
    { "T10.8", "the launched file is always in the order",    t10_8_filtered_initial_file },
    { "T10.9", "neighbours appear while the order grows",     t10_9_neighbours_while_growing },
    { "T10.10","a closed window stops the enumeration",       t10_10_close_stops_enumeration },
    { "T10.11","a seed file becomes the order verbatim",      t10_11_seed_file_verbatim },
    { "T10.12","CRLF lines and the deleted seed file",        t10_12_seed_file_crlf_and_delete },
    { "T10.13","the order is written to a seed file at once", t10_13_seed_file_written_now },
    { "T10.14","the seed file lives in the temp directory",   t10_14_seed_filename },
    { "T10.15","the --vo-seed and --verbose flags parse",   t10_15_cli_arguments },
    { "T10.16","the session end registers a restart",         t10_16_query_end_session },
    { "T10.17","an empty order seeds nothing",                t10_17_empty_order_seeds_nothing },
    { "T10.18","a dirty config is saved at the session end",  t10_18_config_saved_at_session_end },
    { "T10.19","every description pattern is admitted by the filter",
                                                          t10_19_text_patterns_are_admitted_by_the_filter },
    { "T10.20","two orders are independent objects",          t10_20_two_orders_are_independent },
    { NULL, NULL, NULL }
};
