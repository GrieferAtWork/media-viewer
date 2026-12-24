#include "../application_windows.h"
#include "../definc.h"
//

#include "test_phase21_pcx.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_pcx.h"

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
   Phase 21 (PCX): the .pcx/.pcc/.dcx handler - page geometry, palette and
   true-colour planes, run-length decoding, multi-page walking, cancellation
   and failure reports.

   pcx_256.pcx  40x30, one 8-bit indexed page, origin (3,2), seed 12, palette
                at the end of the file.
   pcx_ega.pcx  16x12, one 4-bit indexed page, header palette only, seed 13.
   pcx_mono.pcx 22x6, one 1-bit page, seed 14.
   pcx_rgb.pcx  24x18, three 8-bit planes (RGB), seed 15.
   pcx_rgba.pcx 12x10, four 8-bit planes (RGBA), seed 16.
   pcx_rgi.pcx  10x8, four 1-bit planes indexing the 16 header colours, seed 17.
   pcx_runs.pcx 200x4, one flat 8-bit page, seed 18: a row is three runs.
   pcx_two.pcx  two 10x10 pages, seeds 111 and 112, carrying a plain .pcx name.
   pcx_pages.dcx three pages: 20x16 indexed (seed 101), 12x12 4-bit (seed 102),
                8x8 RGB (seed 103), addressed through the container index.
   -------------------------------------------------------------------------- */

/* ---------------------------------------------------------------- helpers */

static const Loader* pcx_handler(void)
{
    const Loader* l = loader_find_format(FMT_PCX);
    expect(l && loader_decoder_ready(l), "the PCX handler is not wired up");
    return l;
}

