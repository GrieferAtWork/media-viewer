#include "../application_windows.h"
#include "../definc.h"

#include "test_phase36_layer_list.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_pdn.h"

#include <stdio.h>
#include <string.h>

#include "../image.h"
#include "../icon_ids.h"
#include "../icons.h"
#include "../input.h"
#include "../loader.h"
#include "../media.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../ui_layer_menu.h"
#include "../ui_menu.h"
#include "../util.h"
#include "../window.h"

/* --------------------------------------------------------------------------
 * Phase 36 (the layer list on the band): the band's last button carries the
 * layers glyph and stands apart at the far end of the band; pressing it opens
 * the layer list facing the window centre, and the press is carried into that
 * list - releasing it over an entry flips that layer.

 *         pdn_names.pdn      8x6, three layers: "Bottom", an unnamed one, "Top".
 *         pdn_two.pdn        12x9, two layers, the top one multiplies.
 *         seed64.png         media with no layers at all.
 *         ---------------------------------------------------------------- */

static void bar_on(Window* win)
{
    config_set(window_config(win), "control-bar-visibility", "always");
    ui_invalidate(window_render(win));
    test_input_pump(win);
}

/* A band along the rows rather than the columns. */
static bool band_is_vertical(const char* position)
{
    return strcmp(position, "left") == 0 || strcmp(position, "right") == 0;
}

static bool band_from_end(const char* align)
{
    return strcmp(align, "end") == 0;
}

/* Every pixel of `im` is what the fixture composites with the given visibility. */
static void expect_composite(const Image* im, PdnSpec spec, const bool* visible,
                             const char* what)
{
    for (int i = 0; i < spec.layers; ++i) spec.layer[i].visible = visible[i];

    expect(im->w == spec.w && im->h == spec.h, "%s decoded to %dx%d", what, im->w, im->h);

    pixel_bgra* want = (pixel_bgra*)malloc((size_t)im->w * (size_t)im->h * sizeof(pixel_bgra));
    if (!want) { expect(false, "%s: out of memory for the expected picture", what); return; }
    for (int y = 0; y < im->h; ++y)
        for (int x = 0; x < im->w; ++x)
            want[(size_t)y * (size_t)im->w + (size_t)x] = fixture_pdn_pixel(&spec, x, y);

    expect_image_like(im, want, 0, "%s", what);
    free(want);
}

/* Press the layer button at its centre; the press point comes back. */
static void press_layer_button(Window* win, int* out_x, int* out_y)
{
    int bx = 0, by = 0, bw = 0, bh = 0;
    expect(ui_bar_control_box(window_bar(win), SLOT_LAYERS, &bx, &by, &bw, &bh),
           "the layer button is not on the band");

    *out_x = bx + bw / 2;
    *out_y = by + bh / 2;
    test_ui_bar_press(window_bar(win), SLOT_LAYERS, *out_x, *out_y);
    test_input_pump(win);
}

/* The middle of entry `index` of the open list, in client coordinates. */
static void entry_point(LayerMenu* list, int index, int* out_x, int* out_y)
{
    int mx = 0, my = 0, mw = 0, mh = 0;
    expect(test_layer_menu_rect(list, &mx, &my, &mw, &mh), "the list has no box");
    int count = test_layer_menu_entry_count(list);
    expect(count > 0, "the list holds %d entries", count);

    int item = mh / count;
    *out_x = mx + mw / 2;
    *out_y = my + index * item + item / 2;
}

/* -------------------------------------- T36.1 the button comes with layered media */

