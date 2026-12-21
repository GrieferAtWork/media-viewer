#include "../definc.h"

#include "test_phase32_sgi.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_sgi.h"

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
   Phase 32 (SGI): the .sgi/.rgb/.rgba/.bw/.int/.inta handler - the header, the
   plane order, the bottom-row-first scanlines, the sample sizes, the alpha
   plane, the run-length tables, cancellation and failure reports.

        sgi_gray.sgi         24x16, one plane, 1 byte, seed 200.
        sgi_rgb.sgi          20x12, three planes, 1 byte, seed 201.
        sgi_rgba.sgi         16x10, four planes, 1 byte, seed 202.
        sgi_rgb16.sgi        12x8, three planes, 2 bytes, seed 203.
        sgi_rgba16.sgi       12x8, four planes, 2 bytes, seed 204.
        sgi_rle_*.sgi        the pictures above, run-length encoded.
        sgi_dim1.sgi         dimension 1: 5 wide, height 1 whatever ysize says.
        sgi_dim2.sgi         dimension 2: 8x4, one plane.
        sgi_scale16.sgi      3x2, one plane, samples 65535, 32767, 257, 256, 128, 0.
        sgi_rle_maxrun.sgi   127x1: one token covers the whole row.
        sgi_rle_term8/16.sgi terminators written as 80 and 00 80.
        sgi_rle_unsort.sgi   10x4, 2-byte samples: blocks out of table order,
                             with gaps, odd offsets and one reused block.
        sgi_rle_extra.sgi    a row finished before its block ends.
        sgi_*bad*.sgi        headers that refuse themselves.
        sgi_le.sgi           the magic read little endian.
        sgi_truncated.sgi    a head of 300 bytes.
        sgi_cut.sgi          plain pixel data cut after 3 of 8 scanlines.
        sgi_huge.sgi         65535x65535 with 4 planes of 2-byte samples.
        sgi_rle_*bad*.sgi    tables and blocks that refuse themselves.
        sgi_odd.bin          sgi bytes under an unknown extension.
        sgi_as_txt.txt       sgi bytes under a text extension.
        png_as_sgi.sgi       a PNG under an sgi name.
     -------------------------------------------------------------------------- */

/* ------------------------------------------------------------- fixture helpers */

static const Loader* sgi_handler(void)
{
    const Loader* l = loader_find_format(FMT_SGI);
    expect(l && loader_decoder_ready(l), "the sgi handler is not wired up");
    return l;
}

