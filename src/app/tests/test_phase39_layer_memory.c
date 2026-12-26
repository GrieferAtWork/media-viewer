#include "../definc.h"

#include "test_phase39_layer_memory.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_pdn.h"

#include <stdio.h>
#include <string.h>

#include "../icon_ids.h"
#include "../icons.h"
#include "../image.h"
#include "../loader.h"
#include "../loaderthread.h"
#include "../media.h"
#include "../posstore.h"
#include "../render.h"
#include "../split.h"
#include "../ui_bar.h"
#include "../ui_layer_menu.h"
#include "../ui_menu.h"
#include "../util.h"
#include "../window.h"

/* --------------------------------------------------------------------------
   Phase 39 (remembered layer visibility): an item whose layers were changed
   writes their visibility to the `layer_states` table when it is destroyed, and a
   later decode of that file composes with it from its very first picture. A
   selection that differs from the file's own is marked on the band button, the
   right-click entry and each layer line; a middle click on the layer button runs
   CMD_RESET_LAYERS. doc/posstore.md, doc/media.md.

           pdn_names.pdn      8x6, three layers, all painted by the file.
           pdn_invisible.pdn  8x6, two layers, the top one hidden by the file.
           seed64.png         media with no layers at all.
           ---------------------------------------------------------------- */

static void probe_store(PosStore* store)
{
    test_posstore_on();
    posstore_init(store, app_config(test_app()));
    char* path = test_posstore_path();
    if (path) test_posstore_set_path(store, path);
    free(path);
}

static void bar_on(Window* win)
{
    config_set(window_config(win), "control-bar-visibility", "always");
    ui_invalidate(window_render(win));
    test_input_pump(win);
}

/* The running test's own position database, emptied. */
static PosStore* fresh_store(Window* win)
{
    test_posstore_on();
    PosStore* store = window_posstore(win);
    expect(store != NULL, "the window owns no position store");
    if (!store) return NULL;
    expect(test_posstore_clear(store), "the position tables could not be emptied");
    return store;
}

/* Flip a layer and let the recompose come to rest. */
static void flip_layer(Window* win, int index)
{
    Render* r = window_render(win);
    Media* item = render_media(r);

    expect(media_toggle_layer(item, index), "layer %d could not be flipped", index);
    render_recompose(r);
    expect(test_loader_wait_recomposed(media_loader(item), 2000),
           "the recompose never came to rest");
    render_apply_stages(r);
}

/* Every pixel of `im` is what the fixture composites with the given visibility. */
static void expect_composite(const Image* im, PdnSpec spec, const bool* visible,
                             const char* what)
{
    for (int i = 0; i < spec.layers; ++i) spec.layer[i].visible = visible[i];

    pixel_bgra* want = (pixel_bgra*)malloc((size_t)im->w * (size_t)im->h * sizeof(pixel_bgra));
    if (!want) { expect(false, "%s: out of memory for the expected picture", what); return; }
    for (int y = 0; y < im->h; ++y)
        for (int x = 0; x < im->w; ++x)
            want[(size_t)y * (size_t)im->w + (size_t)x] = fixture_pdn_pixel(&spec, x, y);

    expect_image_like(im, want, 0, "%s", what);
    free(want);
}

/* Put another file on the pipeline: the layered item leaves the screen with it. */
static void show_elsewhere(Window* win, const char* fixture)
{
    char* path = fixture_path(fixture);
    expect(test_render_load(window_render(win), path), "%s could not be loaded", fixture);
    test_split_wait_loaded(render_split(window_render(win)));
    free(path);
}

/* A fresh capture of the window and the centre of the layer button's mark;
   NULL without the button. The caller frees the frame. */
static Frame* band_mark_spot(Window* win, int* x, int* y)
{
    UIBar* bar = window_bar(win);
    int bx = 0, by = 0, bw = 0, bh = 0;
    if (!test_ui_bar_control_geometry(bar, SLOT_LAYERS, &bx, &by, &bw, &bh)) return NULL;

    int gx = 0, gy = 0, gs = 0;
    if (!test_ui_bar_control_glyph(bar, SLOT_LAYERS, &gx, &gy, &gs)) return NULL;

    Frame* f = test_window_capture(window_handle(win));
    if (!f) return NULL;

    int cx = 0, cy = 0;
    icon_layer_mark_centre(gx, gy, gs, &cx, &cy);
    *x = bx + cx;
    *y = by + cy;
    return f;
}

/* ----------------------------------------- T39.1 a layer state round trip */

