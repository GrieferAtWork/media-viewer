#include "../definc.h"

#include "test_phase41_psd.h"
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
#include "../../external/libopenpsd/include/openpsd/psd.h"

/* --------------------------------------------------------------------------
 * Phase 41 (PSD/PSB): every colour mode, bit depth and layer kind a file can
 * hold is decoded, and each layer of it can be painted or left out.

 *         psd_mask.psd      18x10, a half mask, an inverted mask and a
 *                           disabled mask over a green base.
 *         psd_vmask.psd     10x10, two layers clipped by vector paths.
 *         psd_clip.psd      10x10, a layer clipped to the smaller one below it.
 *         psd_blendif.psd   10x8, blending ranges on the red channel.
 *         psd_gopacity.psd  10x8, a group whose opacity dims its layers.
 *         psd_fill.psd      12x10, a solid-colour record with no planes.
 *         psd_gray/bitmap/indexed/cmyk/lab/multi  one mode each.
 *         psd_depth16/32    16- and 32-bit RGB.
 *         psd_thumb.psd     10x8, no composite, an embedded thumbnail.
 *         psd_psb_mask.psb  PSB with a raster mask.
 *         ---------------------------------------------------------------- */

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
    source_close(&src);   /* adopted by the context, or left here */
    mediatype_probe_fini(&probe);

    expect(st == LOAD_OK, "%s could not be opened: %s", fixture, util_last_error());
    if (st != LOAD_OK) return NULL;
    return ctx;
}

/* The picture of `fixture` composited with the visibility `want` (NULL: the
 * visibility the file carries). `out_layers`/`out_count` come out holding the
 * array the handler built, which the caller owns. */
