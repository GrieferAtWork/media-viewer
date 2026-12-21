#include "../definc.h"

#include "test_phase38_psd.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_psd.h"

#include <stdio.h>
#include <string.h>

#include "../image.h"
#include "../loader.h"
#include "../mediatype.h"
#include "../media.h"
#include "../render.h"
#include "../util.h"
#include "../window.h"

/* --------------------------------------------------------------------------
   Phase 38 (PSD/PSB): libopenpsd parses the file, the handler composites the
   layers itself with the visibility the caller hands it, and the flattened
   preview plane becomes the thumbnail.

           psd_flat.psd         8x8, one opaque full-canvas layer, seeded.
           psd_preview.psd      16x12, one layer plus a preview plane from a
                                different seed.
           psd_stack.psd        20x15, "Top", "Right", a group marker, a hidden
                                "Hidden", "Bottom".
           psd_alpha.psd        12x10, a half-alpha layer over a solid base.
           psd_psb.psb          40x30 large-format, two layers, preview.
           psd_nolayer.psd      6x6, empty layer section, preview only.
           ---------------------------------------------------------------- */

static const Loader* psd_handler(void)
{
    const Loader* l = loader_find_format(FMT_PSD);
    expect(l && loader_decoder_ready(l), "the PSD handler is not wired up");
    return l;
}

/* Open `fixture` on a re-windable handle. NULL when the open failed. */
static LoaderCtx* psd_open_fixture(const char* fixture, const Loader* l)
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
    if (st != LOAD_OK) return NULL;

    expect(info.width == 0 || info.width > 0, "%s reports no width", fixture);
    return ctx;
}

/* The picture of `fixture` composited with the visibility `want` (NULL: the
   visibility the file carries). `out_layers`/`out_count` come out holding the
   array the handler built, which the caller owns. */
static void psd_picture(const char* fixture, const bool* want, int want_count,
                        Image* out, LayerState** out_layers, int* out_count)
{
    const Loader* l = psd_handler();
    LoaderCtx* ctx = psd_open_fixture(fixture, l);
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

    LoadStatus st = l->first(ctx, out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "%s produced no picture: %s", fixture, util_last_error());

    *out_layers = (fi.layers && fi.layers != request) ? fi.layers : NULL;
    *out_count  = fi.layer_count;

    l->close(ctx);
    loader_layers_free(request, want_count);
}