static LoadStatus sgi_open(const char* fixture, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = sgi_handler();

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

/* Decode the picture of a fixture into `out`; false when it failed. */
static bool sgi_decode(const char* fixture, Image* out)
{
    const Loader* l = sgi_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    FrameInfo fi;

    expect(sgi_open(fixture, true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "%s could not be opened: %s", fixture, util_last_error());
    if (!ctx) return false;

    bool ok = (l->first(ctx, out, true, &fi, NULL, NULL) == LOAD_OK);
    if (!ok) expect(false, "%s produced no frame: %s", fixture, util_last_error());

    l->close(ctx);
    return ok;
}

/* Every pixel of `im` is the colour the fixture's picture stores at (x,y). */
static void expect_sgi_pixels(const Image* im, const SgiSpec* spec, const char* what)
{
    expect(im->w == spec->w && im->h == spec->h, "%s decoded to %dx%d", what, im->w, im->h);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            pixel_bgra got  = test_image_px(im, x, y);
            pixel_bgra want = fixture_sgi_pixel(spec, x, y);

            expect(got == want,
                   "%s pixel %d,%d is (%d,%d,%d,%d); the picture stores (%d,%d,%d,%d)",
                   what, x, y,
                   pixel_bgra_getr(got), pixel_bgra_getg(got),
                   pixel_bgra_getb(got), pixel_bgra_geta(got),
                   pixel_bgra_getr(want), pixel_bgra_getg(want),
                   pixel_bgra_getb(want), pixel_bgra_geta(want));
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

/* ---------------- T32.1 .sgi and friends route to the sgi reader */

static void t32_1_sgi_names_route_to_the_reader(void)
{
    const Loader* l = sgi_handler();
    expect(strcmp(l->name, "sgi reader") == 0, "the sgi handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the sgi handler's kind is %s",
           mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the sgi handler has no open/close");
    expect(l->first != NULL, "the sgi handler has no first frame");
    expect(l->next == NULL, "a single-picture sgi file has a frame walker");
    expect(l->seek == NULL, "an sgi picture can be addressed by index");
    expect(l->load == NULL, "the sgi handler reads no embedded preview");
    expect(l->text == NULL, "the sgi handler reads text");
    expect(l->raster == NULL, "an sgi picture is not rasterized on demand");
    expect(!loader_is_animated(l), "the sgi reader reports a frame walk");

    static const char* names[] = { "pic.sgi", "PIC.SGI", "pic.rgb", "pic.rgba",
                                   "pic.bw", "pic.int", "pic.inta" };
    for (size_t i = 0; i < countof(names); ++i) {
        expect(mediatype_format_from_extension(names[i]) == FMT_SGI,
              "%s is not read as an sgi picture", names[i]);
    }
    expect(mediatype_format_from_extension("pic.sgix") == FMT_UNKNOWN, ".sgix is a known format");

    expect(mediatype_kind_of_format(FMT_SGI) == KIND_IMAGE, "sgi is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_SGI)));
    expect(strcmp(mediatype_format_name(FMT_SGI), "sgi") == 0,
           "the format name is %s", mediatype_format_name(FMT_SGI));
}

/* ---------------- T32.2 the magic identifies the picture */

static void t32_2_the_magic_identifies_the_picture(void)
{
    require_fixture_png_as_sgi_sgi();
    require_fixture_sgi_as_txt_txt();
    require_fixture_sgi_gray_sgi();
    require_fixture_sgi_odd_bin();
    require_fixture_sgi_rgb_sgi();
    require_fixture_sgi_rgba_sgi();
    require_fixture_sgi_rle_rgb_sgi();
    static const struct { const char* name; int w, h; } cases[] = {
        { "sgi_gray.sgi",    24, 16 },
        { "sgi_rgb.sgi",     20, 12 },
        { "sgi_rgba.sgi",    16, 10 },
        { "sgi_rle_rgb.sgi", 20, 12 },
        { "sgi_odd.bin",     20, 12 },
        { "sgi_as_txt.txt",  12,  8 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        char* path = fixture_path(cases[i].name);
        MediaProbe p;
        expect(test_mediatype_probe_file(path, &p),
               "%s could not be probed: %s", cases[i].name, mediatype_error_text(&p));
        free(path);

        expect(p.format == FMT_SGI, "%s is read as %s: %s", cases[i].name,
               mediatype_format_name(p.format), mediatype_error_text(&p));
        expect(p.from_header, "%s was identified by its extension", cases[i].name);
        expect(p.kind == KIND_IMAGE, "%s is kind %s", cases[i].name,
               mediatype_kind_name(p.kind));
        expect(strstr(mediatype_error_text(&p), "01 DA") != NULL,
               "the rule that matched %s is '%s'", cases[i].name, mediatype_error_text(&p));
        mediatype_probe_fini(&p);
    }

    /* A PNG under an sgi name stays a PNG. */
    char* path = fixture_path("png_as_sgi.sgi");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "png_as_sgi.sgi could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_PNG, "png_as_sgi.sgi is read as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);
}

/* ---------------- T32.3 open reports the picture's geometry */

static void t32_3_open_reports_the_geometry(void)
{
    require_fixture_sgi_dim1_sgi();
    require_fixture_sgi_dim2_sgi();
    require_fixture_sgi_gray_sgi();
    require_fixture_sgi_rgb_sgi();
    require_fixture_sgi_rgba16_sgi();
    require_fixture_sgi_rle_gray_sgi();
    require_fixture_sgi_rle_unsort_sgi();
    static const struct { const char* name; int w, h; } cases[] = {
        { "sgi_gray.sgi",     24, 16 },
        { "sgi_rgb.sgi",      20, 12 },
        { "sgi_rgba16.sgi",   12,  8 },
        { "sgi_rle_gray.sgi", 24, 16 },
        { "sgi_dim1.sgi",      5,  1 },
        { "sgi_dim2.sgi",      8,  4 },
        { "sgi_rle_unsort.sgi", 10, 4 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(sgi_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());
        if (!ctx) continue;

        expect(info.width == cases[i].w && info.height == cases[i].h,
               "%s reports %dx%d; the header says %dx%d", cases[i].name,
               info.width, info.height, cases[i].w, cases[i].h);
        expect(info.frames == 1, "%s reports %d frames", cases[i].name, info.frames);
        expect(info.loops == 1, "%s loops %d times", cases[i].name, info.loops);
        expect(info.can_seek, "%s cannot be seeked", cases[i].name);

        sgi_handler()->close(ctx);
    }
}

/* ---------------- T32.4 the magic is big-endian only */

static void t32_4_a_little_endian_magic_is_none(void)
{
    require_fixture_sgi_le_sgi();
    char* path = fixture_path("sgi_le.sgi");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "sgi_le.sgi could not be probed: %s", mediatype_error_text(&p));
    free(path);

    expect(p.format == FMT_SGI, "sgi_le.sgi is read as %s",
           mediatype_format_name(p.format));
    expect(!p.from_header, "the little-endian head identified sgi_le.sgi as an sgi picture");
    expect(!strstr(mediatype_error_text(&p), "01 DA"),
           "the little-endian head matched the sgi magic: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(sgi_open("sgi_le.sgi", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "a little-endian head opened as an sgi picture");
    expect(strstr(util_last_error(), "01 DA") != NULL,
           "the error for sgi_le.sgi is \"%s\"", util_last_error());
    expect(ctx == NULL, "a little-endian head left a context behind");
}

/* ------- T32.5 the planes follow one another and the bottom row comes first */

static void t32_5_planes_are_separate_and_rows_bottom_first(void)
{
    require_fixture_sgi_rgb16_sgi();
    require_fixture_sgi_rgb_sgi();
    require_fixture_sgi_rgba16_sgi();
    require_fixture_sgi_rgba_sgi();
    static const struct { const char* name; const SgiSpec* spec; } cases[] = {
        { "sgi_rgb.sgi",     &SGI_RGB },
        { "sgi_rgba.sgi",    &SGI_RGBA },
        { "sgi_rgb16.sgi",   &SGI_RGB16 },
        { "sgi_rgba16.sgi",  &SGI_RGBA16 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        Image im;
        image_init(&im, test_app());
        if (sgi_decode(cases[i].name, &im)) expect_sgi_pixels(&im, cases[i].spec, cases[i].name);
        image_fini(&im);
    }

    /* The plane order is red, green, blue: the stored planes are not the BGRA
       order the viewer draws with. */
    Image im;
    image_init(&im, test_app());
    if (sgi_decode("sgi_rgb.sgi", &im)) {
        pixel_bgra got  = test_image_px(&im, 0, 0);
        pixel_bgra want = fixture_sgi_pixel(&SGI_RGB, 0, 0);
        expect(pixel_bgra_getr(got) == pixel_bgra_getr(want) &&
               pixel_bgra_getg(got) == pixel_bgra_getg(want) &&
               pixel_bgra_getb(got) == pixel_bgra_getb(want),
               "pixel 0,0 is (%d,%d,%d); the planes store (%d,%d,%d)",
               pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got),
               pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want));
    }
    image_fini(&im);
}

/* --------------- T32.6 one plane is gray, three planes are a colour */

static void t32_6_one_plane_is_gray(void)
{
    require_fixture_sgi_gray_sgi();
    Image im;
    image_init(&im, test_app());
    if (sgi_decode("sgi_gray.sgi", &im)) {
        expect_sgi_pixels(&im, &SGI_GRAY, "sgi_gray.sgi");
        for (int y = 0; y < im.h; ++y) {
            for (int x = 0; x < im.w; ++x) {
                pixel_bgra px = test_image_px(&im, x, y);
                expect(pixel_bgra_getr(px) == pixel_bgra_getg(px) &&
                       pixel_bgra_getg(px) == pixel_bgra_getb(px),
                       "pixel %d,%d of a one-plane picture is (%d,%d,%d)",
                       x, y, pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));
            }
        }
        expect(!image_has_alpha(&im), "sgi_gray.sgi reports alpha");
    }
    image_fini(&im);
}

/* ---------------------- T32.7 the fourth plane carries the alpha */

static void t32_7_the_fourth_plane_carries_alpha(void)
{
    require_fixture_sgi_rgb_sgi();
    require_fixture_sgi_rgba16_sgi();
    require_fixture_sgi_rgba_sgi();
    Image im;
    image_init(&im, test_app());
    if (sgi_decode("sgi_rgba.sgi", &im)) {
        expect_sgi_pixels(&im, &SGI_RGBA, "sgi_rgba.sgi");
        expect(image_has_alpha(&im), "sgi_rgba.sgi reports no alpha");
    }
    image_fini(&im);

    image_init(&im, test_app());
    if (sgi_decode("sgi_rgb.sgi", &im)) {
        pixel_bgra px = test_image_px(&im, 0, 0);
        expect(pixel_bgra_geta(px) == 255, "a picture with three planes has alpha %d",
               pixel_bgra_geta(px));
        expect(!image_has_alpha(&im), "sgi_rgb.sgi reports alpha");
    }
    image_fini(&im);

    /* A 2-byte alpha is scaled like every other sample: 65535 is opaque. */
    image_init(&im, test_app());
    if (sgi_decode("sgi_rgba16.sgi", &im)) {
        expect_sgi_pixels(&im, &SGI_RGBA16, "sgi_rgba16.sgi");
        expect(image_has_alpha(&im), "sgi_rgba16.sgi reports no alpha");
    }
    image_fini(&im);
}

/* ----------------- T32.8 a 2-byte sample is divided by 257 */

static void t32_8_two_byte_samples_are_scaled(void)
{
    require_fixture_sgi_scale16_sgi();
    static const unsigned int stored[6] = { 65535u, 32767u, 257u, 256u, 128u, 0u };

    Image im;
    image_init(&im, test_app());
    if (sgi_decode("sgi_scale16.sgi", &im)) {
        expect(im.w == 3 && im.h == 2, "sgi_scale16.sgi decoded to %dx%d", im.w, im.h);

        /* Scanline 0 is the bottom row, so the samples written first sit in
           display row 1. */
        for (int x = 0; x < 3; ++x) {
            pixel_bgra px = test_image_px(&im, x, 1);
            int want = fixture_sgi_scaled(stored[x]);
            expect(pixel_bgra_getr(px) == want && pixel_bgra_getg(px) == want &&
                   pixel_bgra_getb(px) == want && pixel_bgra_geta(px) == 255,
                   "sample %u at %d,1 reads as (%d,%d,%d,%d); dividing by 257 gives %d",
                   stored[x], x, pixel_bgra_getr(px), pixel_bgra_getg(px),
                   pixel_bgra_getb(px), pixel_bgra_geta(px), want);
        }
        for (int x = 0; x < 3; ++x) {
            pixel_bgra px = test_image_px(&im, x, 0);
            int want = fixture_sgi_scaled(stored[3 + x]);
            expect(pixel_bgra_getr(px) == want && pixel_bgra_getg(px) == want &&
                   pixel_bgra_getb(px) == want,
                   "sample %u at %d,0 reads as %d,%d,%d",
                   stored[3 + x], x, pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));
        }
        expect(!image_has_alpha(&im), "sgi_scale16.sgi reports alpha");
    }
    image_fini(&im);
}

/* ---------------- T32.9 dimensions 1 and 2 hold a single plane */

static void t32_9_dimensions_one_and_two_hold_one_plane(void)
{
    require_fixture_sgi_dim1_sgi();
    require_fixture_sgi_dim2_sgi();
    static const struct { const char* name; const SgiSpec* spec; } cases[] = {
        { "sgi_dim1.sgi", &SGI_DIM1 },
        { "sgi_dim2.sgi", &SGI_DIM2 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        Image im;
        image_init(&im, test_app());
        if (sgi_decode(cases[i].name, &im)) {
            expect_sgi_pixels(&im, cases[i].spec, cases[i].name);
            expect(im.h == cases[i].spec->h, "%s has %d rows; the reader takes %d",
                  cases[i].name, im.h, cases[i].spec->h);
        }
        image_fini(&im);
    }

    /* A one-scanline picture ignores its ysize: the header says 7, the picture
       has one row. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (sgi_open("sgi_dim1.sgi", true, NULL, NULL, &ctx, &info) == LOAD_OK) {
        expect(info.height == 1, "dimension 1 reports a height of %d", info.height);
        sgi_handler()->close(ctx);
    }
}

/* ------------- T32.10 a run-length picture matches its plain picture */

static void t32_10_run_length_pictures_match_plain_ones(void)
{
    require_fixture_sgi_gray_sgi();
    require_fixture_sgi_rgb16_sgi();
    require_fixture_sgi_rgb_sgi();
    require_fixture_sgi_rgba16_sgi();
    require_fixture_sgi_rgba_sgi();
    require_fixture_sgi_rle_gray_sgi();
    require_fixture_sgi_rle_rgb16_sgi();
    require_fixture_sgi_rle_rgb_sgi();
    require_fixture_sgi_rle_rgba16_sgi();
    require_fixture_sgi_rle_rgba_sgi();
    static const struct { const char* plain; const char* rle; const SgiSpec* spec; } cases[] = {
        { "sgi_gray.sgi",     "sgi_rle_gray.sgi",    &SGI_GRAY },
        { "sgi_rgb.sgi",      "sgi_rle_rgb.sgi",     &SGI_RGB },
        { "sgi_rgba.sgi",     "sgi_rle_rgba.sgi",    &SGI_RGBA },
        { "sgi_rgb16.sgi",    "sgi_rle_rgb16.sgi",   &SGI_RGB16 },
        { "sgi_rgba16.sgi",   "sgi_rle_rgba16.sgi",  &SGI_RGBA16 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        Image a, b;
        image_init(&a, test_app());
        image_init(&b, test_app());

        if (sgi_decode(cases[i].plain, &a)) expect_sgi_pixels(&a, cases[i].spec, cases[i].plain);
        if (sgi_decode(cases[i].rle, &b))   expect_sgi_pixels(&b, cases[i].spec, cases[i].rle);

        if (image_is_valid(&a) && image_is_valid(&b) && a.w == b.w && a.h == b.h) {
            for (int y = 0; y < a.h; ++y) {
                for (int x = 0; x < a.w; ++x) {
                    pixel_bgra pa = test_image_px(&a, x, y);
                    pixel_bgra pb = test_image_px(&b, x, y);
                    expect(pa == pb,
                           "%s pixel %d,%d is (%d,%d,%d,%d) and %s is (%d,%d,%d,%d)",
                           cases[i].plain, x, y,
                           pixel_bgra_getr(pa), pixel_bgra_getg(pa),
                           pixel_bgra_getb(pa), pixel_bgra_geta(pa),
                           cases[i].rle, x, y,
                           pixel_bgra_getr(pb), pixel_bgra_getg(pb),
                           pixel_bgra_getb(pb), pixel_bgra_geta(pb));
                }
            }
        }

        image_fini(&a);
        image_fini(&b);
    }
}

/* ------------ T32.11 a run counts samples and a terminator ends the row */

static void t32_11_runs_and_terminators(void)
{
    require_fixture_sgi_rle_extra_sgi();
    require_fixture_sgi_rle_maxrun_sgi();
    require_fixture_sgi_rle_term16_sgi();
    require_fixture_sgi_rle_term8_sgi();
    /* One token covers all 127 samples of the row. */
    Image im;
    image_init(&im, test_app());
    if (sgi_decode("sgi_rle_maxrun.sgi", &im)) {
        expect_sgi_pixels(&im, &SGI_RLE_MAXRUN, "sgi_rle_maxrun.sgi");
    }
    image_fini(&im);

    /* 80 is a terminator too: its count is 0. */
    static const struct { const char* name; const SgiSpec* spec; } cases[] = {
        { "sgi_rle_term8.sgi",  &SGI_RLE_TERM8 },
        { "sgi_rle_term16.sgi", &SGI_RLE_TERM16 },
    };
    for (int i = 0; i < (int)countof(cases); ++i) {
        image_init(&im, test_app());
        if (sgi_decode(cases[i].name, &im)) {
            expect_sgi_pixels(&im, cases[i].spec, cases[i].name);
            expect(!image_has_alpha(&im), "%s reports alpha", cases[i].name);
        }
        image_fini(&im);
    }

    /* A row is complete once it holds its samples: the bytes after it carry
       nothing. */
    image_init(&im, test_app());
    if (sgi_decode("sgi_rle_extra.sgi", &im)) {
        expect(im.w == 6 && im.h == 1, "sgi_rle_extra.sgi decoded to %dx%d", im.w, im.h);
        for (int x = 0; x < im.w; ++x) {
            pixel_bgra px = test_image_px(&im, x, 0);
            expect(pixel_bgra_getr(px) == 100 && pixel_bgra_getg(px) == 100 &&
                   pixel_bgra_getb(px) == 100 && pixel_bgra_geta(px) == 255,
                   "the row past its samples reads as (%d,%d,%d,%d)",
                   pixel_bgra_getr(px), pixel_bgra_getg(px),
                   pixel_bgra_getb(px), pixel_bgra_geta(px));
        }
    }
    image_fini(&im);
}

/* ---------------- T32.12 the blocks need not follow the table order */

static void t32_12_blocks_are_read_at_their_own_offsets(void)
{
    require_fixture_sgi_rle_unsort_sgi();
    Image im;
    image_init(&im, test_app());
    if (sgi_decode("sgi_rle_unsort.sgi", &im)) {
        expect_sgi_pixels(&im, &SGI_RLE_UNSORT, "sgi_rle_unsort.sgi");
        expect(!image_has_alpha(&im), "sgi_rle_unsort.sgi reports alpha");
    }
    image_fini(&im);
}

/* ---------------- T32.13 a header that refuses itself says why */

static void t32_13_a_bad_header_reports(void)
{
    require_fixture_sgi_bad_bpc_sgi();
    require_fixture_sgi_bad_dim_sgi();
    require_fixture_sgi_bad_storage_sgi();
    require_fixture_sgi_cmap1_sgi();
    require_fixture_sgi_cmap2_sgi();
    require_fixture_sgi_cmap3_sgi();
    require_fixture_sgi_zero_height_sgi();
    require_fixture_sgi_zero_width_sgi();
    require_fixture_sgi_zsize2_sgi();
    require_fixture_sgi_zsize5_sgi();
    require_fixture_sgi_zsize_dim2_sgi();
    static const struct { const char* name; const char* why; } cases[] = {
        { "sgi_bad_storage.sgi",    "storage method is 2" },
        { "sgi_bad_bpc.sgi",        "sample size is 4" },
        { "sgi_bad_dim.sgi",        "dimension is 4" },
        { "sgi_cmap1.sgi",          "pixel kind is 1" },
        { "sgi_cmap2.sgi",          "pixel kind is 2" },
        { "sgi_cmap3.sgi",          "pixel kind is 3" },
        { "sgi_zsize2.sgi",         "declares 2 planes" },
        { "sgi_zsize5.sgi",         "declares 5 planes" },
        { "sgi_zsize_dim2.sgi",     "declares 3 planes" },
        { "sgi_zero_width.sgi",     "width is 0" },
        { "sgi_zero_height.sgi",    "height is 0" },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(sgi_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
               "%s opened as a picture", cases[i].name);
        expect(ctx == NULL, "%s left a context behind", cases[i].name);
        expect(strstr(util_last_error(), cases[i].why) != NULL,
               "the error for %s is \"%s\"", cases[i].name, util_last_error());
    }
}

/* ------------- T32.14 a header shorter than 512 bytes fails to decode */

static void t32_14_a_short_header_reports(void)
{
    require_fixture_sgi_truncated_sgi();
    char* path = fixture_path("sgi_truncated.sgi");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "sgi_truncated.sgi could not be probed: %s", mediatype_error_text(&p));
    free(path);

    expect(p.format == FMT_SGI, "sgi_truncated.sgi is read as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(sgi_open("sgi_truncated.sgi", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "a 300-byte head opened as a picture");
    expect(ctx == NULL, "the short header left a context behind");
    expect(strstr(util_last_error(), "shorter than 512 bytes") != NULL,
           "the error for sgi_truncated.sgi is \"%s\"", util_last_error());
    expect(strstr(util_last_error(), "300") != NULL,
           "the error for sgi_truncated.sgi is \"%s\"", util_last_error());
}

/* ------------ T32.15 the pixel data size is measured in 64 bits */

static void t32_15_the_data_size_needs_64_bits(void)
{
    require_fixture_sgi_huge_sgi();
    long long needed = 512LL + 65535LL * 65535LL * 4LL * 2LL;
    expect(needed == 34358690312LL, "65535x65535 with 4 planes of 2 bytes needs %lld bytes",
           needed);
    expect(needed > 0xFFFFFFFFLL, "the pixel data of sgi_huge.sgi fits in 32 bits");

    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(sgi_open("sgi_huge.sgi", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "sgi_huge.sgi could not be opened: %s", util_last_error());
    if (!ctx) return;

    expect(info.width == 65535 && info.height == 65535, "sgi_huge.sgi reports %dx%d",
           info.width, info.height);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    expect(sgi_handler()->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_ERROR,
           "sgi_huge.sgi decoded a picture: %s", util_last_error());
    expect(strstr(util_last_error(), "ends after 0 of its 262140 scanlines") != NULL,
           "the error for sgi_huge.sgi is \"%s\"", util_last_error());
    expect(!image_is_valid(&out), "the failed decode left pixels behind");

    sgi_handler()->close(ctx);
    image_fini(&out);

    expect(test_image_live_buffers() == baseline, "sgi_huge.sgi left %d buffers behind",
           (int)(test_image_live_buffers() - baseline));
}

/* ---------------- T32.16 plain pixel data cut short is reported */

static void t32_16_cut_pixel_data_reports(void)
{
    require_fixture_sgi_cut_sgi();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(sgi_open("sgi_cut.sgi", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "sgi_cut.sgi could not be opened: %s", util_last_error());
    if (!ctx) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    expect(sgi_handler()->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_ERROR,
           "the cut picture produced a frame");
    expect(strstr(util_last_error(), "ends after 3 of its 8 scanlines") != NULL,
           "the error for sgi_cut.sgi is \"%s\"", util_last_error());
    image_fini(&out);

    sgi_handler()->close(ctx);
}

/* ----------------- T32.17 a bad run-length table is reported */

static void t32_17_a_bad_run_length_table_reports(void)
{
    require_fixture_sgi_rle_biglen_sgi();
    require_fixture_sgi_rle_lowoffset_sgi();
    require_fixture_sgi_rle_pastend_sgi();
    require_fixture_sgi_rle_tables_sgi();
    static const struct { const char* name; const char* why; } cases[] = {
        { "sgi_rle_lowoffset.sgi", "before the compressed data at 520" },
        { "sgi_rle_pastend.sgi",   "past the end of the file" },
        { "sgi_rle_biglen.sgi",    "is 19 bytes" },
        { "sgi_rle_tables.sgi",    "tables are shorter than 8 bytes" },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(sgi_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());
        if (!ctx) continue;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;
        expect(sgi_handler()->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_ERROR,
               "%s produced a picture", cases[i].name);
        expect(strstr(util_last_error(), cases[i].why) != NULL,
               "the error for %s is \"%s\"", cases[i].name, util_last_error());
        image_fini(&out);

        sgi_handler()->close(ctx);
    }
}

/* ------------ T32.18 a scanline that ends too early is reported */

static void t32_18_a_short_scanline_reports(void)
{
    require_fixture_sgi_rle_cut_sgi();
    require_fixture_sgi_rle_over_sgi();
    require_fixture_sgi_rle_short_sgi();
    static const struct { const char* name; const char* why; } cases[] = {
        { "sgi_rle_short.sgi", "ends after 4 of its 6 samples" },
        { "sgi_rle_over.sgi",  "runs 5 samples at sample 0" },
        { "sgi_rle_cut.sgi",   "literal run of 3 samples" },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(sgi_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());
        if (!ctx) continue;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;
        expect(sgi_handler()->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_ERROR,
               "%s produced a picture", cases[i].name);
        expect(strstr(util_last_error(), cases[i].why) != NULL,
               "the error for %s is \"%s\"", cases[i].name, util_last_error());
        image_fini(&out);

        sgi_handler()->close(ctx);
    }
}

/* ------------------- T32.19 cancellation stops the decode */

static void t32_19_cancellation_stops_the_decode(void)
{
    require_fixture_sgi_gray_sgi();
    long long baseline = test_image_live_buffers();

    /* Already cancelled: the header is never read. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    CancelCounter done; done.calls = 0; done.stop_at = 1;
    LoadStatus st = sgi_open("sgi_gray.sgi", true, counter_cancel, &done, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a decode cancelled at the start returned %d", (int)st);
    expect(done.calls == 1, "a decode cancelled at the start checked %d times", done.calls);
    expect(ctx == NULL, "a decode cancelled at the start left a context behind");

    /* Cancelled partway through the scanlines. */
    if (sgi_open("sgi_gray.sgi", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    done.calls = 0; done.stop_at = 1;
    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    expect(sgi_handler()->first(ctx, &out, true, &fi, counter_cancel, &done) == LOAD_CANCELLED,
           "the first frame ignored the cancellation");
    expect(done.calls == 1, "the first frame stopped after %d checks", done.calls);

    /* The row walk checks the predicate before every scanline: with 16 rows
       the fifth check trips. */
    done.calls = 0; done.stop_at = 5;
    expect(sgi_handler()->first(ctx, &out, true, &fi, counter_cancel, &done) == LOAD_CANCELLED,
           "the scanline walk ignored the cancellation");
    expect(done.calls == 5, "the scanline walk stopped after %d checks", done.calls);
    expect(!image_is_valid(&out), "the cancelled decode left pixels behind");

    image_fini(&out);
    sgi_handler()->close(ctx);

    expect(test_image_live_buffers() == baseline, "the cancelled decodes left %d buffers",
           (int)(test_image_live_buffers() - baseline));
}

/* ------------------ T32.20 frame 0 is handed over when asked */

static void t32_20_frame_zero_is_handed_over(void)
{
    require_fixture_sgi_gray_sgi();
    const Loader* l = sgi_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (sgi_open("sgi_gray.sgi", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, false, &fi, NULL, NULL) == LOAD_OK,
           "the non-streaming handover failed: %s", util_last_error());
    expect_sgi_pixels(&out, &SGI_GRAY, "the handed-over frame");
    expect(test_image_live_buffers() == baseline + 1,
           "the handover left %d buffers behind", (int)(test_image_live_buffers() - baseline));

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the last call could not take the frame: %s", util_last_error());
    expect_sgi_pixels(&out, &SGI_GRAY, "the frame taken by the last call");
    expect(test_image_live_buffers() == baseline + 1,
           "the last call left %d buffers behind", (int)(test_image_live_buffers() - baseline));

    image_fini(&out);
    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ---------------- T32.21 an sgi picture on screen is a still image */

static void t32_21_an_sgi_picture_on_screen_is_a_still(Window* win)
{
    require_fixture_sgi_rgb_sgi();
    Frame* f = test_scene(win, "sgi_rgb.sgi", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE, "sgi_rgb.sgi is kind %s",
           mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "an sgi picture is treated as multi-frame media");
    expect(test_media_format(item) == FMT_SGI, "sgi_rgb.sgi is read as %s",
           mediatype_format_name(test_media_format(item)));

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 20 && h == 12, "sgi_rgb.sgi reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for an sgi picture");

    test_frame_free(f);
}

/* ---------------- T32.22 a run-length picture on screen shows its pixels */

static void t32_22_a_run_length_picture_on_screen_shows_pixels(Window* win)
{
    require_fixture_sgi_rle_rgb_sgi();
    Frame* f = test_scene(win, "sgi_rle_rgb.sgi", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE, "sgi_rle_rgb.sgi is kind %s",
           mediatype_kind_name(media_kind(item)));
    expect(test_media_format(item) == FMT_SGI, "sgi_rle_rgb.sgi is read as %s",
           mediatype_format_name(test_media_format(item)));

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 20 && h == 12, "sgi_rle_rgb.sgi reports a natural size of %dx%d", w, h);

    const Image* shown = test_media_image(item);
    expect(shown != NULL && image_is_valid(shown), "the picture on screen has no pixels");
    if (shown) expect_sgi_pixels(shown, &SGI_RGB, "the run-length picture on screen");

    test_frame_free(f);
}

const Test phase32_sgi_tests[] = {
    UNIT_TEST("T32.1",  ".sgi and friends route to the reader",        t32_1_sgi_names_route_to_the_reader),
    UNIT_TEST("T32.2",  "the magic identifies the picture",            t32_2_the_magic_identifies_the_picture),
    UNIT_TEST("T32.3",  "open reports the picture's geometry",         t32_3_open_reports_the_geometry),
    UNIT_TEST("T32.4",  "the magic is big-endian only",                t32_4_a_little_endian_magic_is_none),
    UNIT_TEST("T32.5",  "the planes are separate and rows bottom first", t32_5_planes_are_separate_and_rows_bottom_first),
    UNIT_TEST("T32.6",  "one plane is gray, three are a colour",       t32_6_one_plane_is_gray),
    UNIT_TEST("T32.7",  "the fourth plane carries the alpha",          t32_7_the_fourth_plane_carries_alpha),
    UNIT_TEST("T32.8",  "a 2-byte sample is divided by 257",           t32_8_two_byte_samples_are_scaled),
    UNIT_TEST("T32.9",  "dimensions 1 and 2 hold a single plane",      t32_9_dimensions_one_and_two_hold_one_plane),
    UNIT_TEST("T32.10", "a run-length picture matches its plain one",  t32_10_run_length_pictures_match_plain_ones),
    UNIT_TEST("T32.11", "a run counts samples, a terminator ends it",  t32_11_runs_and_terminators),
    UNIT_TEST("T32.12", "the blocks are read at their own offsets",    t32_12_blocks_are_read_at_their_own_offsets),
    UNIT_TEST("T32.13", "a header that refuses itself says why",       t32_13_a_bad_header_reports),
    UNIT_TEST("T32.14", "a header shorter than 512 bytes is reported", t32_14_a_short_header_reports),
    UNIT_TEST("T32.15", "the pixel data size needs 64 bits",           t32_15_the_data_size_needs_64_bits),
    UNIT_TEST("T32.16", "plain pixel data cut short is reported",      t32_16_cut_pixel_data_reports),
    UNIT_TEST("T32.17", "a bad run-length table is reported",          t32_17_a_bad_run_length_table_reports),
    UNIT_TEST("T32.18", "a scanline that ends too early is reported",  t32_18_a_short_scanline_reports),
    UNIT_TEST("T32.19", "cancellation stops the decode",               t32_19_cancellation_stops_the_decode),
    UNIT_TEST("T32.20", "frame 0 is handed over when asked",           t32_20_frame_zero_is_handed_over),
    INTEGRATION_TEST("T32.21", "an sgi picture on screen is a still",  t32_21_an_sgi_picture_on_screen_is_a_still),
    INTEGRATION_TEST("T32.22", "a run-length picture on screen shows its pixels", t32_22_a_run_length_picture_on_screen_shows_pixels),
    TEST_TABLE_END
};
