#include "../definc.h"
//

#include "test_phase24_lerc.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_lerc.h"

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
   Phase 24 (Lerc): the liblerc handler - routing, geometry, interleaved and
   planar bands, an alpha component, the valid-pixel mask, the value-range
   scaling of wider data types, the Lerc 1.0 blob, truncated and foreign
   files, cancellation, and on-screen still media.

   lerc_rgb.lerc2     24x18 interleaved RGB, seed 40.
   lerc_gray.lerc2    16x12 8-bit gray, seed 41.
   lerc_planar.lerc2  20x16 RGB in three bands, seed 42.
   lerc_rgba.lerc2    14x10 RGBA, seed 43.
   lerc_masked.lerc2  18x14 gray, (x + y) % 3 == 0 marked invalid, seed 44.
   lerc_float.lerc2   12x10 float ramp 0..255 along x.
   lerc_old.lerc2     10x11 gray, encoded by codec v2.4, seed 46.
   lerc1_world.lerc1  257x257 float, the Lerc 1.0 blob shipped with liblerc.
   -------------------------------------------------------------------------- */

/* ---------------------------------------------------------------- helpers */

static const Loader* lerc_handler(void)
{
    const Loader* l = loader_find_format(FMT_LERC);
    expect(l && loader_decoder_ready(l), "the Lerc handler is not wired up");
    return l;
}

/* Open a fixture through the liblerc handler. */
static LoadStatus lerc_open(const char* fixture, bool streaming,
                            CancelCheckFn cancel, void* cookie,
                            LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = lerc_handler();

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

/* Decode a fixture into `out`; returns false when the decode failed. */
static bool lerc_decode_fixture(const char* fixture, Image* out)
{
    const Loader* l = lerc_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    FrameInfo fi;

    if (lerc_open(fixture, true, NULL, NULL, &ctx, &info) != LOAD_OK) return false;

    bool ok = (l->first(ctx, out, true, &fi, NULL, NULL) == LOAD_OK);
    l->close(ctx);
    return ok;
}

/* Every pixel of a seeded colour fixture is fixture_expected_pixel's colour,
   with the alpha fixture's alpha where the blob carries a fourth value. */
static void expect_lerc_rgb(const Image* im, unsigned int seed, bool alpha,
                            const char* what)
{
    expect(im->w > 0 && im->h > 0, "%s decoded to %dx%d", what, im->w, im->h);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            pixel_bgra got  = test_image_px(im, x, y);
            pixel_bgra want = fixture_expected_pixel(seed, x, y);
            if (alpha) want = pixel_bgra_witha(want, (int)fixture_alpha_at(seed, x, y));

            expect(pixel_bgra_getr(got) == pixel_bgra_getr(want) &&
                   pixel_bgra_getg(got) == pixel_bgra_getg(want) &&
                   pixel_bgra_getb(got) == pixel_bgra_getb(want),
                   "%s pixel %d,%d is %d,%d,%d; the blob says %d,%d,%d",
                   what, x, y, pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got),
                   pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want));
            expect(pixel_bgra_geta(got) == pixel_bgra_geta(want),
                   "%s pixel %d,%d has alpha %d, not %d",
                   what, x, y, pixel_bgra_geta(got), pixel_bgra_geta(want));
        }
    }
}

/* Every pixel of a seeded gray fixture is the luminance of that coordinate. */
static void expect_lerc_gray(const Image* im, unsigned int seed, const char* what)
{
    expect(im->w > 0 && im->h > 0, "%s decoded to %dx%d", what, im->w, im->h);
    expect(!image_has_alpha(im), "%s carries alpha it does not have", what);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            int want = (int)fixture_gray_at(seed, x, y);
            pixel_bgra got = test_image_px(im, x, y);
            expect(pixel_bgra_getr(got) == want && pixel_bgra_getg(got) == want &&
                   pixel_bgra_getb(got) == want && pixel_bgra_geta(got) == 255,
                   "%s pixel %d,%d is %d,%d,%d,%d; the blob says %d gray",
                   what, x, y, pixel_bgra_getr(got), pixel_bgra_getg(got),
                   pixel_bgra_getb(got), pixel_bgra_geta(got), want);
        }
    }
}