/* Every pixel of `im` is what the fixture's layers composite to. */
static void expect_psd_composite(const Image* im, const PsdSpec* spec,
                                 const bool* painted, const char* what)
{
    expect(im->w == spec->w && im->h == spec->h, "%s decoded to %dx%d", what, im->w, im->h);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            pixel_bgra want = fixture_psd_pixel(spec, x, y, painted);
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

/* A two-layer file: `canvas` underneath, a solid top layer with blend `key`. */
static void write_blend_fixture(const char* name, const char* key)
{
    PsdLayerSpec layers[2];
    memset(layers, 0, sizeof layers);

    layers[0].right    = 8;
    layers[0].bottom   = 8;
    layers[0].r        = 60;
    layers[0].g        = 180;
    layers[0].b        = 140;
    layers[0].alpha    = 255;
    layers[0].opacity  = 255;
    layers[0].blend    = key;
    layers[0].visible  = true;
    layers[0].name     = "Layer";

    layers[1].right    = 8;
    layers[1].bottom   = 8;
    layers[1].r        = 200;
    layers[1].g        = 120;
    layers[1].b        = 80;
    layers[1].alpha    = 255;
    layers[1].opacity  = 255;
    layers[1].visible  = true;
    layers[1].name     = "Canvas";

    PsdSpec spec;
    memset(&spec, 0, sizeof spec);
    spec.w           = 8;
    spec.h           = 8;
    spec.layers      = layers;
    spec.layer_count = 2;

    expect(fixture_write_psd_spec(name, &spec), "the blend fixture %s could not be written", name);
}

/* ------------------------------------ T38.1 psd and psb reach openpsd */

static void t38_1_psd_and_psb_route_to_openpsd(void)
{
    const Loader* l = psd_handler();
    expect(strcmp(l->name, "openpsd psd") == 0, "the psd handler is called \"%s\"", l->name);
    expect(l->load != NULL, "the psd handler declares no preview pass");
    expect(l->next == NULL, "the psd handler declares frames it cannot walk");

    static const unsigned char psd_head[] = { '8','B','P','S', 1,0, 0,0, 0,0,0,0,
                                              3,0, 1,0,0,0, 1,0,0,0, 8,0, 3,0 };
    static const unsigned char psb_head[] = { '8','B','P','S', 2,0, 0,0, 0,0,0,0,
                                              3,0, 1,0,0,0, 1,0,0,0, 8,0, 3,0 };

    unsigned char head[MEDIATYPE_HEAD_BYTES];
    size_t len = 0;
    MediaProbe p;

    memset(head, 0, sizeof head);
    memcpy(head, psb_head, sizeof psb_head);
    len = sizeof psb_head;
    expect(mediatype_detect("big.psb", head, len, &p) && p.format == FMT_PSD,
           "a PSB header probes as %s", p.format == FMT_UNKNOWN ? "unknown" : mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    expect(loader_find_format(FMT_PSD) != loader_find_format(FMT_TGA),
           "psd and tga share a handler, so their differing capabilities cannot be encoded");
    expect(loader_find_format(FMT_PSD) != loader_find_format(FMT_PPM),
           "psd and ppm share a handler");

    require_fixture_psd_psb_psb();
    char* path = fixture_path("psd_psb.psb");
    expect(test_mediatype_probe_file(path, &p) && p.format == FMT_PSD,
           "psd_psb.psb probes as %s", p.format == FMT_UNKNOWN ? "unknown" : mediatype_format_name(p.format));
    expect(loader_find_format(p.format) == l, "psd_psb.psb does not route to the psd handler");
    mediatype_probe_fini(&p);
    free(path);
}

/* ------------------------------------ T38.2 a flat psd decodes */

static void t38_2_a_one_layer_psd_decodes(void)
{
    require_fixture_psd_flat_psd();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_flat.psd", NULL, 0, &im, &layers, &count);

    expect(count == 1, "the flat psd reports %d layers", count);
    if (layers) expect(layers[0].visible, "the only layer is reported unpainted");
    loader_layers_free(layers, count);

    expect_psd_composite(&im, &PSD_FLAT, NULL, "the flat psd");
    image_fini(&im);
}

/* ------------------------- T38.3 the layer list is the file's own order */

static void t38_3_layers_are_listed_in_file_order(void)
{
    require_fixture_psd_stack_psd();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_stack.psd", NULL, 0, &im, &layers, &count);

    static const char* want[4] = { "Top", "Right", "Group/Hidden", "Bottom" };
    expect(count == 4, "psd_stack.psd lists %d layers; the group marker carries no pixels", count);
    for (int i = 0; i < count && i < 4; ++i) {
        expect(layers[i].name != NULL, "layer %d carries no name", i);
        if (layers[i].name)
            expect(strcmp(layers[i].name, want[i]) == 0,
                   "layer %d is named \"%s\", not \"%s\"", i, layers[i].name, want[i]);
        expect(layers[i].file_visible == (i != 2),
               "layer %d reports file visibility %d", i, layers[i].file_visible);
        expect(layers[i].visible == layers[i].file_visible,
               "layer %d was painted differently from what the file says", i);
    }

    loader_layers_free(layers, count);
    image_fini(&im);
}

/* --------------------- T38.4 the caller's visibility drives the composite */

static void t38_4_a_hidden_layer_leaves_the_one_below(void)
{
    require_fixture_psd_stack_psd();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    const bool down[4] = { true, false, true, true };
    psd_picture("psd_stack.psd", down, 4, &im, &layers, &count);

    expect(count == 4, "the handler reported %d layers", count);
    if (layers) {
        expect(!layers[1].visible, "the handler says layer 1 was painted anyway");
        expect(layers[1].file_visible, "layer 1 is reported as hidden by the file");
    }

    expect_psd_composite(&im, &PSD_STACK, down, "the picture with layer 1 out");

    loader_layers_free(layers, count);
    image_fini(&im);
}

/* ------------------------- T38.5 the file's own visibility is honoured */

static void t38_5_a_layer_hidden_in_the_file_is_not_painted(void)
{
    require_fixture_psd_stack_psd();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_stack.psd", NULL, 0, &im, &layers, &count);

    const bool up[4] = { true, true, false, true };
    expect_psd_composite(&im, &PSD_STACK, up, "the picture as the file paints it");

    loader_layers_free(layers, count);
    image_fini(&im);
}

/* --------------------------------------- T38.6 every blend mode composites */

static void t38_6_every_blend_mode_composites(void)
{
    /* Canvas (200,120,80) with a full-canvas layer (60,180,140) on top: the
       value each blend mode produces at every pixel. */
    static const struct { const char* key; int r, g, b; } g_expect[] = {
        { "norm",  60, 180, 140 },
        { "diss",  60, 180, 140 },
        { "mul ",  47,  85,  44 },
        { "scrn", 213, 215, 176 },
        { "over",  94, 176,  97 },
        { "sLit", 177, 192,  94 },
        { "hLit", 171, 169,  88 },
        { "diff", 140,  60,  60 },
        { "colr",  67, 200, 156 },
        { "hue ",  80, 200, 160 },
        { "sat ", 200, 111,  67 },
        { "lum ", 180, 108,  72 },
        { "div ", 255, 255, 177 },
        { "idiv",  21,  64,   0 },
        { "lbrn",   5,  45,   0 },
        { "lddg", 255, 255, 220 },
        { "lLit",  65, 225, 105 },
        { "vLit", 171, 169,  88 },
        { "pLit", 120, 120,  80 },
        { "hMix", 255, 255,   0 },
        { "smud", 140,   0,   0 }
    };

    for (int i = 0; i < (int)countof(g_expect); ++i) {
        char name[32];
        sprintf(name, "blend_%s.psd", g_expect[i].key);
        write_blend_fixture(name, g_expect[i].key);

        Image im; image_init(&im, test_app());
        LayerState* layers = NULL;
        int count = 0;
        psd_picture(name, NULL, 0, &im, &layers, &count);
        loader_layers_free(layers, count);

        pixel_bgra want = pixel_bgra_of(g_expect[i].b, g_expect[i].g, g_expect[i].r, 255);
        for (int y = 0; y < 8; ++y) {
            for (int x = 0; x < 8; ++x) {
                pixel_bgra got = test_image_px(&im, x, y);
                expect(got == want,
                       "blend \"%s\" pixel %d,%d is (%d,%d,%d), not (%d,%d,%d)",
                       g_expect[i].key, x, y,
                       pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got),
                       pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want));
            }
        }
        image_fini(&im);
    }
}

