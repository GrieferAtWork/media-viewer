#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase12_watchreload.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../split.h"
#include "../vieworder.h"
#include "../input.h"
#include "../icons.h"
#include "../ui_menu.h"
#include "../ui_bar.h"
#include "../trash.h"
#include "../config.h"
#include "../util.h"
#include "../stubs.h"

#include <string.h>

/* --------------------------------------------------------------------------
   Phase 12c: "Move to trash".

    - every move is confirmed by a yes/no popup first;
    - "no" leaves the files, the view order and the display alone;
    - "yes" hands the unit - the media file plus its description - to the shell;
    - the entries of the moved files stop being navigable and the display steps
      to the next live unit, or shows the placeholder when the order has none.

   The popup and the move are stubbed (stubs.c): the recorded paths are what the
   shell was asked for.
   -------------------------------------------------------------------------- */

/* Put `paths` in the view order and show `initial` on screen. */
static void show_unit(Window* win, const char** paths, int count, const char* initial)
{
    vo_seed(window_view_order(win), paths, count, initial);
    render_show(window_render(win), initial);
    test_render_wait_idle(window_render(win), 2000);
    ui_invalidate(window_render(win));
}

/* The path the Bin was asked to take, `index` steps past `base`. */
static void expect_trashed(size_t base, size_t index, const char* want)
{
    const char* got = test_trash_path(index);
    expect(got != NULL, "nothing was recorded at trash index %u", (unsigned)index);
    if (got) expect(strcmp(got, want) == 0, "index %u holds \"%s\", expected \"%s\"",
                     (unsigned)index, got ? got : "(nothing)", want);
}

/* The step lands on `want`; NULL when it lands nowhere. */
static void expect_step_to(Window* win, int delta, const char* want)
{
    const char* got = render_step(window_render(win), delta);
    if (want) expect(got && strcmp(got, want) == 0,
                     "the step lands on \"%s\", expected \"%s\"",
                     got ? got : "( nowhere)", want);
    else expect(got == NULL, "the step lands on \"%s\", expected nowhere",
                got ? got : "( nowhere)");
}

static int menu_index_of(Window* win, Command cmd)
{
    UIMenu* m = window_menu(win);
    int n = test_ui_menu_item_count(m);
    for (int i = 0; i < n; ++i)
        if (test_ui_menu_item_command(m, i) == cmd) return i;
    return -1;
}

/* --------------------------------------------------------------- T12.16 */