static void psd_picture(const char* fixture, const bool* want, int want_count,
                        Image* out, LayerState** out_layers, int* out_count)
{
    const Loader* l = psd_handler();
    LoaderCtx* ctx = psd_open_fixture(fixture, l);
    if (!ctx) return;

    LayerState* request = NULL;
    if (want && want_count > 0) {
        request = (LayerState*)calloc((size_t)want_count, sizeof(LayerState));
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

    pixel_bgra* want = (pixel_bgra*)malloc((size_t)im->w * (size_t)im->h * sizeof(pixel_bgra));
    if (!want) { expect(false, "%s: out of memory for the expected picture", what); return; }
    for (int y = 0; y < im->h; ++y)
        for (int x = 0; x < im->w; ++x)
            want[(size_t)y * (size_t)im->w + (size_t)x] = fixture_psd_pixel(spec, x, y, painted);

    expect_image_like(im, want, 0, "%s", what);
    free(want);
}

/* A picture of `fixture` with `want` visibility, checked against `spec`. */
static void check_fixture(const char* fixture, const PsdSpec* spec,
                          const bool* want, int want_count, const char* what)
{
    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture(fixture, want, want_count, &im, &layers, &count);
    loader_layers_free(layers, count);
    expect_psd_composite(&im, spec, want, what);
    image_fini(&im);
}

/* -------------------------------- T41.1 a raster mask trims its layer */

static void t41_1_a_raster_mask_trims_the_layer(void)
{
    require_fixture_psd_mask_psd();
    check_fixture("psd_mask.psd", &PSD_MASK, NULL, 0, "the masked picture");

    pixel_bgra red   = pixel_bgra_of(0, 0, 255, 255);
    pixel_bgra green = pixel_bgra_of(0, 255, 0, 255);

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_mask.psd", NULL, 0, &im, &layers, &count);
    loader_layers_free(layers, count);

    expect_image_is(&im, 1, 5, 1, 5, red,
                    "column 1 is painted although the mask rectangle ends at column 3");
    expect_image_is(&im, 4, 5, 4, 5, green,
                    "column 4 is painted although the mask defaults to transparent there");
    image_fini(&im);
}

/* --------------------- T41.2 the mask's default value shows through */

static void t41_2_a_mask_default_fills_outside_its_rectangle(void)
{
    PsdLayerSpec layers[2];
    memset(layers, 0, sizeof layers);

    layers[0].left         = 0;
    layers[0].top          = 0;
    layers[0].right        = 8;
    layers[0].bottom       = 8;
    layers[0].r            = 0;
    layers[0].g            = 0;
    layers[0].b            = 255;
    layers[0].alpha        = 255;
    layers[0].opacity      = 255;
    layers[0].visible      = true;
    layers[0].name         = "Masked";
    layers[0].mask         = true;
    layers[0].mask_left    = 2;
    layers[0].mask_top     = 0;
    layers[0].mask_right   = 4;
    layers[0].mask_bottom  = 8;
    layers[0].mask_default = 128;

    layers[1].right   = 8;
    layers[1].bottom  = 8;
    layers[1].r       = 200;
    layers[1].g       = 100;
    layers[1].b       = 50;
    layers[1].alpha   = 255;
    layers[1].opacity = 255;
    layers[1].visible = true;
    layers[1].name    = "Canvas";

    PsdSpec spec;
    memset(&spec, 0, sizeof spec);
    spec.w = 8; spec.h = 8; spec.layers = layers; spec.layer_count = 2;
    expect(fixture_write_psd_spec("psd_mask_default.psd", &spec),
           "the mask-default fixture could not be written");

    check_fixture("psd_mask_default.psd", &spec, NULL, 0, "the picture with a 128 mask default");

    /* Half-opaque blue over the canvas: the default is a real mask value, not
     * an all-or-nothing clip. */
    Image im; image_init(&im, test_app());
    LayerState* shown = NULL;
    int count = 0;
    psd_picture("psd_mask_default.psd", NULL, 0, &im, &shown, &count);
    loader_layers_free(shown, count);

    /* Half-opaque blue over the canvas: the default is a real mask value, not
     * an all-or-nothing clip. */
    expect_image_is(&im, 6, 4, 6, 4, pixel_bgra_of(153, 50, 100, 255),
                    "the layer blended at mask value 128");
    image_fini(&im);
}

/* -------------------------- T41.3 an inverted mask keeps the outside */

static void t41_3_an_inverted_mask_keeps_the_outside(void)
{
    require_fixture_psd_mask_psd();

    pixel_bgra blue  = pixel_bgra_of(255, 0, 0, 255);
    pixel_bgra green = pixel_bgra_of(0, 255, 0, 255);

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_mask.psd", NULL, 0, &im, &layers, &count);
    loader_layers_free(layers, count);

    expect_image_is(&im, 7, 5, 7, 5, green, "the inverted mask kept its own rectangle");
    expect_image_is(&im, 10, 5, 10, 5, blue, "the inverted mask hid the area outside its rectangle");
    image_fini(&im);
}

/* ----------------------------- T41.4 a disabled mask paints the layer */

static void t41_4_a_disabled_mask_paints_the_whole_layer(void)
{
    require_fixture_psd_mask_psd();

    pixel_bgra yellow = pixel_bgra_of(0, 255, 255, 255);

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_mask.psd", NULL, 0, &im, &layers, &count);
    loader_layers_free(layers, count);

    expect_image_is(&im, 13, 5, 13, 5, yellow,
                    "a layer whose mask is disabled is not painted whole");
    image_fini(&im);
}

/* --------------------------- T41.5 a vector mask rasterizes its path */

static void t41_5_a_vector_mask_clips_its_layer(void)
{
    require_fixture_psd_vmask_psd();
    check_fixture("psd_vmask.psd", &PSD_VMASK, NULL, 0, "the vector-masked picture");

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_vmask.psd", NULL, 0, &im, &layers, &count);
    loader_layers_free(layers, count);

    pixel_bgra red   = pixel_bgra_of(0, 0, 255, 255);
    pixel_bgra blue  = pixel_bgra_of(255, 0, 0, 255);
    pixel_bgra green = pixel_bgra_of(0, 255, 0, 255);

    expect_image_is(&im, 0, 0, 0, 0, green, "the vector path did not cut out its interior");
    expect_image_is(&im, 4, 5, 4, 5, red,   "the layer outside its vector path is missing");
    expect_image_is(&im, 8, 5, 8, 5, blue,  "the vector path did not keep its interior");
    expect_image_is(&im, 6, 0, 6, 0, green, "the vector mask leaked beyond its path");
    image_fini(&im);
}

/* ------------------ T41.6 a clipped layer follows the layer beneath it */

static void t41_6_a_clipped_layer_covers_only_its_base(void)
{
    require_fixture_psd_clip_psd();
    check_fixture("psd_clip.psd", &PSD_CLIP, NULL, 0, "the clipped picture");

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_clip.psd", NULL, 0, &im, &layers, &count);

    expect(count == 3, "psd_clip.psd lists %d layers", count);
    expect(layers && layers[0].name && strcmp(layers[0].name, "Clipped") == 0,
           "the first layer is not the clipped one");
    loader_layers_free(layers, count);
    layers = NULL;

    pixel_bgra red   = pixel_bgra_of(0, 0, 255, 255);
    pixel_bgra blue  = pixel_bgra_of(255, 0, 0, 255);
    pixel_bgra clear = pixel_bgra_of(0, 0, 0, 0);

    expect_image_is(&im, 4, 5, 4, 5, blue,  "a clipped layer did not paint over its base");
    expect_image_is(&im, 6, 5, 6, 5, clear, "a clipped layer painted outside its base");
    expect_image_is(&im, 1, 5, 1, 5, red,   "the base layer underneath is missing");
    image_fini(&im);
}

/* -------------------------- T41.7 blending ranges remap a channel */

static void t41_7_blending_ranges_remap_the_red_channel(void)
{
    require_fixture_psd_blendif_psd();
    check_fixture("psd_blendif.psd", &PSD_BLENDIF, NULL, 0, "the blended-range picture");

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_blendif.psd", NULL, 0, &im, &layers, &count);
    loader_layers_free(layers, count);

    /* Red 100 inside the range 0..125 moves into 200..250: 200 + 100 * 50 / 125. */
    expect_image_is(&im, 3, 3, 3, 3, pixel_bgra_of(0, 0, 240, 255),
                    "the range-mapped red channel");
    image_fini(&im);
}

/* --------------------------- T41.8 a group's opacity dims its layers */

static void t41_8_a_group_opacity_dims_its_layers(void)
{
    require_fixture_psd_gopacity_psd();
    check_fixture("psd_gopacity.psd", &PSD_GROPACITY, NULL, 0, "the group-opacity picture");

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_gopacity.psd", NULL, 0, &im, &layers, &count);

    expect(count == 3, "psd_gopacity.psd lists %d layers", count);
    expect(layers && layers[1].name && strcmp(layers[1].name, "Group/Inside") == 0,
           "the layer inside the group is named \"%s\"", layers ? layers[1].name : "");
    loader_layers_free(layers, count);

    pixel_bgra full    = pixel_bgra_of(0, 255, 0, 255);
    pixel_bgra dimmed  = pixel_bgra_of(127, 127, 127, 255);

    expect_image_is(&im, 1, 1, 1, 1, full,   "the layer outside the group is dimmed");
    expect_image_is(&im, 5, 4, 5, 4, dimmed, "the layer inside the group is not dimmed by the group");
    image_fini(&im);
}

/* --------------------- T41.9 a solid-colour record paints and toggles */

static void t41_9_a_solid_colour_record_paints_and_toggles(void)
{
    require_fixture_psd_fill_psd();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_fill.psd", NULL, 0, &im, &layers, &count);

    expect(count == 2, "psd_fill.psd lists %d layers; a fill record is a layer", count);
    if (layers) {
        expect(layers[0].name && strcmp(layers[0].name, "Solid") == 0,
              "the fill record is named \"%s\"", layers[0].name ? layers[0].name : "");
        expect(layers[0].file_visible, "the fill record reports itself hidden");
    }
    loader_layers_free(layers, count);

    expect_psd_composite(&im, &PSD_FILL, NULL, "the picture with the fill record");

    const bool off[2] = { false, true };
    Image down; image_init(&down, test_app());
    LayerState* out = NULL;
    int n = 0;
    psd_picture("psd_fill.psd", off, 2, &down, &out, &n);
    loader_layers_free(out, n);
    expect_psd_composite(&down, &PSD_FILL, off, "the picture with the fill record out");
    image_fini(&down);
    image_fini(&im);
}

/* ------------------------------- T41.10 a 16-bit layer decodes */

static void t41_10_a_16_bit_layer_decodes(void)
{
    require_fixture_psd_depth16_psd();
    check_fixture("psd_depth16.psd", &PSD_DEPTH16, NULL, 0, "the 16-bit picture");
}

/* ------------------------------- T41.11 a 32-bit layer decodes */

static void t41_11_a_32_bit_layer_decodes(void)
{
    require_fixture_psd_depth32_psd();
    check_fixture("psd_depth32.psd", &PSD_DEPTH32, NULL, 0, "the 32-bit picture");
}

/* ----------------------- T41.12 grayscale and bitmap files decode */

static void t41_12_grayscale_and_bitmap_files_decode(void)
{
    require_fixture_psd_gray_psd();
    require_fixture_psd_bitmap_psd();

    check_fixture("psd_gray.psd",   &PSD_GRAY,   NULL, 0, "the grayscale picture");
    check_fixture("psd_bitmap.psd", &PSD_BITMAP, NULL, 0, "the bitmap picture");
}

/* ---------------- T41.13 indexed, CMYK, Lab and multichannel decode */

static void t41_13_indexed_cmyk_lab_and_multichannel_decode(void)
{
    require_fixture_psd_indexed_psd();
    require_fixture_psd_cmyk_psd();
    require_fixture_psd_lab_psd();
    require_fixture_psd_multi_psd();

    check_fixture("psd_indexed.psd", &PSD_INDEXED, NULL, 0, "the indexed picture");
    check_fixture("psd_cmyk.psd",    &PSD_CMYK,    NULL, 0, "the CMYK picture");
    check_fixture("psd_multi.psd",   &PSD_MULTI,   NULL, 0, "the multichannel picture");
    check_fixture("psd_lab.psd",     &PSD_LAB,     NULL, 0, "the Lab picture");
}

/* ---------------- T41.14 a layer of a masked PSB can be toggled off */

static void t41_14_a_masked_psb_layer_toggles(void)
{
    require_fixture_psd_psb_mask_psb();

    Image im; image_init(&im, test_app());
    LayerState* layers = NULL;
    int count = 0;
    psd_picture("psd_psb_mask.psb", NULL, 0, &im, &layers, &count);
    loader_layers_free(layers, count);
    expect_psd_composite(&im, &PSD_PSB_MASK, NULL, "the masked psb picture");

    const bool off[2] = { false, true };
    Image down; image_init(&down, test_app());
    LayerState* out = NULL;
    int n = 0;
    psd_picture("psd_psb_mask.psb", off, 2, &down, &out, &n);
    loader_layers_free(out, n);
    expect_psd_composite(&down, &PSD_PSB_MASK, off, "the psb with its masked layer out");
    image_fini(&down);
    image_fini(&im);
}

/* ------------------ T41.15 the embedded thumbnail is the preview */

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

static void t41_15_the_embedded_thumbnail_is_the_preview(void)
{
    require_fixture_psd_thumb_psd();

    const Loader* l = psd_handler();
    LoaderCtx* ctx = psd_open_fixture("psd_thumb.psd", l);
    if (!ctx) return;

    ThumbCapture cap;
    memset(&cap, 0, sizeof cap);
    LoadStatus st = l->load(ctx, thumb_sink, &cap, NULL, NULL);
    l->close(ctx);

    expect(st == LOAD_OK, "the preview pass of psd_thumb.psd failed: %s", util_last_error());
    expect(cap.got, "psd_thumb.psd handed over no preview");
    expect(cap.w == 5 && cap.h == 4, "the thumbnail preview is %dx%d, the resource is 5x4",
           cap.w, cap.h);

    pixel_bgra* got  = (pixel_bgra*)malloc(5 * 4 * sizeof(pixel_bgra));
    pixel_bgra* want = (pixel_bgra*)malloc(5 * 4 * sizeof(pixel_bgra));
    if (!got || !want) {
        expect(false, "out of memory for the thumbnail comparison");
        free(got);
        free(want);
        return;
    }
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 5; ++x) {
            got[(size_t)y * 5 + (size_t)x]  = cap.px[y * 64 + x];
            want[(size_t)y * 5 + (size_t)x] = fixture_expected_pixel(4321, x, y);
        }
    }
    Frame f = test_frame_view(got, 5, 4);
    Frame e = test_frame_view(want, 5, 4);
    expect_region_like(&f, 0, 0, 4, 3, &e, 0, 0, 0,
                       "the thumbnail of psd_thumb.psd is not the resource's picture");
    free(got);
    free(want);
}