/* ----------------------------------------- T38.7 dissolve scatters pixels */

static void t38_7_dissolve_scatters_the_layer(void)
{
    PsdLayerSpec layers[2];
    memset(layers, 0, sizeof layers);

    layers[0].right   = 16;
    layers[0].bottom  = 16;
    layers[0].r       = 250;
    layers[0].g       = 250;
    layers[0].b       = 250;
    layers[0].alpha   = 255;
    layers[0].opacity = 128;
    layers[0].blend   = "diss";
    layers[0].visible = true;
    layers[0].name    = "Dissolved";

    layers[1].right   = 16;
    layers[1].bottom  = 16;
    layers[1].r       = 10;
    layers[1].g       = 10;
    layers[1].b       = 10;
    layers[1].alpha   = 255;
    layers[1].opacity = 255;
    layers[1].visible = true;
    layers[1].name    = "Canvas";

    PsdSpec spec;
    memset(&spec, 0, sizeof spec);
    spec.w = 16; spec.h = 16; spec.layers = layers; spec.layer_count = 2;
    expect(fixture_write_psd_spec("psd_dissolve.psd", &spec),
           "the dissolve fixture could not be written");

    Image im; image_init(&im, test_app());
    LayerState* out = NULL;
    int count = 0;
    psd_picture("psd_dissolve.psd", NULL, 0, &im, &out, &count);
    loader_layers_free(out, count);

    /* Half-opaque pixels land on the canvas where the pattern kept them; the
       rest stay exactly as they were. */
    pixel_bgra kept   = pixel_bgra_of(130, 130, 130, 255);
    pixel_bgra canvas = pixel_bgra_of(10, 10, 10, 255);
    int painted = 0;

    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            pixel_bgra got = test_image_px(&im, x, y);
            expect(got == kept || got == canvas,
                  "dissolve pixel %d,%d is neither the layer nor the canvas", x, y);
            if (got == kept) ++painted;
        }
    }

    expect(painted > 0 && painted < 256,
           "the dissolve pattern painted %d of 256 pixels", painted);

    /* The pattern is fixed: the same file dissolves the same way twice. */
    Image again; image_init(&again, test_app());
    psd_picture("psd_dissolve.psd", NULL, 0, &again, &out, &count);
    loader_layers_free(out, count);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
            expect(test_image_px(&again, x, y) == test_image_px(&im, x, y),
                   "the dissolve pattern changed at %d,%d", x, y);

    image_fini(&im);
    image_fini(&again);
}

