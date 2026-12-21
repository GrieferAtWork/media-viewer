#include "../definc.h"

#include "test_phase33_dds.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_dds.h"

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
   Phase 33 (DDS): the .dds handler - the "DDS " magic and the 124-byte header,
   the channel masks, luminance and alpha-only formats, the BC1/BC2/BC3 blocks,
   the DX10 extension, mip levels, cancellation and failure reports.

         dds_rgba.dds        16x12, 32-bit RGBA masks, seed 300.
         dds_bgra.dds        8x8, 32-bit BGRA masks, seed 301.
         dds_rgb24.dds       10x6, 24-bit, no alpha, seed 302.
         dds_565.dds         9x7, 16-bit 5:6:5, seed 303.
         dds_4444.dds        8x8, 16-bit 4:4:4:4, seed 304.
         dds_lum8.dds        8x6, 8-bit luminance, seed 305.
         dds_lum16.dds       6x4, 16-bit luminance, seed 306.
         dds_a8.dds          5x5, alpha only, seed 307.
         dds_r10a2.dds       8x8, 10:10:10:2, seed 308.
         dds_bc1.dds         8x8, DXT1, one colour per block, seed 309.
         dds_bc1_trans.dds   8x8, DXT1, every texel the transparent index.
         dds_bc1_ramp.dds    8x8, DXT1, indices 0,1,2,3 across each block.
         dds_bc2.dds         8x8, DXT3, per texel alpha, seed 311.
         dds_bc3.dds         8x8, DXT5, per block alpha, seed 312.
         dds_dx10.dds        8x8, DX10 header, R8G8B8A8, seed 313.
         dds_dx10_bc3.dds    8x8, DX10 header, BC3, seed 314.
         dds_bc1_odd.dds     6x5, DXT1: the clipped last block row and column.
         dds_mip.dds         8x8 RGBA plus three smaller mip levels.
         dds_*bad*.dds       headers that refuse themselves.
         dds_cut.dds         8x8 RGBA with only three pixel rows.
         dds_short.dds       the magic and 56 header bytes.
         dds_odd.bin         dds bytes under an unknown extension.
         dds_as_txt.txt      dds bytes under a text extension.
         png_as_dds.dds      a PNG under a dds name.
      -------------------------------------------------------------------------- */

/* ------------------------------------------------------------- fixture helpers */

static const Loader* dds_handler(void)
{
    const Loader* l = loader_find_format(FMT_DDS);
    expect(l && loader_decoder_ready(l), "the dds handler is not wired up");
    return l;
}

static LoadStatus dds_open(const char* fixture, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = dds_handler();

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

/* The picture of a fixture; false when the reader refused it. */
static bool dds_picture(const char* fixture, Image* out)
{
    const Loader* l = dds_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    FrameInfo fi;

    expect(dds_open(fixture, true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "%s could not be opened: %s", fixture, util_last_error());
    if (!ctx) return false;

    bool ok = (l->first(ctx, out, true, &fi, NULL, NULL) == LOAD_OK);
    if (!ok) expect(false, "%s produced no frame: %s", fixture, util_last_error());

    l->close(ctx);
    return ok;
}

/* Every pixel of `im` is the value the fixture's surface stores at (x,y). */
static void expect_dds_pixels(const Image* im, const DdsSpec* spec, const char* what)
{
    expect(im->w == spec->w && im->h == spec->h, "%s decoded to %dx%d", what, im->w, im->h);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            pixel_bgra got  = test_image_px(im, x, y);
            pixel_bgra want = fixture_dds_pixel(spec, x, y);

            expect(got == want,
                   "%s pixel %d,%d is (%d,%d,%d,%d); the surface stores (%d,%d,%d,%d)",
                   what, x, y,
                   pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got), pixel_bgra_geta(got),
                   pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want), pixel_bgra_geta(want));
        }
    }
}

/* A predicate that fires on its `stop_at`-th call. */
typedef struct CancelCounter { int calls; int stop_at; } CancelCounter;

