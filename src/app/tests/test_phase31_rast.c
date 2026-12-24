#include "../application_windows.h"
#include "../definc.h"

#include "test_phase31_rast.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_rast.h"

#include <stdio.h>
#include <string.h>
#include <commctrl.h>

#include "../anim.h"
#include "../image.h"
#include "../loader.h"
#include "../media.h"
#include "../mediatype.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../util.h"
#include "../window.h"

/* --------------------------------------------------------------------------
   Phase 31 (Sun Raster): the .ras/.sun/.sunras/.im1/.im8/.im24/.im32 handler -
   the big-endian header, colour maps, the padded rows of every depth, the
   run-length stream, concatenated pictures, cancellation and failure reports.

       rast_mono.ras       24x16, 1 bit, no map, seed 140.
       rast_4bit.ras       13x7, 4 bits, no map, seed 141.
       rast_8bit.ras       10x8, 8 bits, no map, seed 142.
       rast_map_rgb.ras    12x9, 8 bits, 768-byte RGB map, seed 143.
       rast_map_raw.ras    12x9, 4 bits, 16-byte raw map, seed 144.
       rast_map_1bit.ras   8x6, 1 bit, 6-byte RGB map, seed 145.
       rast_map_long.ras   8x6, 1 bit, 768-byte RGB map: only two entries matter.
       rast_rgb24.ras      16x12, 24 bits, type 3 (red first), seed 147.
       rast_bgr24.ras      16x12, 24 bits, type 1 (blue first), seed 147.
       rast_rgba.ras       8x6, 32 bits, type 3, alpha per pixel, seed 148.
       rast_bgra32.ras     8x6, 32 bits, type 1, alpha per pixel, seed 149.
       rast_map24.ras      6x5, 24 bits carrying a map the reader skips.
       rast_rle8.ras       9x4, 8 bits, run-length, flat 200 with a 128 pixel.
       rast_rle1.ras       24x16, 1 bit, run-length.
       rast_rle4.ras       13x7, 4 bits, run-length.
       rast_rle24.ras      6x4, 24 bits, run-length, type 3.
       rast_rle32.ras      6x4, 32 bits, run-length.
       rast_wronglen.ras   10x8, 8 bits, length field 0.
       rast_biglen.ras     10x8, 8 bits, length field 99999.
       rast_two.ras        two pictures: 24x16 1-bit and 10x8 8-bit, junk between.
       rast_*bad*.ras      headers that refuse themselves.
       rast_type4/5/65535  valid headers, pixel data the reader does not know.
       rast_le.ras         the magic read little endian.
       rast_truncated.ras  a head of 20 bytes.
       rast_cut.ras        pixel data cut after 3 of 16 rows.
       rast_rle_cut.ras    a run-length stream cut inside a run.
       rast_odd.bin        raster bytes under an unknown extension.
       rast_as_txt.txt     raster bytes under a text extension.
       png_as_rast.ras     a PNG under a raster name.
       not_rast.ras        eight bytes that are no raster at all.
    -------------------------------------------------------------------------- */

/* ------------------------------------------------------------- fixture helpers */

static const Loader* rast_handler(void)
{
    const Loader* l = loader_find_format(FMT_RAST);
    expect(l && loader_decoder_ready(l), "the sun raster handler is not wired up");
    return l;
}