static void t39_1_the_store_round_trips_a_layer_state(void)
{
    PosStore store;
    probe_store(&store);

    expect(test_posstore_clear(&store), "the position tables could not be emptied");

    LayerState layers[3] = {
        { "Bottom", true,  true  },
        { "Mid",    false, true  },
        { "Top",    true,  false },
    };

    expect(posstore_save_layers(&store, "pdn_names.pdn", layers, 3),
           "the layer state could not be written: %s", util_last_error());
    expect(test_posstore_layer_count(&store) == 1,
           "the layer table holds %d rows after one save", test_posstore_layer_count(&store));

    LayerVis back = { NULL, 0 };
    expect(posstore_load_layers(&store, "pdn_names.pdn", &back),
           "the stored layer state could not be read back");
    expect(back.count == 3, "the stored state carries %d layers", back.count);
    if (back.count == 3) {
        expect(back.visible[0], "layer 0 came back hidden");
        expect(!back.visible[1], "layer 1 came back painted");
        expect(back.visible[2], "layer 2 came back hidden");
    }
    free(back.visible);

    expect(posstore_save_layers(&store, "pdn_names.pdn", layers, 3),
           "the layer state could not be written a second time");
    expect(test_posstore_layer_count(&store) == 1,
           "the layer table holds %d rows after two saves", test_posstore_layer_count(&store));

    expect(posstore_delete_layers(&store, "pdn_names.pdn"), "the row could not be deleted");
    expect(test_posstore_layer_count(&store) == 0,
           "the layer table still holds %d rows after the delete",
           test_posstore_layer_count(&store));

    LayerVis gone = { NULL, 0 };
    expect(!posstore_load_layers(&store, "pdn_names.pdn", &gone),
           "a deleted row still reads back");
    free(gone.visible);

    posstore_fini(&store);
}

/* ------------------------------------------ T39.2 the switch keeps the table shut */

static void t39_2_the_switch_keeps_layer_states_out(void)
{
    PosStore store;
    probe_store(&store);

    Config* cfg = app_config(test_app());
    expect(test_posstore_clear(&store), "the position tables could not be emptied");
    expect(posstore_wants_layer_states(cfg), "layer remembering is not switched on");

    LayerState layers[2] = { { "A", false, true }, { "B", true, true } };

    config_set(cfg, "remember-layer-visibility", "false");
    expect(!posstore_wants_layer_states(cfg), "the switch did not take effect");
    expect(!posstore_save_layers(&store, "pdn_names.pdn", layers, 2),
           "a switched-off store wrote a layer state");
    expect(test_posstore_layer_count(&store) == 0,
           "the layer table holds %d rows with the switch off",
           test_posstore_layer_count(&store));

    LayerVis nothing = { NULL, 0 };
    expect(!posstore_load_layers(&store, "pdn_names.pdn", &nothing),
           "a switched-off store read a layer state");
    free(nothing.visible);

    config_set(cfg, "remember-layer-visibility", "true");
    expect(posstore_wants_layer_states(cfg), "the switch did not turn back on");

    posstore_fini(&store);
}

/* -------------------------------- T39.3 the mark fills the top-right of its box */

static void t39_3_the_mark_covers_the_top_right_of_its_box(void)
{
    const int size = 16;
    unsigned char mask[16 * 16];

    expect(test_icon_mask_id(CMD_ICON_LAYER_MARK, size, mask),
           "the layer mark carries no glyph");

    int filled = 0;
    for (int i = 0; i < size * size; ++i) if (mask[i] > 127) ++filled;
    expect(filled > 40, "the mark glyph carries only %d covered cells", filled);

    int cx = 0, cy = 0;
    icon_layer_mark_centre(0, 0, size, &cx, &cy);
    expect(cx == 11 && cy == 4, "the mark centre is %d,%d", cx, cy);
    expect(mask[cy * size + cx] > 127, "no ink at the centre of the mark");
    expect(mask[1 * size + 13] > 127, "the disc does not reach the corner of the box");
    expect(mask[5 * size + 7] > 127, "the disc is smaller than the mark box");

    expect(mask[3 * size + 3] == 0, "ink in the top-left of the box");
    expect(mask[13 * size + 3] == 0, "ink in the bottom-left of the box");
    expect(mask[15 * size + 15] == 0, "the mark reaches past the edge of its box");
}

/* ---------------------------------- T39.4 a file nobody touched stores nothing */

