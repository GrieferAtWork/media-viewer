#include "../definc.h"

#include "test_phase29_avif.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_avif.h"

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
   Phase 29 (AVIF): the libavif reader - routing, the container header, the
   decoded pixels, the alpha plane, monochrome and 4:4:4 pictures, 10-bit
   samples, image sequences, frame addressing, containers without a picture,
   cut payloads, foreign bytes, cancellation, frame handover, on-screen media.

     avif_rgb.avif        32x24 RGB, seed 110.
     avif_alpha.avif      24x16 RGB with a second alpha stream, seed 111.
     avif_gray.avif       24x24 monochrome, seed 112.
     avif_444.avif        32x16 RGB with 4:4:4 chroma, seed 113.
     avif_10bit.avif      24x16 RGB with 10-bit samples, seed 114.
     avif_anim.avif       16x12, 4 frames at 2 fps, loops forever, seed 115.
     avif_anim_loop.avif  16x12, 4 frames at 2 fps, 2 extra passes, seed 116.
     avif_head_only.avif  the container header of avif_rgb.avif, nothing else.
     avif_cut.avif        avif_rgb.avif cut in the middle of its payload.
     avif_avis_head.avif  an 'avis' container header with no picture.
     not_avif.avif        sixteen bytes that are no container.
     avif_as_txt.txt      avif_rgb.avif under a text extension.
     avif_as_avifs.avifs  avif_rgb.avif under the .avifs extension.
   -------------------------------------------------------------------------- */

/* ------------------------------------------------------------- fixture list */

static const Loader* avif_handler(void)
{
    const Loader* l = loader_find_format(FMT_AVIF);
    expect(l && loader_decoder_ready(l), "the libavif handler is not wired up");
    return l;
}

