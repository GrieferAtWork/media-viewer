#include "../definc.h"

#include "test_phase34_pdn.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_pdn.h"

#include <stdio.h>
#include <string.h>

#include "../image.h"
#include "../loader.h"
#include "../media.h"
#include "../mediatype.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../util.h"
#include "../window.h"

/* --------------------------------------------------------------------------
   Phase 34 (Paint.NET): the pdn reader - the "PDN3" magic and its XML header,
   the object graph naming the document and its layers, the chunked surface
   streams, the blend ops, opacity, hidden layers and the header preview.

          pdn_one.pdn        10x8, one layer, 32-byte gzip chunks, a 4x4 preview.
          pdn_two.pdn        12x9, two layers: the top one multiplies.
          pdn_blend.pdn      8x6, fourteen layers, one per blend op.
          pdn_blendname.pdn  8x6, the blend op named by its class.
          pdn_alpha.pdn      8x6, one layer whose pixels all carry alpha 128.
          pdn_invisible.pdn  8x6, the top layer hidden.
          pdn_opacity.pdn    8x6, the top layer at 100/255.
          pdn_raw.pdn        8x6, one layer stored uncompressed in 8-byte chunks.
          pdn_order.pdn      8x6, chunks with descending indices.
          pdn_stride.pdn     8x6, rows padded to 40 bytes.
          pdn_clip.pdn       10x8, a 6x4 layer under a layer bigger than the document.
          pdn_no_thumb.pdn   a header without a preview.
          pdn_bad_thumb.pdn  a preview whose base64 decodes to three bytes.
          pdn_bad_*_.pdn     documents that refuse themselves.
          pdn_cut.pdn        a document cut off inside its object graph.
          pdn_odd.bin        pdn bytes under an unknown extension.
          pdn_as_txt.txt     pdn bytes under a text extension.
          not_pdn.pdn        text under a .pdn name.
          png_as_pdn.pdn     a PNG under a pdn name.
       -------------------------------------------------------------------------- */

/* ------------------------------------------------------------- fixture helpers */

static const Loader* pdn_handler(void)
{
    const Loader* l = loader_find_format(FMT_PDN);
    expect(l && loader_decoder_ready(l), "the pdn handler is not wired up");
    return l;
}

static LoadStatus pdn_open(const char* fixture, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = pdn_handler();

    memset(info, 0, sizeof(*info));
    *ctx = NULL;

    if (!l || !test_mediatype_probe_file(path, &probe)) {
        expect(false, "the probe of %s failed: %s", fixture, mediatype_error_text(&probe));
        free(path);
        return LOAD_ERROR;
    }

    LoaderOptions opts;
    opts.stream_frames = streaming;
    opts.app = test_app();

    ByteSource src;
    if (!source_open(&probe, &src)) {
        expect(false, "the stream of %s could not be opened: %s", fixture, util_last_error());
        free(path);
        return LOAD_ERROR;
    }

    LoadStatus st = l->open(&src, &opts, cancel, cookie, ctx, info);

    mediatype_probe_fini(&probe);
    free(path);
    return st;
}

/* The composited picture of a fixture; false when the reader refused it. */
static bool pdn_picture(const char* fixture, Image* out)
{
    const Loader* l = pdn_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    FrameInfo fi;
    memset(&fi, 0, sizeof fi);

    expect(pdn_open(fixture, true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "%s could not be opened: %s", fixture, util_last_error());
    if (!ctx) return false;

    bool ok = (l->load(ctx, NULL, NULL, NULL, NULL) == LOAD_OK);
    if (!ok) expect(false, "%s has no layers to read: %s", fixture, util_last_error());

    if (ok) ok = (l->first(ctx, out, true, &fi, NULL, NULL) == LOAD_OK);
    if (!ok) expect(false, "%s produced no frame: %s", fixture, util_last_error());
    loader_layers_free(fi.layers, fi.layer_count);
    fi.layers = NULL;
    fi.layer_count = 0;

    l->close(ctx);
    return ok;
}

/* Every pixel of `im` is the value the fixture composites at (x,y). */
static void expect_pdn_pixels(const Image* im, const PdnSpec* spec, const char* what)
{
    expect(im->w == spec->w && im->h == spec->h, "%s decoded to %dx%d", what, im->w, im->h);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            pixel_bgra got  = test_image_px(im, x, y);
            pixel_bgra want = fixture_pdn_pixel(spec, x, y);

            expect(got == want,
                   "%s pixel %d,%d is (%d,%d,%d,%d); the layers composite to (%d,%d,%d,%d)",
                   what, x, y,
                   pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got), pixel_bgra_geta(got),
                   pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want), pixel_bgra_geta(want));
        }
    }
}