static void t39_4_a_file_nobody_touched_stores_nothing(Window* win)
{
    require_fixture_pdn_names();
    require_fixture_seed64_png();

    PosStore* store = fresh_store(win);
    if (!store) return;

    Frame* f = test_scene(win, "pdn_names.pdn", 500, 400);
    Media* item = render_media(window_render(win));
    expect(media_layer_count(item) == 3, "pdn_names.pdn reports %d layers",
           media_layer_count(item));
    expect(!media_layers_differ_from_file(item),
           "a freshly opened file does not match its own visibility");

    show_elsewhere(win, "seed64.png");
    expect(test_posstore_layer_count(store) == 0,
           "an untouched file wrote %d layer rows", test_posstore_layer_count(store));

    test_frame_free(f);
}

/* ------------------------- T39.5 the selection is written when the item goes away */

static void t39_5_a_changed_selection_is_written_on_destroy(Window* win)
{
    require_fixture_pdn_names();
    require_fixture_seed64_png();

    PosStore* store = fresh_store(win);
    if (!store) return;

    Frame* f = test_scene(win, "pdn_names.pdn", 500, 400);
    flip_layer(win, 1);

    Media* item = render_media(window_render(win));
    expect(media_layers_differ_from_file(item), "the flip is not seen as a difference");
    expect(!media_layer_visible(item, 1), "layer 1 is still painted after the flip");

    show_elsewhere(win, "seed64.png");
    expect(test_posstore_layer_count(store) == 1,
           "the departing item wrote %d layer rows", test_posstore_layer_count(store));

    LayerVis saved = { NULL, 0 };
    char* path = fixture_path("pdn_names.pdn");
    expect(posstore_load_layers(store, path, &saved), "the saved state could not be read");
    expect(saved.count == 3, "the saved state carries %d layers", saved.count);
    if (saved.count == 3) {
        expect(saved.visible[0] && !saved.visible[1] && saved.visible[2],
               "the saved state reads %d%d%d", saved.visible[0], saved.visible[1],
               saved.visible[2]);
    }
    free(saved.visible);
    free(path);

    test_frame_free(f);
}

/* --------------------- T39.6 the first picture of a reopened file uses the memory */

static void t39_6_a_reopened_file_composes_the_remembered_visibility(Window* win)
{
    require_fixture_pdn_names();
    require_fixture_seed64_png();

    PosStore* store = fresh_store(win);
    if (!store) return;

    Frame* f = test_scene(win, "pdn_names.pdn", 500, 400);
    flip_layer(win, 0);
    show_elsewhere(win, "seed64.png");
    expect(test_posstore_layer_count(store) == 1,
           "the departing item wrote %d layer rows", test_posstore_layer_count(store));

    char* path = fixture_path("pdn_names.pdn");
    expect(test_render_load(window_render(win), path), "pdn_names.pdn did not come back");
    test_split_wait_loaded(render_split(window_render(win)));

    Render* r = window_render(win);
    Media* item = render_media(r);
    LoaderThread* loader = media_loader(item);

    expect(media_layer_count(item) == 3, "the reopened file reports %d layers",
           media_layer_count(item));
    expect(!media_layer_visible(item, 0), "the reopened file painted the remembered layer out");
    expect(media_layer_visible(item, 1) && media_layer_visible(item, 2),
           "the reopened file hid a layer nobody asked to hide");
    expect(media_layer_differs(item, 0) && !media_layer_differs(item, 1),
           "the remembered layers are not marked against the file");
    expect(test_loader_recompose_thread(loader) == 0,
           "the remembered visibility came in through a recompose");

    const bool down[3] = { false, true, true };
    const Image* shown = test_media_image(item);
    if (shown) expect_composite(shown, PDN_NAMES, down, "the first picture of the reopened file");

    free(path);
    test_frame_free(f);
}

/* ------------------------ T39.7 a selection put back leaves no record behind */

