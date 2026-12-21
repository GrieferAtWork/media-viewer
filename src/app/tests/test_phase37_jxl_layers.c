#include "../definc.h"

#include "test_phase37_jxl_layers.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_jxl.h"

#include <stdio.h>
#include <string.h>

#include "../anim.h"
#include "../image.h"
#include "../loader.h"
#include "../media.h"
#include "../mediatype.h"
#include "../icon_ids.h"
#include "../input.h"
#include "../menu_layout.h"
#include "../render.h"
#include "../split.h"
#include "../ui_bar.h"
#include "../ui_layer_menu.h"
#include "../ui_menu.h"
#include "../util.h"
#include "../window.h"

/* --------------------------------------------------------------------------
   Phase 37 (layers in JPEG XL): the codestream is walked uncoalesced, so every
   frame is a layer the handler composites itself with the visibility the caller
   hands it, and the frames of an animation carry that visibility with them.

           jxl_layers.jxl       16x12 still, three named frames: "Bottom" over
                                the whole canvas, "Middle" at 2,2 8x6, "Top" at
                                5,0 4x4.
           jxl_layers_add.jxl   8x8 still, "Base" then "Added" at 1,1 5x5 added.
           jxl_layers_anim.jxl  20x16, three frames of 100 ms named "First",
                                "Second" (4,4 6x6) and "Third" (8,0 4x8).
           ---------------------------------------------------------------- */

static const Loader* jxl_handler(void)
{
    const Loader* l = loader_find_format(FMT_JXL);
    expect(l && loader_decoder_ready(l), "the JPEG XL handler is not wired up");
    return l;
}

/* Open `fixture` on a re-windable handle. NULL when the open failed. */
static LoaderCtx* jxl_open_fixture(const char* fixture, const Loader* l)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    if (!test_mediatype_probe_file(path, &probe)) {
        expect(false, "the probe of %s failed: %s", fixture, mediatype_error_text(&probe));
        free(path);
        return NULL;
    }
    free(path);

    LoaderOptions opts;
    opts.stream_frames = false;
    opts.app = test_app();

    ByteSource src;
    if (!source_open(&probe, &src)) {
        expect(false, "the stream of %s could not be opened: %s", fixture, util_last_error());
        mediatype_probe_fini(&probe);
        return NULL;
    }

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    memset(&info, 0, sizeof info);
    LoadStatus st = l->open(&src, &opts, NULL, NULL, &ctx, &info);
    mediatype_probe_fini(&probe);
    expect(st == LOAD_OK, "%s could not be opened: %s", fixture, util_last_error());
    return ctx;
}

/* The picture of frame `frame` of `fixture`, composited with the visibility
   `want` (NULL: every layer painted). `out_layers`/`out_count` come out holding
   the array the handler built, which the caller owns. */
static void jxl_composite(const char* fixture, int frame, const bool* want, int want_count,
                          Image* out, LayerState** out_layers, int* out_count)
{
    const Loader* l = jxl_handler();
    LoaderCtx* ctx = jxl_open_fixture(fixture, l);
    if (!ctx) return;

    LayerState* request = NULL;
    if (want && want_count > 0) {
        request = (LayerState*)heap_alloc_zero((size_t)want_count * sizeof(LayerState));
        if (!request) {
            expect(false, "out of memory for the visibility request");
            l->close(ctx);
            return;
        }
        for (int i = 0; i < want_count; ++i) request[i].visible = want[i];
    }

    FrameInfo fi;
    memset(&fi, 0, sizeof fi);
    fi.layers      = request;
    fi.layer_count = want_count;

    LayerState* reported  = NULL;
    int         reported_count = 0;

    LoadStatus st = l->first(ctx, out, true, &fi, NULL, NULL);
    if (fi.layers && fi.layers != request) {
        reported       = fi.layers;
        reported_count = fi.layer_count;
    }
    for (int i = 1; st == LOAD_OK && i <= frame; ++i) {
        fi.layers      = request;
        fi.layer_count = want_count;
        st = l->next(ctx, out, &fi, NULL, NULL);
        loader_layers_free(reported, reported_count);
        reported       = (fi.layers && fi.layers != request) ? fi.layers : NULL;
        reported_count = reported ? fi.layer_count : 0;
    }

    expect(st == LOAD_OK, "%s produced no frame %d: %s", fixture, frame, util_last_error());
    expect(fi.index == frame, "frame %d came out as %d", frame, fi.index);

    l->close(ctx);
    loader_layers_free(request, want_count);

    *out_layers = reported;
    *out_count  = reported_count;
}