/* ------------------ T41.16 the composite beats the thumbnail */

static void t41_16_the_flattened_composite_wins_the_thumbnail(void)
{
    PsdLayerSpec layer;
    memset(&layer, 0, sizeof layer);
    layer.right   = 12;
    layer.bottom  = 10;
    layer.seed    = 2020;
    layer.alpha   = 255;
    layer.opacity = 255;
    layer.visible = true;
    layer.name    = "Only";

    PsdSpec spec;
    memset(&spec, 0, sizeof spec);
    spec.w = 12; spec.h = 10; spec.layers = &layer; spec.layer_count = 1;
    spec.preview_seed = 7001;
    spec.thumb_seed   = 7002;
    expect(fixture_write_psd_spec("psd_both.psd", &spec),
           "the composite-plus-thumbnail fixture could not be written");

    const Loader* l = psd_handler();
    LoaderCtx* ctx = psd_open_fixture("psd_both.psd", l);
    if (!ctx) return;

    ThumbCapture cap;
    memset(&cap, 0, sizeof cap);
    LoadStatus st = l->load(ctx, thumb_sink, &cap, NULL, NULL);
    l->close(ctx);

    expect(st == LOAD_OK, "the preview pass of psd_both.psd failed: %s", util_last_error());
    expect(cap.got, "psd_both.psd handed over no preview");
    expect(cap.w == 12 && cap.h == 10, "the preview is %dx%d, the composite plane is 12x10",
           cap.w, cap.h);

    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 12; ++x)
            expect(cap.px[y * 64 + x] == fixture_expected_pixel(7001, x, y),
                   "pixel %d,%d came from the thumbnail, not the composite", x, y);
}