static void t36_1_the_layer_button_comes_with_layered_media(Window* win)
{
    require_fixture_seed64_png();
    require_fixture_pdn_two();
    bar_on(win);

    Frame* f = test_scene(win, "seed64.png", 600, 400);
    expect(media_layer_count(render_media(window_render(win))) == 0,
           "a PNG reports %d layers", media_layer_count(render_media(window_render(win))));
    expect(!ui_bar_control_box(window_bar(win), SLOT_LAYERS, NULL, NULL, NULL, NULL),
           "a media without layers carries a layer button");
    test_frame_free(f);

    f = test_scene(win, "pdn_two.pdn", 600, 400);
    expect(ui_bar_control_box(window_bar(win), SLOT_LAYERS, NULL, NULL, NULL, NULL),
           "a media with two layers carries no layer button");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_LAYERS),
           "the layer button is hidden");
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_LAYERS),
           "the layer button is greyed out");

    int gx = 0, gy = 0, gs = 0;
    expect(test_ui_bar_control_glyph(window_bar(win), SLOT_LAYERS, &gx, &gy, &gs),
           "the layer button carries no glyph");
    expect(icon_id_for_command(CMD_LAYERS) == CMD_ICON_LAYERS,
           "the Layers command draws glyph %d instead of %d",
           icon_id_for_command(CMD_LAYERS), CMD_ICON_LAYERS);

    test_frame_free(f);
}

/* --------------------------------------- T36.2 the button stands apart at the end */

static void t36_2_the_layer_button_stands_apart_at_the_end(Window* win)
{
    require_fixture_pdn_two();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_two.pdn", 900, 600);
    Config* cfg = window_config(win);
    const char* positions[] = { "bottom", "top", "left", "right" };
    const char* aligns[]    = { "start", "end" };

    for (int p = 0; p < 4; ++p) {
        for (int a = 0; a < 2; ++a) {
            config_set(cfg, "bar-position", positions[p]);
            config_set(cfg, "bar-align", aligns[a]);
            ui_invalidate(window_render(win));
            test_input_pump(win);

            int cw = 0, ch = 0;
            window_get_client_size(win, &cw, &ch);
            int pad = dpi_scale(cfg->bar_pad, window_dpi(win));
            int gap = dpi_scale(UI_BAR_LAYER_GAP_LOGICAL, window_dpi(win));

            int bx = 0, by = 0, bw = 0, bh = 0;
            expect(ui_bar_control_box(window_bar(win), SLOT_LAYERS, &bx, &by, &bw, &bh),
                   "the layer button vanished in a %s/%s band", positions[p], aligns[a]);

            bool vertical = band_is_vertical(positions[p]);
            bool from_end = band_from_end(aligns[a]);

            /* Flush with the far end of the band. */
            if (vertical) {
                if (from_end) expect(by == pad, "a %s/%s band puts the button's top row at %d, not %d",
                                     positions[p], aligns[a], by, pad);
                else          expect(by + bh == ch - pad, "a %s/%s band puts the button's bottom row at %d, not %d",
                                     positions[p], aligns[a], by + bh - 1, ch - pad - 1);
            } else {
                if (from_end) expect(bx == pad, "a %s/%s band puts the button's left column at %d, not %d",
                                     positions[p], aligns[a], bx, pad);
                else          expect(bx + bw == cw - pad, "a %s/%s band puts the button's right column at %d, not %d",
                                     positions[p], aligns[a], bx + bw - 1, cw - pad - 1);
            }

            /* Every other control is at least the gap away along the band. */
            for (BarSlot i = 0; i < SLOT_COUNT; ++i) {
                if (i == SLOT_LAYERS) continue;
                int ox = 0, oy = 0, ow = 0, oh = 0;
                if (!test_ui_bar_control_geometry(window_bar(win), i, &ox, &oy, &ow, &oh))
                    continue;

                if (vertical) {
                    int clear = from_end ? oy - (by + bh) : (by - (oy + oh));
                    expect(clear >= gap,
                           "slot %d leaves %d px of the %d px gap in a %s/%s band",
                           (int)i, clear, gap, positions[p], aligns[a]);
                } else {
                    int clear = from_end ? ox - (bx + bw) : (bx - (ox + ow));
                    expect(clear >= gap,
                           "slot %d leaves %d px of the %d px gap in a %s/%s band",
                           (int)i, clear, gap, positions[p], aligns[a]);
                }
            }
        }
    }

    test_frame_free(f);
}

/* --------------------------------------- T36.3 the press opens the layer sub-menu */