/* Every pixel of `im` is what the fixture composites to with that visibility. */
static void expect_composite(const Image* im, const JxlSpec* spec, int up_to,
                             const bool* visible, const char* what)
{
    expect(im->w == spec->w && im->h == spec->h, "%s decoded to %dx%d", what, im->w, im->h);
    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            pixel_bgra want = fixture_jxl_composite(spec, up_to, visible, x, y);
            pixel_bgra got  = test_image_px(im, x, y);
            expect(got == want,
                   "%s pixel %d,%d is (%d,%d,%d,%d); the layers composite to (%d,%d,%d,%d)",
                   what, x, y,
                   pixel_bgra_getr(got), pixel_bgra_getg(got),
                   pixel_bgra_getb(got), pixel_bgra_geta(got),
                   pixel_bgra_getr(want), pixel_bgra_getg(want),
                   pixel_bgra_getb(want), pixel_bgra_geta(want));
        }
    }
}

/* -------------------------------- T37.1 every frame is a named layer */

static void t37_1_each_frame_is_a_layer_of_the_picture(void)
{
    require_fixture_jxl_layers_jxl();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    jxl_composite("jxl_layers.jxl", 0, NULL, 0, &im, &layers, &count);

    expect(count == 3, "the codestream reports %d layers", count);
    const char* want[3] = { "Bottom", "Middle", "Top" };
    for (int i = 0; i < count; ++i) {
        expect(layers && layers[i].name != NULL, "layer %d carries no name", i);
        if (layers) {
            expect(strcmp(layers[i].name, want[i]) == 0,
                   "layer %d is named \"%s\", not \"%s\"", i,
                   layers[i].name ? layers[i].name : "", want[i]);
            expect(layers[i].visible, "layer %d is reported unpainted", i);
            expect(layers[i].file_visible, "layer %d is not painted by the file", i);
        }
    }

    loader_layers_free(layers, count);
    image_fini(&im);
}

/* ---------------- T37.2 all layers on: the picture the file displays */

static void t37_2_all_layers_visible_reproduce_the_file(void)
{
    require_fixture_jxl_layers_jxl();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    jxl_composite("jxl_layers.jxl", 0, NULL, 0, &im, &layers, &count);

    const bool up[3] = { true, true, true };
    expect_composite(&im, &JXL_LAYERS_SPEC, 2, up, "the composite of every layer");

    loader_layers_free(layers, count);
    image_fini(&im);
}

/* ------------------------ T37.3 a layer left out is not painted */

static void t37_3_a_layer_left_out_leaves_the_one_below(void)
{
    require_fixture_jxl_layers_jxl();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    const bool down[3] = { true, false, true };
    jxl_composite("jxl_layers.jxl", 0, down, 3, &im, &layers, &count);

    expect_composite(&im, &JXL_LAYERS_SPEC, 2, down, "the picture with the middle layer out");
    expect(count == 3, "the handler reported %d layers", count);
    if (layers) {
        expect(!layers[1].visible, "the handler says layer 1 was painted anyway");
        expect(layers[0].visible && layers[2].visible,
               "the handler says a painted layer was left out");
    }

    loader_layers_free(layers, count);
    image_fini(&im);
}

/* ---------------- T37.4 the crop and the blend mode come from the file */