static void t39_7_a_selection_put_back_leaves_no_record(Window* win)
{
    require_fixture_pdn_invisible();
    require_fixture_seed64_png();

    PosStore* store = fresh_store(win);
    if (!store) return;

    /* pdn_invisible.pdn paints layer 0 and hides layer 1 of its own. */
    Frame* f = test_scene(win, "pdn_invisible.pdn", 500, 400);
    Media* item = render_media(window_render(win));
    expect(media_layer_count(item) == 2, "pdn_invisible.pdn reports %d layers",
           media_layer_count(item));
    expect(!media_layer_visible(item, 1) && !media_layers_differ_from_file(item),
           "a layer hidden by the file is not read as the file's own visibility");

    flip_layer(win, 1);
    expect(media_layers_differ_from_file(item), "the flip is not seen as a difference");
    show_elsewhere(win, "seed64.png");
    expect(test_posstore_layer_count(store) == 1,
           "the changed file wrote %d layer rows", test_posstore_layer_count(store));

    /* Back to the file's own visibility, then away: nothing left to remember. */
    char* path = fixture_path("pdn_invisible.pdn");
    expect(test_render_load(window_render(win), path), "pdn_invisible.pdn did not come back");
    test_split_wait_loaded(render_split(window_render(win)));

    item = render_media(window_render(win));
    expect(media_toggle_layer(item, 1), "layer 1 could not be flipped back");
    expect(!media_layers_put_back(item),
           "putting the layers back changed something that already matched the file");

    show_elsewhere(win, "seed64.png");
    expect(test_posstore_layer_count(store) == 0,
           "the reset file left %d layer rows behind", test_posstore_layer_count(store));

    free(path);
    test_frame_free(f);
}

/* ------------------- T39.8 the band button is marked when the layers differ */

static void t39_8_the_band_button_is_marked_when_the_layers_differ(Window* win)
{
    require_fixture_pdn_names();

    fresh_store(win);
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 600, 400);

    int mx, my;
    Frame* mark = band_mark_spot(win, &mx, &my);
    expect(mark != NULL, "the layer button has no glyph box");
    if (mark) {
        expect_region_colour_count(mark, mx, my, mx, my,
                                   color_bgr_aspixel(icon_layer_mark_ink(), 255),
                                   12, 0, 0,
                                   "a button whose layers match the file carries the mark");
        test_frame_free(mark);
    }
    expect(!ui_bar_layer_marked(window_bar(win)), "the button reports a mark it does not have");

    flip_layer(win, 2);
    expect(ui_bar_layer_marked(window_bar(win)), "the button is not marked after a flip");

    mark = band_mark_spot(win, &mx, &my);
    expect(mark != NULL, "the marked button has no glyph box");
    if (mark) {
        expect_region_rgb_is(mark, mx, my, mx, my,
                             color_bgr_aspixel(icon_layer_mark_ink(), 255), 12,
                             "the mark on the band button is not the blue of the mark glyph");
        test_frame_free(mark);
    }

    test_frame_free(f);
}

/* ------------------------ T39.9 a middle click puts every layer back to the file */

static void t39_9_a_middle_click_puts_every_layer_back(Window* win)
{
    require_fixture_pdn_names();
    require_fixture_seed64_png();

    PosStore* store = fresh_store(win);
    if (!store) return;

    bar_on(win);
    Frame* f = test_scene(win, "pdn_names.pdn", 600, 400);

    int bx = 0, by = 0, bw = 0, bh = 0;
    expect(ui_bar_control_box(window_bar(win), SLOT_LAYERS, &bx, &by, &bw, &bh),
           "the layer button is not on the band");

    flip_layer(win, 1);

    int before = test_input_command_exec_count(win, CMD_RESET_LAYERS);
    test_ui_bar_middle_press(window_bar(win), SLOT_LAYERS, bx + bw / 2, by + bh / 2);
    test_input_pump(win);
    expect(test_input_command_exec_count(win, CMD_RESET_LAYERS) == before + 1,
           "the middle click ran %d reset commands",
           test_input_command_exec_count(win, CMD_RESET_LAYERS) - before);

    Render* r = window_render(win);
    Media* item = render_media(r);
    expect(test_loader_wait_recomposed(media_loader(item), 2000),
           "the reset recompose never came to rest");
    render_apply_stages(r);

    for (int i = 0; i < media_layer_count(item); ++i)
        expect(media_layer_visible(item, i), "layer %d stayed out of the reset picture", i);
    expect(!media_layers_differ_from_file(item), "the reset left a layer differing from the file");
    expect(!ui_bar_layer_marked(window_bar(win)), "the button is still marked after the reset");

    /* Nothing to remember: no row is written when the item leaves the screen. */
    show_elsewhere(win, "seed64.png");
    expect(test_posstore_layer_count(store) == 0,
           "the reset file left %d layer rows behind", test_posstore_layer_count(store));

    test_frame_free(f);
}

/* -------------------------- T39.10 the menu marks the differing layers */