/* The popup comes first. Answering "no" changes nothing at all. */
static void t12_16_refused_move(Window* win)
{
    require_fixture_seed64_png();
    require_fixture_seed8_png();
    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed64.png");
    const char* order[2] = { a, b };

    Frame* f = test_open_scene(win, 600, 400);
    show_unit(win, order, 2, a);

    size_t moved = test_trash_count();
    int    asked = test_confirm_count();
    int    at    = vo_index(window_view_order(win));

    test_stubs_set_confirm_answer(false);
    expect(!window_trash_current_unit(win), "a refused move reported files moved");

    expect(test_confirm_count() == asked + 1, "the move asked %d times",
           test_confirm_count() - asked);
    expect(strcmp(test_last_confirm_text(), "Move to trash: Move 1 file to the Recycle Bin?") == 0,
           "the popup reads \"%s\"", test_last_confirm_text());
    expect(test_trash_count() == moved, "a refused move handed %d files to the Bin",
           (int)(test_trash_count() - moved));

    ViewOrder* vo = window_view_order(win);
    expect(vo_index(vo) == at, "a refused move moved the cursor to %d", vo_index(vo));
    expect(vo_is_resolved(vo, 0) && vo_is_resolved(vo, 1), "a refused move marked an entry deleted");
    expect(render_media(window_render(win)) != NULL, "a refused move emptied the display");
    expect(strcmp(media_current_path(render_media(window_render(win))), a) == 0,
           "the display shows another file after a refused move");

    free(a);
    free(b);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T12.17 */

/* A confirmed move of a single file: the file goes, its entry stops being a
   neighbour, and the cursor lands on the next live entry. */
static void t12_17_single_file(Window* win)
{
    require_fixture_seed64_png();
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed64.png");
    const char* order[2] = { a, b };

    Frame* f = test_open_scene(win, 600, 400);
    config_set(cfg, "loop-vieworder", "false");
    show_unit(win, order, 2, a);

    size_t moved = test_trash_count();

    test_stubs_set_confirm_answer(true);
    expect(window_trash_current_unit(win), "the confirmed move moved nothing");
    expect(test_trash_count() == moved + 1, "the Bin took %d files",
           (int)(test_trash_count() - moved));
    expect_trashed(moved, moved, a);

    ViewOrder* vo = window_view_order(win);
    expect(!vo_is_resolved(vo, 0), "the moved entry is still live");
    expect(vo_index(vo) == 1, "the cursor sits on entry %d after the move", vo_index(vo));

    /* The moved file's media stays as the backdrop until its successor is decoded. */
    test_render_wait_idle(window_render(win), 2000);
    expect(strcmp(split_side_a_path(render_split(window_render(win))), b) == 0,
           "the pipeline holds \"%s\" instead of the next entry",
           split_side_a_path(render_split(window_render(win))));

    /* The file in the Bin is no longer reachable, in either direction. */
    expect(!vo_has_prev(vo), "Prev is offered over a moved file");
    expect(!vo_has_next(vo), "Next is offered over a moved file");

    test_stubs_set_confirm_answer(false);
    free(a);
    free(b);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T12.18 */

/* A media file and its description are one unit and go to the Bin together. */
static void t12_18_media_pair(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");
    char* other = fixture_path("seed8.png");
    const char* order[3] = { media, text, other };

    Frame* f = test_open_scene(win, 700, 400);
    config_set(cfg, "loop-vieworder", "false");
    show_unit(win, order, 3, media);
    expect(split_active(render_split(window_render(win))), "the unit is not split");

    size_t moved = test_trash_count();
    test_stubs_set_confirm_answer(true);
    expect(window_trash_current_unit(win), "the confirmed move of the pair moved nothing");
    expect(test_trash_count() == moved + 2, "the Bin took %d files of the pair",
           (int)(test_trash_count() - moved));
    expect(strcmp(test_last_confirm_text(), "Move to trash: Move 2 files to the Recycle Bin?") == 0,
           "the popup reads \"%s\"", test_last_confirm_text());

    /* Media first, description second. */
    expect_trashed(moved, moved,     media);
    expect_trashed(moved, moved + 1, text);

    ViewOrder* vo = window_view_order(win);
    expect(!vo_is_resolved(vo, 0) && !vo_is_resolved(vo, 1), "a moved file of the pair is still live");
    expect(vo_index(vo) == 2, "the cursor sits on entry %d after the pair moved", vo_index(vo));

    test_render_wait_idle(window_render(win), 2000);
    MediaSplit* unit = render_split(window_render(win));
    expect(strcmp(split_side_a_path(unit), other) == 0 && split_side_b_path(unit) == NULL,
           "the unit beyond the pair is not on screen");
    expect(!split_active(unit), "the moved description is still paired with the next entry");

    test_stubs_set_confirm_answer(false);
    free(media);
    free(text);
    free(other);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T12.19 */

/* With no live unit left the display area carries the placeholder message. */
static void t12_19_order_empty(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    Config* cfg = window_config(win);
    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");
    const char* order[2] = { media, text };

    config_set(cfg, "control-bar-visibility", "always");
    Frame* f = test_open_scene(win, 600, 400);
    show_unit(win, order, 2, media);

    size_t moved = test_trash_count();
    test_stubs_set_confirm_answer(true);
    expect(window_trash_current_unit(win), "the move of the last unit moved nothing");
    expect(test_trash_count() == moved + 2, "the Bin took %d files",
           (int)(test_trash_count() - moved));

    Render* r = window_render(win);
    expect(render_media(r) == NULL, "a moved unit is still on the pipeline");

    char* title = test_window_title(win);
    expect(strcmp(title, NO_MEDIA_MESSAGE) == 0, "the title reads \"%s\"", title);
    free(title);

    ui_invalidate(r);
    test_input_pump(win);
    Frame* g = test_frame_capture(win, r);
    int band_top = test_band_top(win);
    int left = 0, right = 0;
    expect(test_ink_extent(g, 0, band_top, &left, &right) > 0,
           "the display area is blank where the message belongs");
    test_frame_free(g);

    /* Stepping has nowhere to go. */
    expect_step_to(win, +1, NULL);
    expect_step_to(win, -1, NULL);
    expect(render_media(window_render(win)) == NULL, "stepping over moved files put one on screen");

    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_PREV), "Prev is enabled with nothing live");
    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT), "Next is enabled with nothing live");

    test_stubs_set_confirm_answer(false);
    free(media);
    free(text);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T12.20 */