typedef struct CancelCounter { int calls; int stop_at; } CancelCounter;

static bool counter_cancel(void* cookie)
{
    CancelCounter* c = (CancelCounter*)cookie;
    return ++c->calls >= c->stop_at;
}

typedef struct ThumbCheck { int received; int w, h; unsigned int seed; } ThumbCheck;

static void thumb_check_seed(void* cookie, Image* thumb)
{
    ThumbCheck* t = (ThumbCheck*)cookie;
    if (!t) return;
    ++t->received;
    t->w = thumb->w;
    t->h = thumb->h;

    for (int y = 0; y < thumb->h && y < 8; ++y) {
        for (int x = 0; x < thumb->w && x < 8; ++x) {
            pixel_bgra want = fixture_expected_pixel(t->seed, x, y);
            expect(test_image_px(thumb, x, y) == want,
                   "the preview pixel %d,%d is not the seeded one", x, y);
        }
    }
    image_fini(thumb);   /* the sink owns the image it is handed */
}

/* ---------------- T34.1 .pdn names route to the reader */

static void t34_1_pdn_names_route_to_the_reader(void)
{
    const Loader* l = pdn_handler();
    expect(strcmp(l->name, "pdn reader") == 0, "the pdn handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the pdn handler's kind is %s",
           mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the pdn handler has no open/close");
    expect(l->load != NULL, "the pdn handler reads no embedded preview");
    expect(l->first != NULL, "the pdn handler has no first frame");
    expect(l->next == NULL, "a composed pdn document has a frame walk");
    expect(l->seek == NULL, "a pdn document can be addressed by frame index");
    expect(l->text == NULL, "the pdn handler reads text");
    expect(l->raster == NULL, "a pdn document is rasterized on demand");
    expect(!loader_is_animated(l), "the pdn reader reports a frame walk");

    static const char* names[] = { "pic.pdn", "PIC.PDN" };
    for (size_t i = 0; i < countof(names); ++i) {
        expect(mediatype_format_from_extension(names[i]) == FMT_PDN,
               "%s is not read as a pdn document", names[i]);
    }
    expect(mediatype_format_from_extension("pic.pdnx") == FMT_UNKNOWN, ".pdnx is a known format");

    expect(mediatype_kind_of_format(FMT_PDN) == KIND_IMAGE, "pdn is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_PDN)));
    expect(strcmp(mediatype_format_name(FMT_PDN), "pdn") == 0,
           "the format name is %s", mediatype_format_name(FMT_PDN));
}

/* ---------------- T34.2 the magic identifies the document */

static void t34_2_the_magic_identifies_the_document(void)
{
    require_fixture_pdn_one();
    require_fixture_pdn_two();
    require_fixture_pdn_odd_bin();
    require_fixture_pdn_as_txt_txt();
    require_fixture_not_pdn_pdn();
    require_fixture_png_as_pdn();
    require_fixture_pdn_bad_magic();

    static const char* names[] = { "pdn_one.pdn", "pdn_two.pdn",
                                   "pdn_odd.bin", "pdn_as_txt.txt" };

    for (int i = 0; i < (int)countof(names); ++i) {
        char* path = fixture_path(names[i]);
        MediaProbe p;
        expect(test_mediatype_probe_file(path, &p),
               "%s could not be probed: %s", names[i], mediatype_error_text(&p));
        free(path);

        expect(p.format == FMT_PDN, "%s is read as %s: %s", names[i],
               mediatype_format_name(p.format), mediatype_error_text(&p));
        expect(p.kind == KIND_IMAGE, "%s is kind %s", names[i],
               mediatype_kind_name(p.kind));
        mediatype_probe_fini(&p);
    }

    char* path = fixture_path("not_pdn.pdn");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "not_pdn.pdn could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(!p.from_header, "not_pdn.pdn's header settles its format");
    mediatype_probe_fini(&p);

    path = fixture_path("png_as_pdn.pdn");
    expect(test_mediatype_probe_file(path, &p),
           "png_as_pdn.pdn could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_PNG, "png_as_pdn.pdn is read as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);
}

/* ---------------- T34.3 open reports the document's geometry */

static void t34_3_open_reports_the_geometry(void)
{
    require_fixture_pdn_one();
    require_fixture_pdn_clip();

    static const struct { const char* name; int w, h; } cases[] = {
        { "pdn_one.pdn", 10, 8 },
        { "pdn_clip.pdn", 10, 8 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(pdn_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());
        if (!ctx) continue;

        expect(info.width == cases[i].w && info.height == cases[i].h,
               "%s reports %dx%d", cases[i].name, info.width, info.height);
        expect(info.frames == 1, "%s reports %d frames", cases[i].name, info.frames);
        expect(info.loops == 1, "%s loops %d times", cases[i].name, info.loops);

        pdn_handler()->close(ctx);
    }
}

/* ---------------- T34.4 the header preview reaches the thumbnail sink */

static void t34_4_the_header_preview_is_a_thumbnail(void)
{
    require_fixture_pdn_one();
    const Loader* l = pdn_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (pdn_open("pdn_one.pdn", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    ThumbCheck check;
    check.received = 0;
    check.w = check.h = 0;
    check.seed = 500;
    expect(l->load(ctx, thumb_check_seed, &check, NULL, NULL) == LOAD_OK,
           "the preview pass failed: %s", util_last_error());
    expect(check.received == 1, "the header preview handed over %d thumbnails", check.received);
    expect(check.w == 4 && check.h == 4, "the preview is %dx%d", check.w, check.h);

    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the preview pass left %d buffers",
           (int)(test_image_live_buffers() - baseline));
}

/* ---------------- T34.5 a header with no usable preview offers none */

static void t34_5_a_missing_preview_offers_no_thumbnail(void)
{
    require_fixture_pdn_no_thumb();
    require_fixture_pdn_bad_thumb();
    const Loader* l = pdn_handler();
    long long baseline = test_image_live_buffers();

    static const char* names[] = { "pdn_no_thumb.pdn", "pdn_bad_thumb.pdn" };
    for (int i = 0; i < (int)countof(names); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        if (pdn_open(names[i], true, NULL, NULL, &ctx, &info) != LOAD_OK) continue;

        ThumbCheck check;
        check.received = 0;
        check.w = check.h = 0;
        check.seed = 0;
        expect(l->load(ctx, thumb_check_seed, &check, NULL, NULL) == LOAD_OK,
               "the preview pass of %s failed: %s", names[i], util_last_error());
        expect(check.received == 0, "%s handed over %d thumbnails", names[i], check.received);

        l->close(ctx);
    }

    expect(test_image_live_buffers() == baseline, "the preview pass left %d buffers",
           (int)(test_image_live_buffers() - baseline));
}

/* ---------------- T34.6 a single layer decodes to its surface */

static void t34_6_a_single_layer_decodes_to_its_surface(void)
{
    require_fixture_pdn_one();
    Image im;
    image_init(&im, test_app());
    expect(pdn_picture("pdn_one.pdn", &im), "pdn_one.pdn produced no picture");
    expect_pdn_pixels(&im, &PDN_ONE, "the single-layer document");
    expect(!image_has_alpha(&im), "a layer without alpha has a translucent canvas");
    image_fini(&im);
}

/* ---------------- T34.7 layers composite bottom to top */

static void t34_7_layers_composite_bottom_to_top(void)
{
    require_fixture_pdn_two();
    Image im;
    image_init(&im, test_app());
    expect(pdn_picture("pdn_two.pdn", &im), "pdn_two.pdn produced no picture");
    expect_pdn_pixels(&im, &PDN_TWO, "the two-layer document");
    image_fini(&im);
}

/* ---------------- T34.8 every blend op composites */

static void t34_8_every_blend_op_composites(void)
{
    require_fixture_pdn_blend();
    Image im;
    image_init(&im, test_app());
    expect(pdn_picture("pdn_blend.pdn", &im), "pdn_blend.pdn produced no picture");
    expect_pdn_pixels(&im, &PDN_BLEND, "the fourteen blend ops");
    image_fini(&im);
}

/* ---------------- T34.9 a blend op named by its class */

static void t34_9_a_blend_op_named_by_its_class(void)
{
    require_fixture_pdn_blendname();
    Image im;
    image_init(&im, test_app());
    expect(pdn_picture("pdn_blendname.pdn", &im), "pdn_blendname.pdn produced no picture");
    expect_pdn_pixels(&im, &PDN_BLENDNAME, "the blend op named by its class");
    image_fini(&im);
}

/* ---------------- T34.10 opacity scales a layer */

static void t34_10_opacity_scales_a_layer(void)
{
    require_fixture_pdn_opacity();
    Image im;
    image_init(&im, test_app());
    expect(pdn_picture("pdn_opacity.pdn", &im), "pdn_opacity.pdn produced no picture");
    expect_pdn_pixels(&im, &PDN_OPACITY, "the layer at 100/255");

    /* The top layer is not opaque, so its pixels differ from the bottom one. */
    pixel_bgra bottom = fixture_expected_pixel(529, 3, 2);
    expect(test_image_px(&im, 3, 2) != bottom, "an opaque layer on top left the canvas unchanged");
    image_fini(&im);
}

/* ---------------- T34.11 a hidden layer is skipped */

static void t34_11_a_hidden_layer_is_skipped(void)
{
    require_fixture_pdn_invisible();
    Image im;
    image_init(&im, test_app());
    expect(pdn_picture("pdn_invisible.pdn", &im), "pdn_invisible.pdn produced no picture");
    expect_pdn_pixels(&im, &PDN_INVISIBLE, "the document with a hidden layer");
    image_fini(&im);
}

/* ---------------- T34.12 layers are clipped to the document */

static void t34_12_layers_are_clipped_to_the_document(void)
{
    require_fixture_pdn_clip();
    Image im;
    image_init(&im, test_app());
    expect(pdn_picture("pdn_clip.pdn", &im), "pdn_clip.pdn produced no picture");
    expect(im.w == 10 && im.h == 8, "pdn_clip.pdn decoded to %dx%d", im.w, im.h);
    expect_pdn_pixels(&im, &PDN_CLIP, "the clipped layers");

    /* Outside the 6x4 layer, the canvas holds only the layer below it. */
    pixel_bgra want = fixture_expected_pixel(535, 9, 7);
    expect(test_image_px(&im, 9, 7) == want, "pixel 9,7 is not the top layer alone");
    image_fini(&im);
}

/* ---------------- T34.13 padded stride rows are read */

static void t34_13_padded_stride_rows_are_read(void)
{
    require_fixture_pdn_stride();
    Image im;
    image_init(&im, test_app());
    expect(pdn_picture("pdn_stride.pdn", &im), "pdn_stride.pdn produced no picture");
    expect_pdn_pixels(&im, &PDN_STRIDE, "the padded rows");
    image_fini(&im);
}

/* ---------------- T34.14 raw chunks are read */

static void t34_14_raw_chunks_are_read(void)
{
    require_fixture_pdn_raw();
    Image im;
    image_init(&im, test_app());
    expect(pdn_picture("pdn_raw.pdn", &im), "pdn_raw.pdn produced no picture");
    expect_pdn_pixels(&im, &PDN_RAW, "the uncompressed chunks");
    image_fini(&im);
}

/* ---------------- T34.15 out-of-order chunks land at their index */

static void t34_15_out_of_order_chunks_land_at_their_index(void)
{
    require_fixture_pdn_order();
    Image im;
    image_init(&im, test_app());
    expect(pdn_picture("pdn_order.pdn", &im), "pdn_order.pdn produced no picture");
    expect_pdn_pixels(&im, &PDN_ORDER, "the chunks written in reverse");
    image_fini(&im);
}

/* ---------------- T34.16 an alpha-carrying layer premultiplies */

static void t34_16_an_alpha_layer_premultiplies(void)
{
    require_fixture_pdn_alpha();
    Image im;
    image_init(&im, test_app());
    expect(pdn_picture("pdn_alpha.pdn", &im), "pdn_alpha.pdn produced no picture");
    expect(image_has_alpha(&im), "a layer with alpha 128 reports no alpha");

    /* On an empty canvas the composited colour is the source times its alpha. */
    pixel_bgra src = fixture_expected_pixel(526, 2, 1);
    pixel_bgra want = fixture_pdn_pixel(&PDN_ALPHA, 2, 1);
    expect(test_image_px(&im, 2, 1) == want, "pixel 2,1 is (%d,%d,%d,%d), not the premultiplied "
           "(%d,%d,%d,%d)",
           pixel_bgra_getr(test_image_px(&im, 2, 1)), pixel_bgra_getg(test_image_px(&im, 2, 1)),
           pixel_bgra_getb(test_image_px(&im, 2, 1)), pixel_bgra_geta(test_image_px(&im, 2, 1)),
           pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want), pixel_bgra_geta(want));
    expect(pixel_bgra_geta(want) == 128, "the canvas alpha is %d", pixel_bgra_geta(want));
    expect(pixel_bgra_getr(src) != pixel_bgra_getr(want), "the alpha did not scale the colour");
    image_fini(&im);
}

static void expect_pdn_refuses(const char* name)
{
    const Loader* l = pdn_handler();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;

    LoadStatus st = pdn_open(name, true, NULL, NULL, &ctx, &info);
    if (st == LOAD_OK) st = l->load(ctx, NULL, NULL, NULL, NULL);
    if (ctx) l->close(ctx);

    expect(st == LOAD_ERROR, "%s was read as a document", name);
    expect(util_last_error() && strstr(util_last_error(), "pdn") != NULL,
           "%s reported \"%s\"", name, util_last_error());
}

/* ---------------- T34.17 a chunk size of zero covers the whole surface */

static void t34_17_a_whole_surface_chunk(void)
{
    require_fixture_pdn_whole();
    Image im;
    image_init(&im, test_app());
    expect(pdn_picture("pdn_whole.pdn", &im), "pdn_whole.pdn produced no picture");
    expect_pdn_pixels(&im, &PDN_WHOLE, "the surface in one chunk");
    image_fini(&im);
}

/* ---------------- T34.18 a document that refuses itself says why */

static void t34_18_a_bad_document_reports(void)
{
    require_fixture_pdn_bad_magic();
    require_fixture_pdn_bad_xml();
    require_fixture_pdn_bad_format();
    require_fixture_pdn_bad_index();
    require_fixture_pdn_bad_stride();
    require_fixture_pdn_bad_length();
    require_fixture_pdn_bad_record();
    require_fixture_pdn_cut();
    require_fixture_not_pdn_pdn();

    long long baseline = test_image_live_buffers();
    static const char* names[] = {
        "not_pdn.pdn", "pdn_bad_magic.pdn", "pdn_bad_xml.pdn", "pdn_bad_format.pdn",
        "pdn_bad_index.pdn", "pdn_bad_stride.pdn", "pdn_bad_length.pdn",
        "pdn_bad_record.pdn", "pdn_cut.pdn"
    };

    for (int i = 0; i < (int)countof(names); ++i) expect_pdn_refuses(names[i]);

    expect(test_image_live_buffers() == baseline, "the failed reads left %d buffers",
           (int)(test_image_live_buffers() - baseline));
}

/* ---------------- T34.18 cancellation stops the read */

static void t34_19_cancellation_stops_the_read(void)
{
    require_fixture_pdn_one();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    CancelCounter c; c.calls = 0; c.stop_at = 1;
    expect(pdn_open("pdn_one.pdn", true, counter_cancel, &c, &ctx, &info) == LOAD_CANCELLED,
           "the pdn read ignored the cancellation");
    expect(ctx == NULL, "a cancelled read left a context behind");

    c.calls = 0; c.stop_at = 2;
    if (pdn_open("pdn_one.pdn", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;
    expect(pdn_handler()->load(ctx, NULL, NULL, counter_cancel, &c) == LOAD_CANCELLED,
           "the surface read ignored the cancellation");
    pdn_handler()->close(ctx);

    expect(test_image_live_buffers() == baseline, "the cancelled reads left %d buffers",
           (int)(test_image_live_buffers() - baseline));
}

/* ------------- T34.19 a pdn document on screen is a still picture */

static void t34_20_a_pdn_document_on_screen_is_a_still(Window* win)
{
    require_fixture_pdn_two();
    Frame* f = test_scene(win, "pdn_two.pdn", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE, "pdn_two.pdn is kind %s",
           mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "a composed pdn document is treated as multi-frame media");
    expect(test_media_format(item) == FMT_PDN, "pdn_two.pdn is read as %s",
           mediatype_format_name(test_media_format(item)));

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 12 && h == 9, "pdn_two.pdn reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a pdn document");

    const Image* shown = test_media_image(item);
    expect(shown != NULL && image_is_valid(shown), "the document on screen has no pixels");
    if (shown) expect_pdn_pixels(shown, &PDN_TWO, "the document on screen");

    test_frame_free(f);
}

const Test phase34_pdn_tests[] = {
    UNIT_TEST("T34.1",  ".pdn names route to the reader",           t34_1_pdn_names_route_to_the_reader),
    UNIT_TEST("T34.2",  "the magic identifies the document",        t34_2_the_magic_identifies_the_document),
    UNIT_TEST("T34.3",  "open reports the document's geometry",     t34_3_open_reports_the_geometry),
    UNIT_TEST("T34.4",  "the header preview is a thumbnail",        t34_4_the_header_preview_is_a_thumbnail),
    UNIT_TEST("T34.5",  "a header without a preview offers none",   t34_5_a_missing_preview_offers_no_thumbnail),
    UNIT_TEST("T34.6",  "a single layer decodes to its surface",    t34_6_a_single_layer_decodes_to_its_surface),
    UNIT_TEST("T34.7",  "layers composite bottom to top",           t34_7_layers_composite_bottom_to_top),
    UNIT_TEST("T34.8",  "every blend op composites",                t34_8_every_blend_op_composites),
    UNIT_TEST("T34.9",  "a blend op named by its class",            t34_9_a_blend_op_named_by_its_class),
    UNIT_TEST("T34.10", "opacity scales a layer",                   t34_10_opacity_scales_a_layer),
    UNIT_TEST("T34.11", "a hidden layer is skipped",                t34_11_a_hidden_layer_is_skipped),
    UNIT_TEST("T34.12", "layers are clipped to the document",       t34_12_layers_are_clipped_to_the_document),
    UNIT_TEST("T34.13", "padded stride rows are read",              t34_13_padded_stride_rows_are_read),
    UNIT_TEST("T34.14", "raw chunks are read",                      t34_14_raw_chunks_are_read),
    UNIT_TEST("T34.15", "out-of-order chunks land at their index",  t34_15_out_of_order_chunks_land_at_their_index),
    UNIT_TEST("T34.16", "an alpha layer premultiplies",             t34_16_an_alpha_layer_premultiplies),
    UNIT_TEST("T34.17", "a whole surface arrives in one chunk",     t34_17_a_whole_surface_chunk),
    UNIT_TEST("T34.18", "a document that refuses itself says why",  t34_18_a_bad_document_reports),
    UNIT_TEST("T34.19", "cancellation stops the read",              t34_19_cancellation_stops_the_read),
    INTEGRATION_TEST("T34.20", "a pdn document on screen is a still", t34_20_a_pdn_document_on_screen_is_a_still),
    TEST_TABLE_END
};