static void t36_3_the_press_lists_every_layer(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    UIMenu* menu = window_menu(win);
    LayerMenu* list = window_layer_menu(win);

    expect(!layer_menu_is_open(list), "the layer list is open before the press");

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    expect(layer_menu_is_open(list), "the press did not open the layer list");

    int header = -1;
    expect(test_ui_menu_header_of(menu, CMD_LAYERS, &header), "the menu carries no Layers entry");
    int count = test_ui_menu_submenu_count(menu, header);
    expect(test_layer_menu_entry_count(list) == count,
           "the list holds %d entries, the sub-menu %d",
           test_layer_menu_entry_count(list), count);

    for (int i = 0; i < count; ++i) {
        const char* got  = test_layer_menu_entry_text(list, i);
        const char* want = test_ui_menu_item_text_at(menu, header, i);
        expect(strcmp(got, want) == 0, "entry %d reads \"%s\" instead of \"%s\"", i, got, want);
        expect(test_layer_menu_entry_icon(list, i) == test_ui_menu_item_icon_at(menu, header, i),
               "entry %d carries glyph %d instead of %d",
               test_layer_menu_entry_icon(list, i), test_ui_menu_item_icon_at(menu, header, i));
    }

    layer_menu_close(list);
    expect(!layer_menu_is_open(list), "closing left the list standing");

    test_frame_free(f);
}

/* ------------------------------------------ T36.4 the list faces the window centre */

static void t36_4_the_list_faces_the_window_centre(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 900, 700);
    Config* cfg = window_config(win);
    const char* positions[] = { "bottom", "top", "left", "right" };
    const char* aligns[]    = { "start", "end" };

    for (int p = 0; p < 4; ++p) {
        for (int a = 0; a < 2; ++a) {
            config_set(cfg, "bar-position", positions[p]);
            config_set(cfg, "bar-align", aligns[a]);
            ui_invalidate(window_render(win));
            test_input_pump(win);

            int px = 0, py = 0;
            press_layer_button(win, &px, &py);
            expect(layer_menu_is_open(window_layer_menu(win)),
                   "no list opened in a %s/%s band", positions[p], aligns[a]);

            int bx = 0, by = 0, bw = 0, bh = 0;
            expect(ui_bar_control_box(window_bar(win), SLOT_LAYERS, &bx, &by, &bw, &bh),
                   "the layer button vanished in a %s/%s band", positions[p], aligns[a]);

            int mx = 0, my = 0, mw = 0, mh = 0;
            expect(test_layer_menu_rect(window_layer_menu(win), &mx, &my, &mw, &mh),
                   "the list has no box in a %s/%s band", positions[p], aligns[a]);

            bool vertical  = band_is_vertical(positions[p]);
            bool from_end  = band_from_end(aligns[a]);

            /* Along the band the list lines up with the edge of the button that
             * faces away from the other controls. */
            if (vertical) {
                if (from_end) expect(my == by, "the list's top row is %d, not %d", my, by);
                else          expect(my + mh == by + bh, "the list's bottom row is %d, not %d",
                                     my + mh - 1, by + bh - 1);
            } else {
                if (from_end) expect(mx == bx, "the list's left column is %d, not %d", mx, bx);
                else          expect(mx + mw == bx + bw, "the list's right column is %d, not %d",
                                     mx + mw - 1, bx + bw - 1);
            }

            /* Across the band the list starts at the pointer and grows inwards. */
            if (strcmp(positions[p], "bottom") == 0) expect(my + mh == py, "the list's bottom row is %d, not %d",
                                                            my + mh - 1, py - 1);
            if (strcmp(positions[p], "top") == 0)    expect(my == py, "the list's top row is %d, not %d", my, py);
            if (strcmp(positions[p], "left") == 0)   expect(mx == px, "the list's left column is %d, not %d", mx, px);
            if (strcmp(positions[p], "right") == 0)  expect(mx + mw == px, "the list's right column is %d, not %d",
                                                            mx + mw - 1, px - 1);

            int cw = 0, ch = 0;
            window_get_client_size(win, &cw, &ch);
            expect(mx >= 0 && my >= 0 && mx + mw <= cw && my + mh <= ch,
                   "the list sticks out of the window in a %s/%s band", positions[p], aligns[a]);

            layer_menu_close(window_layer_menu(win));
        }
    }

    test_frame_free(f);
}