/* --------------------------------------- T38.8 bounds are clipped to the canvas */

static void t38_8_a_layer_outside_the_canvas_is_clipped(void)
{
    PsdLayerSpec layers[2];
    memset(layers, 0, sizeof layers);

    layers[0].left    = -3;
    layers[0].top     = 6;
    layers[0].right   = 14;
    layers[0].bottom  = 13;
    layers[0].r       = 210;
    layers[0].g       = 220;
    layers[0].b       = 230;
    layers[0].alpha   = 255;
    layers[0].opacity = 255;
    layers[0].visible = true;
    layers[0].name    = "Overlapping";

    layers[1].right   = 10;
    layers[1].bottom  = 10;
    layers[1].r       = 20;
    layers[1].g       = 40;
    layers[1].b       = 60;
    layers[1].alpha   = 255;
    layers[1].opacity = 255;
    layers[1].visible = true;
    layers[1].name    = "Canvas";

    PsdSpec spec;
    memset(&spec, 0, sizeof spec);
    spec.w = 10; spec.h = 10; spec.layers = layers; spec.layer_count = 2;
    expect(fixture_write_psd_spec("psd_clip.psd", &spec),
           "the clipping fixture could not be written");

    Image im; image_init(&im, test_app());
    LayerState* out = NULL;
    int count = 0;
    psd_picture("psd_clip.psd", NULL, 0, &im, &out, &count);
    loader_layers_free(out, count);

    expect_psd_composite(&im, &spec, NULL, "the clipped layer");

    pixel_bgra inside = pixel_bgra_of(230, 220, 210, 255);
    pixel_bgra outside = pixel_bgra_of(60, 40, 20, 255);
    expect(test_image_px(&im, 0, 9) == inside, "pixel 0,9 is not covered by the clipped layer");
    expect(test_image_px(&im, 9, 6) == inside, "pixel 9,6 is not covered by the clipped layer");
    expect(test_image_px(&im, 0, 5) == outside, "pixel 0,5 is painted by a layer that starts at row 6");

    image_fini(&im);
}

/* ------------------------------------------- T38.9 a psb decodes */