/* ---------------- T41.17 every layer of a mask file toggles in the band */

static void t41_17_the_band_toggles_a_masked_layer(Window* win)
{
    require_fixture_psd_mask_psd();

    Frame* f = test_scene(win, "psd_mask.psd", 700, 500);
    Render* r = window_render(win);
    Media* item = render_media(r);
    LoaderThread* loader = media_loader(item);

    expect(media_layer_count(item) == 4, "the media holds %d psd layers", media_layer_count(item));
    expect(media_toggle_layer(item, 0), "layer 0 could not be flipped");
    render_recompose(r);
    expect(test_loader_wait_recomposed(loader, 2000), "the recompose never came to rest");

    const bool down[4] = { false, true, true, true };
    while (test_loader_pending_stages(loader) > 0) media_poll(item);
    const Image* shown = test_media_image(item);
    if (shown) expect_psd_composite(shown, &PSD_MASK, down, "the picture after the band flip");

    expect(media_layer_visible(item, 0) == false, "layer 0 is still painted after the flip");
    test_frame_free(f);
}

/* ------------- T41.18 a group's markers bound its layers in the file itself */

/* A whole-file byte source for libopenpsd. The buffer outlives the stream. */
typedef struct PsdMemBuf { const char* data; size_t len; size_t pos; } PsdMemBuf;