/* -------------------------------------- T36.5 a release over an entry flips a layer */

static void t36_5_a_release_over_an_entry_flips_a_layer(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    Render* r = window_render(win);
    LayerMenu* list = window_layer_menu(win);
    Media* item = render_media(r);
    LoaderThread* loader = media_loader(item);

    bool before = media_layer_visible(item, 0);

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    expect(layer_menu_is_open(list), "the press did not open the layer list");
    expect(test_layer_menu_hot_entry(list) == -1,
           "the press on the button highlights entry %d", test_layer_menu_hot_entry(list));

    int ex = 0, ey = 0;
    entry_point(list, 0, &ex, &ey);
    test_ui_mouse_move(win, ex, ey);
    test_input_pump(win);
    expect(test_layer_menu_hot_entry(list) == 0,
           "the pointer on entry 0 highlights %d", test_layer_menu_hot_entry(list));

    test_ui_mouse_up(win, ex, ey);
    test_input_pump(win);

    expect(!layer_menu_is_open(list), "the release left the list standing");
    expect(media_layer_visible(render_media(r), 0) != before,
           "the release over entry 0 left layer 0 as it was");

    expect(loader && test_loader_wait_recomposed(loader, 2000),
           "the recompose never came to rest");
    render_apply_stages(r);

    const bool down[3] = { false, true, true };
    const Image* shown = test_media_image(render_media(r));
    if (shown) expect_composite(shown, PDN_NAMES, down, "the picture the drag left");

    test_frame_free(f);
}

/* --------------------------------------- T36.6 a release on the button keeps it open */

static void t36_6_a_release_on_the_button_keeps_the_list_open(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    Render* r = window_render(win);
    LayerMenu* list = window_layer_menu(win);

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    expect(layer_menu_is_open(list), "the press did not open the layer list");

    test_ui_mouse_up(win, px, py);
    test_input_pump(win);
    expect(layer_menu_is_open(list), "the release on the button closed the list");

    /* The list is standing: a click on an entry flips it and stays up. */
    int ex = 0, ey = 0;
    entry_point(list, 2, &ex, &ey);
    bool before = media_layer_visible(render_media(r), 2);
    int icon_before = test_layer_menu_entry_icon(list, 2);
    test_layer_menu_pointer(list, WM_LBUTTONDOWN, ex, ey);
    test_layer_menu_pointer(list, WM_LBUTTONUP,   ex, ey);
    test_input_pump(win);

    expect(layer_menu_is_open(list), "the click on entry 2 closed the list");
    expect(media_layer_visible(render_media(r), 2) != before,
           "the click on entry 2 left layer 2 as it was");
    expect(test_layer_menu_entry_icon(list, 2) != icon_before,
           "entry 2 still carries glyph %d after the flip", icon_before);
    expect(test_layer_menu_hot_entry(list) == 2,
           "the entry the pointer clicked is highlighted %d", test_layer_menu_hot_entry(list));

    /* A press on the button while the list stands takes it down. */
    press_layer_button(win, &px, &py);
    test_input_pump(win);
    expect(!layer_menu_is_open(list), "the press on the standing list left it open");

    /* A release anywhere else leaves the list standing. */
    test_ui_bar_press(window_bar(win), SLOT_LAYERS, px, py);
    test_input_pump(win);
    expect(layer_menu_is_open(list), "the press did not open the layer list again");
    test_ui_mouse_up(win, px, py);
    test_input_pump(win);
    expect(layer_menu_is_open(list), "the release outside the list closed it");

    test_frame_free(f);
}

/* ---------------------------------- T36.7 the list keeps the pointer it took */

