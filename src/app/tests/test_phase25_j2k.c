#include "../definc.h"
//

#include "test_phase25_j2k.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_j2k.h"

#include <stdio.h>
#include <string.h>
#include <ctype.h>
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
   Phase 25 (JPEG 2000): the libopenjpeg handler - routing, geometry, RGB,
   gray and alpha pictures, a multi-tile codestream, a bare codestream,
   truncated and foreign files, cancellation, and on-screen still media.

   jp2_rgb.jp2    40x30 RGB, seed 60.
   jp2_gray.jp2   24x18 gray, seed 61.
   jp2_rgba.jp2   20x16 RGBA, seed 62.
   jp2_tiles.jp2  64x48 RGB in 16x16 tiles, seed 63.
   j2k_raw.j2c    32x24 RGB, a bare codestream, seed 64.
   jp2_head_only.jp2  the JP2 header boxes of jp2_rgb.jp2, nothing else.
   j2k_cut.j2c    the first 60 bytes of j2k_raw.j2c.
   not_jp2.jp2    sixteen bytes that are no codestream.
   jp2_as_txt.txt jp2_gray.jp2 under a text extension.
   jpm_wrapped.jpm a codestream inside a container with boxes ahead of the
                   codestream box.
   -------------------------------------------------------------------------- */

/* ---------------------------------------------------------------- helpers */

static const Loader* j2k_handler(void)
{
    const Loader* l = loader_find_format(FMT_JP2);
    expect(l && loader_decoder_ready(l), "the JPEG 2000 handler is not wired up");
    return l;
}

/* Open a fixture through the libopenjpeg handler. */
static LoadStatus j2k_open(const char* fixture, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = j2k_handler();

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
static bool j2k_decode_fixture(const char* fixture, Image* out)
{
    const Loader* l = j2k_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    FrameInfo fi;

    if (j2k_open(fixture, true, NULL, NULL, &ctx, &info) != LOAD_OK) return false;

    bool ok = (l->first(ctx, out, true, &fi, NULL, NULL) == LOAD_OK);
    l->close(ctx);
    return ok;
}

/* Every pixel of a seeded fixture is fixture_expected_pixel's colour, with the
   alpha fixture's alpha where the codestream carries a fourth component. */
static void expect_j2k_rgb(const Image* im, unsigned int seed, bool alpha,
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
                   "%s pixel %d,%d is %d,%d,%d; the codestream says %d,%d,%d",
                   what, x, y, pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got),
                   pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want));
            expect(pixel_bgra_geta(got) == pixel_bgra_geta(want),
                   "%s pixel %d,%d has alpha %d, not %d", what, x, y,
                   pixel_bgra_geta(got), pixel_bgra_geta(want));
        }
    }
}

/* Every pixel of a seeded gray fixture is that coordinate's luminance. */
static void expect_j2k_gray(const Image* im, unsigned int seed, const char* what)
{
    expect(im->w > 0 && im->h > 0, "%s decoded to %dx%d", what, im->w, im->h);
    expect(!image_has_alpha(im), "%s carries alpha it does not have", what);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            int want = (int)fixture_gray_at(seed, x, y);
            pixel_bgra got = test_image_px(im, x, y);
            expect(pixel_bgra_getr(got) == want && pixel_bgra_getg(got) == want &&
                   pixel_bgra_getb(got) == want && pixel_bgra_geta(got) == 255,
                   "%s pixel %d,%d is %d,%d,%d,%d; the codestream says %d gray",
                   what, x, y, pixel_bgra_getr(got), pixel_bgra_getg(got),
                   pixel_bgra_getb(got), pixel_bgra_geta(got), want);
        }
    }
}

/* -------------------------------- T25.1 JPEG 2000 is routed to libopenjpeg */