static int64_t psd_mem_read (psd_stream_t* s, void* out, size_t count, void* u)
{
    PsdMemBuf* b = (PsdMemBuf*)u;
    if (b->pos >= b->len) return 0;
    size_t n = count > b->len - b->pos ? b->len - b->pos : count;
    memcpy(out, b->data + b->pos, n);
    b->pos += n;
    return (int64_t)n;
}

static int64_t psd_mem_write(psd_stream_t* s, const void* in, size_t count, void* u)
{ (void)s; (void)in; (void)count; (void)u; return -1; }

static int64_t psd_mem_seek (psd_stream_t* s, int64_t off, void* u)
{
    PsdMemBuf* b = (PsdMemBuf*)u;
    if (off < 0 || (size_t)off > b->len) return -1;
    b->pos = (size_t)off;
    return off;
}

static int64_t psd_mem_tell (psd_stream_t* s, void* u)
{ (void)s; return (int64_t)((PsdMemBuf*)u)->pos; }

static void t41_18_the_group_markers_in_the_file_bound_its_layers(void)
{
    require_fixture_psd_groups_psd();

    char* path  = fixture_path("psd_groups.psd");
    size_t len  = 0;
    char* bytes = heap_read_file(path, &len);
    free(path);

    expect(bytes != NULL, "psd_groups.psd could not be read: %s", util_last_error());
    if (!bytes) return;

    PsdMemBuf src = { bytes, len, 0 };
    psd_stream_vtable_t v = {0};
    v.read  = psd_mem_read;
    v.write = psd_mem_write;
    v.seek  = psd_mem_seek;
    v.tell  = psd_mem_tell;

    psd_stream_t* stream = psd_stream_create_custom(NULL, &v, &src);
    expect(stream != NULL, "the byte source of psd_groups.psd could not be made");
    if (!stream) { free(bytes); return; }

    psd_status_t st = PSD_OK;
    psd_document_t* doc = psd_parse_ex(stream, NULL, &st);
    psd_stream_destroy(stream);
    free(bytes);

    expect(doc != NULL, "openpsd could not parse psd_groups.psd: %s", psd_error_string(st));
    if (!doc) return;

    int32_t total = 0;
    psd_document_get_layer_count(doc, &total);
    expect(total == 8, "psd_groups.psd carries %d records, not 8", total);

    /* Records run bottom-up, and Photoshop places a group's name record above
     * the layers it holds and its closing divider below them: from the bottom
     * of the file up, Base, the two dividers, Inside, Off, Gift, Wrap, Top. */
    static const int    want_kind[8]  = { 0, 2, 2, 0, 1, 0, 1, 0 };
    static const char*  want_name[8]  = { "Base", "", "", "Inside", "Off", "Gift", "Wrap", "Top" };
    static const char*  kind_text[3]  = { "a plain layer", "a group opener", "a group divider" };

    for (int32_t i = 0; i < total && i < 8; ++i) {
        psd_layer_features_t f;
        expect(psd_document_get_layer_features(doc, i, &f) == PSD_OK,
               "record %d could not be read", i);

        int kind = f.is_group_start ? 1 : f.is_group_end ? 2 : 0;
        expect(kind == want_kind[i], "record %d is %s, expected %s",
               i, kind_text[kind], kind_text[want_kind[i]]);

        const uint8_t* name = NULL;
        size_t name_len = 0;
        psd_document_get_layer_name(doc, i, &name, &name_len);

        char own[16] = {0};
        if (name && name_len < sizeof own) memcpy(own, name, name_len);
        expect(strcmp(own, want_name[i]) == 0, "record %d is named \"%s\", not \"%s\"",
               i, own, want_name[i]);
    }

    psd_document_free(doc);
}