static void t36_8_a_press_elsewhere_is_not_eaten(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    LayerMenu* list = window_layer_menu(win);

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    expect(layer_menu_is_open(list), "the press did not open the layer list");

    int fx = 0, fy = 0, fw = 0, fh = 0;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_ZOOMIN, &fx, &fy, &fw, &fh),
           "the zoom-in button is not on the band");

    /* While the press that opened the list is still held, the pointer belongs
     * to the list: a press and release elsewhere reach it and do nothing. */
    int before = test_input_command_exec_count(win, CMD_ZOOM_IN);
    test_ui_bar_press(window_bar(win), SLOT_ZOOMIN, fx + fw / 2, fy + fh / 2);
    test_ui_mouse_up(win, fx + fw / 2, fy + fh / 2);
    test_input_pump(win);

    expect(layer_menu_is_open(list), "the release outside the list closed it");
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == before,
           "the zoom-in button ran while the list held the pointer");

    /* Released, the pointer is the window's again: presses elsewhere run their
     * command and leave the list standing. */
    test_ui_bar_press(window_bar(win), SLOT_ZOOMIN, fx + fw / 2, fy + fh / 2);
    gle_warnif(!app_PostMessageW(test_app(), ui_bar_control(window_bar(win), SLOT_ZOOMIN), WM_LBUTTONUP,
                                 0, MAKELONG(fw / 2, fh / 2)));
    test_input_pump(win);

    expect(layer_menu_is_open(list), "a press on another button closed the list");
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == before + 1,
           "the zoom-in button did not run its command");

    /* A click in the display area is an ordinary click, and the list stays. */
    int clicks = test_input_click_count(win);
    test_ui_mouse_click(win, 200, 200);
    test_input_pump(win);
    expect(layer_menu_is_open(list), "the click in the display area closed the list");
    expect(test_input_click_count(win) == clicks + 1, "the click in the display area was swallowed");

    test_frame_free(f);
}

/* ------------------------------------------ T36.9 the highlighted entry follows the pointer */

static void t36_9_the_highlight_follows_the_pointer(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    LayerMenu* list = window_layer_menu(win);

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    expect(layer_menu_is_open(list), "the press did not open the layer list");

    int mx = 0, my = 0, mw = 0, mh = 0;
    expect(test_layer_menu_rect(list, &mx, &my, &mw, &mh), "the list has no box");

    for (int i = 0; i < test_layer_menu_entry_count(list); ++i) {
        int ex = 0, ey = 0;
        entry_point(list, i, &ex, &ey);
        test_ui_mouse_move(win, ex, ey);
        test_input_pump(win);
        expect(test_layer_menu_hot_entry(list) == i,
               "the pointer on entry %d highlights %d", i, test_layer_menu_hot_entry(list));
    }

    /* Out of the box, nothing is highlighted. */
    test_ui_mouse_move(win, mx - 20, my);
    test_input_pump(win);
    expect(test_layer_menu_hot_entry(list) == -1,
           "a pointer outside the list highlights entry %d", test_layer_menu_hot_entry(list));

    test_frame_free(f);
}

/* -------------------------------------------- T36.10 the list follows the media */

static void t36_10_the_list_follows_the_media(Window* win)
{
    require_fixture_pdn_names();
    require_fixture_pdn_two();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    LayerMenu* list = window_layer_menu(win);

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    expect(test_layer_menu_entry_count(list) == 3,
           "the list of pdn_names.pdn holds %d entries", test_layer_menu_entry_count(list));

    char* path = fixture_path("pdn_two.pdn");
    expect(test_render_load(window_render(win), path), "pdn_two.pdn could not be loaded");
    free(path);
    test_input_pump(win);

    test_ui_mouse_move(win, px, py);
    test_input_pump(win);

    expect(layer_menu_is_open(list), "the list vanished when the media changed");
    expect(test_layer_menu_entry_count(list) == 2,
           "the list of pdn_two.pdn holds %d entries", test_layer_menu_entry_count(list));
    expect(strcmp(test_layer_menu_entry_text(list, 0), "Layer 1") == 0,
           "the first entry reads \"%s\"", test_layer_menu_entry_text(list, 0));

    test_frame_free(f);
}

/* ----------------------------------------- T36.11 a narrow band drops the button first */