static void t37_4_a_layer_blends_inside_its_crop(void)
{
    require_fixture_jxl_layers_add_jxl();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    jxl_composite("jxl_layers_add.jxl", 0, NULL, 0, &im, &layers, &count);

    expect(count == 2, "the codestream reports %d layers", count);
    const bool up[2] = { true, true };
    expect_composite(&im, &JXL_LAYERS_ADD_SPEC, 1, up, "the added layers");

    const bool down[2] = { true, false };
    loader_layers_free(layers, count);
    layers = NULL; count = 0;
    image_fini(&im);
    image_init(&im, test_app());
    jxl_composite("jxl_layers_add.jxl", 0, down, 2, &im, &layers, &count);
    expect_composite(&im, &JXL_LAYERS_ADD_SPEC, 1, down, "the picture without the added layer");

    loader_layers_free(layers, count);
    image_fini(&im);
}

/* ---------------- T37.5 a meaningless request still reports sane layers */

static void t37_5_a_request_beyond_the_layers_is_taken_sensibly(void)
{
    require_fixture_jxl_layers_jxl();

    /* More entries than the file has frames: the extra ones are ignored. */
    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    const bool wide[5] = { true, false, true, false, false };
    jxl_composite("jxl_layers.jxl", 0, wide, 5, &im, &layers, &count);

    const bool clipped[3] = { true, false, true };
    expect_composite(&im, &JXL_LAYERS_SPEC, 2, clipped, "the picture from an oversized request");
    expect(count == 3, "the handler reported %d layers", count);
    loader_layers_free(layers, count);
    image_fini(&im);

    /* A negative count asks for nothing: every layer is painted. */
    image_init(&im, test_app());
    layers = NULL; count = 0;
    jxl_composite("jxl_layers.jxl", 0, wide, -1, &im, &layers, &count);
    const bool up[3] = { true, true, true };
    expect_composite(&im, &JXL_LAYERS_SPEC, 2, up, "the picture from a negative request");
    loader_layers_free(layers, count);
    image_fini(&im);

    /* A single-frame codestream has no layers to report. */
    require_fixture_jxl_rgb_jxl();
    image_init(&im, test_app());
    layers = NULL; count = 0;
    jxl_composite("jxl_rgb.jxl", 0, NULL, 0, &im, &layers, &count);
    expect(count == 0, "a one-frame codestream reports %d layers", count);
    expect(layers == NULL, "a one-frame codestream handed out a layer array");
    image_fini(&im);
}

/* ------------- T37.6 the visibility travels with every frame of a run */

static void t37_6_an_animation_composites_every_frame_with_the_request(void)
{
    require_fixture_jxl_layers_anim_jxl();

    const bool down[3] = { true, false, true };

    for (int frame = 0; frame < 3; ++frame) {
        Image im; image_init(&im, test_app());
        LayerState* layers = NULL;
        int count = 0;
        jxl_composite("jxl_layers_anim.jxl", frame, down, 3, &im, &layers, &count);

        expect(count == frame + 1, "frame %d reported %d layers", frame, count);
        expect_composite(&im, &JXL_LAYERS_ANIM_SPEC, frame, down,
                         "the picture of frame %d with the second layer out");

        loader_layers_free(layers, count);
        image_fini(&im);
    }
}

/* --------------- T37.7 the layer menu lists the layers of a JPEG XL */

static void t37_7_the_menu_lists_a_jpeg_xls_layers(Window* win)
{
    require_fixture_jxl_layers_jxl();
    require_fixture_jxl_rgb_jxl();

    UIMenu* m = window_menu(win);
    int header = -1;

    Frame* f = test_scene(win, "jxl_rgb.jxl", 500, 400);
    expect(media_layer_count(render_media(window_render(win))) == 0,
           "a one-frame JPEG XL reports %d layers",
           media_layer_count(render_media(window_render(win))));
    expect(!test_ui_menu_header_of(m, CMD_LAYERS, &header),
           "the menu carries a Layers entry for a JPEG XL without layers");
    test_frame_free(f);

    f = test_scene(win, "jxl_layers.jxl", 500, 400);
    Media* item = render_media(window_render(win));
    expect(media_layer_count(item) == 3, "jxl_layers.jxl reports %d layers",
           media_layer_count(item));
    expect(test_ui_menu_header_of(m, CMD_LAYERS, &header), "the Layers entry is missing");
    expect(test_ui_menu_submenu_count(m, header) == 3,
           "the sub-menu holds %d entries", test_ui_menu_submenu_count(m, header));
    for (int i = 0; i < 3; ++i) {
        const char* text = test_ui_menu_item_text_at(m, header, i);
        expect(strcmp(text, JXL_LAYERS[i].name) == 0,
               "layer %d is lettered \"%s\", not \"%s\"", i, text, JXL_LAYERS[i].name);
        expect(test_ui_menu_item_icon_at(m, header, i) == CMD_ICON_LAYER_ON,
               "a painted layer carries glyph %d", test_ui_menu_item_icon_at(m, header, i));
        expect(media_layer_visible(item, i), "layer %d reads hidden", i);
    }
    test_frame_free(f);
}