const Test phase41_psd_tests[] = {
    UNIT_TEST("T41.1",  "a raster mask trims its layer",                t41_1_a_raster_mask_trims_the_layer),
    UNIT_TEST("T41.2",  "a mask default fills outside its rectangle",   t41_2_a_mask_default_fills_outside_its_rectangle),
    UNIT_TEST("T41.3",  "an inverted mask keeps the outside",           t41_3_an_inverted_mask_keeps_the_outside),
    UNIT_TEST("T41.4",  "a disabled mask paints the whole layer",       t41_4_a_disabled_mask_paints_the_whole_layer),
    UNIT_TEST("T41.5",  "a vector mask clips its layer",                t41_5_a_vector_mask_clips_its_layer),
    UNIT_TEST("T41.6",  "a clipped layer covers only its base",         t41_6_a_clipped_layer_covers_only_its_base),
    UNIT_TEST("T41.7",  "blending ranges remap the red channel",        t41_7_blending_ranges_remap_the_red_channel),
    UNIT_TEST("T41.8",  "a group opacity dims the layers inside it",    t41_8_a_group_opacity_dims_its_layers),
    UNIT_TEST("T41.9",  "a solid-colour record paints and toggles",     t41_9_a_solid_colour_record_paints_and_toggles),
    UNIT_TEST("T41.10", "a 16-bit layer decodes",                       t41_10_a_16_bit_layer_decodes),
    UNIT_TEST("T41.11", "a 32-bit layer decodes",                       t41_11_a_32_bit_layer_decodes),
    UNIT_TEST("T41.12", "grayscale and bitmap files decode",            t41_12_grayscale_and_bitmap_files_decode),
    UNIT_TEST("T41.13", "indexed, CMYK, Lab and multichannel decode",   t41_13_indexed_cmyk_lab_and_multichannel_decode),
    UNIT_TEST("T41.14", "a masked psb layer toggles",                   t41_14_a_masked_psb_layer_toggles),
    UNIT_TEST("T41.15", "the embedded thumbnail is the preview",        t41_15_the_embedded_thumbnail_is_the_preview),
    UNIT_TEST("T41.16", "the flattened composite wins the thumbnail",   t41_16_the_flattened_composite_wins_the_thumbnail),
    INTEGRATION_TEST("T41.17", "the band toggles a masked psd layer",   t41_17_the_band_toggles_a_masked_layer),
    UNIT_TEST("T41.18", "the group markers in the file bound its layers", t41_18_the_group_markers_in_the_file_bound_its_layers),
    { NULL }
};