static void t36_11_a_narrow_band_drops_the_layer_button(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 240, 120);
    expect(ui_bar_control_box(window_bar(win), SLOT_PREV, NULL, NULL, NULL, NULL),
           "the band holds no Prev button");
    expect(!ui_bar_control_box(window_bar(win), SLOT_LAYERS, NULL, NULL, NULL, NULL),
           "a band too narrow for everything still carries the layer button");
    test_frame_free(f);
}

/* ----------------------------------------- T36.11 a list too big for the window still opens */

static void t36_12_a_list_too_big_for_the_window_still_opens(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    /* Wide enough for every control, too short for the list beside them. */
    Frame* f = test_scene(win, "pdn_names.pdn", 1000, 70);
    LayerMenu* list = window_layer_menu(win);

    int bx = 0, by = 0, bw = 0, bh = 0;
    expect(ui_bar_control_box(window_bar(win), SLOT_LAYERS, &bx, &by, &bw, &bh),
           "the wide band dropped the layer button");

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    expect(layer_menu_is_open(list), "a list taller than the window did not open");

    int lx = 0, ly = 0, lw = 0, lh = 0;
    test_layer_menu_rect(list, &lx, &ly, &lw, &lh);
    expect(lh > 70, "the list shrank to %d px instead of hanging out of the window", lh);
    expect(ly + lh == py, "the bottom of the list is not at the button: %d + %d vs %d",
           ly, lh, py);

    test_frame_free(f);
}

/* ----------------------------------------- T36.12 a standing list keeps a drag */

static void t36_13_a_standing_list_survives_a_drag(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    Render* r = window_render(win);
    LayerMenu* list = window_layer_menu(win);

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    test_ui_mouse_up(win, px, py);
    test_input_pump(win);
    expect(layer_menu_is_open(list), "the click on the button closed the list");

    /* The pointer is already in the list: a press there, a move to the entry next
     * to it, a release there. Only the entry it comes up on flips. */
    int ax = 0, ay = 0, bx = 0, by = 0;
    entry_point(list, 0, &ax, &ay);
    entry_point(list, 1, &bx, &by);

    bool before0 = media_layer_visible(render_media(r), 0);
    bool before1 = media_layer_visible(render_media(r), 1);

    test_layer_menu_pointer(list, WM_LBUTTONDOWN, ax, ay);
    test_layer_menu_pointer(list, WM_MOUSEMOVE,   bx, by);
    test_layer_menu_pointer(list, WM_LBUTTONUP,   bx, by);
    test_input_pump(win);

    expect(layer_menu_is_open(list), "the drag over a standing list closed it");
    expect(media_layer_visible(render_media(r), 1) != before1,
           "the release over entry 1 left layer 1 as it was");
    expect(media_layer_visible(render_media(r), 0) == before0,
           "the press over entry 0 flipped layer 0");

    test_frame_free(f);
}

/* --------------------------------------- T36.13 a media without layers closes it */

static void t36_14_a_media_without_layers_closes_the_list(Window* win)
{
    require_fixture_pdn_names();
    require_fixture_seed64_png();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    LayerMenu* list = window_layer_menu(win);

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    expect(layer_menu_is_open(list), "the press did not open the layer list");

    char* path = fixture_path("seed64.png");
    expect(test_render_load(window_render(win), path), "seed64.png could not be loaded");
    free(path);
    test_input_pump(win);

    Frame* shot = test_frame_capture(win, window_render(win));
    if (shot) test_frame_free(shot);

    expect(!layer_menu_is_open(list), "the list stood over a media with no layers");

    test_frame_free(f);
}

/* ------------------------------------------ T36.14 the list answers the keyboard */

