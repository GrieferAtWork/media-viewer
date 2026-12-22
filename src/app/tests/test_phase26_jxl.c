#include "../definc.h"
//

#include "test_phase26_jxl.h"
#include "test_core.h"
#include "fixtures.h"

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
   Phase 26 (JPEG XL): the libjxl handler - routing, geometry, RGB, gray and
   alpha pictures, a codestream inside a container, truncated and foreign
   files, the preview path, animations, cancellation, and on-screen media.

    jxl_rgb.jxl        40x30 RGB, seed 70.
    jxl_gray.jxl       24x18 gray, seed 71.
    jxl_rgba.jxl       20x16 RGBA, seed 72.
    jxl_container.jxl  jxl_rgb.jxl's codestream inside a JXL container.
    jxl_head_only.jxl  the codestream marker and nothing after it.
    jxl_cut.jxl        the first 40 bytes of jxl_rgb.jxl.
    not_jxl.jxl        sixteen bytes that are no codestream.
    jxl_as_txt.txt     jxl_gray.jxl under a text extension.
    jxl_thumb.jxl      40x30 RGB (seed 70) with a 10x8 preview (seed 73).
    jxl_anim.jxl       20x16 RGB, 3 frames seeded 74, 75, 76, 100 ms each.
    jxl_anim_thumb.jxl that animation plus a 5x4 preview (seed 75).
   -------------------------------------------------------------------------- */

/* ------------------------------------------------------------- fixture list */

static const Loader* jxl_handler(void)
{
    const Loader* l = loader_find_format(FMT_JXL);
    expect(l && loader_decoder_ready(l), "the JPEG XL handler is not wired up");
    return l;
}

/* Open a fixture through the libjxl handler. */
static LoadStatus jxl_open(const char* fixture, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = jxl_handler();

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

/* A handler that reports layers hands the test the array it built: the test owns
   it and releases it after each frame. */
static void jxl_release_layers(FrameInfo* fi)
{
    loader_layers_free(fi->layers, fi->layer_count);
    fi->layers      = NULL;
    fi->layer_count = 0;
}

/* Decode a fixture into `out`; returns false when the decode failed. */
static bool jxl_decode_fixture(const char* fixture, Image* out)
{
    const Loader* l = jxl_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    FrameInfo fi; memset(&fi, 0, sizeof fi);

    expect(jxl_open(fixture, true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "%s could not be opened: %s", fixture, util_last_error());
    if (!ctx) return false;

    bool ok = (l->first(ctx, out, true, &fi, NULL, NULL) == LOAD_OK);
    if (!ok) expect(false, "%s produced no frame: %s", fixture, util_last_error());
    l->close(ctx);
    return ok;
}

/* Every pixel of a seeded fixture is fixture_expected_pixel's colour, with the
   fixture's alpha where the codestream carries a fourth component. */
static void expect_jxl_rgb(const Image* im, unsigned int seed, bool alpha,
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
                   "%s pixel %d,%d has alpha %d, not %d",
                   what, x, y, pixel_bgra_geta(got), pixel_bgra_geta(want));
        }
    }
}

/* Every pixel of a seeded gray fixture is that coordinate's luminance. */
static void expect_jxl_gray(const Image* im, unsigned int seed, const char* what)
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

/* ---------------------- T26.1 JPEG XL is routed to the libjxl handler */