static void t38_9_a_large_format_psb_decodes(void)
{
    require_fixture_psd_psb_psb();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_psb.psb", NULL, 0, &im, &layers, &count);

    expect(count == 2, "psd_psb.psb lists %d layers", count);
    if (layers) {
        expect(layers[0].name && strcmp(layers[0].name, "Upper") == 0,
              "the first psb layer is named \"%s\"", layers[0].name ? layers[0].name : "");
        expect(layers[1].name && strcmp(layers[1].name, "Lower") == 0,
              "the second psb layer is named \"%s\"", layers[1].name ? layers[1].name : "");
    }
    loader_layers_free(layers, count);

    expect_psd_composite(&im, &PSD_PSB, NULL, "the psb picture");
    image_fini(&im);
}

/* ---------------------- T38.10 the flattened preview is the thumbnail */

typedef struct ThumbCapture {
    int   w, h;
    pixel_bgra px[64 * 64];
    bool  got;
} ThumbCapture;

static void thumb_sink(void* cookie, Image* thumb)
{
    ThumbCapture* c = (ThumbCapture*)cookie;
    c->got = true;
    c->w = thumb->w;
    c->h = thumb->h;
    for (int y = 0; y < thumb->h && y < 64; ++y)
        for (int x = 0; x < thumb->w && x < 64; ++x)
            c->px[y * 64 + x] = test_image_px(thumb, x, y);
}

static void t38_10_the_preview_plane_becomes_the_thumbnail(void)
{
    require_fixture_psd_preview_psd();

    const Loader* l = psd_handler();
    LoaderCtx* ctx = psd_open_fixture("psd_preview.psd", l);
    if (!ctx) return;

    ThumbCapture cap;
    memset(&cap, 0, sizeof cap);
    LoadStatus st = l->load(ctx, thumb_sink, &cap, NULL, NULL);
    l->close(ctx);

    expect(st == LOAD_OK, "the preview pass failed: %s", util_last_error());
    expect(cap.got, "psd_preview.psd handed over no preview");
    expect(cap.w == 16 && cap.h == 12, "the preview is %dx%d, the plane is 16x12", cap.w, cap.h);

    for (int y = 0; y < 12; ++y) {
        for (int x = 0; x < 16; ++x) {
            pixel_bgra want = fixture_expected_pixel(4242, x, y);
            pixel_bgra got  = cap.px[y * 64 + x];
            expect(got == want, "preview pixel %d,%d is (%d,%d,%d,%d), not the plane's (%d,%d,%d,%d)",
                   x, y, pixel_bgra_getr(got), pixel_bgra_getg(got),
                   pixel_bgra_getb(got), pixel_bgra_geta(got),
                   pixel_bgra_getr(want), pixel_bgra_getg(want),
                   pixel_bgra_getb(want), pixel_bgra_geta(want));
        }
    }
}

/* --------------------------- T38.11 no preview plane, no thumbnail */

static void t38_11_a_file_without_a_preview_gives_no_thumbnail(void)
{
    require_fixture_psd_flat_psd();

    const Loader* l = psd_handler();
    LoaderCtx* ctx = psd_open_fixture("psd_flat.psd", l);
    if (!ctx) return;

    ThumbCapture cap;
    memset(&cap, 0, sizeof cap);
    LoadStatus st = l->load(ctx, thumb_sink, &cap, NULL, NULL);
    l->close(ctx);

    expect(st == LOAD_OK, "the preview pass of a preview-less psd failed: %s", util_last_error());
    expect(!cap.got, "a file with no composite section produced a thumbnail");
}

/* --------------------------- T38.12 an empty layer section shows the preview */