static void t36_15_the_list_answers_the_keyboard(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    Render* r = window_render(win);
    LayerMenu* list = window_layer_menu(win);

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    HWND popup = test_layer_menu_handle(list);
    expect(popup != NULL, "the list has no window");

    app_PostMessageW(test_app(), popup, WM_KEYDOWN, VK_DOWN, 0);
    app_PostMessageW(test_app(), popup, WM_KEYDOWN, VK_DOWN, 0);
    test_input_pump(win);
    expect(test_layer_menu_hot_entry(list) == 1,
           "two Down keys put the cursor on entry %d", test_layer_menu_hot_entry(list));

    bool before = media_layer_visible(render_media(r), 1);
    app_PostMessageW(test_app(), popup, WM_KEYDOWN, VK_RETURN, 0);
    test_input_pump(win);

    expect(layer_menu_is_open(list), "Enter closed the list");
    expect(media_layer_visible(render_media(r), 1) != before,
           "Enter on entry 1 left layer 1 as it was");

    app_PostMessageW(test_app(), popup, WM_KEYDOWN, VK_ESCAPE, 0);
    test_input_pump(win);
    expect(!layer_menu_is_open(list), "Escape left the list standing");

    test_frame_free(f);
}

/* --------------------- T36.15 the highlight clears when the pointer leaves the list */

static void t36_16_the_highlight_clears_when_the_pointer_leaves(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    LayerMenu* list = window_layer_menu(win);

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    expect(layer_menu_is_open(list), "the press did not open the layer list");
    HWND popup = test_layer_menu_handle(list);
    expect(popup != NULL, "the list has no window");

    int ex = 0, ey = 0;
    entry_point(list, 1, &ex, &ey);
    test_layer_menu_pointer(list, WM_MOUSEMOVE, ex, ey);
    test_input_pump(win);
    expect(test_layer_menu_hot_entry(list) == 1,
           "the pointer on entry 1 highlights %d", test_layer_menu_hot_entry(list));

    app_PostMessageW(test_app(), popup, WM_MOUSELEAVE, 0, 0);
    test_input_pump(win);
    expect(layer_menu_is_open(list), "the pointer leaving closed the list");
    expect(test_layer_menu_hot_entry(list) == -1,
           "the leave left entry %d highlighted", test_layer_menu_hot_entry(list));

    /* The leave cancels the tracking: moving back in highlights again. */
    entry_point(list, 2, &ex, &ey);
    test_layer_menu_pointer(list, WM_MOUSEMOVE, ex, ey);
    test_input_pump(win);
    expect(test_layer_menu_hot_entry(list) == 2,
           "the pointer back on entry 2 highlights %d", test_layer_menu_hot_entry(list));

    test_frame_free(f);
}

/* ---------------------------- T36.16 a flip keeps the focus on the list */

static void t36_17_a_flip_keeps_the_focus_on_the_list(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    Render* r = window_render(win);
    LayerMenu* list = window_layer_menu(win);

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    HWND popup = test_layer_menu_handle(list);
    expect(popup != NULL, "the list has no window");
    expect(app_GetFocus(test_app()) == popup, "opening the list did not give it the focus");

    bool before = media_layer_visible(render_media(r), 0);
    app_PostMessageW(test_app(), popup, WM_KEYDOWN, VK_DOWN, 0);
    app_PostMessageW(test_app(), popup, WM_KEYDOWN, VK_RETURN, 0);
    test_input_pump(win);

    expect(media_layer_visible(render_media(r), 0) != before,
           "Enter on entry 0 did not flip layer 0");
    expect(layer_menu_is_open(list), "the flip closed the list");
    expect(app_GetFocus(test_app()) == popup, "the flip took the focus off the list");

    /* The list still holds the focus, so its keys still steer it. */
    app_PostMessageW(test_app(), popup, WM_KEYDOWN, VK_DOWN, 0);
    test_input_pump(win);
    expect(test_layer_menu_hot_entry(list) == 1,
           "Down after a flip put the cursor on entry %d", test_layer_menu_hot_entry(list));

    app_PostMessageW(test_app(), popup, WM_KEYDOWN, VK_ESCAPE, 0);
    test_input_pump(win);
    expect(!layer_menu_is_open(list), "Escape left the list standing");
    expect(app_GetFocus(test_app()) == window_handle(win),
           "closing left the focus with the list");

    test_frame_free(f);
}

/* ----------------- T36.17 the window's Escape binding brings the list down */

