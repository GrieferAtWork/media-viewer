#include "../definc.h"

#include "test_phase35_layers.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_pdn.h"

#include <stdio.h>
#include <string.h>

#include "../image.h"
#include "../loader.h"
#include "../media.h"
#include "../mediatype.h"
#include "../menu_layout.h"
#include "../icon_ids.h"
#include "../render.h"
#include "../split.h"
#include "../ui_menu.h"
#include "../util.h"
#include "../vieworder.h"
#include "../window.h"

/* --------------------------------------------------------------------------
 * Phase 35 (layer selection): FrameInfo carries the visibility the caller
 * wants and the layers the reader composited; the right-click menu lists them
 * and flipping one recomposes the picture from the context the decode left open.

 *         pdn_names.pdn      8x6, three layers: "Bottom", an unnamed one, "Top".
 *         pdn_two.pdn        12x9, two layers, the top one multiplies.
 *         pdn_invisible.pdn  8x6, the top layer hidden by the file.
 *         seed64.png         media with no layers at all.
 *         ---------------------------------------------------------------- */

static const Loader* pdn_handler(void)
{
    const Loader* l = loader_find_format(FMT_PDN);
    expect(l && loader_decoder_ready(l), "the pdn handler is not wired up");
    return l;
}

/* The first frame of `fixture`, composed with the visibility `want` asks for
 * (NULL: the file's own). *out_count receives the layers the reader reports and
 * the returned array - the reader's own - belongs to the caller. */