static void t26_1_jxl_is_routed_to_libjxl(void)
{
    const Loader* l = jxl_handler();
    expect(strcmp(l->name, "libjxl") == 0, "the JPEG XL handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the JPEG XL handler's kind is %s",
           mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the JPEG XL handler has no open/close");
    expect(l->first != NULL, "the JPEG XL handler has no first frame");
    expect(l->next != NULL, "the JPEG XL handler cannot walk frames");
    expect(l->seek != NULL, "the JPEG XL handler cannot address a frame by index");
    expect(l->load != NULL, "the JPEG XL handler reads no embedded preview");
    expect(l->text == NULL, "the JPEG XL handler reads text");
    expect(l->raster == NULL, "a JPEG XL image is rasterized on demand");
    expect(!loader_is_text(l), "the JPEG XL handler is a text handler");
    expect(loader_is_animated(l), "libjxl reports an animated format");

    expect(mediatype_format_from_extension("a.jxl") == FMT_JXL, ".jxl is not JPEG XL");
    expect(mediatype_format_from_extension("A.JXL") == FMT_JXL,
           ".JXL (upper case) is not JPEG XL");
    expect(mediatype_format_from_extension("a.jxlz") == FMT_UNKNOWN,
           ".jxlz is a known format");
    expect(mediatype_kind_of_format(FMT_JXL) == KIND_IMAGE, "JPEG XL is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_JXL)));
    expect(strcmp(mediatype_format_name(FMT_JXL), "jxl") == 0,
           "the format name is %s", mediatype_format_name(FMT_JXL));
}

/* ------------- T26.2 the codestream and the container are both identified */

static void t26_2_headers_are_recognised(void)
{
    require_fixture_jxl_container_jxl();
    require_fixture_jxl_rgb_jxl();
    MediaProbe p;
    char* path = fixture_path("jxl_rgb.jxl");
    expect(test_mediatype_probe_file(path, &p),
           "jxl_rgb.jxl could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JXL, "jxl_rgb.jxl is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "jxl_rgb.jxl was identified by its extension, not its header");
    expect(strstr(p.header.rule, "FF 0A") != NULL, "the rule that matched is '%s'",
           p.header.rule);
    mediatype_probe_fini(&p);

    path = fixture_path("jxl_container.jxl");
    expect(test_mediatype_probe_file(path, &p),
           "jxl_container.jxl could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JXL, "jxl_container.jxl is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "jxl_container.jxl was identified by its extension, not its header");
    expect(strstr(p.header.rule, "container") != NULL, "the rule that matched is '%s'",
           p.header.rule);
    mediatype_probe_fini(&p);
}

/* ------------------- T26.3 open reports the geometry of every fixture */

static void t26_3_open_reports_geometry(void)
{
    require_fixture_jxl_container_jxl();
    require_fixture_jxl_gray_jxl();
    require_fixture_jxl_rgb_jxl();
    require_fixture_jxl_rgba_jxl();
    const Loader* l = jxl_handler();
    static const struct { const char* name; int w, h; } cases[] = {
        { "jxl_rgb.jxl",       40, 30 },
        { "jxl_gray.jxl",      24, 18 },
        { "jxl_rgba.jxl",      20, 16 },
        { "jxl_container.jxl", 40, 30 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        expect(jxl_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());
        if (!ctx) continue;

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

/* --------------------- T26.4 an RGB codestream decodes to its pixels */

static void t26_4_rgb_codestream_decodes(void)
{
    require_fixture_jxl_rgb_jxl();
    Image im;
    image_init(&im, test_app());
    if (!jxl_decode_fixture("jxl_rgb.jxl", &im)) return;

    expect(im.w == 40 && im.h == 30, "jxl_rgb.jxl decoded to %dx%d", im.w, im.h);
    expect(!image_has_alpha(&im), "jxl_rgb.jxl carries alpha it does not have");
    expect_jxl_rgb(&im, 70, false, "jxl_rgb.jxl");
    image_fini(&im);
}

/* ---------------------- T26.5 a single component is a gray level */

static void t26_5_single_component_is_gray(void)
{
    require_fixture_jxl_gray_jxl();
    Image im;
    image_init(&im, test_app());
    if (!jxl_decode_fixture("jxl_gray.jxl", &im)) return;

    expect(im.w == 24 && im.h == 18, "jxl_gray.jxl decoded to %dx%d", im.w, im.h);
    expect_jxl_gray(&im, 71, "jxl_gray.jxl");
    image_fini(&im);
}

/* -------------------- T26.6 the fourth component is the alpha channel */

static void t26_6_fourth_component_is_alpha(void)
{
    require_fixture_jxl_rgba_jxl();
    Image im;
    image_init(&im, test_app());
    if (!jxl_decode_fixture("jxl_rgba.jxl", &im)) return;

    expect(image_has_alpha(&im), "jxl_rgba.jxl is reported as opaque");
    expect_jxl_rgb(&im, 72, true, "jxl_rgba.jxl");
    image_fini(&im);
}

/* ---------------- T26.7 a codestream inside a container decodes as well */

static void t26_7_container_codestream_decodes(void)
{
    require_fixture_jxl_container_jxl();
    Image im;
    image_init(&im, test_app());
    if (!jxl_decode_fixture("jxl_container.jxl", &im)) return;

    expect(im.w == 40 && im.h == 30, "jxl_container.jxl decoded to %dx%d", im.w, im.h);
    expect_jxl_rgb(&im, 70, false, "jxl_container.jxl");
    image_fini(&im);
}

/* ------------ T26.8 a codestream cut short is reported, not displayed */

static void t26_8_cut_codestream_reports_it(void)
{
    require_fixture_jxl_cut_jxl();
    require_fixture_jxl_head_only_jxl();
    const Loader* l = jxl_handler();

    /* No codestream at all: open itself fails. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(jxl_open("jxl_head_only.jxl", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "jxl_head_only.jxl opened as a JPEG XL image");
    expect(strstr(util_last_error(), "JPEG XL") != NULL,
           "the error for jxl_head_only.jxl is \"%s\"", util_last_error());
    expect(strstr(util_last_error(), "end of input") != NULL,
           "the error for jxl_head_only.jxl carries libjxl's reason: \"%s\"",
           util_last_error());
    expect(strstr(util_last_error(), "decode.cc:") != NULL,
           "the reason names the libjxl unit by basename: \"%s\"", util_last_error());
    expect(strstr(util_last_error(), "\\jxl\\") == NULL,
           "the reason carries the absolute libjxl path: \"%s\"", util_last_error());
    expect(ctx == NULL, "a rejected codestream left a context behind");

    /* The header is readable, the pixels are not: the frame is reported. */
    if (jxl_open("jxl_cut.jxl", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi; memset(&fi, 0, sizeof fi);
    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_ERROR,
           "jxl_cut.jxl delivered a frame");
    expect(strstr(util_last_error(), "JPEG XL") != NULL,
           "the error for jxl_cut.jxl is \"%s\"", util_last_error());
    expect(strstr(util_last_error(), "end of input") != NULL,
           "the error for jxl_cut.jxl carries libjxl's reason: \"%s\"",
           util_last_error());
    expect(!image_is_valid(&out), "a cut codestream delivered pixels");
    image_fini(&out);
    l->close(ctx);
}

/* ---------------- T26.9 bytes that are no codestream say so */

static void t26_9_not_a_codestream_says_so(void)
{
    require_fixture_not_jxl_jxl();
    char* path = fixture_path("not_jxl.jxl");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "not_jxl.jxl could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JXL, "not_jxl.jxl is read as %s",
           mediatype_format_name(p.format));
    expect(!p.from_header, "not_jxl.jxl's bytes identified it as JPEG XL");

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(jxl_open("not_jxl.jxl", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "not_jxl.jxl opened as a JPEG XL image");
    expect(strstr(util_last_error(), "JPEG XL") != NULL,
           "the error for not_jxl.jxl is \"%s\"", util_last_error());
    expect(strstr(util_last_error(), "signature") != NULL,
           "the error for not_jxl.jxl carries libjxl's reason: \"%s\"",
           util_last_error());
    expect(ctx == NULL, "a rejected codestream left a context behind");
    mediatype_probe_fini(&p);
}

/* ---------------------- T26.10 the header beats the extension */

static void t26_10_header_beats_extension(void)
{
    require_fixture_jxl_as_txt_txt();
    MediaProbe p;
    char* path = fixture_path("jxl_as_txt.txt");
    expect(test_mediatype_probe_file(path, &p),
           "jxl_as_txt.txt could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JXL, "jxl_as_txt.txt is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "jxl_as_txt.txt was identified by its .txt extension");

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(jxl_open("jxl_as_txt.txt", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "jxl_as_txt.txt did not decode: %s", util_last_error());
    expect(info.width == 24 && info.height == 18, "jxl_as_txt.txt reports %dx%d",
           info.width, info.height);
    jxl_handler()->close(ctx);
    mediatype_probe_fini(&p);
}

/* --------------------- T26.11 cancellation stops open and first */

typedef struct CancelProbe { int calls; int stop_after; } CancelProbe;

static bool cancel_after(void* cookie)
{
    CancelProbe* p = (CancelProbe*)cookie;
    return p && ++p->calls >= p->stop_after;
}

static void t26_11_cancellation_stops_the_decode(void)
{
    require_fixture_jxl_rgb_jxl();
    const Loader* l = jxl_handler();

    /* Already cancelled before the first byte is read. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    CancelProbe always;
    always.calls     = 0;
    always.stop_after = 1;
    expect(jxl_open("jxl_rgb.jxl", true, cancel_after, &always, &ctx, &info) == LOAD_CANCELLED,
           "a JPEG XL open with an already-cancelled predicate returned another status");
    expect(ctx == NULL, "a cancelled open left a context behind");

    /* Cancelled partway through the stream. */
    CancelProbe probe;
    probe.calls     = 0;
    probe.stop_after = 3;
    expect(jxl_open("jxl_rgb.jxl", true, cancel_after, &probe, &ctx, &info) == LOAD_CANCELLED,
           "a JPEG XL open cancelled mid-stream was not reported as cancelled");
    expect(ctx == NULL, "a cancelled open left a context behind");
    expect(probe.calls >= 3, "the predicate was consulted %d times", probe.calls);

    /* A frame the decoder never finished leaves no pixels behind. */
    if (jxl_open("jxl_rgb.jxl", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi; memset(&fi, 0, sizeof fi);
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

/* ---------------- T26.12 a still is held forever and has no next frame */

static void t26_12_a_still_is_held_and_has_no_next(void)
{
    require_fixture_jxl_rgb_jxl();
    const Loader* l = jxl_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (jxl_open("jxl_rgb.jxl", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi; memset(&fi, 0, sizeof fi);

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the picture could not be handed over: %s", util_last_error());
    expect(out.w == 40 && out.h == 30, "the handed-over picture is %dx%d", out.w, out.h);
    expect(fi.index == 0, "the first frame is numbered %d", fi.index);
    expect(fi.delay_ms == FRAME_DELAY_FOREVER, "the picture is held %d ms", fi.delay_ms);
    expect(test_image_live_buffers() == baseline + 1,
           "a non-streaming JPEG XL holds %d pixel buffers",
           (int)(test_image_live_buffers() - baseline));

    expect(l->next(ctx, &out, NULL, NULL, NULL) == LOAD_END, "a JPEG XL still has a second frame");

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1, "close() left %d extra buffers",
           (int)(test_image_live_buffers() - baseline));

    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ------------- T26.13 a codestream with no preview offers no thumbnail */

typedef struct ThumbCount { int received; int w, h; } ThumbCount;

static void thumb_count(void* cookie, Image* thumb)
{
    ThumbCount* t = (ThumbCount*)cookie;
    if (!t) return;
    ++t->received;
    t->w = thumb->w;
    t->h = thumb->h;
    image_fini(thumb);   /* the sink owns the image it is handed */
}

static void t26_13_no_preview_offers_no_thumbnail(void)
{
    require_fixture_jxl_rgb_jxl();
    const Loader* l = jxl_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (jxl_open("jxl_rgb.jxl", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    ThumbCount count;
    count.received = 0;
    count.w = count.h = 0;
    expect(l->load(ctx, thumb_count, &count, NULL, NULL) == LOAD_OK,
           "the preview pass failed: %s", util_last_error());
    expect(count.received == 0, "a codestream without a preview handed over %d thumbnails",
           count.received);
    expect(test_image_live_buffers() == baseline, "the preview pass left %d buffers",
           (int)(test_image_live_buffers() - baseline));

    /* The picture is still decodable after the preview pass. */
    Image out;
    image_init(&out, test_app());
    FrameInfo fi; memset(&fi, 0, sizeof fi);
    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the frame after the preview pass could not be decoded: %s", util_last_error());
    expect(out.w == 40 && out.h == 30, "the picture after the preview pass is %dx%d",
           out.w, out.h);
    image_fini(&out);

    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* Sink for a thumbnail: counts it and checks every pixel against `seed`. */
typedef struct ThumbCheck { int received; int w, h; unsigned int seed; } ThumbCheck;

static void thumb_check_seed(void* cookie, Image* thumb)
{
    ThumbCheck* t = (ThumbCheck*)cookie;
    if (!t) return;
    ++t->received;
    t->w = thumb->w;
    t->h = thumb->h;
    expect_jxl_rgb(thumb, t->seed, false, "the preview");
    image_fini(thumb);   /* the sink owns the image it is handed */
}

/* --------------- T26.15 an embedded preview is handed over as a thumbnail */

static void t26_15_a_preview_is_a_thumbnail(void)
{
    require_fixture_jxl_thumb_jxl();
    const Loader* l = jxl_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (jxl_open("jxl_thumb.jxl", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    ThumbCheck check;
    check.received = 0;
    check.w = check.h = 0;
    check.seed = 73;
    expect(l->load(ctx, thumb_check_seed, &check, NULL, NULL) == LOAD_OK,
           "the preview pass failed: %s", util_last_error());
    expect(check.received == 1, "the preview pass handed over %d thumbnails",
           check.received);
    expect(check.w == 10 && check.h == 8, "the preview is %dx%d, not 10x8",
           check.w, check.h);
    expect(test_image_live_buffers() == baseline, "the preview pass left %d buffers",
           (int)(test_image_live_buffers() - baseline));

    /* The frames are still decodable after the preview pass. */
    Image out; image_init(&out, test_app());
    FrameInfo fi; memset(&fi, 0, sizeof fi);
    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the frame after the preview pass could not be decoded: %s", util_last_error());
    expect_jxl_rgb(&out, 70, false, "jxl_thumb.jxl");
    image_fini(&out);

    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ---------------- T26.16 an animation walks its frames in order */

static void t26_16_an_animation_walks_its_frames(void)
{
    require_fixture_jxl_anim_jxl();
    const Loader* l = jxl_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (jxl_open("jxl_anim.jxl", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.width == 20 && info.height == 16, "jxl_anim.jxl reports %dx%d",
           info.width, info.height);
    expect(info.frames == 0, "an animation reports %d frames", info.frames);
    expect(info.loops == 0, "jxl_anim.jxl loops %d times", info.loops);

    Image out; image_init(&out, test_app());
    FrameInfo fi; memset(&fi, 0, sizeof fi);

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the first frame of jxl_anim.jxl failed: %s", util_last_error());
    expect(fi.index == 0, "the first frame is numbered %d", fi.index);
    expect(fi.delay_ms == 100, "frame 0 is held %d ms", fi.delay_ms);
    expect_jxl_rgb(&out, 74, false, "jxl_anim.jxl frame 0");
    jxl_release_layers(&fi);

    LoadStatus st = LOAD_OK;
    for (int i = 1; st == LOAD_OK && i < 3; ++i) {
        st = l->next(ctx, &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "frame %d of jxl_anim.jxl failed: %s", i,
               util_last_error());
        expect(fi.index == i, "frame %d is numbered %d", i, fi.index);
        expect(fi.delay_ms == 100, "frame %d is held %d ms", i, fi.delay_ms);
        expect_jxl_rgb(&out, 74 + (unsigned)i, false, "jxl_anim.jxl frame");
        jxl_release_layers(&fi);
    }

    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_END,
           "next() past the last frame returned %d", (int)st);
    jxl_release_layers(&fi);

    /* Rewinding through first() replays the same frames. */
    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "jxl_anim.jxl could not be replayed: %s", util_last_error());
    expect(fi.index == 0 && fi.delay_ms == 100,
           "the replayed first frame is index %d held %d ms", fi.index, fi.delay_ms);
    expect_jxl_rgb(&out, 74, false, "the replayed frame 0");
    jxl_release_layers(&fi);

    image_fini(&out);
    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ---------------------- T26.17 seeking lands on the right frame */

static void t26_17_seek_lands_on_the_right_frame(void)
{
    require_fixture_jxl_anim_thumb_jxl();
    const Loader* l = jxl_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (jxl_open("jxl_anim_thumb.jxl", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    ThumbCheck check;
    check.received = 0; check.w = check.h = 0; check.seed = 75;
    expect(l->load(ctx, thumb_check_seed, &check, NULL, NULL) == LOAD_OK,
           "the preview pass of an animation failed: %s", util_last_error());
    expect(check.received == 1, "the animation's preview pass handed over %d thumbnails",
           check.received);
    expect(check.w == 5 && check.h == 4, "the animation's preview is %dx%d, not 5x4",
           check.w, check.h);

    Image out; image_init(&out, test_app());
    FrameInfo fi; memset(&fi, 0, sizeof fi);

    const int wanted[] = { 2, 0, 1 };
    for (int i = 0; i < 3; ++i) {
        expect(l->seek(ctx, wanted[i], &out, &fi, NULL, NULL) == LOAD_OK,
               "seek(%d) failed: %s", wanted[i], util_last_error());
        expect(fi.index == wanted[i], "seek(%d) reports index %d", wanted[i], fi.index);
        expect(fi.delay_ms == 100, "frame %d is held %d ms", wanted[i], fi.delay_ms);
        expect_jxl_rgb(&out, 74 + (unsigned)wanted[i], false, "the sought frame");
        jxl_release_layers(&fi);
    }

    /* Walking on from a seek continues where the seek stopped. */
    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_OK,
           "next() after seek(1) failed: %s", util_last_error());
    expect(fi.index == 2, "next() after seek(1) reports index %d", fi.index);
    expect_jxl_rgb(&out, 76, false, "the frame after seek(1)");
    jxl_release_layers(&fi);

    expect(l->seek(ctx, 3, &out, &fi, NULL, NULL) == LOAD_ERROR,
           "seek() past the last frame returned %d", (int)l->seek(ctx, 3, &out, &fi,
                                                                   NULL, NULL));
    jxl_release_layers(&fi);

    image_fini(&out);
    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ---------------------- T26.14 a JPEG XL image on screen is a still */

static void t26_14_a_jxl_on_screen_is_a_still(Window* win)
{
    require_fixture_jxl_rgb_jxl();
    Frame* f = test_scene(win, "jxl_rgb.jxl", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE,
           "jxl_rgb.jxl is kind %s", mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "a JPEG XL still is treated as multi-frame media");

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 40 && h == 30, "jxl_rgb.jxl reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a JPEG XL still");

    test_frame_free(f);
}

/* ------------------- T26.18 a JPEG XL animation on screen is animated */

static void t26_18_a_jxl_animation_on_screen_is_animated(Window* win)
{
    test_bar_on(win);
    require_fixture_jxl_anim_thumb_jxl();
    Frame* f = test_scene(win, "jxl_anim_thumb.jxl", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE,
           "jxl_anim_thumb.jxl is kind %s", mediatype_kind_name(media_kind(item)));
    expect(media_is_animated(item), "a JPEG XL animation is not treated as multi-frame media");

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 20 && h == 16, "jxl_anim_thumb.jxl reports a natural size of %dx%d", w, h);

    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is hidden for a JPEG XL animation");

    test_frame_free(f);
}

const Test phase26_jxl_tests[] = {
    UNIT_TEST("T26.1",  "JPEG XL is routed to the libjxl handler",        t26_1_jxl_is_routed_to_libjxl),
    UNIT_TEST("T26.2",  "the codestream and the container are recognised", t26_2_headers_are_recognised),
    UNIT_TEST("T26.3",  "open reports the image size",                     t26_3_open_reports_geometry),
    UNIT_TEST("T26.4",  "an RGB codestream decodes to its pixels",         t26_4_rgb_codestream_decodes),
    UNIT_TEST("T26.5",  "a single component is a gray level",              t26_5_single_component_is_gray),
    UNIT_TEST("T26.6",  "the fourth component is the alpha channel",       t26_6_fourth_component_is_alpha),
    UNIT_TEST("T26.7",  "a codestream inside a container decodes",         t26_7_container_codestream_decodes),
    UNIT_TEST("T26.8",  "a codestream cut short is reported",              t26_8_cut_codestream_reports_it),
    UNIT_TEST("T26.9",  "bytes that are no codestream say so",             t26_9_not_a_codestream_says_so),
    UNIT_TEST("T26.10", "the header beats the extension",                  t26_10_header_beats_extension),
    UNIT_TEST("T26.11", "cancellation stops open and first",               t26_11_cancellation_stops_the_decode),
    UNIT_TEST("T26.12", "a still is held forever and has no next frame",   t26_12_a_still_is_held_and_has_no_next),
    UNIT_TEST("T26.13", "a codestream without a preview gives no thumbnail", t26_13_no_preview_offers_no_thumbnail),
    INTEGRATION_TEST("T26.14", "a JPEG XL image shows as a still",         t26_14_a_jxl_on_screen_is_a_still),
    UNIT_TEST("T26.15", "an embedded preview is handed over as a thumbnail", t26_15_a_preview_is_a_thumbnail),
    UNIT_TEST("T26.16", "an animation walks its frames in order",          t26_16_an_animation_walks_its_frames),
    UNIT_TEST("T26.17", "seeking lands on the right frame",                t26_17_seek_lands_on_the_right_frame),
    INTEGRATION_TEST("T26.18", "a JPEG XL animation shows play controls",  t26_18_a_jxl_animation_on_screen_is_animated),
    TEST_TABLE_END
};
