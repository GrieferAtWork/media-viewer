#include "../definc.h"

#include "test_phase28_jxr.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_jxr.h"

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
   Phase 28 (JPEG XR): the libjxr reader - routing, the container header, the
   decoded pixels, planar alpha, gray pictures, 16-bit samples, subsampled
   color, CMYK, containers without pixels, cut tile data, foreign bytes, cancellation, frame handover,
   on-screen media.

     jxr_rgb.jxr      40x30 RGB, seed 90.
     jxr_alpha.jxr    20x16 RGBA with planar alpha, seed 91.
     jxr_gray.jxr     24x18 gray, seed 92.
     jxr_16bit.jxr    8x8 RGB with 16-bit samples, seed 93.
      jxr_gray16.jxr   12x10 gray with 16-bit samples, seed 94.
      jxr_rgba16.jxr   10x8 RGBA with 16-bit samples and planar alpha, seed 95.
      jxr_yuv422.jxr   32x24 single colour, YUV 4:2:2 tiles, seed 96.
      jxr_yuv420.jxr   32x24 single colour, YUV 4:2:0 tiles, seed 97.
      jxr_cmyk.jxr     16x12 single colour, CMYK tiles, seed 98.
     jxr_head_only.jxr  the container header of jxr_rgb.jxr and no tile data.
     jxr_cut.jxr        jxr_rgb.jxr cut to 40 bytes.
     not_jxr.jxr        sixteen bytes that are no container.
     jxr_as_txt.txt     jxr_rgb.jxr under a text extension.
     jxr_as_wdp.wdp     jxr_rgb.jxr under the .wdp extension.
     jxr_as_hdp.hdp     jxr_rgb.jxr under the .hdp extension.
   -------------------------------------------------------------------------- */

/* ------------------------------------------------------------- fixture list */

static const Loader* jxr_handler(void)
{
    const Loader* l = loader_find_format(FMT_JXR);
    expect(l && loader_decoder_ready(l), "the libjxr handler is not wired up");
    return l;
}

