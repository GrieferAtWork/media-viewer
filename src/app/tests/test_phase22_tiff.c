#include "../application_windows.h"
#include "../definc.h"
//

#include "test_phase22_tiff.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_tiff.h"

#include <stdio.h>
#include <string.h>
#include <commctrl.h>

#include "../anim.h"
#include "../image.h"
#include "../input.h"
#include "../loader.h"
#include "../media.h"
#include "../mediatype.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../util.h"
#include "../window.h"

/* --------------------------------------------------------------------------
   Phase 22 (TIFF): the libtiff handler - routing, page geometry, the pixel
   layouts libtiff converts (RGB, gray, bilevel, palette, alpha), compression,
   tiles, multi-page walking, BigTIFF and big-endian files, the libraw sub-decoder, cancellation and
   failure reports.

   tiff_rgb.tif     24x18 RGB, seed 21.
   tiff_gray.tif    16x12 8-bit gray, seed 22.
   tiff_mono.tif    12x10 bilevel, seed 23.
   tiff_cmap.tif    20x16 8-bit palette, seed 24.
   tiff_rgba.tif    12x10 RGB + alpha, seed 25.
   tiff_packbits.tif 200x4 RGB, PackBits, seed 26.
   tiff_lzw.tif     32x24 RGB, LZW, seed 27.
   tiff_lzma.tif    40x32 RGB, LZMA2, seed 31.
   tiff_zstd.tif    40x32 RGB, Zstd, seed 32.
    tiff_lerc.tif    40x32 RGB, LERC, seed 33.
   tiff_strips.tif  16x12 RGB in strips of 2 rows, seed 28.
   tiff_tiles.tif   64x64 RGB in 32x32 tiles, seed 29.
   tiff_two.tif     two pages: 20x16 RGB (seed 101), 12x8 gray (seed 102).
   tiff_big.tiff    BigTIFF, 24x18 RGB, seed 21.
   tiff_be.tif      big-endian classic TIFF, 24x18 RGB, seed 21.
   tiff_12bit.tif   tiff_gray.tif whose BitsPerSample is rewritten to 12.
   tiff_dng.tif     raw_plain.dng behind a .tif extension.
   -------------------------------------------------------------------------- */

/* ---------------------------------------------------------------- helpers */

static const Loader* tiff_handler(void)
{
    const Loader* l = loader_find_format(FMT_TIFF);
    expect(l && loader_decoder_ready(l), "the TIFF handler is not wired up");
    return l;
}

/* Open a fixture through the libtiff handler. */
static LoadStatus tiff_open(const char* fixture, bool streaming,
                            CancelCheckFn cancel, void* cookie,
                            LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = tiff_handler();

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

typedef struct CancelProbe { int calls; int stop_after; } CancelProbe;

static bool cancel_after(void* cookie)
{
    CancelProbe* p = (CancelProbe*)cookie;
    return p && ++p->calls >= p->stop_after;
}

/* How many times libtiff pulls bytes out of the stream while decoding a page. */
static int tiff_read_calls(const char* fixture)
{
    const Loader* l = tiff_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (tiff_open(fixture, true, NULL, NULL, &ctx, &info) != LOAD_OK) return 0;

    CancelProbe probe;
    probe.calls = 0;
    probe.stop_after = INT_MAX;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    l->first(ctx, &out, true, &fi, cancel_after, &probe);

    image_fini(&out);
    l->close(ctx);
    return probe.calls;
}

/* Every pixel of `im` equals the colour the fixture's page stores at (x,y). */
static void expect_page_pixels(const Image* im, unsigned int seed, int samples, int bits,
                               bool palette, bool alpha, const char* what)
{
    expect(image_is_valid(im), "%s decoded no pixels: %s", what, util_last_error());
    if (!image_is_valid(im)) return;

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            pixel_bgra want = fixture_tiff_pixel(seed, x, y, samples, bits, palette, alpha);
            pixel_bgra got  = test_image_px(im, x, y);
            if (got != want) {
                expect(false, "%s pixel (%d,%d) is %d,%d,%d,%d; the page stores %d,%d,%d,%d",
                       what, x, y,
                       pixel_bgra_getr(got), pixel_bgra_getg(got),
                       pixel_bgra_getb(got), pixel_bgra_geta(got),
                       pixel_bgra_getr(want), pixel_bgra_getg(want),
                       pixel_bgra_getb(want), pixel_bgra_geta(want));
                return;
            }
        }
    }
}