static LoadStatus rast_open(const char* fixture, bool streaming,
                            CancelCheckFn cancel, void* cookie,
                            LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = rast_handler();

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

/* Decode picture `index` of a fixture into `out`; false when it failed. */
static bool rast_decode(const char* fixture, int index, Image* out)
{
    const Loader* l = rast_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    FrameInfo fi;

    expect(rast_open(fixture, true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "%s could not be opened: %s", fixture, util_last_error());
    if (!ctx) return false;

    bool ok;
    if (index == 0) {
        ok = (l->first(ctx, out, true, &fi, NULL, NULL) == LOAD_OK);
    } else {
        ok = (l->seek(ctx, index, out, &fi, NULL, NULL) == LOAD_OK);
    }
    if (!ok) expect(false, "%s picture %d produced no frame: %s", fixture, index,
                    util_last_error());

    l->close(ctx);
    return ok;
}

/* Every pixel of `im` is the colour the fixture's picture stores at (x,y). */
static void expect_rast_pixels(const Image* im, const RastSpec* spec, const char* what)
{
    expect(im->w == spec->w && im->h == spec->h, "%s decoded to %dx%d", what, im->w, im->h);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            pixel_bgra got  = test_image_px(im, x, y);
            pixel_bgra want = fixture_rast_pixel(spec, x, y);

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

/* ---------------- T31.1 .ras and friends route to the sun raster reader */

static void t31_1_raster_is_routed_to_the_reader(void)
{
    const Loader* l = rast_handler();
    expect(strcmp(l->name, "sun raster reader") == 0, "the raster handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the raster handler's kind is %s",
           mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the raster handler has no open/close");
    expect(l->first != NULL, "the raster handler has no first frame");
    expect(l->next != NULL, "a file of several pictures has no frame walker");
    expect(l->seek != NULL, "raster pictures cannot be addressed by index");
    expect(l->load == NULL, "the raster handler reads no embedded preview");
    expect(l->text == NULL, "the raster handler reads text");
    expect(l->raster == NULL, "a raster picture is not rasterized on demand");
    expect(loader_is_animated(l), "the raster reader reports no frame walk");

    static const char* names[] = { "pic.ras", "PIC.RAS", "pic.sun", "pic.sunras",
                                   "pic.im1", "pic.im8", "pic.im24", "pic.im32" };
    for (size_t i = 0; i < countof(names); ++i) {
        expect(mediatype_format_from_extension(names[i]) == FMT_RAST,
               "%s is not read as a sun raster", names[i]);
    }
    expect(mediatype_format_from_extension("pic.rsz") == FMT_UNKNOWN, ".rsz is a known format");

    expect(mediatype_kind_of_format(FMT_RAST) == KIND_IMAGE, "sun raster is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_RAST)));
    expect(strcmp(mediatype_format_name(FMT_RAST), "sun raster") == 0,
           "the format name is %s", mediatype_format_name(FMT_RAST));
}

/* ------------- T31.2 the big-endian magic identifies the picture */

static void t31_2_the_magic_identifies_the_picture(void)
{
    require_fixture_rast_4bit_ras();
    require_fixture_rast_as_txt_txt();
    require_fixture_rast_mono_ras();
    require_fixture_rast_odd_bin();
    require_fixture_rast_rgba_ras();
    static const struct { const char* name; int w, h; } cases[] = {
        { "rast_mono.ras",    24, 16 },
        { "rast_4bit.ras",    13,  7 },
        { "rast_rgba.ras",     8,  6 },
        { "rast_odd.bin",      24, 16 },
        { "rast_as_txt.txt",   10,  8 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        char* path = fixture_path(cases[i].name);
        MediaProbe p;
        expect(test_mediatype_probe_file(path, &p),
               "%s could not be probed: %s", cases[i].name, mediatype_error_text(&p));
        free(path);

        expect(p.format == FMT_RAST, "%s is read as %s: %s", cases[i].name,
               mediatype_format_name(p.format), mediatype_error_text(&p));
        expect(p.from_header, "%s was identified by its extension", cases[i].name);
        expect(p.kind == KIND_IMAGE, "%s is kind %s", cases[i].name,
               mediatype_kind_name(p.kind));
        expect(strstr(mediatype_error_text(&p), "59 A6 6A 95") != NULL,
               "the rule that matched %s is '%s'", cases[i].name, mediatype_error_text(&p));
        mediatype_probe_fini(&p);
    }
}

/* ---------------- T31.3 open reports the geometry of every picture */

static void t31_3_open_reports_geometry(void)
{
    require_fixture_rast_4bit_ras();
    require_fixture_rast_map_rgb_ras();
    require_fixture_rast_mono_ras();
    require_fixture_rast_rle8_ras();
    require_fixture_rast_two_ras();
    require_fixture_rast_wronglen_ras();
    static const struct { const char* name; int w, h, frames; } cases[] = {
        { "rast_mono.ras",     24, 16, 1 },
        { "rast_4bit.ras",     13,  7, 1 },
        { "rast_map_rgb.ras",  12,  9, 1 },
        { "rast_rle8.ras",      9,  4, 1 },
        { "rast_wronglen.ras", 10,  8, 1 },
        { "rast_two.ras",      24, 16, 2 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(rast_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());
        if (!ctx) continue;

        expect(info.width == cases[i].w && info.height == cases[i].h,
               "%s reports %dx%d; the widest/tallest picture is %dx%d",
               cases[i].name, info.width, info.height, cases[i].w, cases[i].h);
        expect(info.frames == cases[i].frames, "%s reports %d frames", cases[i].name,
               info.frames);
        expect(info.loops == 1, "%s loops %d times", cases[i].name, info.loops);
        expect(info.can_seek, "%s cannot be seeked", cases[i].name);

        rast_handler()->close(ctx);
    }
}

/* --------------- T31.4 a little-endian head is not a Sun Raster */

static void t31_4_a_little_endian_head_is_none(void)
{
    require_fixture_rast_le_ras();
    char* path = fixture_path("rast_le.ras");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "rast_le.ras could not be probed: %s", mediatype_error_text(&p));
    free(path);

    expect(p.format == FMT_RAST, "rast_le.ras is read as %s",
           mediatype_format_name(p.format));
    expect(!p.from_header, "the little-endian head identified rast_le.ras as a raster");
    expect(!strstr(mediatype_error_text(&p), "59 A6 6A 95"),
           "the little-endian head matched the raster magic: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(rast_open("rast_le.ras", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "the little-endian head opened as a raster");
    expect(strstr(util_last_error(), "no magic 59 A6 6A 95") != NULL,
           "the error for rast_le.ras is \"%s\"", util_last_error());
    expect(ctx == NULL, "a little-endian head left a context behind");
}

/* ---------- T31.5 a picture with no map uses the ramp its depth implies */

static void t31_5_a_mapless_picture_uses_its_ramp(void)
{
    require_fixture_rast_4bit_ras();
    require_fixture_rast_8bit_ras();
    require_fixture_rast_mono_ras();
    static const struct { const char* name; const RastSpec* spec; } cases[] = {
        { "rast_mono.ras", &RAST_MONO },
        { "rast_4bit.ras", &RAST_4BIT },
        { "rast_8bit.ras", &RAST_8BIT },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        Image im;
        image_init(&im, test_app());
        if (rast_decode(cases[i].name, 0, &im)) {
            expect_rast_pixels(&im, cases[i].spec, cases[i].name);
            expect(!image_has_alpha(&im), "%s reports alpha", cases[i].name);
        }
        image_fini(&im);
    }

    /* The 1-bit ramp is black for a set bit and white for a clear one; the
       4-bit ramp runs from 0 to 255 in steps of 17; an 8-bit pixel is its own
       gray value. */
    Image im;
    image_init(&im, test_app());
    if (rast_decode("rast_mono.ras", 0, &im)) {
        for (int y = 0; y < im.h; ++y) {
            for (int x = 0; x < im.w; ++x) {
                pixel_bgra px = test_image_px(&im, x, y);
                unsigned bit = fixture_rast_index(&RAST_MONO, x, y);
                int v = bit ? 0 : 255;
                expect(pixel_bgra_getr(px) == v && pixel_bgra_getg(px) == v &&
                       pixel_bgra_getb(px) == v,
                       "bit %u at %d,%d reads as %d,%d,%d", bit, x, y,
                       pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));
            }
        }
    }
    image_fini(&im);
}

/* --------------- T31.6 a row ends in padding bytes, not pixels */

static void t31_6_a_row_ends_in_padding_bytes(void)
{
    require_fixture_rast_4bit_ras();
    /* width * depth bits rounded up to a whole 16-bit word. */
    static const struct { int w, depth; size_t row; } cases[] = {
        { 24,  1, 4 },
        { 13,  4, 8 },
        { 10,  8, 10 },
        { 16, 24, 48 },
        {  8, 32, 32 },
    };
    for (size_t i = 0; i < countof(cases); ++i) {
        size_t got = fixture_rast_row_bytes(cases[i].w, cases[i].depth);
        expect(got == cases[i].row, "a %d-pixel row of %d bits takes %u bytes; the rule says %u",
              cases[i].w, cases[i].depth, (unsigned)got, (unsigned)cases[i].row);
    }

    /* 13 pixels of 4 bits are 52 bits: eight bytes, twelve of them padding. */
    Image im;
    image_init(&im, test_app());
    if (rast_decode("rast_4bit.ras", 0, &im)) {
        expect(im.w == 13, "rast_4bit.ras has %d columns", im.w);
        expect(image_byte_count(&im) == (size_t)13 * 7 * 4,
               "rast_4bit.ras holds %u pixels", (unsigned)(image_byte_count(&im) / 4));
        expect_rast_pixels(&im, &RAST_4BIT, "rast_4bit.ras");
    }
    image_fini(&im);
}

/* -------------------- T31.7 the colour map is read before the pixels */

static void t31_7_colour_maps_are_read(void)
{
    require_fixture_rast_map24_ras();
    require_fixture_rast_map_1bit_ras();
    require_fixture_rast_map_long_ras();
    require_fixture_rast_map_raw_ras();
    require_fixture_rast_map_rgb_ras();
    static const struct { const char* name; const RastSpec* spec; } cases[] = {
        { "rast_map_rgb.ras",  &RAST_MAP_RGB },  /* 256 RGB entries, three planes */
        { "rast_map_raw.ras",  &RAST_MAP_RAW },  /* 16 gray values, one per index */
        { "rast_map_1bit.ras", &RAST_MAP_1 },    /* three entries for two bits */
        { "rast_map_long.ras", &RAST_MAP_LONG }, /* 256 entries a 1-bit depth cannot reach */
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        Image im;
        image_init(&im, test_app());
        if (rast_decode(cases[i].name, 0, &im)) {
            expect_rast_pixels(&im, cases[i].spec, cases[i].name);
            expect(!image_has_alpha(&im), "%s reports alpha", cases[i].name);
        }
        image_fini(&im);
    }

    /* A map on a 24-bit picture is read and skipped: the pixels carry their
       own colour. */
    Image im;
    image_init(&im, test_app());
    if (rast_decode("rast_map24.ras", 0, &im))
        expect_rast_pixels(&im, &RAST_MAP24, "rast_map24.ras");
    image_fini(&im);
}

/* ------------------- T31.8 a 24-bit picture's channel order follows its type */

static void t31_8_24_bit_channels_follow_the_type(void)
{
    require_fixture_rast_bgr24_ras();
    require_fixture_rast_rgb24_ras();
    Image rgb, bgr;
    image_init(&rgb, test_app());
    image_init(&bgr, test_app());

    if (rast_decode("rast_rgb24.ras", 0, &rgb)) expect_rast_pixels(&rgb, &RAST_RGB24, "rast_rgb24.ras");
    if (rast_decode("rast_bgr24.ras", 0, &bgr)) expect_rast_pixels(&bgr, &RAST_BGR24, "rast_bgr24.ras");

    /* The two files store the same colour, one red-first and one blue-first. */
    if (image_is_valid(&rgb) && image_is_valid(&bgr) && rgb.w == bgr.w && rgb.h == bgr.h) {
        for (int y = 0; y < rgb.h; ++y) {
            for (int x = 0; x < rgb.w; ++x) {
                pixel_bgra a = test_image_px(&rgb, x, y);
                pixel_bgra b = test_image_px(&bgr, x, y);
                expect(pixel_bgra_getr(a) == pixel_bgra_getr(b) &&
                       pixel_bgra_getg(a) == pixel_bgra_getg(b) &&
                       pixel_bgra_getb(a) == pixel_bgra_getb(b),
                       "type 3 pixel %d,%d is (%d,%d,%d) and type 1 is (%d,%d,%d)",
                       x, y, pixel_bgra_getr(a), pixel_bgra_getg(a), pixel_bgra_getb(a),
                           pixel_bgra_getr(b), pixel_bgra_getg(b), pixel_bgra_getb(b));
            }
        }
    }

    image_fini(&rgb);
    image_fini(&bgr);
}

/* ----------------------------- T31.9 a 32-bit pixel carries its alpha */

static void t31_9_a_32_bit_pixel_carries_alpha(void)
{
    require_fixture_rast_alpha0_ras();
    require_fixture_rast_alpha_diff_ras();
    require_fixture_rast_alpha_flat_ras();
    require_fixture_rast_bgra32_ras();
    require_fixture_rast_rgba_ras();
    static const struct { const char* name; const RastSpec* spec; } cases[] = {
        { "rast_rgba.ras",  &RAST_RGBA },
        { "rast_bgra32.ras", &RAST_BGRA },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        Image im;
        image_init(&im, test_app());
        if (rast_decode(cases[i].name, 0, &im)) {
            expect_rast_pixels(&im, cases[i].spec, cases[i].name);
            expect(image_has_alpha(&im), "%s reports no alpha", cases[i].name);
        }
        image_fini(&im);
    }

    /* The byte after the colour holds no colour: it is the alpha of the pixel. */
    Image im;
    image_init(&im, test_app());
    if (rast_decode("rast_rgba.ras", 0, &im)) {
        pixel_bgra px = test_image_px(&im, 0, 0);
        expect(pixel_bgra_geta(px) == (int)fixture_alpha_at(RAST_RGBA.seed, 0, 0),
               "pixel 0,0 has alpha %d; the byte after the colour says %u",
               pixel_bgra_geta(px), fixture_alpha_at(RAST_RGBA.seed, 0, 0));
        expect(pixel_bgra_getr(px) >= 16 && pixel_bgra_getg(px) >= 16 &&
               pixel_bgra_getb(px) >= 16,
               "the unused byte landed in the colour: %d,%d,%d",
               pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));
    }
    image_fini(&im);

    /* A picture whose alpha bytes are all the same carries no transparency: its
       alpha reads as fully opaque. */
    image_init(&im, test_app());
    if (rast_decode("rast_alpha0.ras", 0, &im)) {
        expect_rast_pixels(&im, &RAST_ALPHA0, "rast_alpha0.ras");
        expect(!image_has_alpha(&im), "rast_alpha0.ras reports alpha");
        pixel_bgra px = test_image_px(&im, 0, 0);
        expect(pixel_bgra_geta(px) == 255, "an unused alpha byte reads as %d",
               pixel_bgra_geta(px));
    }
    image_fini(&im);

    /* Transparent pixels of different colours were meant to be seen: the picture
       is drawn fully opaque. */
    image_init(&im, test_app());
    if (rast_decode("rast_alpha_diff.ras", 0, &im)) {
        expect_rast_pixels(&im, &RAST_ALPHA_DIFF, "rast_alpha_diff.ras");
        expect(!image_has_alpha(&im), "rast_alpha_diff.ras reports alpha");
        pixel_bgra px = test_image_px(&im, 0, 0);
        expect(pixel_bgra_geta(px) == 255, "a hidden colour reads as alpha %d",
               pixel_bgra_geta(px));
    }
    image_fini(&im);

    /* Transparent pixels of one colour: the alpha stays. */
    image_init(&im, test_app());
    if (rast_decode("rast_alpha_flat.ras", 0, &im)) {
        expect_rast_pixels(&im, &RAST_ALPHA_FLAT, "rast_alpha_flat.ras");
        expect(image_has_alpha(&im), "rast_alpha_flat.ras reports no alpha");
        pixel_bgra first = test_image_px(&im, 0, 0);
        expect(pixel_bgra_geta(first) == 255,
               "a pixel the alpha does not hide reads as alpha %d", pixel_bgra_geta(first));
        pixel_bgra hidden = test_image_px(&im, 5, 3);
        expect(pixel_bgra_getr(hidden) == 100 && pixel_bgra_getg(hidden) == 100 &&
               pixel_bgra_getb(hidden) == 100 && pixel_bgra_geta(hidden) == 0,
               "a pixel with an invisible colour reads as (%d,%d,%d,%d)",
               pixel_bgra_getr(hidden), pixel_bgra_getg(hidden),
               pixel_bgra_getb(hidden), pixel_bgra_geta(hidden));
    }
    image_fini(&im);
}

/* -------------------- T31.10 a run-length stream decodes byte by byte */

static void t31_10_a_run_length_stream_decodes(void)
{
    require_fixture_rast_rle1_ras();
    require_fixture_rast_rle4_ras();
    require_fixture_rast_rle8_ras();
    require_fixture_rast_rle_long_ras();
    static const struct { const char* name; const RastSpec* spec; } cases[] = {
        { "rast_rle8.ras", &RAST_RLE8 },
        { "rast_rle1.ras", &RAST_RLE1 },
        { "rast_rle4.ras", &RAST_RLE4 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        Image im;
        image_init(&im, test_app());
        if (rast_decode(cases[i].name, 0, &im)) {
            expect_rast_pixels(&im, cases[i].spec, cases[i].name);
            expect(!image_has_alpha(&im), "%s reports alpha", cases[i].name);
        }
        image_fini(&im);
    }

    /* The picture whose whole row is one run: the escape and its count, and a
       run that covers the padding byte between two rows. */
    Image im;
    image_init(&im, test_app());
    if (rast_decode("rast_rle8.ras", 0, &im)) {
        pixel_bgra px = test_image_px(&im, 0, 0);
        expect(pixel_bgra_getr(px) == 128 && pixel_bgra_getg(px) == 128 &&
               pixel_bgra_getb(px) == 128,
               "the 128 pixel reads as %d,%d,%d",
               pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));

        px = test_image_px(&im, 4, 1);
        expect(pixel_bgra_getr(px) == 200, "a byte inside a run reads as %d",
               pixel_bgra_getr(px));
    }
    image_fini(&im);

    /* The longest run the encoding can hold: `128 255 value`, 256 bytes. */
    image_init(&im, test_app());
    if (rast_decode("rast_rle_long.ras", 0, &im))
        expect_rast_pixels(&im, &RAST_RLELONG, "rast_rle_long.ras");
    image_fini(&im);
}

/* ------------------- T31.11 a run covers whole pixels of any depth */

static void t31_11_runs_work_at_every_depth(void)
{
    require_fixture_rast_rle1_ras();
    require_fixture_rast_rle24_ras();
    require_fixture_rast_rle32_ras();
    require_fixture_rast_rle4_ras();
    require_fixture_rast_rle8_ras();
    static const struct { const char* name; const RastSpec* spec; } cases[] = {
        { "rast_rle1.ras",  &RAST_RLE1 },
        { "rast_rle4.ras",  &RAST_RLE4 },
        { "rast_rle8.ras",  &RAST_RLE8 },
        { "rast_rle24.ras", &RAST_RLE24 },
        { "rast_rle32.ras", &RAST_RLE32 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        Image im;
        image_init(&im, test_app());
        if (rast_decode(cases[i].name, 0, &im)) {
            expect_rast_pixels(&im, cases[i].spec, cases[i].name);
            if (cases[i].spec->depth == 32)
                expect(image_has_alpha(&im), "%s reports no alpha", cases[i].name);
        }
        image_fini(&im);
    }
}

/* ---------------- T31.12 every depth decodes with either encoding */

static void t31_12_every_depth_and_encoding_decodes(void)
{
    require_fixture_rast_4bit_ras();
    require_fixture_rast_8bit_ras();
    require_fixture_rast_bgr24_ras();
    require_fixture_rast_bgra32_ras();
    require_fixture_rast_map_1bit_ras();
    require_fixture_rast_map_raw_ras();
    require_fixture_rast_map_rgb_ras();
    require_fixture_rast_mono_ras();
    require_fixture_rast_rgb24_ras();
    require_fixture_rast_rgba_ras();
    require_fixture_rast_rle1_ras();
    require_fixture_rast_rle24_ras();
    require_fixture_rast_rle32_ras();
    require_fixture_rast_rle4_ras();
    require_fixture_rast_rle8_ras();
    static const struct { const char* name; const RastSpec* spec; } cases[] = {
        { "rast_mono.ras",     &RAST_MONO },    /* 1 bit, uncompressed */
        { "rast_map_1bit.ras", &RAST_MAP_1 },   /* 1 bit, with a map */
        { "rast_4bit.ras",     &RAST_4BIT },    /* 4 bits, uncompressed */
        { "rast_map_raw.ras",  &RAST_MAP_RAW }, /* 4 bits, with a map */
        { "rast_8bit.ras",     &RAST_8BIT },    /* 8 bits, uncompressed */
        { "rast_map_rgb.ras",  &RAST_MAP_RGB }, /* 8 bits, with a map */
        { "rast_rgb24.ras",    &RAST_RGB24 },   /* 24 bits, type 3 */
        { "rast_bgr24.ras",    &RAST_BGR24 },   /* 24 bits, type 1 */
        { "rast_rgba.ras",     &RAST_RGBA },    /* 32 bits, type 3 */
        { "rast_bgra32.ras",   &RAST_BGRA },    /* 32 bits, type 1 */
        { "rast_rle1.ras",     &RAST_RLE1 },    /* 1 bit, run-length */
        { "rast_rle4.ras",     &RAST_RLE4 },    /* 4 bits, run-length */
        { "rast_rle8.ras",     &RAST_RLE8 },    /* 8 bits, run-length */
        { "rast_rle24.ras",    &RAST_RLE24 },   /* 24 bits, run-length */
        { "rast_rle32.ras",    &RAST_RLE32 },   /* 32 bits, run-length */
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(rast_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());
        if (!ctx) continue;

        expect(info.width == cases[i].spec->w && info.height == cases[i].spec->h,
               "%s reports %dx%d, its header says %dx%d", cases[i].name, info.width,
               info.height, cases[i].spec->w, cases[i].spec->h);

        Image im;
        image_init(&im, test_app());
        if (rast_decode(cases[i].name, 0, &im))
            expect_rast_pixels(&im, cases[i].spec, cases[i].name);
        image_fini(&im);

        rast_handler()->close(ctx);
    }
}

/* -------------------- T31.13 the length field is a hint, never a size */

static void t31_13_the_length_field_is_a_hint(void)
{
    require_fixture_rast_biglen_ras();
    require_fixture_rast_wronglen_ras();
    static const struct { const char* name; const RastSpec* spec; } cases[] = {
        { "rast_wronglen.ras", &RAST_WRONGLEN },  /* length 0: unknown */
        { "rast_biglen.ras",   &RAST_BIGLEN },    /* length far above the picture */
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        Image im;
        image_init(&im, test_app());
        if (rast_decode(cases[i].name, 0, &im))
            expect_rast_pixels(&im, cases[i].spec, cases[i].name);
        image_fini(&im);
    }
}

/* ---------------- T31.14 several pictures in one file are several frames */

static void t31_14_several_pictures_are_several_frames(void)
{
    require_fixture_rast_two_ras();
    const Loader* l = rast_handler();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (rast_open("rast_two.ras", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 2, "rast_two.ras reports %d frames", info.frames);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, false, &fi, NULL, NULL) == LOAD_OK,
           "picture 0 of rast_two.ras failed: %s", util_last_error());
    expect(fi.index == 0 && fi.delay_ms == FRAME_DELAY_FOREVER,
           "picture 0 is index %d held %d ms", fi.index, fi.delay_ms);
    expect(out.w == RAST_FIRST.w && out.h == RAST_FIRST.h,
           "picture 0 decodes to %dx%d", out.w, out.h);
    expect_rast_pixels(&out, &RAST_FIRST, "rast_two.ras picture 0");

    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_OK,
           "picture 1 of rast_two.ras failed: %s", util_last_error());
    expect(fi.index == 1, "the second picture is numbered %d", fi.index);
    expect(fi.delay_ms == FRAME_DELAY_FOREVER, "the second picture is held %d ms", fi.delay_ms);
    expect(out.w == RAST_SECOND.w && out.h == RAST_SECOND.h,
           "picture 1 decodes to %dx%d, its header says %dx%d", out.w, out.h,
           RAST_SECOND.w, RAST_SECOND.h);
    expect_rast_pixels(&out, &RAST_SECOND, "rast_two.ras picture 1");

    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_END,
           "walking past the last picture returned %d", (int)l->next(ctx, &out, &fi, NULL, NULL));

    expect(l->seek(ctx, 0, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking back to picture 0 failed: %s", util_last_error());
    expect_rast_pixels(&out, &RAST_FIRST, "the rewound picture");

    expect(l->seek(ctx, 2, &out, &fi, NULL, NULL) == LOAD_ERROR,
           "seek(2) in a two-picture file is not an error: %s", util_last_error());
    expect(strstr(util_last_error(), "out of range") != NULL,
           "seek(2) reports \"%s\"", util_last_error());
    expect(l->seek(ctx, -1, &out, &fi, NULL, NULL) == LOAD_ERROR,
           "seek(-1) is not an error: %s", util_last_error());

    image_fini(&out);
    l->close(ctx);
}

/* ---------------------- T31.15 a header that refuses itself says why */

static void t31_15_a_bad_header_reports(void)
{
    require_fixture_rast_bad_depth_ras();
    require_fixture_rast_bad_maplen_ras();
    require_fixture_rast_bad_type_ras();
    require_fixture_rast_huge_field_ras();
    require_fixture_rast_map_big_ras();
    require_fixture_rast_map_no_type_ras();
    require_fixture_rast_zero_h_ras();
    require_fixture_rast_zero_w_ras();
    static const struct { const char* name; const char* about; } cases[] = {
        { "rast_zero_w.ras",      "width is 0" },
        { "rast_zero_h.ras",      "height is 0" },
        { "rast_bad_depth.ras",   "depth is 16" },
        { "rast_bad_type.ras",    "type is 7" },
        { "rast_bad_maplen.ras",  "multiple of 3" },
        { "rast_map_big.ras",     "colour map is 771 bytes" },
        { "rast_map_no_type.ras", "colour map of 12 bytes with map type 0" },
        { "rast_huge_field.ras",  "width is 2147483649" },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(rast_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
               "%s opened as a picture", cases[i].name);
        expect(strstr(util_last_error(), cases[i].about) != NULL,
               "the error for %s is \"%s\"", cases[i].name, util_last_error());
        expect(ctx == NULL, "%s left a context behind", cases[i].name);
    }
}

/* ---------------- T31.16 a head shorter than the header fails to decode */

static void t31_16_a_short_header_reports(void)
{
    require_fixture_rast_truncated_ras();
    char* path = fixture_path("rast_truncated.ras");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "rast_truncated.ras could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_RAST, "rast_truncated.ras is read as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(rast_open("rast_truncated.ras", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "rast_truncated.ras opened as a picture");
    expect(strstr(util_last_error(), "header is shorter than 32 bytes") != NULL,
           "the error for rast_truncated.ras is \"%s\"", util_last_error());
    expect(ctx == NULL, "a truncated header left a context behind");

    /* Bytes under a raster name that are no raster at all. */
    path = fixture_path("not_rast.ras");
    expect(test_mediatype_probe_file(path, &p),
           "not_rast.ras could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_RAST, "not_rast.ras is read as %s", mediatype_format_name(p.format));
    expect(!p.from_header, "not_rast.ras's bytes identified it as a raster");
    mediatype_probe_fini(&p);

    expect(rast_open("not_rast.ras", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "not_rast.ras opened as a picture");
    expect(strstr(util_last_error(), "raster") != NULL,
           "the error for not_rast.ras is \"%s\"", util_last_error());
    expect(ctx == NULL, "a foreign file under a raster name left a context behind");

    /* A real signature beats the raster name. */
    path = fixture_path("png_as_rast.ras");
    expect(test_mediatype_probe_file(path, &p),
           "png_as_rast.ras could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_PNG, "png_as_rast.ras is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "png_as_rast.ras was identified by its extension");
    mediatype_probe_fini(&p);
}

/* -------------------- T31.17 pixel data cut short is reported */

static void t31_17_cut_pixel_data_reports(void)
{
    require_fixture_rast_cut_ras();
    require_fixture_rast_rle_cut_ras();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;

    /* An uncompressed picture whose rows stop after 3 of 16. */
    expect(rast_open("rast_cut.ras", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "rast_cut.ras could not be opened: %s", util_last_error());
    if (ctx) {
        Image out;
        image_init(&out, test_app());
        FrameInfo fi;
        expect(rast_handler()->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_ERROR,
               "a picture with no rows decoded anyway");
        expect(strstr(util_last_error(), "ends after 3 of its 16 rows") != NULL,
               "the error for rast_cut.ras is \"%s\"", util_last_error());
        image_fini(&out);
        rast_handler()->close(ctx);
    }

    /* A run-length stream cut inside a run. */
    ctx = NULL;
    expect(rast_open("rast_rle_cut.ras", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "rast_rle_cut.ras could not be opened: %s", util_last_error());
    if (ctx) {
        Image out;
        image_init(&out, test_app());
        FrameInfo fi;
        expect(rast_handler()->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_ERROR,
               "a run-length stream that never finishes decoded anyway");
        expect(strstr(util_last_error(), "run-length stream ends after") != NULL,
               "the error for rast_rle_cut.ras is \"%s\"", util_last_error());
        image_fini(&out);
        rast_handler()->close(ctx);
    }
}

/* --------------------- T31.18 types 4, 5 and 65535 name themselves */

static void t31_18_unsupported_types_say_so(void)
{
    require_fixture_rast_type4_ras();
    require_fixture_rast_type5_ras();
    require_fixture_rast_type65535_ras();
    static const struct { const char* name; int type; const char* about; } cases[] = {
        { "rast_type4.ras",    4,     "TIFF" },
        { "rast_type5.ras",    5,     "IFF" },
        { "rast_type65535.ras", 65535, "experimental" },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(rast_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());
        if (!ctx) continue;

        expect(info.frames == 1, "%s reports %d frames", cases[i].name, info.frames);

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;
        expect(rast_handler()->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_ERROR,
               "%s decoded pixels", cases[i].name);
        expect(strstr(util_last_error(), "type") != NULL &&
               strstr(util_last_error(), cases[i].about) != NULL &&
               strstr(util_last_error(), "not decoded") != NULL,
               "the error for %s is \"%s\"", cases[i].name, util_last_error());
        image_fini(&out);
        rast_handler()->close(ctx);
    }
}

/* ------------------------- T31.19 cancellation stops the decode */

static void t31_19_cancellation_stops_the_decode(void)
{
    require_fixture_rast_biglen_ras();
    require_fixture_rast_map_rgb_ras();
    require_fixture_rast_mono_ras();
    long long baseline = test_image_live_buffers();

    /* Already cancelled: the file is never read. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    CancelCounter done; done.calls = 0; done.stop_at = 1;
    LoadStatus st = rast_open("rast_mono.ras", true, counter_cancel, &done, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a decode cancelled at the start returned %d", (int)st);
    expect(done.calls == 1, "a decode cancelled at the start checked %d times", done.calls);
    expect(ctx == NULL, "a decode cancelled at the start left a context behind");

    /* Cancelled while the file is being read: the first block is read, the
       check before the second one trips. */
    done.calls = 0; done.stop_at = 3;
    st = rast_open("rast_biglen.ras", true, counter_cancel, &done, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a decode cut mid-read returned %d", (int)st);
    expect(done.calls == 3, "the read was cut on its %d-th check", done.calls);
    expect(ctx == NULL, "a cancelled read left a context behind");

    /* Cancelled before the first picture is decoded. */
    if (rast_open("rast_map_rgb.ras", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;
    done.calls = 0; done.stop_at = 1;
    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    expect(rast_handler()->first(ctx, &out, true, &fi, counter_cancel, &done) == LOAD_CANCELLED,
           "the first picture ignored the cancellation");
    expect(done.calls == 1, "the first picture stopped after %d checks", done.calls);

    /* Cancelled halfway through the pixel expansion. */
    done.calls = 0; done.stop_at = 5;
    expect(rast_handler()->first(ctx, &out, true, &fi, counter_cancel, &done) == LOAD_CANCELLED,
           "the row walk ignored the cancellation");
    expect(done.calls == 5, "the row walk stopped after %d checks", done.calls);

    image_fini(&out);
    rast_handler()->close(ctx);

    expect(test_image_live_buffers() == baseline, "the cancelled decodes left %d buffers",
           (int)(test_image_live_buffers() - baseline));
}

/* --------------------- T31.20 frame 0 is handed over when asked */

static void t31_20_frame_zero_is_handed_over(void)
{
    require_fixture_rast_mono_ras();
    const Loader* l = rast_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (rast_open("rast_mono.ras", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, false, &fi, NULL, NULL) == LOAD_OK,
           "the non-streaming handover failed: %s", util_last_error());
    expect_rast_pixels(&out, &RAST_MONO, "the handed-over frame");
    expect(test_image_live_buffers() == baseline + 1,
           "the handover left %d buffers behind", (int)(test_image_live_buffers() - baseline));

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the last call could not take the frame: %s", util_last_error());
    expect_rast_pixels(&out, &RAST_MONO, "the frame taken by the last call");
    expect(test_image_live_buffers() == baseline + 1,
           "the last call left %d buffers behind", (int)(test_image_live_buffers() - baseline));

    image_fini(&out);
    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ---------------- T31.21 a raster picture on screen is a still image */

static void t31_21_a_raster_on_screen_is_a_still(Window* win)
{
    require_fixture_rast_mono_ras();
    Frame* f = test_scene(win, "rast_mono.ras", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE,
           "rast_mono.ras is kind %s", mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "a single-picture raster is treated as multi-frame media");
    expect(test_media_format(item) == FMT_RAST, "rast_mono.ras is read as %s",
           mediatype_format_name(test_media_format(item)));

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 24 && h == 16, "rast_mono.ras reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a single-picture raster");

    test_frame_free(f);
}

/* -------------- T31.22 several pictures step but never play on screen */

static void t31_22_pictures_step_without_playing(Window* win)
{
    require_fixture_rast_two_ras();
    Frame* f = test_scene(win, "rast_two.ras", 400, 300);
    Media* item = render_media(window_render(win));
    Anim* anim = media_anim(item);

    expect(media_is_animated(item), "a two-picture raster is not multi-frame media");
    expect(test_media_frame_count(item) == 2, "the media model counts %d frames",
           test_media_frame_count(item));
    expect(!anim_playing(anim), "a raster opened playing");
    expect(test_anim_frame_delay(anim) == FRAME_DELAY_FOREVER,
           "the picture on screen is held %d ms", test_anim_frame_delay(anim));

    HWND bar = ui_bar_control(window_bar(win), SLOT_SEEK);
    expect(bar != NULL, "there is no seek control for a multi-picture raster");
    if (bar) {
        int lo = (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMIN, 0, 0);
        int hi = (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMAX, 0, 0);
        expect(lo == 0 && hi == 1, "the seek bar spans %d..%d for two pictures", lo, hi);
    }

    for (int i = 0; i < 3; ++i) {
        test_press(win, CMD_NEXT_FRAME, 1);
        test_input_pump(win);
        expect(test_anim_wait_quiet(anim, 2000), "the frame step did not settle");
        expect(test_anim_frame_index(anim) == (i + 1) % 2,
               "the %dth Next frame landed on picture %d", i + 1, test_anim_frame_index(anim));
        expect(!anim_playing(anim), "stepping pictures started playback");
    }

    test_press(win, CMD_PREV_FRAME, 1);
    test_input_pump(win);
    expect(test_anim_wait_quiet(anim, 2000), "the step back did not settle");
    expect(test_anim_frame_index(anim) == 0, "Previous frame went to picture %d",
           test_anim_frame_index(anim));

    test_frame_free(f);
}

const Test phase31_rast_tests[] = {
    UNIT_TEST("T31.1",  ".ras and friends route to the reader",        t31_1_raster_is_routed_to_the_reader),
    UNIT_TEST("T31.2",  "the big-endian magic identifies the picture",  t31_2_the_magic_identifies_the_picture),
    UNIT_TEST("T31.3",  "open reports the geometry of every picture",   t31_3_open_reports_geometry),
    UNIT_TEST("T31.4",  "a little-endian head is no Sun Raster",        t31_4_a_little_endian_head_is_none),
    UNIT_TEST("T31.5",  "a mapless picture uses its depth's ramp",      t31_5_a_mapless_picture_uses_its_ramp),
    UNIT_TEST("T31.6",  "a row ends in padding bytes, not pixels",      t31_6_a_row_ends_in_padding_bytes),
    UNIT_TEST("T31.7",  "the colour map is read before the pixels",     t31_7_colour_maps_are_read),
    UNIT_TEST("T31.8",  "a 24-bit channel order follows the type",      t31_8_24_bit_channels_follow_the_type),
    UNIT_TEST("T31.9",  "a 32-bit pixel carries its alpha",             t31_9_a_32_bit_pixel_carries_alpha),
    UNIT_TEST("T31.10", "a run-length stream decodes byte by byte",     t31_10_a_run_length_stream_decodes),
    UNIT_TEST("T31.11", "a run covers whole pixels of any depth",       t31_11_runs_work_at_every_depth),
    UNIT_TEST("T31.12", "every depth decodes with either encoding",     t31_12_every_depth_and_encoding_decodes),
    UNIT_TEST("T31.13", "the length field is a hint, never a size",     t31_13_the_length_field_is_a_hint),
    UNIT_TEST("T31.14", "several pictures are several frames",          t31_14_several_pictures_are_several_frames),
    UNIT_TEST("T31.15", "a header that refuses itself says why",        t31_15_a_bad_header_reports),
    UNIT_TEST("T31.16", "a head shorter than the header is reported",   t31_16_a_short_header_reports),
    UNIT_TEST("T31.17", "pixel data cut short is reported",             t31_17_cut_pixel_data_reports),
    UNIT_TEST("T31.18", "types 4, 5 and 65535 name themselves",         t31_18_unsupported_types_say_so),
    UNIT_TEST("T31.19", "cancellation stops the decode",                t31_19_cancellation_stops_the_decode),
    UNIT_TEST("T31.20", "frame 0 is handed over when asked",            t31_20_frame_zero_is_handed_over),
    INTEGRATION_TEST("T31.21", "a raster on screen is a still",         t31_21_a_raster_on_screen_is_a_still),
    INTEGRATION_TEST("T31.22", "pictures step but never play",          t31_22_pictures_step_without_playing),
    TEST_TABLE_END
};