static void t39_10_the_menu_marks_differing_layers(Window* win)
{
    require_fixture_pdn_invisible();

    Frame* f = test_scene(win, "pdn_invisible.pdn", 600, 400);
    UIMenu* menu = window_menu(win);

    int header = -1;
    expect(test_ui_menu_header_of(menu, CMD_LAYERS, &header), "the Layers entry is missing");
    expect(test_ui_menu_submenu_count(menu, header) == 2,
           "the Layers sub-menu holds %d entries", test_ui_menu_submenu_count(menu, header));

    expect(!test_ui_menu_item_mark(menu, header),
           "the Layers header is marked for a file nobody touched");
    expect(!test_ui_menu_item_mark_at(menu, header, 0) &&
           !test_ui_menu_item_mark_at(menu, header, 1),
           "an untouched file's layers are marked in the menu");

    flip_layer(win, 1);

    expect(test_ui_menu_item_mark(menu, header),
           "the Layers header is unmarked while a layer differs from the file");
    expect(test_ui_menu_item_mark_at(menu, header, 1),
           "the flipped layer is unmarked in the menu");
    expect(!test_ui_menu_item_mark_at(menu, header, 0),
           "an unchanged layer is marked in the menu");

    test_frame_free(f);
}

/* --------------------------- T39.11 the layer list marks its own entries */

static void t39_11_the_layer_list_marks_its_own_entries(Window* win)
{
    require_fixture_pdn_names();

    bar_on(win);
    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    LayerMenu* list = window_layer_menu(win);

    int bx = 0, by = 0, bw = 0, bh = 0;
    expect(ui_bar_control_box(window_bar(win), SLOT_LAYERS, &bx, &by, &bw, &bh),
           "the layer button is not on the band");

    test_ui_bar_press(window_bar(win), SLOT_LAYERS, bx + bw / 2, by + bh / 2);
    test_input_pump(win);
    expect(layer_menu_is_open(list), "the press did not open the layer list");

    int count = test_layer_menu_entry_count(list);
    expect(count == 3, "the list holds %d entries", count);
    for (int i = 0; i < count; ++i)
        expect(!test_layer_menu_entry_marked(list, i),
               "entry %d of an untouched file is marked", i);
    layer_menu_close(list);

    flip_layer(win, 1);

    test_ui_bar_press(window_bar(win), SLOT_LAYERS, bx + bw / 2, by + bh / 2);
    test_input_pump(win);
    expect(layer_menu_is_open(list), "the second press did not open the layer list");

    for (int i = 0; i < count; ++i)
        expect(test_layer_menu_entry_marked(list, i) == (i == 1),
               "entry %d carries the wrong mark after the flip", i);
    expect(test_layer_menu_entry_icon(list, 1) == 0,
           "a layer flipped off still carries the checkmark glyph");

    layer_menu_close(list);
    test_frame_free(f);
}

/* ---------------------- T39.12 a remembered selection is marked on the next opening */

static void t39_12_a_remembered_selection_is_marked_on_the_next_open(Window* win)
{
    require_fixture_pdn_invisible();
    require_fixture_seed64_png();

    fresh_store(win);
    bar_on(win);

    Frame* f = test_scene(win, "pdn_invisible.pdn", 600, 400);
    flip_layer(win, 1);
    show_elsewhere(win, "seed64.png");

    char* path = fixture_path("pdn_invisible.pdn");
    expect(test_render_load(window_render(win), path), "pdn_invisible.pdn did not come back");
    test_split_wait_loaded(render_split(window_render(win)));
    bar_on(win);

    Render* r = window_render(win);
    Media* item = render_media(r);
    expect(media_layer_visible(item, 1), "the reopened file hid the remembered layer");
    expect(media_layer_differs(item, 1) && !media_layer_differs(item, 0),
           "the remembered layers are not marked against the file");

    int mx, my;
    Frame* mark = band_mark_spot(win, &mx, &my);
    expect(mark != NULL, "the reopened button has no glyph box");
    if (mark) {
        expect_region_rgb_is(mark, mx, my, mx, my,
                             color_bgr_aspixel(icon_layer_mark_ink(), 255), 12,
                             "the reopened button carries no mark");
        test_frame_free(mark);
    }

    free(path);
    test_frame_free(f);
}

/* ------------------------------ T39.13 the reset command can be bound */