/* --------------------------------------- T22.1 TIFF is routed to libtiff */

static void t22_1_tiff_is_routed_to_libtiff(void)
{
    require_fixture_tiff_rgb_tif();
    const Loader* l = tiff_handler();
    expect(strcmp(l->name, "libtiff") == 0, "the TIFF handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the TIFF handler's kind is %s", mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the TIFF handler has no open/close");
    expect(l->first != NULL, "the TIFF handler has no first frame");
    expect(l->next != NULL, "the TIFF handler cannot walk pages");
    expect(l->seek != NULL, "the TIFF handler cannot address a page by index");
    expect(l->load == NULL, "the TIFF handler reads an embedded preview");
    expect(l->raster == NULL, "a TIFF is rasterized on demand");
    expect(!loader_is_text(l), "the TIFF handler is a text handler");

    expect(mediatype_format_from_extension("a.tif")  == FMT_TIFF, ".tif is not a TIFF");
    expect(mediatype_format_from_extension("a.tiff") == FMT_TIFF, ".tiff is not a TIFF");
    expect(mediatype_format_from_extension("a.TIF")  == FMT_TIFF, ".TIF is not a TIFF");
    expect(mediatype_kind_of_format(FMT_TIFF) == KIND_IMAGE, "TIFF is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_TIFF)));
    expect(strcmp(mediatype_format_name(FMT_TIFF), "tiff") == 0,
           "the format name is %s", mediatype_format_name(FMT_TIFF));

    MediaProbe p;
    char* path = fixture_path("tiff_rgb.tif");
    expect(test_mediatype_probe_file(path, &p),
           "tiff_rgb.tif could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_TIFF, "tiff_rgb.tif is read as %s", mediatype_format_name(p.format));
    expect(p.kind == KIND_IMAGE, "tiff_rgb.tif is kind %s", mediatype_kind_name(p.kind));
    expect(p.from_header, "tiff_rgb.tif was identified by its extension, not its header");
    expect(strstr(p.header.rule, "TIFF") != NULL, "the rule that matched is '%s'",
           p.header.rule);
    mediatype_probe_fini(&p);
}

/* -------------------------------------- T22.2 open reports the page geometry */

static void t22_2_open_reports_geometry(void)
{
    require_fixture_tiff_be_tif();
    require_fixture_tiff_big_tiff();
    require_fixture_tiff_cmap_tif();
    require_fixture_tiff_gray_tif();
    require_fixture_tiff_lzw_tif();
    require_fixture_tiff_mono_tif();
    require_fixture_tiff_packbits_tif();
    require_fixture_tiff_rgb_tif();
    require_fixture_tiff_rgba_tif();
    require_fixture_tiff_tiles_tif();
    require_fixture_tiff_two_tif();
    const Loader* l = tiff_handler();
    static const struct { const char* name; int w, h, frames; } cases[] = {
        { "tiff_rgb.tif",      24, 18, 1 },
        { "tiff_gray.tif",     16, 12, 1 },
        { "tiff_mono.tif",     12, 10, 1 },
        { "tiff_cmap.tif",     20, 16, 1 },
        { "tiff_rgba.tif",     12, 10, 1 },
        { "tiff_packbits.tif", 200, 4, 1 },
        { "tiff_lzw.tif",      32, 24, 1 },
        { "tiff_tiles.tif",    64, 64, 1 },
        { "tiff_big.tiff",     24, 18, 1 },
        { "tiff_be.tif",       24, 18, 1 },
        { "tiff_two.tif",      20, 16, 2 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (tiff_open(cases[i].name, true, NULL, NULL, &ctx, &info) != LOAD_OK) continue;

        expect(info.width  == cases[i].w, "%s reports %dx%d; its directory says %d x %d",
               cases[i].name, info.width, info.height, cases[i].w, cases[i].h);
        expect(info.height == cases[i].h, "%s reports %dx%d", cases[i].name, info.width, info.height);
        expect(info.frames == cases[i].frames, "%s reports %d frames", cases[i].name, info.frames);
        expect(info.loops == 1, "%s loops %d times", cases[i].name, info.loops);
        expect(info.can_seek, "%s cannot be re-wound", cases[i].name);

        l->close(ctx);
    }
}

/* -------------------------------------------- T22.3 an RGB page pixel by pixel */

static void t22_3_rgb_page_decodes(void)
{
    require_fixture_tiff_rgb_tif();
    const Loader* l = tiff_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (tiff_open("tiff_rgb.tif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "tiff_rgb.tif failed to decode: %s", util_last_error());
    expect(out.w == 24 && out.h == 18, "tiff_rgb.tif decoded to %dx%d", out.w, out.h);
    expect(!image_has_alpha(&out), "tiff_rgb.tif carries alpha it does not have");
    expect_page_pixels(&out, 21, 3, 8, false, false, "tiff_rgb.tif");

    image_fini(&out);
    l->close(ctx);
}

/* ----------------------------------------- T22.4 gray and bilevel pages decode */

static void t22_4_gray_and_bilevel_pages(void)
{
    require_fixture_tiff_gray_tif();
    require_fixture_tiff_mono_tif();
    const Loader* l = tiff_handler();
    static const struct { const char* name; int samples; int bits; unsigned int seed; } cases[] = {
        { "tiff_gray.tif", 1, 8, 22 },
        { "tiff_mono.tif", 1, 1, 23 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (tiff_open(cases[i].name, true, NULL, NULL, &ctx, &info) != LOAD_OK) continue;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
               "%s failed to decode: %s", cases[i].name, util_last_error());
        expect(!image_has_alpha(&out), "%s carries alpha it does not have", cases[i].name);
        expect_page_pixels(&out, cases[i].seed, cases[i].samples, cases[i].bits, false, false,
                           cases[i].name);

        image_fini(&out);
        l->close(ctx);
    }
}

/* --------------------------------------- T22.5 a palette page indexes its Colormap */

static void t22_5_palette_page_indexes_its_colormap(void)
{
    require_fixture_tiff_cmap_tif();
    const Loader* l = tiff_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (tiff_open("tiff_cmap.tif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "tiff_cmap.tif failed to decode: %s", util_last_error());
    expect(out.w == 20 && out.h == 16, "tiff_cmap.tif decoded to %dx%d", out.w, out.h);
    expect_page_pixels(&out, 24, 1, 8, true, false, "tiff_cmap.tif");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------ T22.6 a fourth sample is alpha */

static void t22_6_alpha_page(void)
{
    require_fixture_tiff_rgba_tif();
    const Loader* l = tiff_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (tiff_open("tiff_rgba.tif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "tiff_rgba.tif failed to decode: %s", util_last_error());
    expect(image_has_alpha(&out), "tiff_rgba.tif reports no alpha");
    expect_page_pixels(&out, 25, 3, 8, false, true, "tiff_rgba.tif");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------ T22.7 PackBits, LZW, JBIG, LZMA, Zstd and LERC pages decode whole */

static void t22_7_compressed_pages_decode(void)
{
    require_fixture_tiff_jbig_tif();
    require_fixture_tiff_lerc_tif();
    require_fixture_tiff_lzma_tif();
    require_fixture_tiff_lzw_tif();
    require_fixture_tiff_packbits_tif();
    require_fixture_tiff_zstd_tif();
    const Loader* l = tiff_handler();
    static const struct { const char* name; unsigned int seed; int samples; int bits; } cases[] = {
        { "tiff_packbits.tif", 26, 3, 8 },
        { "tiff_lzw.tif",      27, 3, 8 },
        { "tiff_jbig.tif",     30, 1, 1 },
        { "tiff_lzma.tif",     31, 3, 8 },
        { "tiff_zstd.tif",     32, 3, 8 },
        { "tiff_lerc.tif",     33, 3, 8 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        expect(tiff_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
               "%s failed to decode: %s", cases[i].name, util_last_error());
        expect_page_pixels(&out, cases[i].seed, cases[i].samples, cases[i].bits,
                           false, false, cases[i].name);

        image_fini(&out);
        l->close(ctx);
    }
}

/* ------------------------------------------- T22.8 a tiled page decodes */

static void t22_8_tiled_page_decodes(void)
{
    require_fixture_tiff_tiles_tif();
    const Loader* l = tiff_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (tiff_open("tiff_tiles.tif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "tiff_tiles.tif failed to decode: %s", util_last_error());
    expect(out.w == 64 && out.h == 64, "tiff_tiles.tif decoded to %dx%d", out.w, out.h);
    expect_page_pixels(&out, 29, 3, 8, false, false, "tiff_tiles.tif");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------- T22.9 pages come in order and are held forever */

static void t22_9_pages_in_order_held_forever(void)
{
    require_fixture_tiff_two_tif();
    const Loader* l = tiff_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (tiff_open("tiff_two.tif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "page 0 of tiff_two.tif failed: %s", util_last_error());

    for (int i = 0; i < 2 && st == LOAD_OK; ++i) {
        expect(fi.index == i, "page %d is reported as index %d", i, fi.index);
        expect(fi.delay_ms == FRAME_DELAY_FOREVER,
               "page %d is held %d ms; a TIFF page never ends", i, fi.delay_ms);
        st = l->next(ctx, &out, &fi, NULL, NULL);
    }

    expect(st == LOAD_END, "after the last page next() returned %d, not LOAD_END", (int)st);

    int before_index = fi.index, before_delay = fi.delay_ms;
    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_END, "next() past the end returned %d", (int)st);
    expect(fi.index == before_index && fi.delay_ms == before_delay,
           "LOAD_END rewrote the frame info to index %d, %d ms", fi.index, fi.delay_ms);

    expect(l->seek(ctx, 2, &out, &fi, NULL, NULL) == LOAD_ERROR,
           "seek(2) in a two-page file is not an error: %s", util_last_error());
    expect(strstr(util_last_error(), "out of range") != NULL,
           "seek(2) reports '%s'", util_last_error());
    expect(l->seek(ctx, -1, &out, &fi, NULL, NULL) == LOAD_ERROR,
           "seek(-1) is not an error: %s", util_last_error());

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------ T22.10 every page keeps its own geometry */

static void t22_10_pages_keep_their_own_size(void)
{
    require_fixture_tiff_two_tif();
    const Loader* l = tiff_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (tiff_open("tiff_two.tif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "page 0 failed: %s", util_last_error());
    expect(out.w == 20 && out.h == 16, "page 0 decodes to %dx%d", out.w, out.h);

    expect(l->seek(ctx, 1, &out, &fi, NULL, NULL) == LOAD_OK,
           "seek to page 1 failed: %s", util_last_error());
    expect(out.w == 12 && out.h == 8, "page 1 decodes to %dx%d", out.w, out.h);
    expect_page_pixels(&out, 102, 1, 8, false, false, "tiff_two.tif page 1");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------ T22.11 BigTIFF and big-endian headers decode */

static void t22_11_bigtiff_and_big_endian(void)
{
    require_fixture_tiff_be_tif();
    require_fixture_tiff_big_tiff();
    const Loader* l = tiff_handler();
    static const struct { const char* name; const char* rule; } cases[] = {
        { "tiff_big.tiff", "43" },
        { "tiff_be.tif",   "42" },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        MediaProbe p;
        char* path = fixture_path(cases[i].name);
        expect(test_mediatype_probe_file(path, &p),
               "%s could not be probed: %s", cases[i].name, mediatype_error_text(&p));
        free(path);
        expect(p.format == FMT_TIFF, "%s is read as %s", cases[i].name,
               mediatype_format_name(p.format));
        expect(p.from_header, "%s was identified by its extension only", cases[i].name);
        expect(strstr(p.header.rule, cases[i].rule) != NULL,
               "%s matched the rule '%s'", cases[i].name, p.header.rule);
        mediatype_probe_fini(&p);

        LoaderCtx* ctx;
        LoaderInfo info;
        if (tiff_open(cases[i].name, true, NULL, NULL, &ctx, &info) != LOAD_OK) continue;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
               "%s failed to decode: %s", cases[i].name, util_last_error());
        expect(out.w == 24 && out.h == 18, "%s decoded to %dx%d", cases[i].name, out.w, out.h);
        expect_page_pixels(&out, 21, 3, 8, false, false, cases[i].name);

        image_fini(&out);
        l->close(ctx);
    }
}

/* ---------------------------- T22.12 a file cut short is reported, not shown */

static void t22_12_a_cut_file_reports_it(void)
{
    require_fixture_tiff_cut_tif();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;

    /* libtiff writes pixel data before the directory, so cutting the tail of
       tiff_rgb.tif removes the last directory: the open fails. */
    expect(tiff_open("tiff_cut.tif", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "tiff_cut.tif opened as a TIFF");
    expect(ctx == NULL, "a cut TIFF left a context behind");
    expect(util_last_error() != NULL && strstr(util_last_error(), "libtiff") != NULL,
           "tiff_cut.tif is described as '%s'", util_last_error());
}
/* -------------------------------- T22.13 a directory that cannot be read says why */

static void t22_13_a_bad_directory_reports_why(void)
{
    require_fixture_tiff_no_dir_tif();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;

    expect(tiff_open("tiff_no_dir.tif", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "tiff_no_dir.tif opened as a TIFF");
    expect(ctx == NULL, "a rejected TIFF left a context behind");
    expect(util_last_error() != NULL && strstr(util_last_error(), "libtiff") != NULL,
           "tiff_no_dir.tif is described as '%s'", util_last_error());
}

/* ------------------------------------ T22.14 cancellation stops the decode */

static void t22_14_cancellation_stops_the_decode(void)
{
    require_fixture_tiff_rgb_tif();
    require_fixture_tiff_strips_tif();
    const Loader* l = tiff_handler();

    /* Before anything is read. */
    CancelProbe probe;
    probe.calls = 0;
    probe.stop_after = 1;
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(tiff_open("tiff_rgb.tif", true, cancel_after, &probe, &ctx, &info) == LOAD_CANCELLED,
           "open() ignored the cancel predicate");
    expect(ctx == NULL, "a cancelled open left a context behind");

    /* Partway through the pixel data: the predicate stops libtiff's reads. */
    int reads = tiff_read_calls("tiff_strips.tif");
    expect(reads > 2, "decoding tiff_strips.tif reads %d times; nothing to cancel mid-way", reads);

    if (tiff_open("tiff_strips.tif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    probe.calls = 0;
    probe.stop_after = reads / 2;
    expect(l->first(ctx, &out, true, &fi, cancel_after, &probe) == LOAD_CANCELLED,
           "first() decoded the page despite the cancel predicate");
    expect(!image_is_valid(&out), "a cancelled decode left %dx%d pixels", out.w, out.h);

    probe.calls = 0;
    probe.stop_after = 1;
    expect(l->next(ctx, &out, &fi, cancel_after, &probe) == LOAD_CANCELLED,
           "next() ignored the cancel predicate");

    image_fini(&out);
    l->close(ctx);
}

/* ----------------------------- T22.15 non-streaming hands frame 0 to the caller */

static void t22_15_non_streaming_hands_frame_zero_over(void)
{
    require_fixture_tiff_rgb_tif();
    const Loader* l = tiff_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx;
    LoaderInfo info;
    if (tiff_open("tiff_rgb.tif", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "first() failed: %s", util_last_error());

    st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the last first() failed: %s", util_last_error());
    expect(test_image_live_buffers() == baseline + 1,
           "a non-streaming TIFF holds %d pixel buffers after the first page",
           (int)(test_image_live_buffers() - baseline));

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1, "close() left %d extra buffers",
           (int)(test_image_live_buffers() - baseline));

    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* -------------------------------- T22.16 the TIFF header beats the extension */

static void t22_16_header_beats_extension(void)
{
    require_fixture_not_tiff_tif();
    require_fixture_tiff_as_txt_txt();
    MediaProbe p;
    char* path = fixture_path("tiff_as_txt.txt");
    expect(test_mediatype_probe_file(path, &p),
           "tiff_as_txt.txt could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_TIFF, "tiff_as_txt.txt is read as %s", mediatype_format_name(p.format));
    expect(p.from_header, "tiff_as_txt.txt was identified by its .txt extension");
    mediatype_probe_fini(&p);

    /* Bytes no TIFF header rule matches: the extension identifies the format, and
       the decoder then says why the file is not a TIFF. */
    path = fixture_path("not_tiff.tif");
    expect(test_mediatype_probe_file(path, &p),
           "not_tiff.tif could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_TIFF, "not_tiff.tif is read as %s", mediatype_format_name(p.format));
    expect(!p.from_header, "not_tiff.tif's bytes identified the format");
    expect(strstr(mediatype_error_text(&p), "extension") != NULL,
           "not_tiff.tif is described as '%s'", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(tiff_open("not_tiff.tif", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "not_tiff.tif opened as a TIFF");
    expect(ctx == NULL, "a rejected TIFF left a context behind");
}

/* ----------------- T22.19 libraw covers a page libtiff cannot rasterise */

static void t22_19_libraw_covers_what_libtiff_refuses(void)
{
    require_fixture_tiff_12bit_tif();
    const Loader* l = tiff_handler();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;

    /* The directory is readable; only the sample width is beyond libtiff's RGBA
       reader. */
    expect(tiff_open("tiff_12bit.tif", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "tiff_12bit.tif could not be opened: %s", util_last_error());
    expect(info.frames == 1, "tiff_12bit.tif reports %d frames", info.frames);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);

    /* Either libraw decoded it, or the failure is the libtiff message: the
       libraw attempt leaves no trace in the error. */
    expect(st == LOAD_OK || strstr(util_last_error(), "libtiff") != NULL,
           "tiff_12bit.tif is described as '%s'", util_last_error());
    expect(st == LOAD_OK || strstr(util_last_error(), "12-bit") != NULL,
           "tiff_12bit.tif is described as '%s'", util_last_error());
    expect(strstr(util_last_error(), "libraw") == NULL,
           "the libraw attempt shows up in '%s'", util_last_error());

    /* The handle is gone and libraw could not read the file: the page is not
       recoverable, and every later call repeats the libtiff message. */
    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_ERROR,
           "tiff_12bit.tif reported no failure on the second call");
    expect(strstr(util_last_error(), "libtiff") != NULL &&
           strstr(util_last_error(), "libraw") == NULL,
           "tiff_12bit.tif is described as '%s'", util_last_error());

    image_fini(&out);
    l->close(ctx);
}

/* ------------------ T22.20 a rejected TIFF keeps its libtiff message */

static void t22_20_a_rejected_tiff_keeps_its_error(void)
{
    require_fixture_not_tiff_tif();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;

    expect(tiff_open("not_tiff.tif", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "not_tiff.tif opened as a TIFF");
    expect(ctx == NULL, "a rejected TIFF left a context behind");
    expect(util_last_error() != NULL && strstr(util_last_error(), "libtiff") != NULL,
           "not_tiff.tif is described as '%s'", util_last_error());
    expect(strstr(util_last_error(), "libraw") == NULL,
           "the libraw attempt shows up in '%s'", util_last_error());
}

/* ----------------- T22.21 libraw takes over a page libtiff cannot read */

static void t22_21_libraw_takes_over_a_page_libtiff_cannot_read(void)
{
    require_fixture_tiff_dng_tif();
    const Loader* l = tiff_handler();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;

    /* A DNG carries a TIFF header: libtiff reads the directory, then refuses the
       raw photometric interpretation. */
    expect(tiff_open("tiff_dng.tif", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "tiff_dng.tif could not be opened: %s", util_last_error());
    expect(info.frames == 1, "tiff_dng.tif reports %d frames", info.frames);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the libraw sub-decoder did not decode tiff_dng.tif: %s", util_last_error());
    expect(out.w == 32 && out.h == 24, "tiff_dng.tif decoded to %dx%d", out.w, out.h);
    expect(image_is_valid(&out), "tiff_dng.tif produced no pixels");

    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_END,
           "tiff_dng.tif has more than one frame");
    expect(l->seek(ctx, 0, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking tiff_dng.tif to page 0 failed: %s", util_last_error());

    image_fini(&out);
    l->close(ctx);
}

/* --------------------------------------- T22.17 a TIFF on screen is a still */

static void t22_17_a_single_page_shows_as_a_still(Window* win)
{
    require_fixture_tiff_rgb_tif();
    Frame* f = test_scene(win, "tiff_rgb.tif", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE,
           "tiff_rgb.tif is kind %s", mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "a single-page TIFF is treated as multi-frame media");

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 24 && h == 18, "tiff_rgb.tif reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a single-page TIFF");

    test_frame_free(f);
}

/* ------------------------------- T22.18 a multi-page TIFF steps but never plays */

static void t22_18_pages_step_without_playing(Window* win)
{
    require_fixture_tiff_two_tif();
    Frame* f = test_scene(win, "tiff_two.tif", 400, 300);
    Media* item = render_media(window_render(win));
    Anim* anim = media_anim(item);

    expect(media_is_animated(item), "a two-page TIFF is not treated as multi-frame media");
    expect(test_media_frame_count(item) == 2, "the media model counts %d frames",
           test_media_frame_count(item));
    expect(!anim_playing(anim), "a multi-page TIFF opened playing");
    expect(test_anim_frame_delay(anim) == FRAME_DELAY_FOREVER,
           "the page on screen is held %d ms", test_anim_frame_delay(anim));

    HWND bar = ui_bar_control(window_bar(win), SLOT_SEEK);
    expect(bar != NULL, "there is no seek control for a multi-page TIFF");
    if (bar) {
        int lo = (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMIN, 0, 0);
        int hi = (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMAX, 0, 0);
        expect(lo == 0 && hi == 1, "the seek bar spans %d..%d for a two-page TIFF", lo, hi);
    }

    for (int i = 0; i < 3; ++i) {
        test_press(win, CMD_NEXT_FRAME, 1);
        test_input_pump(win);
        expect(test_anim_wait_quiet(anim, 2000), "the frame step did not settle");
        expect(test_anim_frame_index(anim) == (i + 1) % 2,
               "the %dth Next frame landed on page %d", i + 1, test_anim_frame_index(anim));
        expect(!anim_playing(anim), "stepping pages started playback");
    }

    test_press(win, CMD_PREV_FRAME, 1);
    test_input_pump(win);
    expect(test_anim_wait_quiet(anim, 2000), "the step back did not settle");
    expect(test_anim_frame_index(anim) == 0, "Previous frame went to page %d",
           test_anim_frame_index(anim));

    test_frame_free(f);
}

const Test phase22_tiff_tests[] = {
    UNIT_TEST("T22.1",  "TIFF is routed to the libtiff handler",        t22_1_tiff_is_routed_to_libtiff),
    UNIT_TEST("T22.2",  "open reports the page geometry",               t22_2_open_reports_geometry),
    UNIT_TEST("T22.3",  "an RGB page decodes pixel by pixel",           t22_3_rgb_page_decodes),
    UNIT_TEST("T22.4",  "gray and bilevel pages decode",                t22_4_gray_and_bilevel_pages),
    UNIT_TEST("T22.5",  "a palette page indexes its Colormap",          t22_5_palette_page_indexes_its_colormap),
    UNIT_TEST("T22.6",  "a fourth sample is alpha",                     t22_6_alpha_page),
    UNIT_TEST("T22.7",  "PackBits, LZW, JBIG, LZMA, Zstd and LERC pages decode whole", t22_7_compressed_pages_decode),
    UNIT_TEST("T22.8",  "a tiled page decodes",                         t22_8_tiled_page_decodes),
    UNIT_TEST("T22.9",  "pages come in order and are held forever",     t22_9_pages_in_order_held_forever),
    UNIT_TEST("T22.10", "every page keeps its own size",                t22_10_pages_keep_their_own_size),
    UNIT_TEST("T22.11", "BigTIFF and big-endian headers decode",        t22_11_bigtiff_and_big_endian),
    UNIT_TEST("T22.12", "a file cut short is reported",                 t22_12_a_cut_file_reports_it),
    UNIT_TEST("T22.13", "a directory that cannot be read says why",     t22_13_a_bad_directory_reports_why),
    UNIT_TEST("T22.14", "cancellation stops open, first and next",      t22_14_cancellation_stops_the_decode),
    UNIT_TEST("T22.15", "non-streaming hands frame 0 to the caller",    t22_15_non_streaming_hands_frame_zero_over),
    UNIT_TEST("T22.16", "the TIFF header beats the extension",          t22_16_header_beats_extension),
    INTEGRATION_TEST("T22.17", "a single-page TIFF shows as a still",   t22_17_a_single_page_shows_as_a_still),
    INTEGRATION_TEST("T22.18", "pages step but never play on screen",   t22_18_pages_step_without_playing),
    UNIT_TEST("T22.19", "libraw covers a page libtiff refuses",         t22_19_libraw_covers_what_libtiff_refuses),
    UNIT_TEST("T22.20", "a rejected TIFF keeps its libtiff message",    t22_20_a_rejected_tiff_keeps_its_error),
    UNIT_TEST("T22.21", "libraw takes over a page libtiff cannot read",  t22_21_libraw_takes_over_a_page_libtiff_cannot_read),
    TEST_TABLE_END
};