static bool counter_cancel(void* cookie)
{
    CancelCounter* c = (CancelCounter*)cookie;
    return ++c->calls >= c->stop_at;
}

/* ---------------- T33.1 .dds names route to the reader */

static void t33_1_dds_names_route_to_the_reader(void)
{
    const Loader* l = dds_handler();
    expect(strcmp(l->name, "dds reader") == 0, "the dds handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the dds handler's kind is %s",
           mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the dds handler has no open/close");
    expect(l->first != NULL, "the dds handler has no first frame");
    expect(l->next == NULL, "a single-surface dds file has a frame walker");
    expect(l->seek == NULL, "a dds surface can be addressed by index");
    expect(l->load == NULL, "the dds handler reads no embedded preview");
    expect(l->text == NULL, "the dds handler reads text");
    expect(l->raster == NULL, "a dds surface is not rasterized on demand");
    expect(!loader_is_animated(l), "the dds reader reports a frame walk");

    static const char* names[] = { "pic.dds", "PIC.DDS" };
    for (size_t i = 0; i < countof(names); ++i) {
        expect(mediatype_format_from_extension(names[i]) == FMT_DDS,
               "%s is not read as a dds surface", names[i]);
    }
    expect(mediatype_format_from_extension("pic.ddsc") == FMT_UNKNOWN, ".ddsc is a known format");

    expect(mediatype_kind_of_format(FMT_DDS) == KIND_IMAGE, "dds is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_DDS)));
    expect(strcmp(mediatype_format_name(FMT_DDS), "dds") == 0,
           "the format name is %s", mediatype_format_name(FMT_DDS));
}

/* ---------------- T33.2 the magic identifies the surface */

static void t33_2_the_magic_identifies_the_surface(void)
{
    require_fixture_png_as_dds();
    require_fixture_dds_short();
    require_fixture_dds_odd_bin();
    require_fixture_dds_as_txt_txt();
    require_fixture_dds_bc2();
    require_fixture_dds_rgba();
    require_fixture_dds_rgb24();

    static const struct { const char* name; int w, h; } cases[] = {
        { "dds_rgba.dds",     16, 12 },
        { "dds_rgb24.dds",    10,  6 },
        { "dds_bc2.dds",       8,  8 },
        { "dds_odd.bin",       16, 12 },
        { "dds_as_txt.txt",     8,  8 },
        { "dds_short.dds",     16, 12 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        char* path = fixture_path(cases[i].name);
        MediaProbe p;
        expect(test_mediatype_probe_file(path, &p),
               "%s could not be probed: %s", cases[i].name, mediatype_error_text(&p));
        free(path);

        expect(p.format == FMT_DDS, "%s is read as %s: %s", cases[i].name,
               mediatype_format_name(p.format), mediatype_error_text(&p));
        expect(p.from_header, "%s was identified by its extension", cases[i].name);
        expect(p.kind == KIND_IMAGE, "%s is kind %s", cases[i].name,
               mediatype_kind_name(p.kind));
        expect(strstr(mediatype_error_text(&p), "DDS ") != NULL,
               "the rule that matched %s is '%s'", cases[i].name, mediatype_error_text(&p));
        mediatype_probe_fini(&p);
    }

    /* A file holding only part of the header is still settled by the magic. */
    char* path = fixture_path("dds_short.dds");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "dds_short.dds could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_DDS && p.from_header,
           "dds_short.dds is read as %s: %s", mediatype_format_name(p.format),
           mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* A PNG under a dds name stays a PNG. */
    path = fixture_path("png_as_dds.dds");
    expect(test_mediatype_probe_file(path, &p),
           "png_as_dds.dds could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_PNG, "png_as_dds.dds is read as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);
}

/* ---------------- T33.3 open reports the surface's geometry */

static void t33_3_open_reports_the_geometry(void)
{
    require_fixture_dds_bc1_odd();
    require_fixture_dds_dx10();
    require_fixture_dds_lum16();
    require_fixture_dds_mip();
    require_fixture_dds_rgba();
    static const struct { const char* name; int w, h; } cases[] = {
        { "dds_rgba.dds",      16, 12 },
        { "dds_bc1_odd.dds",    6,  5 },
        { "dds_dx10.dds",       8,  8 },
        { "dds_lum16.dds",      6,  4 },
        { "dds_mip.dds",        8,  8 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(dds_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());
        if (!ctx) continue;

        expect(info.width == cases[i].w && info.height == cases[i].h,
               "%s reports %dx%d; the header says %dx%d", cases[i].name,
               info.width, info.height, cases[i].w, cases[i].h);
        expect(info.frames == 1, "%s reports %d frames", cases[i].name, info.frames);
        expect(info.loops == 1, "%s loops %d times", cases[i].name, info.loops);
        expect(info.can_seek, "%s cannot be seeked", cases[i].name);

        dds_handler()->close(ctx);
    }
}

/* ---------------- T33.4 the masks name the channels */

static void t33_4_the_masks_name_the_channels(void)
{
    require_fixture_dds_565();
    require_fixture_dds_4444();
    require_fixture_dds_bgra();
    require_fixture_dds_r10a2();
    require_fixture_dds_rgb24();
    require_fixture_dds_rgba();
    static const struct { const char* name; const DdsSpec* spec; } cases[] = {
        { "dds_rgba.dds",  &DDS_RGBA },
        { "dds_bgra.dds",  &DDS_BGRA },
        { "dds_rgb24.dds", &DDS_RGB24 },
        { "dds_565.dds",   &DDS_565 },
        { "dds_4444.dds",  &DDS_4444 },
        { "dds_r10a2.dds", &DDS_R10A2 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        Image im;
        image_init(&im, test_app());
        if (dds_picture(cases[i].name, &im)) expect_dds_pixels(&im, cases[i].spec, cases[i].name);
        image_fini(&im);
    }

    /* A surface with no alpha mask is opaque. */
    Image im;
    image_init(&im, test_app());
    if (dds_picture("dds_rgb24.dds", &im)) {
        pixel_bgra px = test_image_px(&im, 0, 0);
        expect(pixel_bgra_geta(px) == 255, "a surface without an alpha mask has alpha %d",
               pixel_bgra_geta(px));
        expect(!image_has_alpha(&im), "dds_rgb24.dds reports alpha");
    }
    image_fini(&im);

    /* A 2-bit alpha keeps only four values. */
    image_init(&im, test_app());
    if (dds_picture("dds_r10a2.dds", &im)) {
        pixel_bgra px = test_image_px(&im, 0, 0);
        expect(pixel_bgra_geta(px) == 85, "an alpha of 100 stored in 2 bits reads as %d",
               pixel_bgra_geta(px));
        expect(image_has_alpha(&im), "dds_r10a2.dds reports no alpha");
    }
    image_fini(&im);
}

/* --------------- T33.5 a single channel is luminance or alpha */

static void t33_5_one_channel_is_luminance_or_alpha(void)
{
    require_fixture_dds_a8();
    require_fixture_dds_lum16();
    require_fixture_dds_lum8();

    static const struct { const char* name; const DdsSpec* spec; } cases[] = {
        { "dds_lum8.dds",  &DDS_LUM8 },
        { "dds_lum16.dds", &DDS_LUM16 },
        { "dds_a8.dds",    &DDS_A8 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        Image im;
        image_init(&im, test_app());
        if (dds_picture(cases[i].name, &im)) {
            expect_dds_pixels(&im, cases[i].spec, cases[i].name);
            for (int y = 0; y < im.h; ++y) {
                for (int x = 0; x < im.w; ++x) {
                    pixel_bgra px = test_image_px(&im, x, y);
                    expect(pixel_bgra_getr(px) == pixel_bgra_getg(px) &&
                           pixel_bgra_getg(px) == pixel_bgra_getb(px),
                           "pixel %d,%d of a one-channel surface is (%d,%d,%d)",
                           x, y, pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));
                }
            }
        }
        image_fini(&im);
    }

    /* A 16-bit sample scales to 8 bits without losing its value. */
    expect(fixture_dds_quant(255, 16) == 255 && fixture_dds_quant(128, 16) == 128,
           "a 16-bit luminance sample does not round-trip");
}

/* ---------------- T33.6 BC1 blocks carry two colours */

static void t33_6_bc1_blocks_carry_two_colours(void)
{
    require_fixture_dds_bc1();
    require_fixture_dds_bc1_ramp();
    require_fixture_dds_bc1_trans();
    require_fixture_dds_bc1_opaque();

    Image im;
    image_init(&im, test_app());
    if (dds_picture("dds_bc1.dds", &im)) {
        expect_dds_pixels(&im, &DDS_BC1, "dds_bc1.dds");

        /* Every texel of a block is the block's colour: the 4x4 block at 0,0 is
           one flat colour. */
        pixel_bgra base = test_image_px(&im, 0, 0);
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 4; ++x) {
                pixel_bgra px = test_image_px(&im, x, y);
                expect(px == base, "texel %d,%d of block 0,0 is (%d,%d,%d); "
                       "the block colour is (%d,%d,%d)", x, y,
                       pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px),
                       pixel_bgra_getr(base), pixel_bgra_getg(base), pixel_bgra_getb(base));
            }
        }
        expect(!image_has_alpha(&im), "dds_bc1.dds reports alpha");
    }
    image_fini(&im);

    /* Indices 0, 1, 2 and 3 of a block with colour0 <= colour1: colour0, colour1,
       the midpoint and the transparent entry. */
    image_init(&im, test_app());
    if (dds_picture("dds_bc1_ramp.dds", &im)) {
        expect_dds_pixels(&im, &DDS_BC1_RAMP, "dds_bc1_ramp.dds");

        pixel_bgra mid = test_image_px(&im, 2, 0);
        expect(pixel_bgra_geta(mid) == 255, "the midpoint texel has alpha %d",
               pixel_bgra_geta(mid));
        pixel_bgra inv = test_image_px(&im, 3, 0);
        expect(pixel_bgra_getr(inv) == 0 && pixel_bgra_getg(inv) == 0 &&
               pixel_bgra_getb(inv) == 0 && pixel_bgra_geta(inv) == 0,
               "index 3 of a BC1 block reads as (%d,%d,%d,%d)",
               pixel_bgra_getr(inv), pixel_bgra_getg(inv),
               pixel_bgra_getb(inv), pixel_bgra_geta(inv));
        expect(image_has_alpha(&im), "the transparent BC1 texels report no alpha");
    }
    image_fini(&im);

    /* A block whose two colours are in order and whose texels all use index 3 is
       fully transparent. */
    image_init(&im, test_app());
    if (dds_picture("dds_bc1_trans.dds", &im)) {
        expect_dds_pixels(&im, &DDS_BC1_TRANS, "dds_bc1_trans.dds");
        expect(image_has_alpha(&im), "a fully transparent surface reports no alpha");
        for (int y = 0; y < im.h; ++y) {
            for (int x = 0; x < im.w; ++x) {
                pixel_bgra px = test_image_px(&im, x, y);
                expect(px == 0, "texel %d,%d is (%d,%d,%d,%d)", x, y,
                       pixel_bgra_getr(px), pixel_bgra_getg(px),
                       pixel_bgra_getb(px), pixel_bgra_geta(px));
            }
        }
    }
    image_fini(&im);

    /* A block whose colours are out of order (colour0 > colour1): index 3 is the
       third interpolation and no texel is transparent, not even a black one. */
    image_init(&im, test_app());
    if (dds_picture("dds_bc1_opaque.dds", &im)) {
        expect_dds_pixels(&im, &DDS_BC1_OPAQUE, "dds_bc1_opaque.dds");

        pixel_bgra black = test_image_px(&im, 1, 0);
        expect(pixel_bgra_getr(black) == 0 && pixel_bgra_getg(black) == 0 &&
               pixel_bgra_getb(black) == 0,
               "index 1 of a block with colour1 0 reads as (%d,%d,%d,%d)",
               pixel_bgra_getr(black), pixel_bgra_getg(black),
               pixel_bgra_getb(black), pixel_bgra_geta(black));
        expect(pixel_bgra_geta(black) == 255,
               "a black texel of an opaque BC1 block has alpha %d",
               pixel_bgra_geta(black));
        expect(!image_has_alpha(&im), "dds_bc1_opaque.dds reports alpha");
    }
    image_fini(&im);
}

/* ---------------- T33.7 BC2 stores the alpha of every texel */

static void t33_7_bc2_stores_a_per_texel_alpha(void)
{
    require_fixture_dds_bc2();
    Image im;
    image_init(&im, test_app());
    if (dds_picture("dds_bc2.dds", &im)) {
        expect_dds_pixels(&im, &DDS_BC2, "dds_bc2.dds");

        /* The colour is the block's, the alpha is the texel's. */
        pixel_bgra p0 = test_image_px(&im, 0, 0);
        pixel_bgra p1 = test_image_px(&im, 1, 0);
        expect(pixel_bgra_getr(p0) == pixel_bgra_getr(p1) &&
               pixel_bgra_getg(p0) == pixel_bgra_getg(p1) &&
               pixel_bgra_getb(p0) == pixel_bgra_getb(p1),
               "texels 0,0 and 1,0 of one block differ in colour: "
               "(%d,%d,%d) and (%d,%d,%d)",
               pixel_bgra_getr(p0), pixel_bgra_getg(p0), pixel_bgra_getb(p0),
               pixel_bgra_getr(p1), pixel_bgra_getg(p1), pixel_bgra_getb(p1));
        expect(pixel_bgra_geta(p0) == 255 && pixel_bgra_geta(p1) == 187,
               "the nibbles of texels 0,0 and 1,0 read as %d and %d",
               pixel_bgra_geta(p0), pixel_bgra_geta(p1));
        expect(image_has_alpha(&im), "dds_bc2.dds reports no alpha");
    }
    image_fini(&im);
}

/* ---------------- T33.8 BC3 interpolates two alpha endpoints */

static void t33_8_bc3_interpolates_two_alpha_values(void)
{
    require_fixture_dds_bc3();
    require_fixture_dds_bc3_ramp();
    Image im;
    image_init(&im, test_app());
    if (dds_picture("dds_bc3.dds", &im)) {
        expect_dds_pixels(&im, &DDS_BC3, "dds_bc3.dds");
        pixel_bgra px = test_image_px(&im, 0, 0);
        int a = pixel_bgra_geta(px);
        expect((a < 255) == image_has_alpha(&im), "dds_bc3.dds has alpha %d and reports "
               "the alpha flag %d", a, image_has_alpha(&im) ? 1 : 0);
    }
    image_fini(&im);

    /* alpha0 is the block's alpha, alpha1 is 0: code 0 is alpha0, code 1 is
       alpha1 and codes 2 and 3 step down from alpha0 in sevenths. */
    image_init(&im, test_app());
    if (dds_picture("dds_bc3_ramp.dds", &im)) {
        expect_dds_pixels(&im, &DDS_BC3_RAMP, "dds_bc3_ramp.dds");

        pixel_bgra p0 = test_image_px(&im, 0, 0);
        pixel_bgra p1 = test_image_px(&im, 1, 0);
        pixel_bgra p2 = test_image_px(&im, 2, 0);
        pixel_bgra p3 = test_image_px(&im, 3, 0);
        int a0 = pixel_bgra_geta(p0), a1 = pixel_bgra_geta(p1),
            a2 = pixel_bgra_geta(p2), a3 = pixel_bgra_geta(p3);
        expect(a1 == 0 && a2 == (6 * a0) / 7 && a3 == (5 * a0) / 7,
               "codes 1,2,3 of a block with alpha0=%d give %d, %d, %d", a0, a1, a2, a3);
    }
    image_fini(&im);
}

/* ---------------- T33.9 the DX10 extension names the format */

static void t33_9_the_dx10_header_names_the_format(void)
{
    require_fixture_dds_dx10();
    require_fixture_dds_dx10_bc3();
    require_fixture_dds_bad_dxgi();
    require_fixture_dds_bad_bc4();

    Image im;
    image_init(&im, test_app());
    if (dds_picture("dds_dx10.dds", &im)) expect_dds_pixels(&im, &DDS_DX10, "dds_dx10.dds");
    image_fini(&im);

    image_init(&im, test_app());
    if (dds_picture("dds_dx10_bc3.dds", &im)) expect_dds_pixels(&im, &DDS_DX10_BC3, "dds_dx10_bc3.dds");
    image_fini(&im);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(dds_open("dds_bad_dxgi.dds", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "a surface with dxgi format 98 opened");
    expect(ctx == NULL, "the unknown dxgi format left a context behind");
    expect(strstr(util_last_error(), "dxgi format 98 is not decoded") != NULL,
           "the error for dds_bad_dxgi.dds is \"%s\"", util_last_error());

    ctx = NULL;
    expect(dds_open("dds_bad_bc4.dds", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "a surface with dxgi format 80 (BC4) opened");
    expect(ctx == NULL, "the unknown BC4 format left a context behind");
    expect(strstr(util_last_error(), "BC1..BC3") != NULL,
           "the error for an unsupported BCn format is \"%s\"", util_last_error());
}

/* ------------- T33.10 a surface that is not a multiple of four is clipped */

static void t33_10_a_surface_of_odd_size_is_clipped(void)
{
    require_fixture_dds_bc1_odd();
    Image im;
    image_init(&im, test_app());
    if (dds_picture("dds_bc1_odd.dds", &im)) {
        expect_dds_pixels(&im, &DDS_BC1_ODD, "dds_bc1_odd.dds");
        expect(im.w == 6 && im.h == 5, "dds_bc1_odd.dds decoded to %dx%d", im.w, im.h);

        /* The last block column and row hold texels outside the surface. */
        pixel_bgra got  = test_image_px(&im, 5, 4);
        pixel_bgra want = fixture_dds_pixel(&DDS_BC1_ODD, 5, 4);
        expect(pixel_bgra_getr(got) == pixel_bgra_getr(want) &&
               pixel_bgra_getg(got) == pixel_bgra_getg(want) &&
               pixel_bgra_getb(got) == pixel_bgra_getb(want),
               "texel 5,4 is (%d,%d,%d); its block colour is (%d,%d,%d)",
               pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got),
               pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want));
    }
    image_fini(&im);
}

/* ---------------- T33.11 only the first mip level is read */

static void t33_11_only_the_first_mip_level_is_read(void)
{
    require_fixture_dds_mip();
    Image im;
    image_init(&im, test_app());
    if (dds_picture("dds_mip.dds", &im)) {
        expect_dds_pixels(&im, &DDS_MIP, "dds_mip.dds");
        expect(im.w == 8 && im.h == 8, "dds_mip.dds shows %dx%d; the header declares 8x8",
               im.w, im.h);
    }
    image_fini(&im);
}

/* ---------------- T33.12 a header that refuses itself says why */

static void t33_12_a_bad_header_reports(void)
{
    require_fixture_dds_bad_cc();
    require_fixture_dds_bad_flags();
    require_fixture_dds_bad_masks();
    require_fixture_dds_bad_pfsize();
    require_fixture_dds_bad_size();
    require_fixture_dds_zero_size();

    static const struct { const char* name; const char* why; } cases[] = {
        { "dds_bad_size.dds",    "declares a size of 125" },
        { "dds_bad_flags.dds",   "flags are 1" },
        { "dds_zero_size.dds",   "image is 0x0" },
        { "dds_bad_pfsize.dds",  "pixel format declares a size of 20" },
        { "dds_bad_masks.dds",   "do not fit 32 bits" },
        { "dds_bad_cc.dds",      "fourcc 'RGBG' is not decoded" },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(dds_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
               "%s opened as a surface", cases[i].name);
        expect(ctx == NULL, "%s left a context behind", cases[i].name);
        expect(strstr(util_last_error(), cases[i].why) != NULL,
               "the error for %s is \"%s\"", cases[i].name, util_last_error());
    }

    /* Bits per pixel that are not a whole number of bytes. */
    require_fixture_dds_bad_bits();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(dds_open("dds_bad_bits.dds", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "a surface with 12 bits per pixel opened");
    expect(strstr(util_last_error(), "12 bits per pixel") != NULL,
           "the error for dds_bad_bits.dds is \"%s\"", util_last_error());
}

/* ------------- T33.13 a header shorter than 128 bytes is reported */

static void t33_13_a_short_header_reports(void)
{
    require_fixture_dds_short();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(dds_open("dds_short.dds", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "a 60-byte head opened as a surface");
    expect(ctx == NULL, "the short header left a context behind");
    expect(strstr(util_last_error(), "shorter than 128 bytes") != NULL,
           "the error for dds_short.dds is \"%s\"", util_last_error());
}

/* ---------------- T33.14 pixel data cut short is reported */

static void t33_14_cut_pixel_data_reports(void)
{
    require_fixture_dds_cut();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(dds_open("dds_cut.dds", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "a surface with three of its eight rows opened");
    expect(ctx == NULL, "the cut surface left a context behind");
    expect(strstr(util_last_error(), "ends after 3 of its 8 rows") != NULL,
           "the error for dds_cut.dds is \"%s\"", util_last_error());
}

/* ---------------- T33.15 cancellation stops the row walk */

static void t33_15_cancellation_stops_the_row_walk(void)
{
    require_fixture_dds_rgba();
    long long baseline = test_image_live_buffers();

    CancelCounter done; done.calls = 0; done.stop_at = 1;
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(dds_open("dds_rgba.dds", true, counter_cancel, &done, &ctx, &info) == LOAD_CANCELLED,
           "the decode ignored the cancellation");
    expect(done.calls == 1, "the open stopped after %d checks", done.calls);
    expect(ctx == NULL, "a cancelled decode left a context behind");

    /* The row walk checks the predicate before every row: with 12 rows the fifth
       check trips. */
    done.calls = 0; done.stop_at = 5;
    expect(dds_open("dds_rgba.dds", true, counter_cancel, &done, &ctx, &info) == LOAD_CANCELLED,
           "the row walk ignored the cancellation");
    expect(done.calls == 5, "the row walk stopped after %d checks", done.calls);
    expect(test_image_live_buffers() == baseline, "the cancelled decodes left %d buffers",
           (int)(test_image_live_buffers() - baseline));
}

/* ---------------- T33.16 frame 0 is handed over when asked */

static void t33_16_frame_zero_is_handed_over(void)
{
    require_fixture_dds_bc3();
    const Loader* l = dds_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (dds_open("dds_bc3.dds", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, false, &fi, NULL, NULL) == LOAD_OK,
           "the streaming handover failed: %s", util_last_error());
    expect_dds_pixels(&out, &DDS_BC3, "the handed-over frame");
    expect(test_image_live_buffers() == baseline + 2,
           "the streaming handover left %d buffers", (int)(test_image_live_buffers() - baseline));

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the last call could not take the frame: %s", util_last_error());
    expect_dds_pixels(&out, &DDS_BC3, "the frame taken by the last call");
    expect(fi.delay_ms == FRAME_DELAY_FOREVER, "a still surface reports a delay of %d",
           (int)fi.delay_ms);
    expect(test_image_live_buffers() == baseline + 1,
           "the last call left %d buffers behind", (int)(test_image_live_buffers() - baseline));

    image_fini(&out);
    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");

    /* Without streaming there is no frame to keep: the first call moves it. */
    ctx = NULL;
    if (dds_open("dds_bc3.dds", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    image_init(&out, test_app());
    expect(l->first(ctx, &out, false, &fi, NULL, NULL) == LOAD_OK,
           "the non-streaming handover failed: %s", util_last_error());
    expect_dds_pixels(&out, &DDS_BC3, "the frame the non-streaming reader moved");
    expect(test_image_live_buffers() == baseline + 1,
           "the non-streaming handover left %d buffers", (int)(test_image_live_buffers() - baseline));

    image_fini(&out);
    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the non-streaming decode leaked a buffer");
}

/* ---------------- T33.17 a dds surface on screen is a still image */

static void t33_17_a_dds_surface_on_screen_is_a_still(Window* win)
{
    require_fixture_dds_rgb24();
    Frame* f = test_scene(win, "dds_rgb24.dds", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE, "dds_rgb24.dds is kind %s",
           mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "a dds surface is treated as multi-frame media");
    expect(test_media_format(item) == FMT_DDS, "dds_rgb24.dds is read as %s",
           mediatype_format_name(test_media_format(item)));

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 10 && h == 6, "dds_rgb24.dds reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a dds surface");

    test_frame_free(f);
}

/* ------------- T33.18 a block-compressed surface on screen shows its pixels */

static void t33_18_a_block_compressed_surface_on_screen_shows_pixels(Window* win)
{
    require_fixture_dds_bc1();
    Frame* f = test_scene(win, "dds_bc1.dds", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE, "dds_bc1.dds is kind %s",
           mediatype_kind_name(media_kind(item)));
    expect(test_media_format(item) == FMT_DDS, "dds_bc1.dds is read as %s",
           mediatype_format_name(test_media_format(item)));

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 8 && h == 8, "dds_bc1.dds reports a natural size of %dx%d", w, h);

    const Image* shown = test_media_image(item);
    expect(shown != NULL && image_is_valid(shown), "the surface on screen has no pixels");
    if (shown) expect_dds_pixels(shown, &DDS_BC1, "the block-compressed surface on screen");

    test_frame_free(f);
}

const Test phase33_dds_tests[] = {
    UNIT_TEST("T33.1",  ".dds names route to the reader",              t33_1_dds_names_route_to_the_reader),
    UNIT_TEST("T33.2",  "the magic identifies the surface",            t33_2_the_magic_identifies_the_surface),
    UNIT_TEST("T33.3",  "open reports the surface's geometry",         t33_3_open_reports_the_geometry),
    UNIT_TEST("T33.4",  "the masks name the channels",                 t33_4_the_masks_name_the_channels),
    UNIT_TEST("T33.5",  "one channel is luminance or alpha",           t33_5_one_channel_is_luminance_or_alpha),
    UNIT_TEST("T33.6",  "BC1 blocks carry two colours",                t33_6_bc1_blocks_carry_two_colours),
    UNIT_TEST("T33.7",  "BC2 stores a per-texel alpha",                t33_7_bc2_stores_a_per_texel_alpha),
    UNIT_TEST("T33.8",  "BC3 interpolates two alpha values",           t33_8_bc3_interpolates_two_alpha_values),
    UNIT_TEST("T33.9",  "the DX10 header names the format",            t33_9_the_dx10_header_names_the_format),
    UNIT_TEST("T33.10", "a surface of odd size is clipped",            t33_10_a_surface_of_odd_size_is_clipped),
    UNIT_TEST("T33.11", "only the first mip level is read",            t33_11_only_the_first_mip_level_is_read),
    UNIT_TEST("T33.12", "a header that refuses itself says why",       t33_12_a_bad_header_reports),
    UNIT_TEST("T33.13", "a header shorter than 128 bytes is reported", t33_13_a_short_header_reports),
    UNIT_TEST("T33.14", "pixel data cut short is reported",            t33_14_cut_pixel_data_reports),
    UNIT_TEST("T33.15", "cancellation stops the row walk",             t33_15_cancellation_stops_the_row_walk),
    UNIT_TEST("T33.16", "frame 0 is handed over when asked",           t33_16_frame_zero_is_handed_over),
    INTEGRATION_TEST("T33.17", "a dds surface on screen is a still image",           t33_17_a_dds_surface_on_screen_is_a_still),
    INTEGRATION_TEST("T33.18", "a block-compressed surface on screen shows pixels",  t33_18_a_block_compressed_surface_on_screen_shows_pixels),
    TEST_TABLE_END
};