static void t39_13_the_reset_command_is_unbound_by_default(Window* win)
{
    require_fixture_pdn_names();
    Config* cfg = window_config(win);

    expect(strcmp(test_config_default_text("bind-reset-layers"), "none") == 0,
           "bind-reset-layers defaults to '%s'", test_config_default_text("bind-reset-layers"));
    expect(test_config_binding_count(cfg, CMD_RESET_LAYERS) == 0,
           "CMD_RESET_LAYERS carries %d triggers by default",
           test_config_binding_count(cfg, CMD_RESET_LAYERS));

    bar_on(win);
    Frame* f = test_scene(win, "pdn_names.pdn", 600, 400);

    int ran = test_input_command_exec_count(win, CMD_RESET_LAYERS);
    test_ui_send_key(win, 'Y');
    expect(test_input_command_exec_count(win, CMD_RESET_LAYERS) == ran,
           "the unbound key ran %d reset commands",
           test_input_command_exec_count(win, CMD_RESET_LAYERS) - ran);

    expect(config_set(cfg, "bind-reset-layers", "y"), "the reset command could not be bound");
    ran = test_input_command_exec_count(win, CMD_RESET_LAYERS);
    test_ui_send_key(win, 'Y');
    expect(test_input_command_exec_count(win, CMD_RESET_LAYERS) == ran + 1,
           "the bound key ran %d reset commands",
           test_input_command_exec_count(win, CMD_RESET_LAYERS) - ran);

    test_frame_free(f);
}

/* ---------------- T39.14 a picture without layers never opens the database */

static void t39_14_a_layerless_picture_never_opens_the_database(Window* win)
{
    require_fixture_seed64_png();

    test_posstore_on();
    PosStore* store = window_posstore(win);
    expect(store != NULL, "the window owns no position store");
    if (!store) return;

    const char* db = posstore_path(store);
    expect(db != NULL, "the store has no database path");
    if (!db) return;

    wchar_t* wide = wide_from_utf8(db);
    if (wide) {
        if (!DeleteFileW(wide)) SetLastError(0);
        free(wide);
    }

    char* path = fixture_path("seed64.png");
    expect(test_render_load(window_render(win), path), "seed64.png could not be loaded");
    test_split_wait_loaded(render_split(window_render(win)));

    Media* item = render_media(window_render(win));
    expect(!loader_has_layers(loader_find_format(FMT_PNG)),
           "the png handler advertises layers");
    expect(media_layer_count(item) == 0, "seed64.png reports %d layers",
           media_layer_count(item));

    wide = wide_from_utf8(db);
    expect(wide && GetFileAttributesW(wide) == INVALID_FILE_ATTRIBUTES,
           "opening a picture with no layers created %s", path_basename(db));
    if (wide) free(wide);

    free(path);
}

const Test phase39_layer_memory_tests[] = {
    UNIT_TEST("T39.1",  "the store round-trips a layer state",           t39_1_the_store_round_trips_a_layer_state),
    UNIT_TEST("T39.2",  "the switch keeps layer states out of the store", t39_2_the_switch_keeps_layer_states_out),
    UNIT_TEST("T39.3",  "the mark fills the top-right of its box",       t39_3_the_mark_covers_the_top_right_of_its_box),
    INTEGRATION_TEST("T39.4",  "a file nobody touched stores nothing",           t39_4_a_file_nobody_touched_stores_nothing),
    INTEGRATION_TEST("T39.5",  "a changed selection is written when the item goes away", t39_5_a_changed_selection_is_written_on_destroy),
    INTEGRATION_TEST("T39.6",  "a reopened file composes the remembered visibility", t39_6_a_reopened_file_composes_the_remembered_visibility),
    INTEGRATION_TEST("T39.7",  "a selection put back leaves no record",          t39_7_a_selection_put_back_leaves_no_record),
    INTEGRATION_TEST("T39.8",  "the band button is marked when the layers differ", t39_8_the_band_button_is_marked_when_the_layers_differ),
    INTEGRATION_TEST("T39.9",  "a middle click puts every layer back",           t39_9_a_middle_click_puts_every_layer_back),
    INTEGRATION_TEST("T39.10", "the menu marks the differing layers",            t39_10_the_menu_marks_differing_layers),
    INTEGRATION_TEST("T39.11", "the layer list marks its own entries",           t39_11_the_layer_list_marks_its_own_entries),
    INTEGRATION_TEST("T39.12", "a remembered selection is marked on the next opening", t39_12_a_remembered_selection_is_marked_on_the_next_open),
    INTEGRATION_TEST("T39.13", "the reset command is unbound by default and can be bound", t39_13_the_reset_command_is_unbound_by_default),
    INTEGRATION_TEST("T39.14", "a picture without layers never opens the database", t39_14_a_layerless_picture_never_opens_the_database),
    TEST_TABLE_END,
};