/* A float ramp: the blob's value range maps to 0..255 along `axis`. */
static void expect_lerc_ramp(const Image* im, int axis, int steps, const char* what)
{
    expect(im->w > 0 && im->h > 0, "%s decoded to %dx%d", what, im->w, im->h);
    expect(!image_has_alpha(im), "%s carries alpha it does not have", what);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            int i = (axis == 2) ? y : x;
            int want = (int)(255.0 * i / (double)steps + 0.5);
            pixel_bgra got = test_image_px(im, x, y);
            expect(pixel_bgra_getr(got) == want && pixel_bgra_getg(got) == want &&
                   pixel_bgra_getb(got) == want && pixel_bgra_geta(got) == 255,
                   "%s pixel %d,%d is %d,%d,%d,%d; the ramp says %d gray",
                   what, x, y, pixel_bgra_getr(got), pixel_bgra_getg(got),
                   pixel_bgra_getb(got), pixel_bgra_geta(got), want);
        }
    }
}

/* ------------------------------------- T24.1 Lerc is routed to liblerc */

static void t24_1_lerc_is_routed_to_liblerc(void)
{
    require_fixture_lerc_rgb_lerc2();
    const Loader* l = lerc_handler();
    expect(strcmp(l->name, "liblerc") == 0, "the Lerc handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the Lerc handler's kind is %s",
           mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the Lerc handler has no open/close");
    expect(l->first != NULL, "the Lerc handler has no first frame");
    expect(l->next == NULL, "the Lerc handler pretends to animate");
    expect(l->seek == NULL, "the Lerc handler addresses frames by index");
    expect(l->load == NULL, "the Lerc handler reads an embedded preview");
    expect(l->raster == NULL, "a Lerc image is rasterized on demand");
    expect(!loader_is_text(l), "the Lerc handler is a text handler");
    expect(!loader_is_animated(l), "liblerc reports an animated format");

    expect(mediatype_format_from_extension("a.lerc1") == FMT_LERC, ".lerc1 is not Lerc");
    expect(mediatype_format_from_extension("a.lerc2") == FMT_LERC, ".lerc2 is not Lerc");
    expect(mediatype_format_from_extension("A.LERC2") == FMT_LERC, ".LERC2 is not Lerc");
    expect(mediatype_format_from_extension("a.lerc3") == FMT_UNKNOWN, ".lerc3 is a known format");
    expect(mediatype_kind_of_format(FMT_LERC) == KIND_IMAGE, "Lerc is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_LERC)));
    expect(strcmp(mediatype_format_name(FMT_LERC), "lerc") == 0,
           "the format name is %s", mediatype_format_name(FMT_LERC));

    MediaProbe p;
    char* path = fixture_path("lerc_rgb.lerc2");
    expect(test_mediatype_probe_file(path, &p),
           "lerc_rgb.lerc2 could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_LERC, "lerc_rgb.lerc2 is read as %s",
           mediatype_format_name(p.format));
    expect(p.kind == KIND_IMAGE, "lerc_rgb.lerc2 is kind %s", mediatype_kind_name(p.kind));
    expect(p.from_header, "lerc_rgb.lerc2 was identified by its extension, not its header");
    expect(strstr(p.header.rule, "Lerc") != NULL, "the rule that matched is '%s'",
           p.header.rule);
    mediatype_probe_fini(&p);
}

/* ------------------------------------ T24.2 open reports the image size */

static void t24_2_open_reports_geometry(void)
{
    require_fixture_lerc1_world_lerc1();
    require_fixture_lerc_float_lerc2();
    require_fixture_lerc_gray_lerc2();
    require_fixture_lerc_masked_lerc2();
    require_fixture_lerc_old_lerc2();
    require_fixture_lerc_planar_lerc2();
    require_fixture_lerc_rgb_lerc2();
    require_fixture_lerc_rgba_lerc2();
    const Loader* l = lerc_handler();
    static const struct { const char* name; int w, h; } cases[] = {
        { "lerc_rgb.lerc2",    24, 18 },
        { "lerc_gray.lerc2",   16, 12 },
        { "lerc_planar.lerc2", 20, 16 },
        { "lerc_rgba.lerc2",   14, 10 },
        { "lerc_masked.lerc2", 18, 14 },
        { "lerc_float.lerc2",  12, 10 },
        { "lerc_old.lerc2",    10, 11 },
        { "lerc1_world.lerc1", 257, 257 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (lerc_open(cases[i].name, true, NULL, NULL, &ctx, &info) != LOAD_OK) continue;

        expect(info.width  == cases[i].w, "%s reports %dx%d", cases[i].name,
               info.width, info.height);
        expect(info.height == cases[i].h, "%s reports %dx%d", cases[i].name,
               info.width, info.height);
        expect(info.frames == 1, "%s reports %d frames", cases[i].name, info.frames);
        expect(info.loops == 1, "%s loops %d times", cases[i].name, info.loops);
        expect(info.can_seek, "%s cannot be re-wound", cases[i].name);

        l->close(ctx);
    }
}

/* ----------------------- T24.3 interleaved RGB values become pixel colours */

static void t24_3_interleaved_rgb_decodes(void)
{
    require_fixture_lerc_rgb_lerc2();
    Image out;
    image_init(&out, test_app());
    expect(lerc_decode_fixture("lerc_rgb.lerc2", &out),
           "lerc_rgb.lerc2 failed to decode: %s", util_last_error());
    expect(out.w == 24 && out.h == 18, "lerc_rgb.lerc2 decoded to %dx%d", out.w, out.h);
    expect_lerc_rgb(&out, 40, false, "lerc_rgb.lerc2");
    image_fini(&out);
}

/* ----------------------------- T24.4 an 8-bit sample is a gray level as is */

static void t24_4_gray_sample_decodes(void)
{
    require_fixture_lerc_gray_lerc2();
    Image out;
    image_init(&out, test_app());
    expect(lerc_decode_fixture("lerc_gray.lerc2", &out),
           "lerc_gray.lerc2 failed to decode: %s", util_last_error());
    expect(out.w == 16 && out.h == 12, "lerc_gray.lerc2 decoded to %dx%d", out.w, out.h);
    expect_lerc_gray(&out, 41, "lerc_gray.lerc2");
    image_fini(&out);
}

/* ---------------------------- T24.5 three bands are the three colour planes */

static void t24_5_planar_bands_decodes(void)
{
    require_fixture_lerc_planar_lerc2();
    Image out;
    image_init(&out, test_app());
    expect(lerc_decode_fixture("lerc_planar.lerc2", &out),
           "lerc_planar.lerc2 failed to decode: %s", util_last_error());
    expect(out.w == 20 && out.h == 16, "lerc_planar.lerc2 decoded to %dx%d", out.w, out.h);
    expect_lerc_rgb(&out, 42, false, "lerc_planar.lerc2");
    image_fini(&out);
}

/* -------------------------- T24.6 the fourth value of a pixel is its alpha */

static void t24_6_fourth_value_is_alpha(void)
{
    require_fixture_lerc_rgba_lerc2();
    Image out;
    image_init(&out, test_app());
    expect(lerc_decode_fixture("lerc_rgba.lerc2", &out),
           "lerc_rgba.lerc2 failed to decode: %s", util_last_error());
    expect(out.w == 14 && out.h == 10, "lerc_rgba.lerc2 decoded to %dx%d", out.w, out.h);
    expect_lerc_rgb(&out, 43, true, "lerc_rgba.lerc2");
    image_fini(&out);
}

/* ------------------- T24.7 a blob mask makes the pixels it marks transparent */

static void t24_7_masked_pixels_are_transparent(void)
{
    require_fixture_lerc_masked_lerc2();
    Image out;
    image_init(&out, test_app());
    expect(lerc_decode_fixture("lerc_masked.lerc2", &out),
           "lerc_masked.lerc2 failed to decode: %s", util_last_error());
    expect(out.w == 18 && out.h == 14, "lerc_masked.lerc2 decoded to %dx%d", out.w, out.h);
    expect(image_has_alpha(&out), "lerc_masked.lerc2 has no transparent pixel");

    for (int y = 0; y < out.h; ++y) {
        for (int x = 0; x < out.w; ++x) {
            pixel_bgra px = test_image_px(&out, x, y);
            if ((x + y) % 3 == 0) {
                expect(pixel_bgra_geta(px) == 0 && pixel_bgra_getr(px) == 0 &&
                       pixel_bgra_getg(px) == 0 && pixel_bgra_getb(px) == 0,
                       "lerc_masked.lerc2 pixel %d,%d is marked invalid but is %d,%d,%d,%d",
                       x, y, pixel_bgra_getr(px), pixel_bgra_getg(px),
                       pixel_bgra_getb(px), pixel_bgra_geta(px));
            } else {
                int want = (int)fixture_gray_at(44, x, y);
                expect(pixel_bgra_geta(px) == 255 && pixel_bgra_getr(px) == want &&
                       pixel_bgra_getg(px) == want && pixel_bgra_getb(px) == want,
                       "lerc_masked.lerc2 pixel %d,%d is %d,%d,%d,%d; the blob says %d gray",
                       x, y, pixel_bgra_getr(px), pixel_bgra_getg(px),
                       pixel_bgra_getb(px), pixel_bgra_geta(px), want);
            }
        }
    }

    image_fini(&out);
}

/* ---------------- T24.8 a wider data type is scaled from its own value range */

static void t24_8_float_values_are_scaled(void)
{
    require_fixture_lerc_float_lerc2();
    Image out;
    image_init(&out, test_app());
    expect(lerc_decode_fixture("lerc_float.lerc2", &out),
           "lerc_float.lerc2 failed to decode: %s", util_last_error());
    expect(out.w == 12 && out.h == 10, "lerc_float.lerc2 decoded to %dx%d", out.w, out.h);
    expect_lerc_ramp(&out, 1, 11, "lerc_float.lerc2");
    image_fini(&out);
}

/* ------------------------- T24.9 an older codec version decodes as well */

static void t24_9_older_codec_version_decodes(void)
{
    require_fixture_lerc_old_lerc2();
    Image out;
    image_init(&out, test_app());
    expect(lerc_decode_fixture("lerc_old.lerc2", &out),
           "lerc_old.lerc2 failed to decode: %s", util_last_error());
    expect(out.w == 10 && out.h == 11, "lerc_old.lerc2 decoded to %dx%d", out.w, out.h);
    expect_lerc_gray(&out, 46, "lerc_old.lerc2");
    image_fini(&out);
}

/* ----------------------- T24.10 the Lerc 1.0 blob decodes through liblerc */

static void t24_10_lerc1_blob_decodes(void)
{
    require_fixture_lerc1_world_lerc1();
    Image out;
    image_init(&out, test_app());
    expect(lerc_decode_fixture("lerc1_world.lerc1", &out),
           "lerc1_world.lerc1 failed to decode: %s", util_last_error());
    expect(out.w == 257 && out.h == 257, "lerc1_world.lerc1 decoded to %dx%d", out.w, out.h);

    /* The blob's value range maps to 0..255, so both extremes appear, and a
       pixel is either fully opaque or fully transparent. */
    int low = -1, high = -1;
    for (int y = 0; y < out.h; ++y) {
        for (int x = 0; x < out.w; ++x) {
            pixel_bgra px = test_image_px(&out, x, y);
            int a = pixel_bgra_geta(px);
            expect(a == 0 || a == 255, "lerc1_world.lerc1 pixel %d,%d has alpha %d",
                   x, y, a);
            if (a == 255) {
                int r = pixel_bgra_getr(px);
                expect(r == pixel_bgra_getg(px) && r == pixel_bgra_getb(px),
                       "lerc1_world.lerc1 pixel %d,%d is %d,%d,%d",
                       x, y, r, pixel_bgra_getg(px), pixel_bgra_getb(px));
                if (low < 0 || r < low) low = r;
                if (r > high) high = r;
            }
        }
    }
    expect(low == 0, "the darkest opaque pixel of lerc1_world.lerc1 is %d", low);
    expect(high == 255, "the brightest opaque pixel of lerc1_world.lerc1 is %d", high);
    image_fini(&out);
}

/* ------------------------- T24.11 a blob cut short reports why it failed */

static void t24_11_a_cut_blob_reports_it(void)
{
    require_fixture_lerc1_cut_lerc1();
    require_fixture_lerc_cut_lerc2();
    static const char* names[] = { "lerc_cut.lerc2", "lerc1_cut.lerc1" };

    for (int i = 0; i < (int)countof(names); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(lerc_open(names[i], true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
               "%s opened as a complete Lerc image", names[i]);
        expect(ctx == NULL, "a rejected Lerc blob left a context behind");
        expect(strstr(util_last_error(), "liblerc") != NULL,
               "%s is reported as '%s'", names[i], util_last_error());
    }
}

/* ---------------------- T24.12 bytes that are no Lerc blob say so */

static void t24_12_not_a_lerc_blob_says_so(void)
{
    require_fixture_not_lerc_lerc2();
    MediaProbe p;
    char* path = fixture_path("not_lerc.lerc2");
    expect(test_mediatype_probe_file(path, &p),
           "not_lerc.lerc2 could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_LERC, "not_lerc.lerc2 is read as %s",
           mediatype_format_name(p.format));
    expect(!p.from_header, "not_lerc.lerc2's bytes identified the format");
    expect(strstr(mediatype_error_text(&p), "extension") != NULL,
           "not_lerc.lerc2 is described as '%s'", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(lerc_open("not_lerc.lerc2", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "not_lerc.lerc2 opened as a Lerc image");
    expect(ctx == NULL, "a rejected Lerc blob left a context behind");
}

/* --------------------- T24.13 the blob key beats the file's extension */

static void t24_13_header_beats_extension(void)
{
    require_fixture_lerc_as_txt_txt();
    MediaProbe p;
    char* path = fixture_path("lerc_as_txt.txt");
    expect(test_mediatype_probe_file(path, &p),
           "lerc_as_txt.txt could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_LERC, "lerc_as_txt.txt is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "lerc_as_txt.txt was identified by its .txt extension");

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(lerc_open("lerc_as_txt.txt", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "lerc_as_txt.txt did not decode: %s", util_last_error());
    expect(info.width == 16 && info.height == 12, "lerc_as_txt.txt reports %dx%d",
           info.width, info.height);
    lerc_handler()->close(ctx);
    mediatype_probe_fini(&p);
}

/* ----------------------- T24.14 cancellation stops open and first */

typedef struct CancelProbe { int calls; int stop_after; } CancelProbe;

static bool cancel_after(void* cookie)
{
    CancelProbe* p = (CancelProbe*)cookie;
    return p && ++p->calls >= p->stop_after;
}

static void t24_14_cancellation_stops_the_decode(void)
{
    require_fixture_lerc_rgb_lerc2();
    const Loader* l = lerc_handler();

    /* Already cancelled before the first byte is read. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    CancelProbe always;
    always.calls     = 0;
    always.stop_after = 1;
    expect(lerc_open("lerc_rgb.lerc2", true, cancel_after, &always, &ctx, &info) == LOAD_CANCELLED,
           "a Lerc open with an already-cancelled predicate returned another status");
    expect(ctx == NULL, "a cancelled open left a context behind");

    /* Cancelled partway through the stream: the first block is read, the second
       is not. */
    CancelProbe probe;
    probe.calls     = 0;
    probe.stop_after = 2;
    expect(lerc_open("lerc_rgb.lerc2", true, cancel_after, &probe, &ctx, &info) == LOAD_CANCELLED,
           "a Lerc open cancelled mid-stream was not reported as cancelled");
    expect(ctx == NULL, "a cancelled open left a context behind");
    expect(probe.calls >= 2, "the predicate was consulted %d times", probe.calls);

    /* A decoded picture handed to a cancelled first call keeps no pixels. */
    if (lerc_open("lerc_rgb.lerc2", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    long long before = test_image_live_bytes();
    CancelProbe stop_now;
    stop_now.calls     = 0;
    stop_now.stop_after = 1;
    expect(l->first(ctx, &out, true, &fi, cancel_after, &stop_now) == LOAD_CANCELLED,
           "first() ignored the cancellation");
    expect(!image_is_valid(&out), "a cancelled first() delivered pixels");
    expect(test_image_live_bytes() == before, "a cancelled first() kept %lld bytes",
           test_image_live_bytes() - before);

    image_fini(&out);
    l->close(ctx);
}

/* --------------- T24.15 non-streaming hands the picture to the caller */

static void t24_15_non_streaming_hands_the_picture_over(void)
{
    require_fixture_lerc_rgb_lerc2();
    const Loader* l = lerc_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (lerc_open("lerc_rgb.lerc2", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the first frame could not be handed over: %s", util_last_error());
    expect(out.w == 24 && out.h == 18, "the handed-over picture is %dx%d", out.w, out.h);
    expect(fi.delay_ms == FRAME_DELAY_FOREVER, "the picture is held %d ms", fi.delay_ms);
    expect(test_image_live_buffers() == baseline + 1,
           "a non-streaming Lerc holds %d pixel buffers",
           (int)(test_image_live_buffers() - baseline));

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1, "close() left %d extra buffers",
           (int)(test_image_live_buffers() - baseline));

    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ------------------------ T24.16 a Lerc image on screen is a still */

static void t24_16_a_lerc_on_screen_is_a_still(Window* win)
{
    require_fixture_lerc_rgb_lerc2();
    Frame* f = test_scene(win, "lerc_rgb.lerc2", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE,
           "lerc_rgb.lerc2 is kind %s", mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "a Lerc image is treated as multi-frame media");

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 24 && h == 18, "lerc_rgb.lerc2 reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a Lerc image");

    test_frame_free(f);
}

const Test phase24_lerc_tests[] = {
    UNIT_TEST("T24.1",  "Lerc is routed to the liblerc handler",        t24_1_lerc_is_routed_to_liblerc),
    UNIT_TEST("T24.2",  "open reports the image size",                  t24_2_open_reports_geometry),
    UNIT_TEST("T24.3",  "interleaved RGB values decode as colours",     t24_3_interleaved_rgb_decodes),
    UNIT_TEST("T24.4",  "an 8-bit sample is a gray level as is",        t24_4_gray_sample_decodes),
    UNIT_TEST("T24.5",  "three bands are the three colour planes",      t24_5_planar_bands_decodes),
    UNIT_TEST("T24.6",  "the fourth value of a pixel is its alpha",     t24_6_fourth_value_is_alpha),
    UNIT_TEST("T24.7",  "a blob mask makes pixels transparent",         t24_7_masked_pixels_are_transparent),
    UNIT_TEST("T24.8",  "wider data types are scaled from their range", t24_8_float_values_are_scaled),
    UNIT_TEST("T24.9",  "an older codec version decodes as well",       t24_9_older_codec_version_decodes),
    UNIT_TEST("T24.10", "the Lerc 1.0 blob decodes through liblerc",    t24_10_lerc1_blob_decodes),
    UNIT_TEST("T24.11", "a blob cut short is reported",                 t24_11_a_cut_blob_reports_it),
    UNIT_TEST("T24.12", "bytes that are no Lerc blob say so",           t24_12_not_a_lerc_blob_says_so),
    UNIT_TEST("T24.13", "the blob key beats the extension",             t24_13_header_beats_extension),
    UNIT_TEST("T24.14", "cancellation stops open and first",            t24_14_cancellation_stops_the_decode),
    UNIT_TEST("T24.15", "non-streaming hands the picture to the caller",t24_15_non_streaming_hands_the_picture_over),
    INTEGRATION_TEST("T24.16", "a Lerc image shows as a still",         t24_16_a_lerc_on_screen_is_a_still),
    TEST_TABLE_END
};