/* Open a fixture through the PCX handler. */
static LoadStatus pcx_open(const char* fixture, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = pcx_handler();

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

/* Every pixel of `im` equals the colour the fixture's page stores at (x,y). */
static void expect_page_pixels(const Image* im, unsigned int seed, int planes, int bits,
                               bool flat, const char* what)
{
    expect(image_is_valid(im), "%s decoded no pixels: %s", what, util_last_error());
    if (!image_is_valid(im)) return;

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            pixel_bgra want = fixture_pcx_pixel(seed, x, y, planes, bits, flat);
            pixel_bgra got  = test_image_px(im, x, y);
            if (got != want) {
                expect(false, "%s pixel (%d,%d) is (%d,%d,%d,%d); the page stores (%d,%d,%d,%d)",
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

/* ------------------------------------------------ T21.1 PCX is routed to one handler */

static void t21_1_pcx_is_routed_to_one_handler(void)
{
    require_fixture_pcx_256_pcx();
    const Loader* l = loader_find_format(FMT_PCX);
    expect(l != NULL, "no handler is registered for PCX");
    if (!l) return;

    expect(strcmp(l->name, "pcx reader") == 0, "the PCX handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the PCX handler is kind %s", mediatype_kind_name(l->kind));
    expect(loader_decoder_ready(l), "the PCX handler is not ready");
    expect(loader_is_animated(l), "a PCX has no frame walk");
    expect(!loader_is_text(l), "the PCX handler reads text");
    expect(l->raster == NULL, "PCX rasterizes a vector");
    expect(l->load == NULL, "PCX reads an embedded preview");
    expect(l->seek != NULL, "PCX frames cannot be addressed by index");

    expect(mediatype_format_from_extension("image.pcx") == FMT_PCX,
           "the extension .pcx does not map to PCX");
    expect(mediatype_format_from_extension("image.pcc") == FMT_PCX,
           "the extension .pcc does not map to PCX");
    expect(mediatype_format_from_extension("image.dcx") == FMT_PCX,
           "the extension .dcx does not map to PCX");
    expect(mediatype_format_from_extension("IMAGE.PCX") == FMT_PCX,
           "the extension check is case sensitive");

    MediaProbe p;
    char* path = fixture_path("pcx_256.pcx");
    expect(test_mediatype_probe_file(path, &p),
           "pcx_256.pcx could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_PCX, "pcx_256.pcx is read as %s", mediatype_format_name(p.format));
    expect(p.kind == KIND_IMAGE, "pcx_256.pcx is kind %s", mediatype_kind_name(p.kind));
    expect(p.from_header, "pcx_256.pcx was identified by its extension: %s",
           mediatype_error_text(&p));
    expect(strstr(mediatype_error_text(&p), "PCX header") != NULL,
           "the rule that matched pcx_256.pcx is '%s'", mediatype_error_text(&p));
    mediatype_probe_fini(&p);
}

/* ------------------------------------------------- T21.2 page geometry */

static void t21_2_open_reports_geometry(void)
{
    require_fixture_pcx_256_pcx();
    require_fixture_pcx_mono_pcx();
    require_fixture_pcx_pages_dcx();
    require_fixture_pcx_rgb_pcx();
    require_fixture_pcx_runs_pcx();
    require_fixture_pcx_two_pcx();
    static const struct { const char* name; int w, h, frames; } cases[] = {
        { "pcx_256.pcx",   40, 30, 1 },
        { "pcx_mono.pcx",  22,  6, 1 },
        { "pcx_rgb.pcx",   24, 18, 1 },
        { "pcx_runs.pcx", 200,  4, 1 },
        { "pcx_two.pcx",   10, 10, 2 },
        { "pcx_pages.dcx", 20, 16, 3 },
    };

    const Loader* l = pcx_handler();
    for (size_t i = 0; i < countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        LoadStatus st = pcx_open(cases[i].name, true, NULL, NULL, &ctx, &info);

        expect(st == LOAD_OK, "opening %s failed: %s", cases[i].name, util_last_error());
        if (st != LOAD_OK) continue;

        expect(info.width  == cases[i].w,     "%s reports %d wide; the widest page is %d",
              cases[i].name, info.width, cases[i].w);
        expect(info.height == cases[i].h,     "%s reports %d high; the tallest page is %d",
              cases[i].name, info.height, cases[i].h);
        expect(info.frames == cases[i].frames, "%s reports %d frames; the file has %d pages",
              cases[i].name, info.frames, cases[i].frames);
        expect(info.loops == 1,               "%s reports %d loops", cases[i].name, info.loops);
        expect(info.can_seek,                "%s cannot be seeked", cases[i].name);

        l->close(ctx);
    }
}

/* --------------------------------- T21.3 an 8-bit page indexes the file palette */

static void t21_3_an_indexed_page_reads_its_palette(void)
{
    require_fixture_pcx_256_pcx();
    const Loader* l = pcx_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (pcx_open("pcx_256.pcx", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "pcx_256.pcx failed to decode: %s", util_last_error());
    expect(out.w == 40 && out.h == 30, "pcx_256.pcx decoded to %dx%d; the header says 40x30",
           out.w, out.h);
    expect(!image_has_alpha(&out), "an indexed page has alpha");
    expect_page_pixels(&out, 12, 1, 8, false, "pcx_256.pcx");

    image_fini(&out);
    l->close(ctx);
}

/* -------------------------------- T21.4 a page without a file palette uses the header's */

static void t21_4_short_pages_use_the_header_palette(void)
{
    require_fixture_pcx_ega_pcx();
    require_fixture_pcx_mono_pcx();
    static const struct { const char* name; int w, h; unsigned int seed; } cases[] = {
        { "pcx_ega.pcx",  16, 12, 13 },
        { "pcx_mono.pcx", 22,  6, 14 },
    };

    const Loader* l = pcx_handler();
    for (size_t i = 0; i < countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (pcx_open(cases[i].name, true, NULL, NULL, &ctx, &info) != LOAD_OK) continue;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
               "%s failed to decode: %s", cases[i].name, util_last_error());
        expect(out.w == cases[i].w && out.h == cases[i].h,
               "%s decoded to %dx%d; the header says %dx%d",
               cases[i].name, out.w, out.h, cases[i].w, cases[i].h);
        expect_page_pixels(&out, cases[i].seed, 1, i == 0 ? 4 : 1, false, cases[i].name);

        image_fini(&out);
        l->close(ctx);
    }
}

/* ------------------------------------------ T21.5 true colour planes */

static void t21_5_true_colour_pages_decode(void)
{
    require_fixture_pcx_rgb_pcx();
    require_fixture_pcx_rgba_pcx();
    static const struct { const char* name; int planes; unsigned int seed; bool alpha; } cases[] = {
        { "pcx_rgb.pcx",  3, 15, false },
        { "pcx_rgba.pcx", 4, 16, true  },
    };

    const Loader* l = pcx_handler();
    for (size_t i = 0; i < countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (pcx_open(cases[i].name, true, NULL, NULL, &ctx, &info) != LOAD_OK) continue;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
               "%s failed to decode: %s", cases[i].name, util_last_error());
        expect_page_pixels(&out, cases[i].seed, cases[i].planes, 8, false, cases[i].name);
        expect(image_has_alpha(&out) == cases[i].alpha,
               "%s reports %s alpha", cases[i].name, cases[i].alpha ? "no" : "partial");

        image_fini(&out);
        l->close(ctx);
    }
}

/* ------------------------------------ T21.6 four 1-bit planes index one palette */

static void t21_6_rgb_planes_of_one_bit_each(void)
{
    require_fixture_pcx_rgi_pcx();
    const Loader* l = pcx_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (pcx_open("pcx_rgi.pcx", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "pcx_rgi.pcx failed to decode: %s", util_last_error());
    expect(out.w == 10 && out.h == 8, "pcx_rgi.pcx decoded to %dx%d", out.w, out.h);
    expect_page_pixels(&out, 17, 4, 1, false, "pcx_rgi.pcx");

    image_fini(&out);
    l->close(ctx);
}

/* -------------------------------- T21.7 pages come in order and are held forever */

static void t21_7_pages_in_order_held_forever(void)
{
    require_fixture_pcx_pages_dcx();
    const Loader* l = pcx_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (pcx_open("pcx_pages.dcx", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the first page of pcx_pages.dcx failed: %s", util_last_error());

    for (int i = 0; i < 3 && st == LOAD_OK; ++i) {
        expect(fi.index == i, "page %d is reported as index %d", i, fi.index);
        expect(fi.delay_ms == FRAME_DELAY_FOREVER,
              "page %d is held %d ms; a PCX page never ends", i, fi.delay_ms);
        st = l->next(ctx, &out, &fi, NULL, NULL);
    }

    expect(st == LOAD_END, "after the last page next() returned %d, not LOAD_END", (int)st);

    int before_index = fi.index, before_delay = fi.delay_ms;
    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_END, "next() past the end returned %d", (int)st);
    expect(fi.index == before_index && fi.delay_ms == before_delay,
           "LOAD_END rewrote the frame info to index %d, %d ms", fi.index, fi.delay_ms);

    /* An index outside the page list is an error, not the end of the stream. */
    expect(l->seek(ctx, 3, &out, &fi, NULL, NULL) == LOAD_ERROR,
           "seek(3) in a three-page file is not an error: %s", util_last_error());
    expect(strstr(util_last_error(), "out of range") != NULL,
           "seek(3) reports '%s'", util_last_error());
    expect(l->seek(ctx, -1, &out, &fi, NULL, NULL) == LOAD_ERROR,
           "seek(-1) is not an error: %s", util_last_error());

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------ T21.8 every page keeps its own size */

static void t21_8_pages_keep_their_own_size(void)
{
    require_fixture_pcx_pages_dcx();
    const Loader* l = pcx_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (pcx_open("pcx_pages.dcx", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    static const int want[3] = { 20, 12, 8 };
    static const int want_h[3] = { 16, 12, 8 };

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "page 0 failed: %s", util_last_error());
    for (int i = 0; i < 3; ++i) {
        expect(out.w == want[i] && out.h == want_h[i],
               "page %d decodes to %dx%d; its header says %d x %d",
               i, out.w, out.h, want[i], want_h[i]);
        if (i < 2) expect(l->seek(ctx, i + 1, &out, &fi, NULL, NULL) == LOAD_OK,
                          "seek to page %d failed: %s", i + 1, util_last_error());
    }

    expect_page_pixels(&out, 103, 3, 8, false, "pcx_pages.dcx page 2");

    image_fini(&out);
    l->close(ctx);
}

/* ----------------------- T21.9 pages are counted whatever the extension says */

static void t21_9_pages_are_counted_whatever_the_extension(void)
{
    require_fixture_pcx_index_dcx();
    require_fixture_pcx_two_pcx();
    const Loader* l = pcx_handler();

    /* A file named .pcx that carries two pages. */
    LoaderCtx* ctx;
    LoaderInfo info;
    if (pcx_open("pcx_two.pcx", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 2, "pcx_two.pcx reports %d frames", info.frames);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "page 0 of pcx_two.pcx failed: %s", util_last_error());
    expect_page_pixels(&out, 111, 1, 8, false, "pcx_two.pcx page 0");

    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_OK,
           "page 1 of pcx_two.pcx failed: %s", util_last_error());
    expect(fi.index == 1, "the second page is reported as index %d", fi.index);
    expect_page_pixels(&out, 112, 1, 8, false, "pcx_two.pcx page 1");

    image_fini(&out);
    l->close(ctx);

    /* A DCX whose index points past the end of the file fails, with the offset
       named. */
    LoaderCtx* bad = NULL;
    LoaderInfo bad_info;
    LoadStatus st = pcx_open("pcx_index.dcx", true, NULL, NULL, &bad, &bad_info);
    expect(st == LOAD_ERROR, "the DCX with a broken index opened anyway");
    expect(bad == NULL, "a failed open left a context behind");
    expect(strstr(util_last_error(), "index") != NULL,
           "the broken DCX index reports '%s'", util_last_error());
}

/* --------------------------------------- T21.10 runs longer than 63 bytes */

static void t21_10_long_runs_are_split(void)
{
    require_fixture_pcx_runs_pcx();
    const Loader* l = pcx_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (pcx_open("pcx_runs.pcx", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "pcx_runs.pcx failed to decode: %s", util_last_error());
    expect(out.w == 200 && out.h == 4, "pcx_runs.pcx decoded to %dx%d", out.w, out.h);

    /* Each of the four rows of 200 identical bytes is stored as four pairs:
       63, 63, 63 and 11. A run that is not split leaves the row short. */
    expect_page_pixels(&out, 18, 1, 8, true, "pcx_runs.pcx");

    image_fini(&out);
    l->close(ctx);
}

/* -------------------------------------- T21.11 a header that cannot be read */

static void t21_11_a_bad_header_reports_why(void)
{
    require_fixture_pcx_no_rle_pcx();
    require_fixture_pcx_planes_pcx();
    require_fixture_pcx_stride_pcx();
    static const struct { const char* name; const char* about; } cases[] = {
        { "pcx_planes.pcx",  "color planes" },
        { "pcx_no_rle.pcx",  "method" },
        { "pcx_stride.pcx",  "scanline" },
    };

    for (size_t i = 0; i < countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        LoadStatus st = pcx_open(cases[i].name, true, NULL, NULL, &ctx, &info);

        expect(st == LOAD_ERROR, "%s opened despite its header", cases[i].name);
        expect(ctx == NULL, "a failed open of %s left a context behind", cases[i].name);
        expect(util_last_error() && util_last_error()[0] != '\0',
               "%s failed without a message", cases[i].name);
        expect(strstr(util_last_error(), cases[i].about) != NULL,
               "%s reports '%s', which does not name the field", cases[i].name,
               util_last_error());
    }
}

/* ------------------------------------ T21.12 truncated scanline data */

static void t21_12_truncated_data_reports_it(void)
{
    require_fixture_pcx_cut_pcx();
    const Loader* l = pcx_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (pcx_open("pcx_cut.pcx", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 1 && info.width == 24 && info.height == 18,
           "pcx_cut.pcx reports %dx%d with %d frames", info.width, info.height, info.frames);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_ERROR, "the truncated pcx_cut.pcx decoded anyway");
    expect(!image_is_valid(&out), "a failed decode left pixels behind");
    expect(strstr(util_last_error(), "scanline bytes") != NULL,
           "the truncated page reports '%s'", util_last_error());

    image_fini(&out);
    l->close(ctx);
}

/* -------------------------------------- T21.13 cancellation */

static void t21_13_cancellation_stops_the_decode(void)
{
    require_fixture_pcx_pages_dcx();
    require_fixture_pcx_rgb_pcx();
    const Loader* l = pcx_handler();

    /* Cancelled before the file is touched. */
    {
        CancelProbe probe = { 0, 1 };
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(pcx_open("pcx_rgb.pcx", true, cancel_after, &probe, &ctx, &info) == LOAD_CANCELLED,
               "open was not cancelled before reading");
        expect(ctx == NULL, "a cancelled open left a context behind");
    }

    /* Cancelled while the file is being read. */
    {
        CancelProbe probe = { 0, 2 };
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(pcx_open("pcx_rgb.pcx", true, cancel_after, &probe, &ctx, &info) == LOAD_CANCELLED,
               "open was not cancelled while reading");
        expect(ctx == NULL, "a cancelled open left a context behind");
    }

    /* Cancelled during the decode of a page: the predicate is asked per row. */
    {
        CancelProbe probe = { 0, 3 };
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        if (pcx_open("pcx_rgb.pcx", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        expect(l->first(ctx, &out, true, &fi, cancel_after, &probe) == LOAD_CANCELLED,
               "first() ignored the cancel predicate");
        expect(!image_is_valid(&out), "a cancelled decode produced pixels");
        l->close(ctx);

        /* A context with pages left stops when the predicate fires. */
        LoaderCtx* fresh = NULL;
        LoaderInfo fresh_info;
        expect(pcx_open("pcx_pages.dcx", true, NULL, NULL, &fresh, &fresh_info) == LOAD_OK,
               "the fresh context could not be opened: %s", util_last_error());

        CancelProbe next_probe = { 0, 2 };
        expect(l->next(fresh, &out, &fi, cancel_after, &next_probe) == LOAD_CANCELLED,
               "next() ignored the cancel predicate");

        image_fini(&out);
        l->close(fresh);
    }
}

/* --------------------------- T21.14 non-streaming hands frame 0 to the caller */

static void t21_14_non_streaming_hands_frame_zero_over(void)
{
    require_fixture_pcx_256_pcx();
    const Loader* l = pcx_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx;
    LoaderInfo info;
    if (pcx_open("pcx_256.pcx", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "first() failed: %s", util_last_error());

    st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the last first() failed: %s", util_last_error());
    expect(test_image_live_buffers() == baseline + 1,
           "a non-streaming PCX holds %d pixel buffers after the first page",
           (int)(test_image_live_buffers() - baseline));

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1, "close() left %d extra buffers",
           (int)(test_image_live_buffers() - baseline));

    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ------------------------------------- T21.15 the header beats the extension */

static void t21_15_header_beats_extension(void)
{
    require_fixture_not_pcx_pcx();
    require_fixture_pcx_as_txt_txt();
    MediaProbe p;
    char* path = fixture_path("pcx_as_txt.txt");
    expect(test_mediatype_probe_file(path, &p),
           "pcx_as_txt.txt could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_PCX, "pcx_as_txt.txt is read as %s", mediatype_format_name(p.format));
    expect(p.from_header, "pcx_as_txt.txt was identified by its .txt extension");
    mediatype_probe_fini(&p);

    /* Bytes no PCX rule matches: the extension identifies the format, and the
       decoder then says why the file is not a PCX. */
    path = fixture_path("not_pcx.pcx");
    expect(test_mediatype_probe_file(path, &p),
           "not_pcx.pcx could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_PCX, "not_pcx.pcx is read as %s", mediatype_format_name(p.format));
    expect(!p.from_header, "not_pcx.pcx's bytes identified the format");
    expect(strstr(mediatype_error_text(&p), "extension") != NULL,
           "not_pcx.pcx is described as '%s'", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(pcx_open("not_pcx.pcx", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "not_pcx.pcx opened as a PCX");
    expect(ctx == NULL, "a rejected PCX left a context behind");
}

/* -------------------------------------- T21.16 a PCX on screen is a still */

static void t21_16_a_single_page_shows_as_a_still(Window* win)
{
    require_fixture_pcx_256_pcx();
    Frame* f = test_scene(win, "pcx_256.pcx", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE,
           "pcx_256.pcx is kind %s", mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "a single-page PCX is treated as multi-frame media");

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 40 && h == 30, "pcx_256.pcx reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a single-page PCX");

    test_frame_free(f);
}

/* -------------------------------- T21.17 a multi-page PCX steps but never plays */

static void t21_17_pages_step_without_playing(Window* win)
{
    require_fixture_pcx_pages_dcx();
    Frame* f = test_scene(win, "pcx_pages.dcx", 400, 300);
    Media* item = render_media(window_render(win));
    Anim* anim = media_anim(item);

    expect(media_is_animated(item), "a three-page DCX is not treated as multi-frame media");
    expect(test_media_frame_count(item) == 3, "the media model counts %d frames",
           test_media_frame_count(item));
    expect(!anim_playing(anim), "a DCX opened playing");
    expect(test_anim_frame_delay(anim) == FRAME_DELAY_FOREVER,
           "the page on screen is held %d ms", test_anim_frame_delay(anim));

    HWND bar = ui_bar_control(window_bar(win), SLOT_SEEK);
    expect(bar != NULL, "there is no seek control for a multi-page PCX");
    if (bar) {
        int lo = (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMIN, 0, 0);
        int hi = (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMAX, 0, 0);
        expect(lo == 0 && hi == 2, "the seek bar spans %d..%d for a three-page DCX", lo, hi);
    }

    /* The frame commands walk the pages; playback stays stopped. */
    for (int i = 0; i < 4; ++i) {
        test_press(win, CMD_NEXT_FRAME, 1);
        test_input_pump(win);
        expect(test_anim_wait_quiet(anim, 2000), "the frame step did not settle");
        expect(test_anim_frame_index(anim) == (i + 1) % 3,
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

const Test phase21_pcx_tests[] = {
    UNIT_TEST("T21.1",  "PCX is routed to one handler",                 t21_1_pcx_is_routed_to_one_handler),
    UNIT_TEST("T21.2",  "open reports the page geometry",               t21_2_open_reports_geometry),
    UNIT_TEST("T21.3",  "an 8-bit page indexes the palette at its end", t21_3_an_indexed_page_reads_its_palette),
    UNIT_TEST("T21.4",  "short pages use the header palette",           t21_4_short_pages_use_the_header_palette),
    UNIT_TEST("T21.5",  "true colour pages decode channel by channel",  t21_5_true_colour_pages_decode),
    UNIT_TEST("T21.6",  "four 1-bit planes index one palette",          t21_6_rgb_planes_of_one_bit_each),
    UNIT_TEST("T21.7",  "pages come in order and are held forever",     t21_7_pages_in_order_held_forever),
    UNIT_TEST("T21.8",  "every page keeps its own size",                t21_8_pages_keep_their_own_size),
    UNIT_TEST("T21.9",  "pages are counted whatever the extension says",t21_9_pages_are_counted_whatever_the_extension),
    UNIT_TEST("T21.10", "a run longer than 63 bytes is split",          t21_10_long_runs_are_split),
    UNIT_TEST("T21.11", "a header that cannot be read says why",        t21_11_a_bad_header_reports_why),
    UNIT_TEST("T21.12", "truncated scanline data is reported",          t21_12_truncated_data_reports_it),
    UNIT_TEST("T21.13", "cancellation stops open, first and next",      t21_13_cancellation_stops_the_decode),
    UNIT_TEST("T21.14", "non-streaming hands frame 0 to the caller",    t21_14_non_streaming_hands_frame_zero_over),
    UNIT_TEST("T21.15", "the PCX header beats the extension",           t21_15_header_beats_extension),
    INTEGRATION_TEST("T21.16", "a single-page PCX shows as a still",    t21_16_a_single_page_shows_as_a_still),
    INTEGRATION_TEST("T21.17", "pages step but never play on screen",   t21_17_pages_step_without_playing),
    TEST_TABLE_END
};