/* ----------------------- T37.8 a click recomposes the picture */

static void t37_8_a_layer_click_composites_a_jpeg_xl(Window* win)
{
    require_fixture_jxl_layers_jxl();

    Frame* f = test_scene(win, "jxl_layers.jxl", 500, 400);
    Render* r = window_render(win);
    Media* item = render_media(r);
    LoaderThread* loader = media_loader(item);
    UIMenu* m = window_menu(win);

    int header = -1;
    expect(test_ui_menu_header_of(m, CMD_LAYERS, &header), "the Layers entry is missing");
    expect(test_ui_menu_invoke_at(m, header, 1), "the layer entry could not be invoked");
    expect(test_loader_wait_recomposed(loader, 2000), "the recompose never came to rest");
    render_apply_stages(r);

    Media* after = render_media(r);
    expect(after == item, "the layer change rebuilt the item");
    expect(!media_layer_visible(after, 1), "layer 1 still reads visible");

    const bool down[3] = { true, false, true };
    const Image* shown = test_media_image(after);
    expect(shown != NULL && image_is_valid(shown), "the recomposed picture has no pixels");
    if (shown) expect_composite(shown, &JXL_LAYERS_SPEC, 2, down, "the picture after the click");

    test_frame_free(f);
}

/* ------------ T37.9 an animation on screen keeps its chosen visibility */

static void t37_9_an_animation_keeps_its_layers_as_frames_advance(Window* win)
{
    require_fixture_jxl_layers_anim_jxl();

    Frame* f = test_scene(win, "jxl_layers_anim.jxl", 500, 400);
    Render* r = window_render(win);
    Media* item = render_media(r);
    Anim* anim = media_anim(item);
    expect(anim != NULL, "jxl_layers_anim.jxl has no playback object");

    expect(test_anim_wait_quiet(anim, 2000), "the animation never came to rest");

    /* The run names every frame it has walked: as the pump reaches frame 2 the
       item carries three layers. */
    anim_set_playing(anim, false);
    anim_seek(anim, 2);
    expect(test_anim_wait_quiet(anim, 2000), "the seek never came to rest");
    expect(media_layer_count(item) == 3, "the run reported %d layers",
           media_layer_count(item));
    for (int i = 0; i < 3; ++i) {
        const char* name = media_layer_name(item, i);
        expect(name && strcmp(name, JXL_LAYERS_ANIM[i].name) == 0,
               "layer %d is named \"%s\"", i, name ? name : "");
    }

    const bool down[3] = { true, false, true };
    expect(media_toggle_layer(item, 1), "layer 1 could not be flipped");
    render_recompose(r);
    expect(test_anim_wait_quiet(anim, 2000), "the recompose never came to rest");
    render_apply_stages(r);

    const Image* shown = test_media_image(render_media(r));
    expect(shown != NULL && image_is_valid(shown), "the recomposed frame has no pixels");
    if (shown) expect_composite(shown, &JXL_LAYERS_ANIM_SPEC, 2, down,
                                "frame 2 with the second layer out");

    /* The same visibility holds as the run advances to another frame. */
    anim_seek(anim, 1);
    expect(test_anim_wait_quiet(anim, 2000), "the step never came to rest");
    render_apply_stages(r);
    shown = test_media_image(render_media(r));
    if (shown) expect_composite(shown, &JXL_LAYERS_ANIM_SPEC, 1, down,
                                "frame 1 with the second layer out");

    test_frame_free(f);
}