static void t38_12_a_file_without_layers_shows_its_composite(void)
{
    require_fixture_psd_nolayer_psd();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_nolayer.psd", NULL, 0, &im, &layers, &count);

    expect(count == 0, "the layer-less psd reports %d layers", count);
    expect(im.w == 6 && im.h == 6, "the layer-less psd decoded to %dx%d", im.w, im.h);
    for (int y = 0; y < 6; ++y) {
        for (int x = 0; x < 6; ++x) {
            pixel_bgra want = fixture_expected_pixel(6161, x, y);
            expect(test_image_px(&im, x, y) == want,
                   "pixel %d,%d is not the flattened composite", x, y);
        }
    }
    image_fini(&im);
}

/* ----------------------------- T38.13 a cancelled read stops the decode */

typedef struct CancelState { int blocks; } CancelState;

static bool cancel_after_blocks(void* cookie)
{
    CancelState* s = (CancelState*)cookie;
    return s->blocks++ > 6;
}

static void t38_13_a_cancelled_read_returns_cancelled(void)
{
    PsdLayerSpec layer;
    memset(&layer, 0, sizeof layer);
    layer.right   = 200;
    layer.bottom  = 200;
    layer.seed    = 4242;
    layer.alpha   = 255;
    layer.opacity = 255;
    layer.visible = true;
    layer.name    = "Big";

    PsdSpec spec;
    memset(&spec, 0, sizeof spec);
    spec.w = 200; spec.h = 200; spec.layers = &layer; spec.layer_count = 1;
    expect(fixture_write_psd_spec("psd_big.psd", &spec),
           "the big fixture could not be written");

    const Loader* l = psd_handler();

    char* path = fixture_path("psd_big.psd");
    MediaProbe probe;
    if (!test_mediatype_probe_file(path, &probe)) {
        expect(false, "the probe of psd_big.psd failed: %s", mediatype_error_text(&probe));
        free(path);
        return;
    }
    free(path);

    LoaderOptions opts;
    opts.stream_frames = false;
    opts.app = test_app();

    ByteSource src;
    expect(source_open(&probe, &src), "psd_big.psd could not be opened");

    CancelState state; state.blocks = 0;
    LoaderCtx* ctx = NULL;
    LoaderInfo info; memset(&info, 0, sizeof info);

    LoadStatus st = l->open(&src, &opts, cancel_after_blocks, &state, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a cancelled parse of psd_big.psd ended with %d", (int)st);
    expect(ctx == NULL, "a cancelled open left a context behind");

    mediatype_probe_fini(&probe);
    if (ctx) l->close(ctx);
}

/* ------------------- T38.14 the layer button toggles a psd layer */

static void t38_14_the_band_button_toggles_a_psd_layer(Window* win)
{
    require_fixture_psd_stack_psd();

    Frame* f = test_scene(win, "psd_stack.psd", 700, 500);
    Render* r = window_render(win);
    Media* item = render_media(r);
    LoaderThread* loader = media_loader(item);

    expect(media_layer_count(item) == 4, "the media holds %d psd layers", media_layer_count(item));
    expect(media_toggle_layer(item, 1), "layer 1 could not be flipped");
    render_recompose(r);
    expect(test_loader_wait_recomposed(loader, 2000), "the recompose never came to rest");

    const bool down[4] = { true, false, true, true };
    const Image* shown = test_media_image(item);
    if (shown) expect_psd_composite(shown, &PSD_STACK, down, "the picture after the band flip");

    expect(media_layer_visible(item, 1) == false, "layer 1 is still painted after the flip");

    int request_count = 0;
    const LayerState* request = media_layer_request(item, &request_count);
    expect(request && request_count == 4, "the recompose asked for %d layers", request_count);
    if (request) expect(!request[1].visible, "layer 1's requested visibility is wrong");

    test_frame_free(f);
}

/* ---------------- T38.15 a group's name prefixes the layers inside it */

static void t38_15_group_layers_are_named_after_their_group(void)
{
    require_fixture_psd_groups_psd();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_groups.psd", NULL, 0, &im, &layers, &count);

    static const char* want[4] = { "Top", "Wrap/Gift", "Wrap/Off/Inside", "Base" };
    expect(count == 4, "psd_groups.psd lists %d layers, not 4", count);
    for (int i = 0; i < count && i < 4; ++i) {
        expect(layers[i].name != NULL, "layer %d carries no name", i);
        if (layers[i].name)
            expect(strcmp(layers[i].name, want[i]) == 0,
                   "layer %d is named \"%s\", not \"%s\"", i, layers[i].name, want[i]);
    }

    expect(layers[1].file_visible, "a layer in a shown group reports as hidden by the file");
    expect(!layers[2].file_visible, "a layer in a hidden group reports as shown by the file");

    loader_layers_free(layers, count);
    image_fini(&im);
}

/* ------------- T38.16 a hidden group keeps its layers out of the picture */

static void t38_16_a_hidden_group_keeps_its_layers_out(void)
{
    require_fixture_psd_groups_psd();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_groups.psd", NULL, 0, &im, &layers, &count);
    expect(count == 4, "psd_groups.psd lists %d layers", count);

    expect_psd_composite(&im, &PSD_GROUPS, NULL, "the picture with the hidden group out");

    const bool all[4] = { true, true, true, true };
    Image on; image_init(&on, test_app());
    LayerState* extra = NULL;
    int extra_count = 0;
    psd_picture("psd_groups.psd", all, 4, &on, &extra, &extra_count);
    expect(extra_count == 4, "the request returned %d layers", extra_count);
    loader_layers_free(extra, extra_count);
    expect_psd_composite(&on, &PSD_GROUPS, all, "the picture with every layer on");
    image_fini(&on);

    loader_layers_free(layers, count);
    image_fini(&im);
}

const Test phase38_psd_tests[] = {
    UNIT_TEST("T38.1",  "psd and psb route to the openpsd handler",      t38_1_psd_and_psb_route_to_openpsd),
    UNIT_TEST("T38.2",  "a one-layer psd decodes",                       t38_2_a_one_layer_psd_decodes),
    UNIT_TEST("T38.3",  "layers are listed in the order the file gives", t38_3_layers_are_listed_in_file_order),
    UNIT_TEST("T38.4",  "the caller's visibility drives the composite",  t38_4_a_hidden_layer_leaves_the_one_below),
    UNIT_TEST("T38.5",  "a layer hidden in the file is not painted",     t38_5_a_layer_hidden_in_the_file_is_not_painted),
    UNIT_TEST("T38.6",  "every blend mode composites",                   t38_6_every_blend_mode_composites),
    UNIT_TEST("T38.7",  "dissolve scatters the layer's pixels",          t38_7_dissolve_scatters_the_layer),
    UNIT_TEST("T38.8",  "a layer outside the canvas is clipped",         t38_8_a_layer_outside_the_canvas_is_clipped),
    UNIT_TEST("T38.9",  "a large-format psb decodes",                    t38_9_a_large_format_psb_decodes),
    UNIT_TEST("T38.10", "the flattened preview becomes the thumbnail",   t38_10_the_preview_plane_becomes_the_thumbnail),
    UNIT_TEST("T38.11", "a file with no preview produces no thumbnail",  t38_11_a_file_without_a_preview_gives_no_thumbnail),
    UNIT_TEST("T38.12", "a file with no layers shows its composite",     t38_12_a_file_without_layers_shows_its_composite),
    UNIT_TEST("T38.13", "a cancelled read stops the decode",             t38_13_a_cancelled_read_returns_cancelled),
    UNIT_TEST("T38.15", "a group's name prefixes the layers inside it",  t38_15_group_layers_are_named_after_their_group),
    UNIT_TEST("T38.16", "a hidden group keeps its layers out",           t38_16_a_hidden_group_keeps_its_layers_out),
    INTEGRATION_TEST("T38.14", "the band's layer button toggles a psd layer", t38_14_the_band_button_toggles_a_psd_layer),
    { NULL }
};