/* Marking entries deleted is what makes navigation skip them. */
static void t12_20_skipping_entries(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_seed64_png();
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed64.png");
    char* c = fixture_path("anim4.gif");
    const char* order[3] = { a, b, c };

    Frame* f = test_open_scene(win, 600, 400);
    config_set(cfg, "loop-vieworder", "false");
    show_unit(win, order, 3, a);

    ViewOrder* vo = window_view_order(win);
    expect(!vo_mark_deleted(vo, "no/such/file.png"), "an unknown path was marked deleted");

    expect(vo_mark_deleted(vo, b), "the order does not hold \"%s\"", b);
    expect_step_to(win, +1, c);
    expect(vo_index(vo) == 2, "the cursor is on entry %d after the step", vo_index(vo));
    expect(vo_has_prev(vo), "Prev cannot step back to the entry before the deleted one");

    /* Nothing live is left: the cursor stays put and the steps fail. */
    expect(vo_mark_deleted(vo, a), "the order does not hold \"%s\"", a);
    expect(vo_mark_deleted(vo, c), "the order does not hold \"%s\"", c);
    expect_step_to(win, +1, NULL);
    expect_step_to(win, -1, NULL);

    free(a);
    free(b);
    free(c);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T12.21 */

/* The menu entry, its glyph and the delete key. */
static void t12_21_menu_glyph_and_key(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "seed8.png", 400, 300);

    int at = menu_index_of(win, CMD_MOVE_TO_TRASH);
    expect(at >= 0, "the context menu has no \"Move to trash\" entry");
    if (at >= 0) {
        expect(strcmp(test_ui_menu_item_text(window_menu(win), at), "Move to trash") == 0,
               "the entry reads \"%s\"", test_ui_menu_item_text(window_menu(win), at));
        expect(test_ui_menu_item_enabled(window_menu(win), at),
               "the entry is greyed although media is on screen");

        size_t moved = test_trash_count();
        test_stubs_set_confirm_answer(false);
        expect(test_ui_menu_invoke(window_menu(win), at), "the entry could not be invoked");
        expect(test_trash_count() == moved, "the invoked entry moved %d files",
               (int)(test_trash_count() - moved));
    }

    /* Its glyph is its own. */
    static unsigned char a[32 * 32], b[32 * 32];
    expect(test_icon_mask(CMD_MOVE_TO_TRASH, 32, a), "the command has no glyph");
    expect(test_icon_mask(CMD_COPY_FILENAME, 32, b), "\"Copy filename\" has no glyph");
    bool same = true;
    for (int i = 0; i < 32 * 32; ++i) if (a[i] != b[i]) { same = false; break; }
    expect(!same, "\"Move to trash\" is drawn with the \"Copy filename\" glyph");

    /* delete runs it. */
    int ran = test_input_command_exec_count(win, CMD_MOVE_TO_TRASH);
    test_ui_send_key(win, VK_DELETE);
    expect(test_input_command_exec_count(win, CMD_MOVE_TO_TRASH) == ran + 1,
           "delete ran %d trash commands", test_input_command_exec_count(win, CMD_MOVE_TO_TRASH) - ran);

    config_set(cfg, "bind-move-to-trash", "none");
    ran = test_input_command_exec_count(win, CMD_MOVE_TO_TRASH);
    test_ui_send_key(win, VK_DELETE);
    expect(test_input_command_exec_count(win, CMD_MOVE_TO_TRASH) == ran,
           "delete still runs the command after the binding is removed");
    config_set(cfg, "bind-move-to-trash", "delete");

    /* With nothing on screen the entry is greyed and the key does nothing. */
    render_clear_display(window_render(win));
    ui_invalidate(window_render(win));
    if (at >= 0) {
        expect(!test_ui_menu_item_enabled(window_menu(win), at),
               "the entry is enabled with no media loaded");
        expect(!test_ui_menu_invoke(window_menu(win), at), "the greyed entry was invoked");
    }

    test_frame_free(f);
}

const Test phase12_trash_tests[] = {
    INTEGRATION_TEST("T12.16",  "answering no moves nothing",                 t12_16_refused_move),
    INTEGRATION_TEST("T12.17",  "a single file goes to the Bin",              t12_17_single_file),
    REAL_INTEGRATION_TEST("T12.18",  "a media pair is moved as a unit",            t12_18_media_pair),
    REAL_INTEGRATION_TEST("T12.19", "an order with nothing live shows the message", t12_19_order_empty),
    INTEGRATION_TEST("T12.20", "navigation skips deleted entries",           t12_20_skipping_entries),
    INTEGRATION_TEST("T12.21", "the menu entry, its glyph and delete",       t12_21_menu_glyph_and_key),
    TEST_TABLE_END
};