static LayerState* pdn_first_layers(const char* fixture, Image* out,
                                    const bool* want, int want_count, int* out_count)
{
    const Loader* l = pdn_handler();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;

    *out_count = 0;

    char* path = fixture_path(fixture);
    MediaProbe probe;
    if (!test_mediatype_probe_file(path, &probe)) {
        expect(false, "the probe of %s failed: %s", fixture, mediatype_error_text(&probe));
        free(path);
        return NULL;
    }
    memset(&info, 0, sizeof info);

    LoaderOptions opts;
    opts.stream_frames = false;
    opts.app = test_app();

    ByteSource src;
    if (!source_open(&probe, &src)) {
        expect(false, "the stream of %s could not be opened: %s", fixture, util_last_error());
        mediatype_probe_fini(&probe);
        free(path);
        return NULL;
    }
    free(path);

    if (l->open(&src, &opts, NULL, NULL, &ctx, &info) != LOAD_OK) {
        expect(false, "%s could not be opened: %s", fixture, util_last_error());
        mediatype_probe_fini(&probe);
        return NULL;
    }
    mediatype_probe_fini(&probe);

    if (l->load(ctx, NULL, NULL, NULL, NULL) != LOAD_OK) {
        expect(false, "%s has no layers to read: %s", fixture, util_last_error());
        l->close(ctx);
        return NULL;
    }

    LayerState* request = NULL;
    if (want && want_count > 0) {
        request = (LayerState*)calloc((size_t)want_count, sizeof(LayerState));
        if (!request) { expect(false, "out of memory for the visibility request"); l->close(ctx); return NULL; }
        for (int i = 0; i < want_count; ++i) request[i].visible = want[i];
    }

    FrameInfo fi;
    memset(&fi, 0, sizeof fi);
    fi.layers      = request;
    fi.layer_count = want_count;

    LoadStatus st = l->first(ctx, out, true, &fi, NULL, NULL);
    l->close(ctx);
    loader_layers_free(request, want_count);

    expect(st == LOAD_OK, "%s produced no frame: %s", fixture, util_last_error());
    *out_count = fi.layer_count;
    return fi.layers;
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

/* ---------------------------------------------------- T35.1 the reader names its layers */

static void t35_1_the_reader_names_its_layers(void)
{
    require_fixture_pdn_names();
    require_fixture_pdn_invisible();
    require_fixture_pdn_one();

    Image im;
    image_init(&im, test_app());

    int n = 0;
    LayerState* ls = pdn_first_layers("pdn_names.pdn", &im, NULL, 0, &n);
    expect(n == 3, "pdn_names.pdn reports %d layers", n);
    if (ls && n == 3) {
        expect(ls[0].name && strcmp(ls[0].name, "Bottom") == 0,
               "layer 0 is named \"%s\"", ls[0].name ? ls[0].name : "");
        expect(ls[1].name == NULL, "the nameless layer reports \"%s\"", ls[1].name);
        expect(ls[2].name && strcmp(ls[2].name, "Top") == 0,
               "layer 2 is named \"%s\"", ls[2].name ? ls[2].name : "");
        for (int i = 0; i < n; ++i)
            expect(ls[i].visible, "layer %d is not painted by the file", i);
    }
    loader_layers_free(ls, n);

    ls = pdn_first_layers("pdn_invisible.pdn", &im, NULL, 0, &n);
    expect(n == 2, "pdn_invisible.pdn reports %d layers", n);
    if (ls && n == 2) {
        expect(ls[0].visible && !ls[1].visible, "the hidden layer reports visibility %d",
               ls[1].visible ? 1 : 0);
    }
    loader_layers_free(ls, n);

    ls = pdn_first_layers("pdn_one.pdn", &im, NULL, 0, &n);
    expect(n == 1, "pdn_one.pdn reports %d layers", n);
    loader_layers_free(ls, n);

    image_fini(&im);
}

/* --------------------------------- T35.2 the picture follows the requested visibility */

static void t35_2_a_requested_visibility_is_composited(void)
{
    require_fixture_pdn_two();

    const bool both[2] = { true,  true  };
    const bool top[2]  = { false, true  };
    const bool down[2] = { true,  false };

    Image im;
    image_init(&im, test_app());

    int n = 0;
    LayerState* ls = pdn_first_layers("pdn_two.pdn", &im, both, 2, &n);
    expect_composite(&im, PDN_TWO, both, "both layers painted");
    expect(n == 2 && ls && ls[0].visible && ls[1].visible, "the reader reports both layers painted");
    loader_layers_free(ls, n);

    ls = pdn_first_layers("pdn_two.pdn", &im, top, 2, &n);
    expect_composite(&im, PDN_TWO, top, "the bottom layer hidden");
    expect(n == 2 && ls && !ls[0].visible && ls[1].visible, "the reader reports %d/%d painted",
           ls ? ls[0].visible : 0, ls ? ls[1].visible : 0);
    loader_layers_free(ls, n);

    ls = pdn_first_layers("pdn_two.pdn", &im, down, 2, &n);
    expect_composite(&im, PDN_TWO, down, "the top layer hidden");
    loader_layers_free(ls, n);

    image_fini(&im);
}

/* ------------------------------------------- T35.3 a meaningless request is dropped */

static void t35_3_a_meaningless_request_still_decodes(void)
{
    require_fixture_pdn_names();

    Image im;
    image_init(&im, test_app());

    /* More entries than the document has layers: the extra ones are ignored. */
    bool wide[6] = { true, false, true, true, true, true };
    int n = 0;
    LayerState* ls = pdn_first_layers("pdn_names.pdn", &im, wide, 6, &n);
    expect(n == 3, "the reader reported %d layers for a three-layer document", n);
    if (ls && n == 3) {
        expect(ls[0].visible && !ls[1].visible && ls[2].visible,
               "the request was applied as %d,%d,%d", ls[0].visible, ls[1].visible, ls[2].visible);
    }
    loader_layers_free(ls, n);

    const bool shown[3] = { true, false, true };
    expect_composite(&im, PDN_NAMES, shown, "the request past the last layer");

    /* A request shorter than the layer list: the layers it does not mention keep
     * the visibility the file gives them. */
    ls = pdn_first_layers("pdn_names.pdn", &im, wide, 1, &n);
    expect(n == 3, "the short request reported %d layers", n);
    if (ls && n == 3) {
        expect(ls[0].visible && ls[1].visible && ls[2].visible,
               "layers beyond the request read %d,%d,%d",
               ls[0].visible, ls[1].visible, ls[2].visible);
    }
    loader_layers_free(ls, n);

    /* A count that means nothing at all. */
    ls = pdn_first_layers("pdn_names.pdn", &im, wide, -4, &n);
    expect(n == 3, "the nonsense count reported %d layers", n);
    loader_layers_free(ls, n);

    image_fini(&im);
}

/* --------------------------------------------- T35.4 media without layers reports none */

static void t35_4_media_without_layers_reports_none(void)
{
    require_fixture_seed8_ppm();

    const Loader* l = loader_find_format(FMT_PPM);
    expect(l && loader_decoder_ready(l), "the ppm handler is not wired up");

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    memset(&info, 0, sizeof info);

    char* path = fixture_path("seed8.ppm");
    MediaProbe probe;
    if (!test_mediatype_probe_file(path, &probe)) {
        expect(false, "the probe of seed8.ppm failed: %s", mediatype_error_text(&probe));
        free(path);
        return;
    }
    free(path);

    LoaderOptions opts;
    opts.stream_frames = false;
    opts.app = test_app();

    ByteSource src;
    if (!source_open(&probe, &src)) {
        expect(false, "the stream of seed8.ppm could not be opened: %s", util_last_error());
        mediatype_probe_fini(&probe);
        return;
    }
    mediatype_probe_fini(&probe);

    if (l->open(&src, &opts, NULL, NULL, &ctx, &info) != LOAD_OK) {
        expect(false, "seed8.ppm could not be opened: %s", util_last_error());
        return;
    }

    /* A request is handed to every reader; one without layers leaves it alone. */
    LayerState request[3];
    memset(request, 0, sizeof request);
    request[0].visible = true;
    request[2].visible = true;

    FrameInfo fi;
    memset(&fi, 0, sizeof fi);
    fi.layers      = request;
    fi.layer_count = 3;

    Image im;
    image_init(&im, test_app());
    expect(l->first(ctx, &im, true, &fi, NULL, NULL) == LOAD_OK,
           "seed8.ppm produced no frame: %s", util_last_error());
    expect(fi.layers == request, "a reader without layers replaced the request array");
    expect(fi.layer_count == 3, "a reader without layers reported %d layers", fi.layer_count);
    l->close(ctx);
    image_fini(&im);
}

/* ------------------------------------------------- T35.5 the entry follows the media */

static void t35_5_the_layers_entry_appears_with_layers(Window* win)
{
    require_fixture_pdn_two();
    require_fixture_seed64_png();

    UIMenu* m = window_menu(win);

    Frame* f = test_scene(win, "seed64.png", 500, 400);
    expect(media_layer_count(render_media(window_render(win))) == 0,
           "a PNG reports %d layers", media_layer_count(render_media(window_render(win))));
    int header = -1;
    expect(!test_ui_menu_header_of(m, CMD_LAYERS, &header),
           "the menu carries a Layers entry for a media with no layers");
    test_frame_free(f);

    f = test_scene(win, "pdn_two.pdn", 500, 400);
    expect(media_layer_count(render_media(window_render(win))) == 2,
           "pdn_two.pdn reports %d layers", media_layer_count(render_media(window_render(win))));
    expect(test_ui_menu_header_of(m, CMD_LAYERS, &header), "the Layers entry is missing");
    expect(header >= 0, "the Layers header is at %d", header);
    expect(strcmp(test_ui_menu_item_text(m, header), "Layers") == 0,
           "the entry reads \"%s\"", test_ui_menu_item_text(m, header));
    expect(test_ui_menu_item_icon_at(m, -1, header) == CMD_ICON_LAYERS,
           "the Layers entry carries glyph %d", test_ui_menu_item_icon_at(m, -1, header));
    expect(test_ui_menu_item_has_submenu(m, header), "the Layers entry has no sub-menu");
    expect(test_ui_menu_submenu_count(m, header) == 2,
           "the sub-menu holds %d entries", test_ui_menu_submenu_count(m, header));
    expect(test_ui_menu_item_enabled_at(m, header, 0), "a layer entry is greyed");

    test_frame_free(f);
}

/* ----------------------------------------- T35.6 each layer is named and marked */

static void t35_6_the_sub_menu_names_and_marks_every_layer(Window* win)
{
    require_fixture_pdn_names();
    require_fixture_pdn_invisible();

    UIMenu* m = window_menu(win);
    int header = -1;

    Frame* f = test_scene(win, "pdn_names.pdn", 500, 400);
    Media* item = render_media(window_render(win));

    expect(test_ui_menu_header_of(m, CMD_LAYERS, &header), "the Layers entry is missing");
    expect(test_ui_menu_submenu_count(m, header) == 3,
           "the sub-menu holds %d entries", test_ui_menu_submenu_count(m, header));

    const char* want[3] = { "Bottom", "Layer 2", "Top" };
    for (int i = 0; i < 3; ++i) {
        const char* text = test_ui_menu_item_text_at(m, header, i);
        expect(strcmp(text, want[i]) == 0, "layer %d is lettered \"%s\", not \"%s\"",
               i, text, want[i]);
        expect(test_ui_menu_item_icon_at(m, header, i) == CMD_ICON_LAYER_ON,
               "a painted layer carries glyph %d", test_ui_menu_item_icon_at(m, header, i));
        expect(media_layer_visible(item, i), "layer %d reads hidden", i);
    }
    test_frame_free(f);

    /* The file's own visibility: a hidden layer gets no glyph at all. */
    f = test_scene(win, "pdn_invisible.pdn", 500, 400);
    item = render_media(window_render(win));
    expect(test_ui_menu_header_of(m, CMD_LAYERS, &header), "the Layers entry is missing");
    expect(test_ui_menu_submenu_count(m, header) == 2,
           "the sub-menu holds %d entries", test_ui_menu_submenu_count(m, header));
    expect(strcmp(test_ui_menu_item_text_at(m, header, 0), "Layer 1") == 0,
           "the first layer is lettered \"%s\"", test_ui_menu_item_text_at(m, header, 0));
    expect(test_ui_menu_item_icon_at(m, header, 0) == CMD_ICON_LAYER_ON,
           "the painted layer carries glyph %d", test_ui_menu_item_icon_at(m, header, 0));
    expect(test_ui_menu_item_icon_at(m, header, 1) == 0,
           "the hidden layer carries glyph %d", test_ui_menu_item_icon_at(m, header, 1));
    expect(!media_layer_visible(item, 1), "the hidden layer reads painted");

    test_frame_free(f);
}

/* --------------------------------------- T35.7 a click composites the layer out */

static void t35_7_a_layer_click_composites_the_layer_out(Window* win)
{
    require_fixture_pdn_names();

    Frame* f = test_scene(win, "pdn_names.pdn", 500, 400);
    Render* r = window_render(win);
    Media* item = render_media(r);
    LoaderThread* loader = media_loader(item);
    UIMenu* m = window_menu(win);

    int header = -1;
    expect(test_ui_menu_header_of(m, CMD_LAYERS, &header), "the Layers entry is missing");
    expect(media_layer_visible(item, 1), "the middle layer starts hidden");

    LoaderCtx* ctx_before = test_loader_layer_ctx(loader);
    expect(ctx_before != NULL, "a layered picture has no open decode context");

    expect(test_ui_menu_invoke_at(m, header, 1), "the layer entry could not be invoked");
    expect(test_loader_wait_recomposed(loader, 2000), "the recompose never came to rest");
    render_apply_stages(r);
    ui_invalidate(r);

    Media* after = render_media(r);
    expect(after == item, "the layer change rebuilt the item");
    expect(test_loader_layer_ctx(loader) == ctx_before, "the recompose opened a new context");
    expect(!media_layer_visible(after, 1), "layer 1 still reads visible");
    expect(media_layer_count(after) == 3, "the recomposed item reports %d layers",
           media_layer_count(after));
    expect(media_layer_name(after, 1) == NULL, "layer 1 is named \"%s\"",
           media_layer_name(after, 1) ? media_layer_name(after, 1) : "");

    const bool down[3] = { true, false, true };
    const Image* shown = test_media_image(after);
    expect(shown != NULL && image_is_valid(shown), "the re-composited picture has no pixels");
    if (shown) expect_composite(shown, PDN_NAMES, down, "the picture after the click");

    /* Clicking it again brings the layer back. */
    int header2 = -1;
    expect(test_ui_menu_header_of(m, CMD_LAYERS, &header2), "the Layers entry is gone");
    expect(test_ui_menu_invoke_at(m, header2, 1), "the layer entry could not be invoked again");
    expect(test_loader_wait_recomposed(loader, 2000), "the second recompose never came to rest");
    render_apply_stages(r);
    expect(media_layer_visible(render_media(r), 1), "the second click left the layer hidden");

    test_frame_free(f);
}

/* --------------------------------------- T35.8 the choice survives a reload */

static void t35_8_a_reload_keeps_the_chosen_visibility(Window* win)
{
    require_fixture_pdn_names();

    Frame* f = test_scene(win, "pdn_names.pdn", 500, 400);
    UIMenu* m = window_menu(win);

    int header = -1;
    expect(test_ui_menu_header_of(m, CMD_LAYERS, &header), "the Layers entry is missing");
    expect(test_ui_menu_invoke_at(m, header, 0), "the layer entry could not be invoked");
    test_split_wait_loaded(render_split(window_render(win)));

    Media* after_toggle = render_media(window_render(win));
    expect(!media_layer_visible(after_toggle, 0), "the click did not hide layer 0");

    int reloads = test_input_command_exec_count(win, CMD_RELOAD);
    test_press(win, CMD_RELOAD, 1);
    expect(test_input_command_exec_count(win, CMD_RELOAD) == reloads + 1,
           "Reload ran %d commands", test_input_command_exec_count(win, CMD_RELOAD) - reloads);
    test_split_wait_loaded(render_split(window_render(win)));

    Media* reloaded = render_media(window_render(win));
    expect(media_layer_count(reloaded) == 3, "the reload reported %d layers",
           media_layer_count(reloaded));
    expect(!media_layer_visible(reloaded, 0), "the reload put layer 0 back on");
    expect(media_layer_visible(reloaded, 1), "the reload hid a layer nobody asked to hide");

    const bool down[3] = { false, true, true };
    const Image* shown = test_media_image(reloaded);
    if (shown) expect_composite(shown, PDN_NAMES, down, "the reloaded picture");

    test_frame_free(f);
}

/* -------------------------------------- T35.9 navigation puts the file back */

static void t35_9_navigation_resets_the_visibility(Window* win)
{
    require_fixture_pdn_names();
    require_fixture_pdn_two();

    char* names = fixture_path("pdn_names.pdn");
    char* other = fixture_path("pdn_two.pdn");
    Render* r = window_render(win);
    MediaSplit* pipe = render_split(r);

    test_render_load(r, names);
    test_split_wait_loaded(pipe);
    Media* first = render_media(r);
    expect(media_toggle_layer(first, 1), "layer 1 could not be flipped");

    render_reload(r);
    test_split_wait_loaded(pipe);
    Media* toggled = render_media(r);
    expect(toggled != first, "the reload did not rebuild the item");
    expect(!media_layer_visible(toggled, 1), "the reload put layer 1 back on");

    /* A different file on the pipeline: the layers start as the file describes. */
    test_render_load(r, other);
    test_split_wait_loaded(pipe);
    Media* second = render_media(r);
    printf("DBG T35.9 after other: backdrop=%d cached-1=%p cached-2=%p\n",
           test_split_has_no_backdrop(pipe), test_split_cached_side(pipe, -1),
           test_split_cached_side(pipe, -2));
    expect(media_layer_count(second) == 2, "pdn_two.pdn reports %d layers",
           media_layer_count(second));

    test_render_load(r, names);
    test_split_wait_loaded(pipe);
    Media* back = render_media(r);
    /* The object the cursor left was destroyed with its pane: its address can be
     * handed to the next media object, so the pane is compared with the unit's own
     * side rather than with the address of an object that no longer exists. */
    expect(back == split_side_a(pipe), "the pane shows the media of the unit it left behind");
    expect(media_layer_count(back) == 3, "the visited file reports %d layers",
           media_layer_count(back));
    expect(media_layer_visible(back, 1), "navigation left layer 1 hidden");

    const bool up[3] = { true, true, true };
    const Image* shown = test_media_image(back);
    if (shown) expect_composite(shown, PDN_NAMES, up, "the picture navigation brought back");

    free(names);
    free(other);
}

/* --------------------------------- T35.10 the recompose re-uses the open context */

static void t35_10_the_recompose_reuses_the_open_context(Window* win)
{
    require_fixture_pdn_names();

    Frame* f = test_scene(win, "pdn_names.pdn", 500, 400);
    Render* r = window_render(win);
    Media* item = render_media(r);
    LoaderThread* loader = media_loader(item);

    LoaderCtx* before = test_loader_layer_ctx(loader);
    expect(before != NULL, "the layered picture holds no open context");

    expect(media_toggle_layer(item, 2), "layer 2 could not be flipped");
    render_recompose(r);
    expect(test_loader_wait_recomposed(loader, 2000), "the recompose never came to rest");
    render_apply_stages(r);

    expect(render_media(r) == item, "the flip put a new item on the pipeline");
    expect(test_loader_layer_ctx(loader) == before, "the recompose opened a new context");
    expect(test_loader_status(loader) == LOADER_LOADED, "the recompose left the loader at %d",
           (int)test_loader_status(loader));

    const bool down[3] = { true, true, false };
    const Image* shown = test_media_image(item);
    expect(shown != NULL && image_is_valid(shown), "the recomposed picture has no pixels");
    if (shown) expect_composite(shown, PDN_NAMES, down, "the recomposed picture");

    test_frame_free(f);
}

/* ------------------------- T35.11 the recompose runs on a loader worker thread */

static void t35_11_the_recompose_runs_on_a_loader_worker(Window* win)
{
    require_fixture_pdn_names();

    Frame* f = test_scene(win, "pdn_names.pdn", 500, 400);
    Render* r = window_render(win);
    LoaderThread* loader = media_loader(render_media(r));

    expect(media_toggle_layer(render_media(r), 0), "layer 0 could not be flipped");
    render_recompose(r);
    expect(test_loader_wait_recomposed(loader, 2000), "the recompose never came to rest");

    DWORD ran = test_loader_recompose_thread(loader);
    expect(ran != 0, "no thread ran the recompose");
    expect(ran != GetCurrentThreadId(), "the recompose ran on the calling thread (%lu)",
           GetCurrentThreadId());

    test_frame_free(f);
}

/* --------------------------- T35.12 a resting layered still holds no worker */

static void t35_12_a_resting_layered_still_holds_no_worker(Window* win)
{
    require_fixture_pdn_names();

    Frame* f = test_scene(win, "pdn_names.pdn", 500, 400);
    Render* r = window_render(win);
    LoaderThread* loader = media_loader(render_media(r));

    expect(test_loader_wait_terminal(loader, 2000), "the decode never came to rest");
    expect(!loader_holds_worker(loader), "the layered still keeps a worker after its decode");

    expect(media_toggle_layer(render_media(r), 1), "layer 1 could not be flipped");
    render_recompose(r);
    expect(test_loader_wait_recomposed(loader, 2000), "the recompose never came to rest");
    expect(!loader_holds_worker(loader), "the recompose left its worker claimed");

    test_frame_free(f);
}

/* -------------------------------- T35.13 a preloaded layered file is read once */

static void t35_13_a_preloaded_layered_file_is_decoded_once(Window* win)
{
    require_fixture_pdn_names();
    require_fixture_seed64_png();

    Config* cfg = app_config(test_app());
    test_config_set_int(cfg, "preload-prev-count", 0);
    test_config_set_int(cfg, "preload-next-count", 1);
    test_config_set_int(cfg, "preload-threads", 2);

    char* start   = fixture_path("seed64.png");
    char* layered = fixture_path("pdn_names.pdn");
    const char* order[2] = { start, layered };

    Render* r = window_render(win);
    MediaSplit* pipe = render_split(r);

    window_set_size(win, 600, 400);
    vo_seed(window_view_order(win), order, 2, start);
    render_show(r, start);
    expect(test_render_wait_idle(r, 2000), "the first unit never came to rest");
    test_split_wait_loaded(pipe);
    expect(test_split_wait_cached(pipe, 4000), "the neighbour's decode never came to rest");

    Media* cached = test_split_cached_side(pipe, 1);
    expect(cached != NULL, "the layered neighbour was not preloaded");
    LoaderThread* loader = media_loader(cached);
    LoaderCtx* ctx = test_loader_layer_ctx(loader);
    expect(ctx != NULL, "the preloaded layered picture holds no open context");

    render_go_next(r);
    expect(render_media(r) == cached, "stepping onto the cached file decoded it again");
    expect(test_loader_layer_ctx(loader) == ctx, "the adopted picture opened a new context");
    render_apply_stages(r);

    const bool up[3] = { true, true, true };
    const Image* shown = test_media_image(cached);
    if (shown) expect_composite(shown, PDN_NAMES, up, "the preloaded picture");

    free(start);
    free(layered);
}

/* ------------------------- T35.14 a revisited item reads the file's visibility */

static void t35_14_a_revisited_item_puts_the_visibility_back(Window* win)
{
    require_fixture_pdn_names();
    require_fixture_seed64_png();

    Config* cfg = app_config(test_app());
    test_config_set_int(cfg, "preload-prev-count", 1);
    test_config_set_int(cfg, "preload-next-count", 1);
    test_config_set_int(cfg, "preload-threads", 2);

    char* layered = fixture_path("pdn_names.pdn");
    char* other   = fixture_path("seed64.png");
    const char* order[2] = { layered, other };

    Render* r = window_render(win);
    MediaSplit* pipe = render_split(r);

    window_set_size(win, 600, 400);
    vo_seed(window_view_order(win), order, 2, layered);
    render_show(r, layered);
    test_split_wait_loaded(pipe);

    Media* item = render_media(r);
    LoaderThread* loader = media_loader(item);
    expect(media_toggle_layer(item, 1), "layer 1 could not be flipped");
    render_recompose(r);
    expect(test_loader_wait_recomposed(loader, 2000), "the recompose never came to rest");
    render_apply_stages(r);
    expect(!media_layer_visible(item, 1), "the flip left layer 1 painted");

    render_go_next(r);
    test_split_wait_loaded(pipe);

    render_go_prev(r);
    expect(render_media(r) == item, "stepping back decoded the file again");
    expect(test_loader_wait_recomposed(loader, 2000), "the revisit recompose never came to rest");
    render_apply_stages(r);

    expect(media_layer_visible(item, 1), "the revisit left layer 1 hidden");
    const bool up[3] = { true, true, true };
    const Image* shown = test_media_image(item);
    if (shown) expect_composite(shown, PDN_NAMES, up, "the picture the revisit brought back");

    free(layered);
    free(other);
}

/* ------------------- T35.15 a back-and-forth step recomposes nothing */

static void t35_15_a_back_and_forth_step_recomposes_nothing(Window* win)
{
    require_fixture_pdn_names();
    require_fixture_pdn_two();
    require_fixture_seed64_png();

    Config* cfg = app_config(test_app());
    test_config_set_int(cfg, "preload-prev-count", 2);
    test_config_set_int(cfg, "preload-next-count", 2);
    test_config_set_int(cfg, "preload-threads", 3);

    char* left   = fixture_path("pdn_two.pdn");
    char* middle = fixture_path("pdn_names.pdn");
    char* right  = fixture_path("seed64.png");
    const char* order[3] = { left, middle, right };

    Render* r = window_render(win);
    MediaSplit* pipe = render_split(r);

    window_set_size(win, 600, 400);
    vo_seed(window_view_order(win), order, 3, middle);
    render_show(r, middle);
    expect(test_render_wait_idle(r, 2000), "the first unit never came to rest");
    test_split_wait_loaded(pipe);
    expect(test_split_wait_cached(pipe, 4000), "the neighbours' decodes never came to rest");

    Media* layered = render_media(r);
    LoaderThread* loader = media_loader(layered);
    expect(media_layer_count(layered) == 3, "the item under the cursor reports %d layers",
           media_layer_count(layered));

    /* right, then straight back onto the layered item */
    render_go_next(r);
    test_split_wait_loaded(pipe);
    render_go_prev(r);
    expect(render_media(r) == layered, "stepping back decoded the file again");
    render_apply_stages(r);
    expect(test_loader_recompose_thread(loader) == 0,
           "the step back recomposed a picture nobody changed");

    /* left, then straight back the other way */
    render_go_prev(r);
    test_split_wait_loaded(pipe);
    render_go_next(r);
    expect(render_media(r) == layered, "the second step back decoded the file again");
    render_apply_stages(r);
    expect(test_loader_recompose_thread(loader) == 0,
           "the second step back recomposed a picture nobody changed");

    const bool up[3] = { true, true, true };
    const Image* shown = test_media_image(layered);
    if (shown) expect_composite(shown, PDN_NAMES, up, "the picture the back and forth left");

    free(left);
    free(middle);
    free(right);
}

const Test phase35_layer_tests[] = {
    UNIT_TEST("T35.1",  "the reader names its layers",               t35_1_the_reader_names_its_layers),
    UNIT_TEST("T35.2",  "a requested visibility is composited",      t35_2_a_requested_visibility_is_composited),
    UNIT_TEST("T35.3",  "a meaningless request is dropped",          t35_3_a_meaningless_request_still_decodes),
    UNIT_TEST("T35.4",  "media without layers reports none",         t35_4_media_without_layers_reports_none),
    INTEGRATION_TEST("T35.5", "the Layers entry appears with the media that has layers", t35_5_the_layers_entry_appears_with_layers),
    INTEGRATION_TEST("T35.6", "the sub-menu names and marks every layer",                t35_6_the_sub_menu_names_and_marks_every_layer),
    INTEGRATION_TEST("T35.7", "a layer click composites the layer out",                  t35_7_a_layer_click_composites_the_layer_out),
    INTEGRATION_TEST("T35.8", "a reload keeps the chosen visibility",                    t35_8_a_reload_keeps_the_chosen_visibility),
    INTEGRATION_TEST("T35.9", "navigation puts the file's visibility back",              t35_9_navigation_resets_the_visibility),
    INTEGRATION_TEST("T35.10", "the recompose re-uses the open context",                 t35_10_the_recompose_reuses_the_open_context),
    INTEGRATION_TEST("T35.11", "the recompose runs on a loader worker",                  t35_11_the_recompose_runs_on_a_loader_worker),
    INTEGRATION_TEST("T35.12", "a resting layered still holds no worker",                t35_12_a_resting_layered_still_holds_no_worker),
    INTEGRATION_TEST("T35.13", "a preloaded layered file is decoded once",               t35_13_a_preloaded_layered_file_is_decoded_once),
    INTEGRATION_TEST("T35.14", "a revisited item reads the file's visibility",           t35_14_a_revisited_item_puts_the_visibility_back),
    INTEGRATION_TEST("T35.15", "a back and forth step recomposes nothing",               t35_15_a_back_and_forth_step_recomposes_nothing),
    TEST_TABLE_END,
};