static void t36_18_the_window_binding_closes_the_list(Window* win)
{
    require_fixture_pdn_names();
    bar_on(win);

    Frame* f = test_scene(win, "pdn_names.pdn", 700, 500);
    LayerMenu* list = window_layer_menu(win);
    Config* cfg = window_config(win);

    int px = 0, py = 0;
    press_layer_button(win, &px, &py);
    expect(layer_menu_is_open(list), "the press did not open the layer list");

    /* The key goes to the window, not to the popup: the binding closes the list. */
    test_ui_send_key(win, VK_ESCAPE);
    expect(!layer_menu_is_open(list), "Escape sent to the window left the list standing");

    /* The binding is a key like any other: moved, the old key stops working. */
    config_set(cfg, "bind-close-layer-menu", "x");
    press_layer_button(win, &px, &py);
    expect(layer_menu_is_open(list), "the press did not open the layer list again");

    test_ui_send_key(win, VK_ESCAPE);
    expect(layer_menu_is_open(list), "Escape with the binding moved closed the list anyway");
    test_ui_send_key(win, 'X');
    expect(!layer_menu_is_open(list), "the moved binding did not close the list");

    /* A closed list keeps the command from running. */
    expect(!input_command_is_possible(win, CMD_CLOSE_LAYER_MENU),
           "the command is possible with no list on screen");
    test_ui_send_key(win, 'X');
    expect(!layer_menu_is_open(list), "the command opened a list from nowhere");

    config_set(cfg, "bind-close-layer-menu", "none");
    press_layer_button(win, &px, &py);
    expect(layer_menu_is_open(list), "the press did not open the layer list again");
    test_ui_send_key(win, VK_ESCAPE);
    expect(layer_menu_is_open(list), "an unbound command closed the list");

    test_frame_free(f);
}

const Test phase36_layer_list_tests[] = {
    INTEGRATION_TEST("T36.1",  "the layer button comes with layered media",        t36_1_the_layer_button_comes_with_layered_media),
    INTEGRATION_TEST("T36.2",  "the layer button stands apart at the end of the band", t36_2_the_layer_button_stands_apart_at_the_end),
    INTEGRATION_TEST("T36.3",  "the press lists every layer of the media",         t36_3_the_press_lists_every_layer),
    INTEGRATION_TEST("T36.4",  "the list faces the centre of the window",          t36_4_the_list_faces_the_window_centre),
    INTEGRATION_TEST("T36.5",  "a release over an entry flips that layer",         t36_5_a_release_over_an_entry_flips_a_layer),
    INTEGRATION_TEST("T36.6",  "a release on the button keeps the list open",      t36_6_a_release_on_the_button_keeps_the_list_open),
    INTEGRATION_TEST("T36.7",  "a press elsewhere closes the list and is not eaten", t36_8_a_press_elsewhere_is_not_eaten),
    INTEGRATION_TEST("T36.8",  "the highlighted entry follows the pointer",        t36_9_the_highlight_follows_the_pointer),
    INTEGRATION_TEST("T36.9",  "the list follows the media on screen",             t36_10_the_list_follows_the_media),
    INTEGRATION_TEST("T36.10", "a narrow band drops the layer button",             t36_11_a_narrow_band_drops_the_layer_button),
    INTEGRATION_TEST("T36.11", "a list too big for the window still opens",          t36_12_a_list_too_big_for_the_window_still_opens),
    INTEGRATION_TEST("T36.12", "a standing list survives a press-move-release inside it", t36_13_a_standing_list_survives_a_drag),
    INTEGRATION_TEST("T36.13", "a media without layers closes the list",             t36_14_a_media_without_layers_closes_the_list),
    INTEGRATION_TEST("T36.14", "the list answers the keyboard without closing",      t36_15_the_list_answers_the_keyboard),
    INTEGRATION_TEST("T36.15", "the highlight clears when the pointer leaves the list", t36_16_the_highlight_clears_when_the_pointer_leaves),
    INTEGRATION_TEST("T36.16", "a layer flip keeps the focus on the list",             t36_17_a_flip_keeps_the_focus_on_the_list),
    INTEGRATION_TEST("T36.17", "the window's Escape binding brings the list down",     t36_18_the_window_binding_closes_the_list),
    TEST_TABLE_END,
};