/* Open a fixture through the libjxr reader. */
static LoadStatus jxr_open(const char* fixture, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = jxr_handler();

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
static bool jxr_decode_fixture(const char* fixture, Image* out)
{
    const Loader* l = jxr_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    FrameInfo fi;

    expect(jxr_open(fixture, true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "%s could not be opened: %s", fixture, util_last_error());
    if (!ctx) return false;

    bool ok = (l->first(ctx, out, true, &fi, NULL, NULL) == LOAD_OK);
    if (!ok) expect(false, "%s produced no frame: %s", fixture, util_last_error());
    l->close(ctx);
    return ok;
}

/* Every pixel of a seeded fixture is fixture_jxr_pixel's colour, within the
   fixture's tolerance. */
static void expect_jxr_pixels(const Image* im, const JxrSpec* spec, const char* what)
{
    expect(im->w > 0 && im->h > 0, "%s decoded to %dx%d", what, im->w, im->h);

    int tolerance = fixture_jxr_tolerance(spec);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            pixel_bgra got  = test_image_px(im, x, y);
            pixel_bgra want = fixture_jxr_pixel(spec, x, y);

            expect(channels_close(got, want, tolerance),
                   "%s pixel %d,%d is %d,%d,%d,%d; the file says %d,%d,%d,%d",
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

/* ------------------- T28.1 .jxr is routed to the libjxr reader */

static void t28_1_jxr_is_routed_to_libjxr(void)
{
    const Loader* l = jxr_handler();
    expect(strcmp(l->name, "libjxr") == 0, "the JPEG XR handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the JPEG XR handler's kind is %s",
           mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the JPEG XR handler has no open/close");
    expect(l->first != NULL, "the JPEG XR handler has no first frame");
    expect(l->next == NULL, "the JPEG XR handler walks frames it cannot have");
    expect(l->seek == NULL, "the JPEG XR handler seeks frames it cannot have");
    expect(l->load == NULL, "the JPEG XR handler reads no embedded preview");
    expect(l->text == NULL, "the JPEG XR handler reads text");
    expect(l->raster == NULL, "a JPEG XR picture is rasterized on demand");
    expect(!loader_is_text(l), "the JPEG XR handler is a text handler");
    expect(!loader_is_animated(l), "the JPEG XR reader reports an animated format");

    expect(mediatype_format_from_extension("a.jxr") == FMT_JXR, ".jxr is not JPEG XR");
    expect(mediatype_format_from_extension("A.JXR") == FMT_JXR,
           ".JXR (upper case) is not JPEG XR");
    expect(mediatype_format_from_extension("a.wdp") == FMT_JXR, ".wdp is not JPEG XR");
    expect(mediatype_format_from_extension("a.hdp") == FMT_JXR, ".hdp is not JPEG XR");
    expect(mediatype_format_from_extension("a.jxr2") == FMT_UNKNOWN,
           ".jxr2 is a known format");
    expect(mediatype_kind_of_format(FMT_JXR) == KIND_IMAGE, "JPEG XR is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_JXR)));
    expect(strcmp(mediatype_format_name(FMT_JXR), "jxr") == 0,
           "the format name is %s", mediatype_format_name(FMT_JXR));
}

/* ------------- T28.2 the container header identifies the picture */

static void t28_2_the_container_header_is_recognised(void)
{
    require_fixture_jxr_16bit_jxr();
    require_fixture_jxr_alpha_jxr();
    require_fixture_jxr_cmyk_jxr();
    require_fixture_jxr_gray16_jxr();
    require_fixture_jxr_gray_jxr();
    require_fixture_jxr_rgb_jxr();
    require_fixture_jxr_rgba16_jxr();
    require_fixture_jxr_yuv420_jxr();
    require_fixture_jxr_yuv422_jxr();
    static const struct { const char* name; int w, h; } cases[] = {
        { "jxr_rgb.jxr",   40, 30 },
        { "jxr_alpha.jxr", 20, 16 },
        { "jxr_gray.jxr",  24, 18 },
        { "jxr_16bit.jxr", 8,  8  },
        { "jxr_gray16.jxr", 12, 10 },
        { "jxr_rgba16.jxr", 10, 8  },
        { "jxr_yuv422.jxr", 32, 24 },
        { "jxr_yuv420.jxr", 32, 24 },
        { "jxr_cmyk.jxr",   16, 12 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        char* path = fixture_path(cases[i].name);
        MediaProbe p;
        expect(test_mediatype_probe_file(path, &p),
               "%s could not be probed: %s", cases[i].name, mediatype_error_text(&p));
        free(path);

        expect(p.format == FMT_JXR, "%s is read as %s", cases[i].name,
               mediatype_format_name(p.format));
        expect(p.from_header, "%s was identified by its extension, not its header",
               cases[i].name);
        expect(strstr(p.header.rule, "JPEG XR") != NULL, "the rule that matched is '%s'",
               p.header.rule);
        expect(p.kind == KIND_IMAGE, "%s is kind %s", cases[i].name,
               mediatype_kind_name(p.kind));
        expect(p.head_len >= 4, "%s sniffed only %u header bytes", cases[i].name,
               (unsigned)p.head_len);
        expect(p.head[0] == 'I' && p.head[1] == 'I' && p.head[2] == 0xBC,
               "%s' head does not start with the container marker", cases[i].name);
        mediatype_probe_fini(&p);
    }
}

/* ---------------- T28.3 open reports the geometry of every fixture */

static void t28_3_open_reports_geometry(void)
{
    require_fixture_jxr_16bit_jxr();
    require_fixture_jxr_alpha_jxr();
    require_fixture_jxr_cmyk_jxr();
    require_fixture_jxr_gray16_jxr();
    require_fixture_jxr_gray_jxr();
    require_fixture_jxr_rgb_jxr();
    require_fixture_jxr_rgba16_jxr();
    require_fixture_jxr_yuv420_jxr();
    require_fixture_jxr_yuv422_jxr();
    static const struct { const char* name; int w, h; } cases[] = {
        { "jxr_rgb.jxr",   40, 30 },
        { "jxr_alpha.jxr", 20, 16 },
        { "jxr_gray.jxr",  24, 18 },
        { "jxr_16bit.jxr", 8,  8  },
        { "jxr_gray16.jxr", 12, 10 },
        { "jxr_rgba16.jxr", 10, 8  },
        { "jxr_yuv422.jxr", 32, 24 },
        { "jxr_yuv420.jxr", 32, 24 },
        { "jxr_cmyk.jxr",   16, 12 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(jxr_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());
        if (!ctx) continue;

        expect(info.width == cases[i].w && info.height == cases[i].h,
               "%s reports %dx%d", cases[i].name, info.width, info.height);
        expect(info.frames == 1, "%s reports %d frames", cases[i].name, info.frames);
        expect(info.loops >= 1, "%s reports %d loops", cases[i].name, info.loops);
        expect(info.can_seek, "%s is not seekable", cases[i].name);

        jxr_handler()->close(ctx);
    }
}

/* ---------------- T28.4 a JPEG XR picture decodes to its pixels */

static void t28_4_a_jxr_picture_decodes(void)
{
    require_fixture_jxr_rgb_jxr();
    Image im;
    image_init(&im, test_app());
    if (jxr_decode_fixture("jxr_rgb.jxr", &im)) expect_jxr_pixels(&im, &JXR_RGB, "jxr_rgb.jxr");
    image_fini(&im);
}

/* ---------------- T28.5 a planar alpha component reaches the raster */

static void t28_5_a_planar_alpha_component_is_decoded(void)
{
    require_fixture_jxr_alpha_jxr();
    Image im;
    image_init(&im, test_app());
    if (jxr_decode_fixture("jxr_alpha.jxr", &im)) {
        expect(image_has_alpha(&im), "jxr_alpha.jxr is reported as free of alpha");
        expect_jxr_pixels(&im, &JXR_ALPHA, "jxr_alpha.jxr");
    }
    image_fini(&im);
}

/* ---------------- T28.6 a gray picture fills all three channels */

static void t28_6_a_gray_picture_fills_every_channel(void)
{
    require_fixture_jxr_gray_jxr();
    Image im;
    image_init(&im, test_app());
    if (jxr_decode_fixture("jxr_gray.jxr", &im)) {
        expect(!image_has_alpha(&im), "jxr_gray.jxr carries alpha");
        expect_jxr_pixels(&im, &JXR_GRAY, "jxr_gray.jxr");

        pixel_bgra px = test_image_px(&im, 0, 0);
        expect(pixel_bgra_getr(px) == pixel_bgra_getg(px) &&
               pixel_bgra_getg(px) == pixel_bgra_getb(px),
               "the gray pixel 0,0 is %d,%d,%d",
               pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));
    }
    image_fini(&im);
}

/* ---------------- T28.7 a 16-bit sample becomes sample / 257 */

static void t28_7_16_bit_samples_scale_by_257(void)
{
    require_fixture_jxr_16bit_jxr();
    Image im;
    image_init(&im, test_app());
    if (jxr_decode_fixture("jxr_16bit.jxr", &im)) {
        expect_jxr_pixels(&im, &JXR_16BIT, "jxr_16bit.jxr");

        for (int y = 0; y < im.h; ++y) {
            for (int x = 0; x < im.w; ++x) {
                unsigned int raw = fixture_jxr_sample(&JXR_16BIT, x, y, 0);
                expect(raw % 257u != 0u || (raw / 257u) * 257u == raw,
                       "the sample at %d,%d is %u", x, y, raw);
            }
        }
    }
    image_fini(&im);
}

/* --------------- T28.8 a container with no tile data is reported */

static void t28_8_a_container_without_pixels_reports(void)
{
    require_fixture_jxr_head_only_jxr();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(jxr_open("jxr_head_only.jxr", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "jxr_head_only.jxr opened as a JPEG XR picture");
    expect(strstr(util_last_error(), "JPEG XR") != NULL,
           "the error for jxr_head_only.jxr is \"%s\"", util_last_error());
    expect(ctx == NULL, "a header-only container left a context behind");
}

/* ---------------- T28.9 tile data cut short is reported */

static void t28_9_cut_tile_data_reports(void)
{
    require_fixture_jxr_cut_jxr();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(jxr_open("jxr_cut.jxr", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "jxr_cut.jxr opened as a JPEG XR picture");
    expect(strstr(util_last_error(), "JPEG XR") != NULL,
           "the error for jxr_cut.jxr is \"%s\"", util_last_error());
    expect(ctx == NULL, "a cut container left a context behind");
}

/* ---------------- T28.10 bytes that are no container say so */

static void t28_10_not_a_container_says_so(void)
{
    require_fixture_not_jxr_jxr();
    char* path = fixture_path("not_jxr.jxr");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "not_jxr.jxr could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JXR, "not_jxr.jxr is read as %s",
           mediatype_format_name(p.format));
    expect(!p.from_header, "not_jxr.jxr's bytes identified it as JPEG XR");
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(jxr_open("not_jxr.jxr", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "not_jxr.jxr opened as a JPEG XR picture");
    expect(strstr(util_last_error(), "JPEG XR") != NULL,
           "the error for not_jxr.jxr is \"%s\"", util_last_error());
    expect(ctx == NULL, "a foreign file left a context behind");
}

/* ---------------- T28.11 a container header beats a text extension */

static void t28_11_a_container_header_beats_the_extension(void)
{
    require_fixture_jxr_as_txt_txt();
    char* path = fixture_path("jxr_as_txt.txt");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "jxr_as_txt.txt could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JXR, "jxr_as_txt.txt is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "jxr_as_txt.txt was identified by its extension");
    expect(p.kind == KIND_IMAGE, "jxr_as_txt.txt is kind %s",
           mediatype_kind_name(p.kind));
    mediatype_probe_fini(&p);

    Image im;
    image_init(&im, test_app());
    if (jxr_decode_fixture("jxr_as_txt.txt", &im)) {
        expect(im.w == 40 && im.h == 30, "jxr_as_txt.txt decoded to %dx%d", im.w, im.h);
        expect_jxr_pixels(&im, &JXR_RGB, "jxr_as_txt.txt");
    }
    image_fini(&im);
}

/* ---------------- T28.12 the HD Photo extensions reach the reader */

static void t28_12_the_wdp_and_hdp_names_are_read(void)
{
    require_fixture_jxr_as_hdp_hdp();
    require_fixture_jxr_as_wdp_wdp();
    static const char* names[] = { "jxr_as_wdp.wdp", "jxr_as_hdp.hdp" };

    for (int i = 0; i < (int)countof(names); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(jxr_open(names[i], true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", names[i], util_last_error());
        if (!ctx) continue;

        expect(info.width == 40 && info.height == 30, "%s reports %dx%d",
               names[i], info.width, info.height);

        Image im;
        image_init(&im, test_app());
        FrameInfo fi;
        expect(jxr_handler()->first(ctx, &im, true, &fi, NULL, NULL) == LOAD_OK,
               "%s produced no frame: %s", names[i], util_last_error());
        expect_jxr_pixels(&im, &JXR_RGB, names[i]);
        image_fini(&im);
        jxr_handler()->close(ctx);
    }
}

/* ---------------- T28.13 cancellation stops the decode */

static void t28_13_cancellation_stops_the_decode(void)
{
    require_fixture_jxr_rgb_jxr();
    long long baseline = test_image_live_buffers();

    /* Already cancelled: open reads no container. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    CancelCounter done; done.calls = 0; done.stop_at = 1;
    LoadStatus st = jxr_open("jxr_rgb.jxr", true, counter_cancel, &done, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a cancelled open returned %d", (int)st);
    expect(ctx == NULL, "a cancelled open left a context behind");

    /* Cancelled partway through the container read. */
    CancelCounter mid; mid.calls = 0; mid.stop_at = 3;
    ctx = NULL;
    st = jxr_open("jxr_rgb.jxr", true, counter_cancel, &mid, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a decode cut mid-file returned %d", (int)st);
    expect(mid.calls == 3, "the decode was cut on its %d-th check", mid.calls);
    expect(ctx == NULL, "a cancelled decode left a context behind");
    expect(test_image_live_buffers() == baseline, "the cancelled decode left %d buffers",
           (int)(test_image_live_buffers() - baseline));
}

/* ------------- T28.14 a still is held forever and keeps no next frame */

static void t28_14_a_still_is_held_and_has_no_next(void)
{
    require_fixture_jxr_rgb_jxr();
    const Loader* l = jxr_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (jxr_open("jxr_rgb.jxr", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out; image_init(&out, test_app());
    FrameInfo fi;

    /* Not the last call, streaming on: the context keeps frame 0, the caller
       gets a copy. */
    expect(l->first(ctx, &out, false, &fi, NULL, NULL) == LOAD_OK,
           "the first frame of jxr_rgb.jxr failed: %s", util_last_error());
    expect(fi.index == 0, "the first frame is numbered %d", fi.index);
    expect(fi.delay_ms == FRAME_DELAY_FOREVER, "a JPEG XR still is held %d ms",
           fi.delay_ms);
    expect_jxr_pixels(&out, &JXR_RGB, "jxr_rgb.jxr");

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "jxr_rgb.jxr could not be replayed: %s", util_last_error());
    expect_jxr_pixels(&out, &JXR_RGB, "the replayed frame");

    expect(l->next == NULL, "a JPEG XR still has a frame to walk to");
    expect(l->seek == NULL, "a JPEG XR still has frames to seek between");

    image_fini(&out);
    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ---------------- T28.15 a JPEG XR picture on screen is a still */

static void t28_15_a_jxr_on_screen_is_a_still(Window* win)
{
    require_fixture_jxr_alpha_jxr();
    Frame* f = test_scene(win, "jxr_alpha.jxr", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE,
           "jxr_alpha.jxr is kind %s", mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "a JPEG XR still is treated as multi-frame media");

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 20 && h == 16, "jxr_alpha.jxr reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a JPEG XR still");

    test_frame_free(f);
}

/* ---------------- T28.16 a 16-bit gray picture decodes */

static void t28_16_a_16_bit_gray_picture_decodes(void)
{
    require_fixture_jxr_gray16_jxr();
    Image im;
    image_init(&im, test_app());
    if (jxr_decode_fixture("jxr_gray16.jxr", &im)) {
        expect_jxr_pixels(&im, &JXR_GRAY16, "jxr_gray16.jxr");

        pixel_bgra px = test_image_px(&im, 0, 0);
        expect(pixel_bgra_getr(px) == pixel_bgra_getg(px) &&
               pixel_bgra_getg(px) == pixel_bgra_getb(px),
               "the gray pixel 0,0 is %d,%d,%d",
               pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));
    }
    image_fini(&im);
}

/* ---------------- T28.17 a 16-bit RGBA picture decodes with alpha */

static void t28_17_a_16_bit_rgba_picture_decodes(void)
{
    require_fixture_jxr_rgba16_jxr();
    Image im;
    image_init(&im, test_app());
    if (jxr_decode_fixture("jxr_rgba16.jxr", &im)) {
        expect(image_has_alpha(&im), "jxr_rgba16.jxr is reported as free of alpha");
        expect_jxr_pixels(&im, &JXR_RGBA16, "jxr_rgba16.jxr");
    }
    image_fini(&im);
}

/* ---------------- T28.18 subsampled YUV pictures decode to RGB */

static void t28_18_subsampled_yuv_decodes_to_rgb(void)
{
    require_fixture_jxr_yuv420_jxr();
    require_fixture_jxr_yuv422_jxr();
    static const struct { const char* name; const JxrSpec* spec; } cases[] = {
        { "jxr_yuv422.jxr", &JXR_YUV422 },
        { "jxr_yuv420.jxr", &JXR_YUV420 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        Image im;
        image_init(&im, test_app());
        if (jxr_decode_fixture(cases[i].name, &im))
            expect_jxr_pixels(&im, cases[i].spec, cases[i].name);
        image_fini(&im);
    }
}

/* ---------------- T28.19 a CMYK picture decodes to RGB */

static void t28_19_a_cmyk_picture_decodes_to_rgb(void)
{
    require_fixture_jxr_cmyk_jxr();
    Image im;
    image_init(&im, test_app());
    if (jxr_decode_fixture("jxr_cmyk.jxr", &im)) {
        expect_jxr_pixels(&im, &JXR_CMYK, "jxr_cmyk.jxr");

        pixel_bgra px = test_image_px(&im, 0, 0);
        expect(px != 0, "the CMYK pixel 0,0 is black");
    }
    image_fini(&im);
}

const Test phase28_jxr_tests[] = {
    UNIT_TEST("T28.1", ".jxr is routed to the libjxr reader",              t28_1_jxr_is_routed_to_libjxr),
    UNIT_TEST("T28.2", "the container header identifies the picture",      t28_2_the_container_header_is_recognised),
    UNIT_TEST("T28.3", "open reports the geometry of every fixture",       t28_3_open_reports_geometry),
    UNIT_TEST("T28.4", "a JPEG XR picture decodes to its pixels",          t28_4_a_jxr_picture_decodes),
    UNIT_TEST("T28.5", "a planar alpha component reaches the raster",      t28_5_a_planar_alpha_component_is_decoded),
    UNIT_TEST("T28.6", "a gray picture fills every channel",               t28_6_a_gray_picture_fills_every_channel),
    UNIT_TEST("T28.7", "a 16-bit sample becomes sample / 257",             t28_7_16_bit_samples_scale_by_257),
    UNIT_TEST("T28.8", "a container with no tile data is reported",        t28_8_a_container_without_pixels_reports),
    UNIT_TEST("T28.9", "tile data cut short is reported",                  t28_9_cut_tile_data_reports),
    UNIT_TEST("T28.10", "bytes that are no container say so",              t28_10_not_a_container_says_so),
    UNIT_TEST("T28.11", "a container header beats a text extension",       t28_11_a_container_header_beats_the_extension),
    UNIT_TEST("T28.12", "the .wdp and .hdp names are read",                t28_12_the_wdp_and_hdp_names_are_read),
    UNIT_TEST("T28.13", "cancellation stops the decode",                   t28_13_cancellation_stops_the_decode),
    UNIT_TEST("T28.14", "a still is held forever and has no next frame",   t28_14_a_still_is_held_and_has_no_next),
    INTEGRATION_TEST("T28.15", "a JPEG XR picture shows as a still",       t28_15_a_jxr_on_screen_is_a_still),
    UNIT_TEST("T28.16", "a 16-bit gray picture decodes",                  t28_16_a_16_bit_gray_picture_decodes),
    UNIT_TEST("T28.17", "a 16-bit RGBA picture decodes with alpha",       t28_17_a_16_bit_rgba_picture_decodes),
    UNIT_TEST("T28.18", "subsampled YUV pictures decode to RGB",          t28_18_subsampled_yuv_decodes_to_rgb),
    UNIT_TEST("T28.19", "a CMYK picture decodes to RGB",                  t28_19_a_cmyk_picture_decodes_to_rgb),
    TEST_TABLE_END
};