/* Open a fixture through the libavif reader. */
static LoadStatus avif_open(const char* fixture, bool streaming,
                            CancelCheckFn cancel, void* cookie,
                            LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = avif_handler();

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

/* Decode frame 0 of a fixture into `out`; returns false when the decode failed. */
static bool avif_decode_fixture(const char* fixture, Image* out)
{
    const Loader* l = avif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    FrameInfo fi;

    expect(avif_open(fixture, true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "%s could not be opened: %s", fixture, util_last_error());
    if (!ctx) return false;

    bool ok = (l->first(ctx, out, true, &fi, NULL, NULL) == LOAD_OK);
    if (!ok) expect(false, "%s produced no frame: %s", fixture, util_last_error());
    l->close(ctx);
    return ok;
}

/* Every pixel of a seeded fixture is fixture_avif_pixel's colour, within the
   fixture's tolerance. */
static void expect_avif_pixels(const Image* im, const AvifSpec* spec, int frame,
                               const char* what)
{
    expect(im->w > 0 && im->h > 0, "%s decoded to %dx%d", what, im->w, im->h);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            pixel_bgra got  = test_image_px(im, x, y);
            pixel_bgra want = fixture_avif_pixel(spec, frame, x, y);

            expect(channels_close(got, want, AVIF_TOLERANCE),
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

/* ------------------ T29.1 .avif is routed to the libavif reader */

static void t29_1_avif_is_routed_to_libavif(void)
{
    const Loader* l = avif_handler();
    expect(strcmp(l->name, "libavif") == 0, "the AVIF handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the AVIF handler's kind is %s",
           mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the AVIF handler has no open/close");
    expect(l->first != NULL, "the AVIF handler has no first frame");
    expect(l->next != NULL, "the AVIF handler cannot walk an image sequence");
    expect(l->seek != NULL, "the AVIF handler cannot address a frame by index");
    expect(l->load == NULL, "the AVIF handler reads no embedded preview");
    expect(l->text == NULL, "the AVIF handler reads text");
    expect(l->raster == NULL, "an AVIF picture is not rasterized on demand");
    expect(!loader_is_text(l), "the AVIF handler is a text handler");
    expect(loader_is_animated(l), "the AVIF reader reports no animated format");

    expect(mediatype_format_from_extension("a.avif") == FMT_AVIF, ".avif is not AVIF");
    expect(mediatype_format_from_extension("A.AVIFS") == FMT_AVIF,
           ".AVIFS (upper case) is not AVIF");
    expect(mediatype_format_from_extension("a.avifs") == FMT_AVIF, ".avifs is not AVIF");
    expect(mediatype_format_from_extension("a.avif2") == FMT_UNKNOWN,
           ".avif2 is a known format");
    expect(mediatype_kind_of_format(FMT_AVIF) == KIND_IMAGE, "AVIF is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_AVIF)));
    expect(strcmp(mediatype_format_name(FMT_AVIF), "avif") == 0,
           "the format name is %s", mediatype_format_name(FMT_AVIF));
}

/* ------------- T29.2 the container header identifies the picture */

static void t29_2_the_container_header_is_recognised(void)
{
    require_fixture_avif_avis_head_avif();
    require_fixture_avif_rgb_avif();
    char* path = fixture_path("avif_rgb.avif");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "avif_rgb.avif could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_AVIF, "avif_rgb.avif is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "avif_rgb.avif was identified by its extension");
    expect(p.kind == KIND_IMAGE, "avif_rgb.avif is kind %s",
           mediatype_kind_name(p.kind));
    mediatype_probe_fini(&p);

    /* The image-sequence brand is an AVIF too, even with no picture behind it. */
    path = fixture_path("avif_avis_head.avif");
    expect(test_mediatype_probe_file(path, &p),
           "avif_avis_head.avif could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_AVIF, "avif_avis_head.avif is read as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);
}

/* ---------------- T29.3 open reports the geometry of every fixture */

static void t29_3_open_reports_geometry(void)
{
    require_fixture_avif_10bit_avif();
    require_fixture_avif_444_avif();
    require_fixture_avif_alpha_avif();
    require_fixture_avif_anim_avif();
    require_fixture_avif_anim_loop_avif();
    require_fixture_avif_gray_avif();
    require_fixture_avif_rgb_avif();
    static const struct { const char* name; const AvifSpec* spec; int loops; } cases[] = {
        { "avif_rgb.avif",        &AVIF_RGB,       1 },
        { "avif_alpha.avif",      &AVIF_ALPHA,     1 },
        { "avif_gray.avif",       &AVIF_GRAY,      1 },
        { "avif_444.avif",        &AVIF_444,       1 },
        { "avif_10bit.avif",      &AVIF_10BIT,     1 },
        { "avif_anim.avif",       &AVIF_ANIM,      0 },
        { "avif_anim_loop.avif",  &AVIF_ANIM_LOOP, 2 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(avif_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());
        if (!ctx) continue;

        const AvifSpec* spec = cases[i].spec;
        expect(info.width == spec->w && info.height == spec->h,
               "%s reports %dx%d, the container says %dx%d", cases[i].name,
               info.width, info.height, spec->w, spec->h);
        expect(info.frames == spec->frames, "%s reports %d frames", cases[i].name,
               info.frames);
        expect(info.loops == cases[i].loops, "%s loops %d times", cases[i].name,
               info.loops);
        expect(info.can_seek, "%s cannot be seeked", cases[i].name);
        avif_handler()->close(ctx);
    }
}

/* ---------------- T29.4 an AVIF picture decodes to its pixels */

static void t29_4_an_avif_picture_decodes(void)
{
    require_fixture_avif_rgb_avif();
    Image im;
    image_init(&im, test_app());
    if (avif_decode_fixture("avif_rgb.avif", &im))
        expect_avif_pixels(&im, &AVIF_RGB, 0, "avif_rgb.avif");
    image_fini(&im);
}

/* ---------------- T29.5 the second stream becomes the alpha channel */

static void t29_5_a_second_stream_is_the_alpha_channel(void)
{
    require_fixture_avif_alpha_avif();
    Image im;
    image_init(&im, test_app());
    if (avif_decode_fixture("avif_alpha.avif", &im)) {
        expect(image_has_alpha(&im), "avif_alpha.avif is reported as free of alpha");
        expect_avif_pixels(&im, &AVIF_ALPHA, 0, "avif_alpha.avif");

        pixel_bgra px = test_image_px(&im, 0, 0);
        expect(pixel_bgra_geta(px) < 255,
               "the alpha of pixel 0,0 of avif_alpha.avif is %d", pixel_bgra_geta(px));
    }
    image_fini(&im);
}

/* ---------------- T29.6 a monochrome picture fills every channel */

static void t29_6_a_monochrome_picture_fills_every_channel(void)
{
    require_fixture_avif_gray_avif();
    Image im;
    image_init(&im, test_app());
    if (avif_decode_fixture("avif_gray.avif", &im)) {
        expect_avif_pixels(&im, &AVIF_GRAY, 0, "avif_gray.avif");

        pixel_bgra px = test_image_px(&im, 10, 10);
        expect(abs(pixel_bgra_getr(px) - pixel_bgra_getg(px)) <= AVIF_TOLERANCE &&
               abs(pixel_bgra_getg(px) - pixel_bgra_getb(px)) <= AVIF_TOLERANCE,
               "the gray pixel 10,10 is %d,%d,%d",
               pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));
    }
    image_fini(&im);
}

/* ---------------- T29.7 a 4:4:4 picture decodes to RGB */

static void t29_7_a_444_picture_decodes_to_rgb(void)
{
    require_fixture_avif_444_avif();
    Image im;
    image_init(&im, test_app());
    if (avif_decode_fixture("avif_444.avif", &im))
        expect_avif_pixels(&im, &AVIF_444, 0, "avif_444.avif");
    image_fini(&im);
}

/* ---------------- T29.8 a 10-bit picture decodes to 8-bit samples */

static void t29_8_a_10_bit_picture_decodes(void)
{
    require_fixture_avif_10bit_avif();
    Image im;
    image_init(&im, test_app());
    if (avif_decode_fixture("avif_10bit.avif", &im)) {
        expect_avif_pixels(&im, &AVIF_10BIT, 0, "avif_10bit.avif");

        pixel_bgra px = test_image_px(&im, 0, 0);
        expect(pixel_bgra_getr(px) > 0 && pixel_bgra_getg(px) > 0 && pixel_bgra_getb(px) > 0,
               "the pixel 0,0 of avif_10bit.avif is %d,%d,%d",
               pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));
    }
    image_fini(&im);
}

/* ---------- T29.9 an animation walks its frames and reports their delays */

static void t29_9_an_animation_walks_its_frames(void)
{
    require_fixture_avif_anim_avif();
    const Loader* l = avif_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(avif_open("avif_anim.avif", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "avif_anim.avif could not be opened: %s", util_last_error());
    if (!ctx) return;

    expect(info.frames == 4, "avif_anim.avif reports %d frames", info.frames);
    expect(info.loops == 0, "avif_anim.avif loops %d times", info.loops);

    Image out; image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, false, &fi, NULL, NULL) == LOAD_OK,
           "the first frame of avif_anim.avif failed: %s", util_last_error());
    expect(fi.index == 0, "the first frame is numbered %d", fi.index);
    expect(fi.delay_ms == 500, "the first frame of a 2 fps AVIF is held %d ms",
           fi.delay_ms);
    expect_avif_pixels(&out, &AVIF_ANIM, 0, "avif_anim.avif frame 0");

    int seen = 1;
    while (l->next(ctx, &out, &fi, NULL, NULL) == LOAD_OK) {
        expect(fi.index == seen, "the %d-th frame of avif_anim.avif is numbered %d",
               seen, fi.index);
        expect(fi.delay_ms == 500, "frame %d of a 2 fps AVIF is held %d ms",
               fi.index, fi.delay_ms);
        char* what = heap_format("avif_anim.avif frame %d", fi.index);
        expect_avif_pixels(&out, &AVIF_ANIM, fi.index, what);
        free(what);
        ++seen;
    }
    expect(seen == info.frames, "the walk delivered %d of the %d frames", seen,
           info.frames);

    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_END,
           "the walk past the last frame of avif_anim.avif returned %d",
           (int)l->next(ctx, &out, &fi, NULL, NULL));

    image_fini(&out);
    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the frame walk leaked a pixel buffer");
}

/* ---------------- T29.10 a frame of a sequence is addressed by index */

static void t29_10_a_frame_is_addressed_by_index(void)
{
    require_fixture_avif_anim_avif();
    const Loader* l = avif_handler();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(avif_open("avif_anim.avif", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "avif_anim.avif could not be opened: %s", util_last_error());
    if (!ctx) return;

    Image out; image_init(&out, test_app());
    FrameInfo fi;

    /* Seeking backwards lands on an earlier frame of the sequence. */
    expect(l->seek(ctx, 3, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 3 of avif_anim.avif failed: %s", util_last_error());
    expect(fi.index == 3, "the seek of frame 3 reported index %d", fi.index);
    expect(fi.delay_ms == 500, "frame 3 of a 2 fps AVIF is held %d ms", fi.delay_ms);
    expect_avif_pixels(&out, &AVIF_ANIM, 3, "avif_anim.avif frame 3");

    expect(l->seek(ctx, 0, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking back to frame 0 failed: %s", util_last_error());
    expect_avif_pixels(&out, &AVIF_ANIM, 0, "the sought frame 0");

    /* Indices outside the sequence are an error, not the end of the stream. */
    expect(l->seek(ctx, 4, &out, &fi, NULL, NULL) == LOAD_ERROR,
           "seeking frame 4 of a 4-frame AVIF returned %d",
           (int)l->seek(ctx, 4, &out, &fi, NULL, NULL));
    expect(l->seek(ctx, -1, &out, &fi, NULL, NULL) == LOAD_ERROR,
           "seeking frame -1 returned %d", (int)l->seek(ctx, -1, &out, &fi, NULL, NULL));
    expect(strstr(util_last_error(), "AVIF") != NULL,
           "the error for an out-of-range frame is \"%s\"", util_last_error());

    image_fini(&out);
    l->close(ctx);
}

/* ------------- T29.11 a container with no picture is reported */

static void t29_11_a_container_without_a_picture_reports(void)
{
    require_fixture_avif_avis_head_avif();
    require_fixture_avif_head_only_avif();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(avif_open("avif_head_only.avif", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "avif_head_only.avif opened as an AVIF picture");
    expect(strstr(util_last_error(), "AVIF") != NULL,
           "the error for avif_head_only.avif is \"%s\"", util_last_error());
    expect(ctx == NULL, "a header-only container left a context behind");

    expect(avif_open("avif_avis_head.avif", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "avif_avis_head.avif opened as an AVIF picture");
    expect(strstr(util_last_error(), "AVIF") != NULL,
           "the error for avif_avis_head.avif is \"%s\"", util_last_error());
    expect(ctx == NULL, "a brand-only container left a context behind");
}

/* ---------------- T29.12 an AV1 payload cut short is reported */

static void t29_12_a_cut_payload_reports(void)
{
    require_fixture_avif_cut_avif();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(avif_open("avif_cut.avif", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "avif_cut.avif opened as an AVIF picture");
    expect(strstr(util_last_error(), "AVIF") != NULL,
           "the error for avif_cut.avif is \"%s\"", util_last_error());
    expect(ctx == NULL, "a cut container left a context behind");
}

/* ---------------- T29.13 bytes that are no container say so */

static void t29_13_not_a_container_says_so(void)
{
    require_fixture_not_avif_avif();
    char* path = fixture_path("not_avif.avif");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "not_avif.avif could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_AVIF, "not_avif.avif is read as %s",
           mediatype_format_name(p.format));
    expect(!p.from_header, "not_avif.avif's bytes identified it as AVIF");
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(avif_open("not_avif.avif", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "not_avif.avif opened as an AVIF picture");
    expect(strstr(util_last_error(), "AVIF") != NULL,
           "the error for not_avif.avif is \"%s\"", util_last_error());
    expect(ctx == NULL, "a foreign file left a context behind");
}

/* ---------------- T29.14 a container header beats a text extension */

static void t29_14_a_container_header_beats_the_extension(void)
{
    require_fixture_avif_as_txt_txt();
    char* path = fixture_path("avif_as_txt.txt");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "avif_as_txt.txt could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_AVIF, "avif_as_txt.txt is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "avif_as_txt.txt was identified by its extension");
    expect(p.kind == KIND_IMAGE, "avif_as_txt.txt is kind %s",
           mediatype_kind_name(p.kind));
    mediatype_probe_fini(&p);

    Image im;
    image_init(&im, test_app());
    if (avif_decode_fixture("avif_as_txt.txt", &im)) {
        expect(im.w == 32 && im.h == 24, "avif_as_txt.txt decoded to %dx%d", im.w, im.h);
        expect_avif_pixels(&im, &AVIF_RGB, 0, "avif_as_txt.txt");
    }
    image_fini(&im);
}

/* ---------------- T29.15 the .avifs name reaches the reader */

static void t29_15_the_avifs_name_is_read(void)
{
    require_fixture_avif_as_avifs_avifs();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(avif_open("avif_as_avifs.avifs", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "avif_as_avifs.avifs could not be opened: %s", util_last_error());
    if (!ctx) return;

    expect(info.width == 32 && info.height == 24, "avif_as_avifs.avifs reports %dx%d",
           info.width, info.height);

    Image im;
    image_init(&im, test_app());
    FrameInfo fi;
    expect(avif_handler()->first(ctx, &im, true, &fi, NULL, NULL) == LOAD_OK,
           "avif_as_avifs.avifs produced no frame: %s", util_last_error());
    expect_avif_pixels(&im, &AVIF_RGB, 0, "avif_as_avifs.avifs");
    image_fini(&im);
    avif_handler()->close(ctx);
}

/* ---------------- T29.16 cancellation stops the decode */

static void t29_16_cancellation_stops_the_decode(void)
{
    require_fixture_avif_anim_avif();
    require_fixture_avif_rgb_avif();
    long long baseline = test_image_live_buffers();

    /* Already cancelled: open reads no container. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    CancelCounter done; done.calls = 0; done.stop_at = 1;
    LoadStatus st = avif_open("avif_rgb.avif", true, counter_cancel, &done, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a decode cancelled at the start returned %d", (int)st);
    expect(done.calls == 1, "a decode cancelled at the start checked %d times", done.calls);
    expect(ctx == NULL, "a decode cancelled at the start left a context behind");

    /* Cancelled while the container is being read. */
    done.calls = 0; done.stop_at = 2;
    st = avif_open("avif_rgb.avif", true, counter_cancel, &done, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a decode cut mid-file returned %d", (int)st);
    expect(done.calls == 2, "the read was cut on its %d-th check", done.calls);
    expect(ctx == NULL, "a cancelled read left a context behind");

    /* Cancelled before the first frame is decoded. */
    if (avif_open("avif_anim.avif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;
    done.calls = 0; done.stop_at = 2;
    Image out; image_init(&out, test_app());
    FrameInfo fi;
    expect(avif_handler()->first(ctx, &out, true, &fi, counter_cancel, &done) == LOAD_CANCELLED,
           "the frame decode ignored the cancellation");
    expect(done.calls == 2, "the frame decode stopped after %d checks", done.calls);
    image_fini(&out);
    avif_handler()->close(ctx);

    expect(test_image_live_buffers() == baseline, "the cancelled decodes left %d buffers",
           (int)(test_image_live_buffers() - baseline));
}

/* ---------- T29.17 a still is held forever and keeps no next frame */

static void t29_17_a_still_is_held_and_has_no_next(void)
{
    require_fixture_avif_rgb_avif();
    const Loader* l = avif_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (avif_open("avif_rgb.avif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out; image_init(&out, test_app());
    FrameInfo fi;

    /* Not the last call, streaming on: the context keeps frame 0, the caller
       gets a copy. */
    expect(l->first(ctx, &out, false, &fi, NULL, NULL) == LOAD_OK,
           "the first frame of avif_rgb.avif failed: %s", util_last_error());
    expect(fi.index == 0, "the first frame is numbered %d", fi.index);
    expect(fi.delay_ms == FRAME_DELAY_FOREVER, "an AVIF still is held %d ms",
           fi.delay_ms);
    expect_avif_pixels(&out, &AVIF_RGB, 0, "avif_rgb.avif");

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "avif_rgb.avif could not be replayed: %s", util_last_error());
    expect_avif_pixels(&out, &AVIF_RGB, 0, "the replayed frame");

    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_END,
           "a still AVIF's next returned %d", (int)l->next(ctx, &out, &fi, NULL, NULL));

    image_fini(&out);
    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ---------------- T29.18 an AVIF picture on screen is a still */

static void t29_18_an_avif_on_screen_is_a_still(Window* win)
{
    require_fixture_avif_alpha_avif();
    Frame* f = test_scene(win, "avif_alpha.avif", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE,
           "avif_alpha.avif is kind %s", mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "an AVIF still is treated as multi-frame media");
    expect(test_media_format(item) == FMT_AVIF, "avif_alpha.avif is read as %s",
           mediatype_format_name(test_media_format(item)));

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 24 && h == 16, "avif_alpha.avif reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for an AVIF still");

    test_frame_free(f);
}

/* ---------------- T29.19 an animated AVIF on screen has a play state */

static void t29_19_an_animated_avif_on_screen_plays(Window* win)
{
    test_bar_on(win);
    require_fixture_avif_anim_avif();
    Frame* f = test_scene(win, "avif_anim.avif", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_is_animated(item), "avif_anim.avif has no play state");
    expect(test_media_frame_count(item) == 4, "the media model counts %d frames",
           test_media_frame_count(item));
    expect(test_media_loops(item) == 0, "avif_anim.avif loops %d times",
           test_media_loops(item));
    expect(media_frame_delay_ms(item) == 500, "an AVIF frame is held %d ms",
           media_frame_delay_ms(item));

    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is hidden for an animated AVIF");

    test_frame_free(f);
}

const Test phase29_avif_tests[] = {
    UNIT_TEST("T29.1", ".avif is routed to the libavif reader",              t29_1_avif_is_routed_to_libavif),
    UNIT_TEST("T29.2", "the container header identifies the picture",        t29_2_the_container_header_is_recognised),
    UNIT_TEST("T29.3", "open reports the geometry of every fixture",         t29_3_open_reports_geometry),
    UNIT_TEST("T29.4", "an AVIF picture decodes to its pixels",              t29_4_an_avif_picture_decodes),
    UNIT_TEST("T29.5", "the second stream becomes the alpha channel",        t29_5_a_second_stream_is_the_alpha_channel),
    UNIT_TEST("T29.6", "a monochrome picture fills every channel",           t29_6_a_monochrome_picture_fills_every_channel),
    UNIT_TEST("T29.7", "a 4:4:4 picture decodes to RGB",                     t29_7_a_444_picture_decodes_to_rgb),
    UNIT_TEST("T29.8", "a 10-bit picture decodes to 8-bit samples",          t29_8_a_10_bit_picture_decodes),
    UNIT_TEST("T29.9", "an animation walks its frames and reports delays",   t29_9_an_animation_walks_its_frames),
    UNIT_TEST("T29.10", "a frame of a sequence is addressed by index",        t29_10_a_frame_is_addressed_by_index),
    UNIT_TEST("T29.11", "a container with no picture is reported",            t29_11_a_container_without_a_picture_reports),
    UNIT_TEST("T29.12", "an AV1 payload cut short is reported",               t29_12_a_cut_payload_reports),
    UNIT_TEST("T29.13", "bytes that are no container say so",                t29_13_not_a_container_says_so),
    UNIT_TEST("T29.14", "a container header beats a text extension",         t29_14_a_container_header_beats_the_extension),
    UNIT_TEST("T29.15", "the .avifs name is read",                           t29_15_the_avifs_name_is_read),
    UNIT_TEST("T29.16", "cancellation stops the decode",                     t29_16_cancellation_stops_the_decode),
    UNIT_TEST("T29.17", "a still is held forever and has no next frame",      t29_17_a_still_is_held_and_has_no_next),
    INTEGRATION_TEST("T29.18", "an AVIF picture shows as a still",           t29_18_an_avif_on_screen_is_a_still),
    INTEGRATION_TEST("T29.19", "an animated AVIF shows a play state",        t29_19_an_animated_avif_on_screen_plays),
    TEST_TABLE_END
};