/* ---------------- T37.10 the band's layer button lists the frames of a run */

static void t37_10_the_band_button_lists_the_frames_of_a_run(Window* win)
{
    require_fixture_jxl_layers_anim_jxl();

    config_set(window_config(win), "control-bar-visibility", "always");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    Frame* f = test_scene(win, "jxl_layers_anim.jxl", 700, 500);
    LayerMenu* list = window_layer_menu(win);
    Render* r = window_render(win);
    Media* item = render_media(r);
    Anim* anim = media_anim(item);

    anim_set_playing(anim, false);
    anim_seek(anim, 2);
    expect(test_anim_wait_quiet(anim, 2000), "the run never came to rest");

    int bx = 0, by = 0, bw = 0, bh = 0;
    expect(ui_bar_control_box(window_bar(win), SLOT_LAYERS, &bx, &by, &bw, &bh),
           "the band carries no layer button for an animation with layers");
    test_ui_bar_press(window_bar(win), SLOT_LAYERS, bx + bw / 2, by + bh / 2);
    test_input_pump(win);
    expect(layer_menu_is_open(list), "the press did not open the layer list");
    expect(test_layer_menu_entry_count(list) == 3,
           "the list of a running animation holds %d entries",
           test_layer_menu_entry_count(list));
    for (int i = 0; i < 3; ++i) {
        expect(strcmp(test_layer_menu_entry_text(list, i), JXL_LAYERS_ANIM[i].name) == 0,
               "entry %d reads \"%s\"", i, test_layer_menu_entry_text(list, i));
        expect(test_layer_menu_entry_icon(list, i) == CMD_ICON_LAYER_ON,
               "entry %d carries glyph %d", i, test_layer_menu_entry_icon(list, i));
    }
    layer_menu_close(list);

    expect(media_toggle_layer(item, 1), "layer 1 could not be flipped");
    render_recompose(r);
    expect(test_anim_wait_quiet(anim, 2000), "the recompose never came to rest");
    render_apply_stages(r);

    const bool down[3] = { true, false, true };
    const Image* shown = test_media_image(render_media(r));
    if (shown) expect_composite(shown, &JXL_LAYERS_ANIM_SPEC, 2, down,
                                "the frame the band flip composed");

    test_frame_free(f);
}

const Test phase37_jxl_layer_tests[] = {
    UNIT_TEST("T37.1",  "every frame of a codestream is a named layer",        t37_1_each_frame_is_a_layer_of_the_picture),
    UNIT_TEST("T37.2",  "all layers painted give the picture the file shows",  t37_2_all_layers_visible_reproduce_the_file),
    UNIT_TEST("T37.3",  "a layer left out leaves the one below it",            t37_3_a_layer_left_out_leaves_the_one_below),
    UNIT_TEST("T37.4",  "a layer blends only inside its crop",                 t37_4_a_layer_blends_inside_its_crop),
    UNIT_TEST("T37.5",  "a request past the last layer is taken sensibly",     t37_5_a_request_beyond_the_layers_is_taken_sensibly),
    UNIT_TEST("T37.6",  "an animation composites every frame with the request",t37_6_an_animation_composites_every_frame_with_the_request),
    INTEGRATION_TEST("T37.7", "the layer menu lists a JPEG XL's layers",       t37_7_the_menu_lists_a_jpeg_xls_layers),
    INTEGRATION_TEST("T37.8", "a layer click recomposes a JPEG XL",            t37_8_a_layer_click_composites_a_jpeg_xl),
    INTEGRATION_TEST("T37.9", "an animation keeps its layers while frames advance", t37_9_an_animation_keeps_its_layers_as_frames_advance),
    INTEGRATION_TEST("T37.10", "the band button lists the frames of a run",     t37_10_the_band_button_lists_the_frames_of_a_run),
    TEST_TABLE_END,
};