static void t25_1_j2k_is_routed_to_libopenjpeg(void)
{
    const Loader* l = j2k_handler();
    expect(strcmp(l->name, "libopenjpeg") == 0, "the JPEG 2000 handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the JPEG 2000 handler's kind is %s",
           mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the JPEG 2000 handler has no open/close");
    expect(l->first != NULL, "the JPEG 2000 handler has no first frame");
    expect(l->next == NULL, "the JPEG 2000 handler pretends to animate");
    expect(l->seek == NULL, "the JPEG 2000 handler addresses frames by index");
    expect(l->load == NULL, "the JPEG 2000 handler reads an embedded preview");
    expect(l->raster == NULL, "a JPEG 2000 image is rasterized on demand");
    expect(!loader_is_text(l), "the JPEG 2000 handler is a text handler");
    expect(!loader_is_animated(l), "libopenjpeg reports an animated format");

    static const char* exts[] = { "jp2", "j2c", "j2k", "jpf", "jpm",
                                  "jpg2", "jpc", "jpx", "jpt" };
    for (int i = 0; i < (int)countof(exts); ++i) {
        char* name = heap_format("a.%s", exts[i]);
        expect(mediatype_format_from_extension(name) == FMT_JP2,
               ".%s is not JPEG 2000", exts[i]);
        free(name);

        char* upper = heap_format("a.%s", exts[i]);
        for (char* c = upper; *c; ++c) *c = (char)toupper((unsigned char)*c);
        expect(mediatype_format_from_extension(upper) == FMT_JP2,
               ".%s (upper case) is not JPEG 2000", exts[i]);
        free(upper);
    }

    expect(mediatype_format_from_extension("a.jp3") == FMT_UNKNOWN,
           ".jp3 is a known format");
    expect(mediatype_kind_of_format(FMT_JP2) == KIND_IMAGE, "JPEG 2000 is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_JP2)));
    expect(strcmp(mediatype_format_name(FMT_JP2), "jp2") == 0,
           "the format name is %s", mediatype_format_name(FMT_JP2));
}

/* ----------------------- T25.2 the container and the codestream are both
                            identified by their header */

static void t25_2_headers_are_recognised(void)
{
    require_fixture_j2k_raw_j2c();
    require_fixture_jp2_rgb_jp2();
    MediaProbe p;
    char* path = fixture_path("jp2_rgb.jp2");
    expect(test_mediatype_probe_file(path, &p),
           "jp2_rgb.jp2 could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JP2, "jp2_rgb.jp2 is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "jp2_rgb.jp2 was identified by its extension, not its header");
    expect(strstr(p.header.rule, "jP  ") != NULL, "the rule that matched is '%s'",
           p.header.rule);
    mediatype_probe_fini(&p);

    path = fixture_path("j2k_raw.j2c");
    expect(test_mediatype_probe_file(path, &p),
           "j2k_raw.j2c could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JP2, "j2k_raw.j2c is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "j2k_raw.j2c was identified by its extension, not its header");
    expect(strstr(p.header.rule, "FF 4F") != NULL, "the rule that matched is '%s'",
           p.header.rule);
    mediatype_probe_fini(&p);
}

/* ------------------- T25.3 open reports the geometry of every fixture */

static void t25_3_open_reports_geometry(void)
{
    require_fixture_j2k_raw_j2c();
    require_fixture_jp2_gray_jp2();
    require_fixture_jp2_rgb_jp2();
    require_fixture_jp2_rgba_jp2();
    require_fixture_jp2_tiles_jp2();
    const Loader* l = j2k_handler();
    static const struct { const char* name; int w, h; } cases[] = {
        { "jp2_rgb.jp2",   40, 30 },
        { "jp2_gray.jp2",  24, 18 },
        { "jp2_rgba.jp2",  20, 16 },
        { "jp2_tiles.jp2", 64, 48 },
        { "j2k_raw.j2c",   32, 24 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (j2k_open(cases[i].name, true, NULL, NULL, &ctx, &info) != LOAD_OK) continue;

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

/* --------------------- T25.4 an RGB codestream decodes to its pixels */

static void t25_4_rgb_codestream_decodes(void)
{
    require_fixture_jp2_rgb_jp2();
    Image im;
    image_init(&im, test_app());
    if (!j2k_decode_fixture("jp2_rgb.jp2", &im)) return;

    expect(im.w == 40 && im.h == 30, "jp2_rgb.jp2 decoded to %dx%d", im.w, im.h);
    expect(!image_has_alpha(&im), "jp2_rgb.jp2 carries alpha it does not have");
    expect_j2k_rgb(&im, 60, false, "jp2_rgb.jp2");
    image_fini(&im);
}

/* ---------------------- T25.5 a single component is a gray level */

static void t25_5_single_component_is_gray(void)
{
    require_fixture_jp2_gray_jp2();
    Image im;
    image_init(&im, test_app());
    if (!j2k_decode_fixture("jp2_gray.jp2", &im)) return;

    expect(im.w == 24 && im.h == 18, "jp2_gray.jp2 decoded to %dx%d", im.w, im.h);
    expect_j2k_gray(&im, 61, "jp2_gray.jp2");
    image_fini(&im);
}

/* -------------------- T25.6 the fourth component is the alpha channel */

static void t25_6_fourth_component_is_alpha(void)
{
    require_fixture_jp2_rgba_jp2();
    Image im;
    image_init(&im, test_app());
    if (!j2k_decode_fixture("jp2_rgba.jp2", &im)) return;

    expect(image_has_alpha(&im), "jp2_rgba.jp2 is reported as opaque");
    expect_j2k_rgb(&im, 62, true, "jp2_rgba.jp2");
    image_fini(&im);
}

/* ------------------------ T25.7 a multi-tile codestream decodes whole */

static void t25_7_multi_tile_codestream_decodes(void)
{
    require_fixture_jp2_tiles_jp2();
    Image im;
    image_init(&im, test_app());
    if (!j2k_decode_fixture("jp2_tiles.jp2", &im)) return;

    expect(im.w == 64 && im.h == 48, "jp2_tiles.jp2 decoded to %dx%d", im.w, im.h);
    expect_j2k_rgb(&im, 63, false, "jp2_tiles.jp2");
    image_fini(&im);
}

/* ---------------------- T25.8 a bare codestream decodes as well */

static void t25_8_bare_codestream_decodes(void)
{
    require_fixture_j2k_raw_j2c();
    Image im;
    image_init(&im, test_app());
    if (!j2k_decode_fixture("j2k_raw.j2c", &im)) return;

    expect(im.w == 32 && im.h == 24, "j2k_raw.j2c decoded to %dx%d", im.w, im.h);
    expect_j2k_rgb(&im, 64, false, "j2k_raw.j2c");
    image_fini(&im);
}

/* ---------------- T25.9 a codestream cut after its header is reported */

static void t25_9_cut_codestream_reports_it(void)
{
    require_fixture_j2k_cut_j2c();
    require_fixture_jp2_head_only_jp2();
    static const char* names[] = { "jp2_head_only.jp2", "j2k_cut.j2c" };
    for (int i = 0; i < (int)countof(names); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(j2k_open(names[i], true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
               "%s opened as a complete JPEG 2000 image", names[i]);
        expect(strstr(util_last_error(), "JPEG 2000") != NULL,
               "the error for %s is \"%s\"", names[i], util_last_error());
        expect(ctx == NULL, "a rejected codestream left a context behind");
    }
}

/* ---------------- T25.10 bytes that are no codestream say so */

static void t25_10_not_a_codestream_says_so(void)
{
    require_fixture_not_jp2_jp2();
    char* path = fixture_path("not_jp2.jp2");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "not_jp2.jp2 could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JP2, "not_jp2.jp2 is read as %s",
           mediatype_format_name(p.format));
    expect(!p.from_header, "not_jp2.jp2's bytes identified it as JPEG 2000");

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(j2k_open("not_jp2.jp2", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "not_jp2.jp2 opened as a JPEG 2000 image");
    expect(strstr(util_last_error(), "codestream") != NULL,
           "the error for not_jp2.jp2 is \"%s\"", util_last_error());
    expect(ctx == NULL, "a rejected codestream left a context behind");
    mediatype_probe_fini(&p);
}

/* ---------------------- T25.11 the header beats the extension */

static void t25_11_header_beats_extension(void)
{
    require_fixture_jp2_as_txt_txt();
    MediaProbe p;
    char* path = fixture_path("jp2_as_txt.txt");
    expect(test_mediatype_probe_file(path, &p),
           "jp2_as_txt.txt could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JP2, "jp2_as_txt.txt is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "jp2_as_txt.txt was identified by its .txt extension");

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(j2k_open("jp2_as_txt.txt", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "jp2_as_txt.txt did not decode: %s", util_last_error());
    expect(info.width == 24 && info.height == 18, "jp2_as_txt.txt reports %dx%d",
           info.width, info.height);
    j2k_handler()->close(ctx);
    mediatype_probe_fini(&p);
}

/* --------------------- T25.12 cancellation stops open and first */

typedef struct CancelProbe { int calls; int stop_after; } CancelProbe;

static bool cancel_after(void* cookie)
{
    CancelProbe* p = (CancelProbe*)cookie;
    return p && ++p->calls >= p->stop_after;
}

static void t25_12_cancellation_stops_the_decode(void)
{
    require_fixture_jp2_rgb_jp2();
    const Loader* l = j2k_handler();

    /* Already cancelled before the first byte is read. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    CancelProbe always;
    always.calls     = 0;
    always.stop_after = 1;
    expect(j2k_open("jp2_rgb.jp2", true, cancel_after, &always, &ctx, &info) == LOAD_CANCELLED,
           "a JPEG 2000 open with an already-cancelled predicate returned another status");
    expect(ctx == NULL, "a cancelled open left a context behind");

    /* Cancelled partway through the stream. */
    CancelProbe probe;
    probe.calls     = 0;
    probe.stop_after = 3;
    expect(j2k_open("jp2_rgb.jp2", true, cancel_after, &probe, &ctx, &info) == LOAD_CANCELLED,
           "a JPEG 2000 open cancelled mid-stream was not reported as cancelled");
    expect(ctx == NULL, "a cancelled open left a context behind");
    expect(probe.calls >= 3, "the predicate was consulted %d times", probe.calls);

    /* A decoded picture handed to a cancelled first call keeps no pixels. */
    if (j2k_open("jp2_rgb.jp2", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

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

/* ---------------- T25.13 non-streaming hands the picture to the caller */

static void t25_13_non_streaming_hands_the_picture_over(void)
{
    require_fixture_jp2_rgb_jp2();
    const Loader* l = j2k_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (j2k_open("jp2_rgb.jp2", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the first frame could not be handed over: %s", util_last_error());
    expect(out.w == 40 && out.h == 30, "the handed-over picture is %dx%d", out.w, out.h);
    expect(fi.delay_ms == FRAME_DELAY_FOREVER, "the picture is held %d ms", fi.delay_ms);
    expect(test_image_live_buffers() == baseline + 1,
           "a non-streaming JPEG 2000 holds %d pixel buffers",
           (int)(test_image_live_buffers() - baseline));

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1, "close() left %d extra buffers",
           (int)(test_image_live_buffers() - baseline));

    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ------------- T25.15 a codestream behind other boxes is still found */

static void t25_15_codestream_behind_other_boxes(void)
{
    require_fixture_jpm_wrapped_jpm();
    char* path = fixture_path("jpm_wrapped.jpm");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "jpm_wrapped.jpm could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JP2, "jpm_wrapped.jpm is read as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    Image im;
    image_init(&im, test_app());
    if (!j2k_decode_fixture("jpm_wrapped.jpm", &im)) return;

    expect(im.w == 32 && im.h == 24, "jpm_wrapped.jpm decoded to %dx%d", im.w, im.h);
    expect_j2k_rgb(&im, 64, false, "jpm_wrapped.jpm");
    image_fini(&im);
}

/* ------------- T25.16 a codestream box sized by its 64-bit field is found */

static void t25_16_codestream_box_with_64bit_size(void)
{
    require_fixture_jpf_wrapped_jpf();
    char* path = fixture_path("jpf_wrapped.jpf");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "jpf_wrapped.jpf could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JP2, "jpf_wrapped.jpf is read as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    Image im;
    image_init(&im, test_app());
    if (!j2k_decode_fixture("jpf_wrapped.jpf", &im)) return;

    expect(im.w == 32 && im.h == 24, "jpf_wrapped.jpf decoded to %dx%d", im.w, im.h);
    expect_j2k_rgb(&im, 64, false, "jpf_wrapped.jpf");
    image_fini(&im);
}

/* ---------------------- T25.14 a JPEG 2000 image on screen is a still */

static void t25_14_a_j2k_on_screen_is_a_still(Window* win)
{
    require_fixture_jp2_rgb_jp2();
    Frame* f = test_scene(win, "jp2_rgb.jp2", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE,
           "jp2_rgb.jp2 is kind %s", mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "a JPEG 2000 image is treated as multi-frame media");

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 40 && h == 30, "jp2_rgb.jp2 reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a JPEG 2000 image");

    test_frame_free(f);
}

const Test phase25_j2k_tests[] = {
    UNIT_TEST("T25.1",  "JPEG 2000 is routed to the libopenjpeg handler",  t25_1_j2k_is_routed_to_libopenjpeg),
    UNIT_TEST("T25.2",  "the container and the codestream are recognised",  t25_2_headers_are_recognised),
    UNIT_TEST("T25.3",  "open reports the image size",                      t25_3_open_reports_geometry),
    UNIT_TEST("T25.4",  "an RGB codestream decodes to its pixels",          t25_4_rgb_codestream_decodes),
    UNIT_TEST("T25.5",  "a single component is a gray level",               t25_5_single_component_is_gray),
    UNIT_TEST("T25.6",  "the fourth component is the alpha channel",        t25_6_fourth_component_is_alpha),
    UNIT_TEST("T25.7",  "a multi-tile codestream decodes whole",            t25_7_multi_tile_codestream_decodes),
    UNIT_TEST("T25.8",  "a bare codestream decodes as well",                t25_8_bare_codestream_decodes),
    UNIT_TEST("T25.9",  "a codestream cut short is reported",               t25_9_cut_codestream_reports_it),
    UNIT_TEST("T25.10", "bytes that are no codestream say so",              t25_10_not_a_codestream_says_so),
    UNIT_TEST("T25.11", "the header beats the extension",                   t25_11_header_beats_extension),
    UNIT_TEST("T25.12", "cancellation stops open and first",                t25_12_cancellation_stops_the_decode),
    UNIT_TEST("T25.13", "non-streaming hands the picture to the caller",    t25_13_non_streaming_hands_the_picture_over),
    UNIT_TEST("T25.15", "a codestream behind other boxes is still found",   t25_15_codestream_behind_other_boxes),
    UNIT_TEST("T25.16", "a codestream box with a 64-bit size is found",     t25_16_codestream_box_with_64bit_size),
    INTEGRATION_TEST("T25.14", "a JPEG 2000 image shows as a still",        t25_14_a_j2k_on_screen_is_a_still),
    TEST_TABLE_END
};
