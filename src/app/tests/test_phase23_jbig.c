#include "../definc.h"
//

#include "test_phase23_jbig.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_jbig.h"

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
   Phase 23 (JBIG): the libjbig handler - routing, geometry, bi-level and
   multi-plane pixels, planes whose width is not a byte multiple, progressive
   layers, stripes, cancellation, failure reports and on-screen still media.

   jbg_mono.jbg    24x18 bi-level, seed 30.
   jbg_wide.jbg    13x9 bi-level, seed 31.
   jbg_gray.jbg    16x12, 4 planes (16 gray levels), seed 32.
   jbg_gray8.jbg   8x8, 8 planes, seed 33.
   jbg_layers.jbg  32x24 bi-level over 2 resolution layers, seed 34.
   jbg_stripes.jbg 20x16 bi-level, 2 lines per stripe, seed 35.
   jbg_plain.jbg   12x10 bi-level, no ordering bits, no prediction, seed 36.
   -------------------------------------------------------------------------- */

/* ---------------------------------------------------------------- helpers */

static const Loader* jbig_handler(void)
{
    const Loader* l = loader_find_format(FMT_JBIG);
    expect(l && loader_decoder_ready(l), "the JBIG handler is not wired up");
    return l;
}

/* Open a fixture through the libjbig handler. */
static LoadStatus jbig_open(const char* fixture, bool streaming,
                            CancelCheckFn cancel, void* cookie,
                            LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = jbig_handler();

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

/* Every pixel of a seeded JBIG fixture is the gray level its planes encode. */
static void expect_jbig_pixels(const Image* im, unsigned int seed, int planes,
                               const char* what)
{
    expect(im->w > 0 && im->h > 0, "%s decoded to %dx%d", what, im->w, im->h);
    expect(!image_has_alpha(im), "%s carries alpha it does not have", what);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            int want = fixture_jbig_luma(seed, x, y, planes);
            pixel_bgra px = im->bgra[(size_t)y * (size_t)im->w + (size_t)x];
            int got_b = pixel_bgra_getb(px), got_g = pixel_bgra_getg(px), got_r = pixel_bgra_getr(px);
            expect(got_b == want && got_g == want && got_r == want,
                   "%s pixel %d,%d is %d,%d,%d; the planes say %d",
                   what, x, y, got_b, got_g, got_r, want);
            expect(pixel_bgra_geta(px) == 255, "%s pixel %d,%d has alpha %d",
                   what, x, y, pixel_bgra_geta(px));
        }
    }
}

/* --------------------------------------- T23.1 JBIG is routed to libjbig */

static void t23_1_jbig_is_routed_to_libjbig(void)
{
    require_fixture_jbg_mono_jbg();
    const Loader* l = jbig_handler();
    expect(strcmp(l->name, "libjbig") == 0, "the JBIG handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the JBIG handler's kind is %s", mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the JBIG handler has no open/close");
    expect(l->first != NULL, "the JBIG handler has no first frame");
    expect(l->next == NULL, "the JBIG handler pretends to animate");
    expect(l->seek == NULL, "the JBIG handler addresses frames by index");
    expect(l->load == NULL, "the JBIG handler reads an embedded preview");
    expect(l->raster == NULL, "a JBIG picture is rasterized on demand");
    expect(!loader_is_text(l), "the JBIG handler is a text handler");
    expect(!loader_is_animated(l), "libjbig reports an animated format");

    expect(mediatype_format_from_extension("a.jbg")  == FMT_JBIG, ".jbg is not JBIG");
    expect(mediatype_format_from_extension("a.jbig") == FMT_JBIG, ".jbig is not JBIG");
    expect(mediatype_format_from_extension("A.JBG")  == FMT_JBIG, ".JBG is not JBIG");
    expect(mediatype_format_from_extension("a.jbgx") == FMT_UNKNOWN, ".jbgx is a known format");
    expect(mediatype_kind_of_format(FMT_JBIG) == KIND_IMAGE, "JBIG is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_JBIG)));
    expect(strcmp(mediatype_format_name(FMT_JBIG), "jbig") == 0,
           "the format name is %s", mediatype_format_name(FMT_JBIG));

    MediaProbe p;
    char* path = fixture_path("jbg_mono.jbg");
    expect(test_mediatype_probe_file(path, &p),
           "jbg_mono.jbg could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JBIG, "jbg_mono.jbg is read as %s", mediatype_format_name(p.format));
    expect(p.kind == KIND_IMAGE, "jbg_mono.jbg is kind %s", mediatype_kind_name(p.kind));
    expect(p.from_header, "jbg_mono.jbg was identified by its extension, not its header");
    expect(strstr(p.header.rule, "JBIG") != NULL, "the rule that matched is '%s'",
           p.header.rule);
    mediatype_probe_fini(&p);
}

/* ------------------------------------- T23.2 open reports the picture size */

static void t23_2_open_reports_geometry(void)
{
    require_fixture_jbg_gray8_jbg();
    require_fixture_jbg_gray_jbg();
    require_fixture_jbg_layers_jbg();
    require_fixture_jbg_mono_jbg();
    require_fixture_jbg_plain_jbg();
    require_fixture_jbg_stripes_jbg();
    require_fixture_jbg_wide_jbg();
    const Loader* l = jbig_handler();
    static const struct { const char* name; int w, h; } cases[] = {
        { "jbg_mono.jbg",    24, 18 },
        { "jbg_wide.jbg",    13,  9 },
        { "jbg_gray.jbg",    16, 12 },
        { "jbg_gray8.jbg",    8,  8 },
        { "jbg_layers.jbg",  32, 24 },
        { "jbg_stripes.jbg", 20, 16 },
        { "jbg_plain.jbg",   12, 10 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (jbig_open(cases[i].name, true, NULL, NULL, &ctx, &info) != LOAD_OK) continue;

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

/* -------------------------------- T23.3 a bi-level picture pixel by pixel */

static void t23_3_bi_level_picture_decodes(void)
{
    require_fixture_jbg_mono_jbg();
    const Loader* l = jbig_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    if (jbig_open("jbg_mono.jbg", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "jbg_mono.jbg failed to decode: %s", util_last_error());
    expect(out.w == 24 && out.h == 18, "jbg_mono.jbg decoded to %dx%d", out.w, out.h);
    expect(fi.index == 0, "the first frame is frame %d", fi.index);
    expect(fi.delay_ms == FRAME_DELAY_FOREVER, "the picture is held %d ms", fi.delay_ms);
    expect_jbig_pixels(&out, 30, 1, "jbg_mono.jbg");

    image_fini(&out);
    l->close(ctx);
}

/* ---------------------- T23.4 a plane width that is not a byte multiple */

static void t23_4_padded_planes_decode(void)
{
    require_fixture_jbg_wide_jbg();
    const Loader* l = jbig_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    if (jbig_open("jbg_wide.jbg", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "jbg_wide.jbg failed to decode: %s", util_last_error());
    expect(out.w == 13 && out.h == 9, "jbg_wide.jbg decoded to %dx%d", out.w, out.h);
    expect_jbig_pixels(&out, 31, 1, "jbg_wide.jbg");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------- T23.5 several bit planes stack into a gray level */

static void t23_5_multi_plane_picture_decodes(void)
{
    require_fixture_jbg_gray8_jbg();
    require_fixture_jbg_gray_jbg();
    const Loader* l = jbig_handler();
    static const struct { const char* name; int w, h, planes; unsigned int seed; } cases[] = {
        { "jbg_gray.jbg",  16, 12, 4, 32 },
        { "jbg_gray8.jbg",  8,  8, 8, 33 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (jbig_open(cases[i].name, true, NULL, NULL, &ctx, &info) != LOAD_OK) continue;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
               "%s failed to decode: %s", cases[i].name, util_last_error());
        expect(out.w == cases[i].w && out.h == cases[i].h, "%s decoded to %dx%d",
               cases[i].name, out.w, out.h);
        expect_jbig_pixels(&out, cases[i].seed, cases[i].planes, cases[i].name);

        image_fini(&out);
        l->close(ctx);
    }
}

/* ---------------------------- T23.6 progressive layers end at full size */

static void t23_6_progressive_layers_decode(void)
{
    require_fixture_jbg_layers_jbg();
    const Loader* l = jbig_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    if (jbig_open("jbg_layers.jbg", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "jbg_layers.jbg failed to decode: %s", util_last_error());
    expect(out.w == 32 && out.h == 24, "jbg_layers.jbg decoded to %dx%d", out.w, out.h);
    expect_jbig_pixels(&out, 34, 1, "jbg_layers.jbg");

    image_fini(&out);
    l->close(ctx);
}

/* ----------------- T23.7 stripes and a plain ordering decode whole */

static void t23_7_stripes_and_plain_order_decode(void)
{
    require_fixture_jbg_plain_jbg();
    require_fixture_jbg_stripes_jbg();
    const Loader* l = jbig_handler();
    static const struct { const char* name; int w, h; unsigned int seed; } cases[] = {
        { "jbg_stripes.jbg", 20, 16, 35 },
        { "jbg_plain.jbg",   12, 10, 36 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (jbig_open(cases[i].name, true, NULL, NULL, &ctx, &info) != LOAD_OK) continue;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
               "%s failed to decode: %s", cases[i].name, util_last_error());
        expect(out.w == cases[i].w && out.h == cases[i].h, "%s decoded to %dx%d",
               cases[i].name, out.w, out.h);
        expect_jbig_pixels(&out, cases[i].seed, 1, cases[i].name);

        image_fini(&out);
        l->close(ctx);
    }
}

/* --------------------------- T23.8 a picture cut short reports why */

static void t23_8_a_cut_picture_reports_it(void)
{
    require_fixture_jbg_cut_jbg();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;

    expect(jbig_open("jbg_cut.jbg", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "jbg_cut.jbg opened as a complete JBIG picture");
    expect(ctx == NULL, "a rejected JBIG left a context behind");
    expect(strstr(util_last_error(), "libjbig") != NULL,
           "jbg_cut.jbg is reported as '%s'", util_last_error());
}

/* --------------------- T23.9 bytes that are no JBIG picture say so */

static void t23_9_not_a_jbig_picture_says_so(void)
{
    require_fixture_not_jbig_jbg();
    MediaProbe p;
    char* path = fixture_path("not_jbig.jbg");
    expect(test_mediatype_probe_file(path, &p),
           "not_jbig.jbg could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JBIG, "not_jbig.jbg is read as %s", mediatype_format_name(p.format));
    expect(!p.from_header, "not_jbig.jbg's bytes identified the format");
    expect(strstr(mediatype_error_text(&p), "extension") != NULL,
           "not_jbig.jbg is described as '%s'", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(jbig_open("not_jbig.jbg", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "not_jbig.jbg opened as a JBIG picture");
    expect(ctx == NULL, "a rejected JBIG left a context behind");
}

/* -------------------------- T23.10 the JBIG header beats the extension */

static void t23_10_header_beats_extension(void)
{
    require_fixture_jbg_as_txt_txt();
    MediaProbe p;
    char* path = fixture_path("jbg_as_txt.txt");
    expect(test_mediatype_probe_file(path, &p),
           "jbg_as_txt.txt could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_JBIG, "jbg_as_txt.txt is read as %s", mediatype_format_name(p.format));
    expect(p.from_header, "jbg_as_txt.txt was identified by its .txt extension");

    LoaderCtx* ctx;
    LoaderInfo info;
    expect(jbig_open("jbg_as_txt.txt", true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "jbg_as_txt.txt did not decode: %s", util_last_error());
    expect(info.width == 24 && info.height == 18, "jbg_as_txt.txt reports %dx%d",
           info.width, info.height);
    jbig_handler()->close(ctx);
    mediatype_probe_fini(&p);
}

/* -------------------------------- T23.11 cancellation stops the decode */

typedef struct CancelProbe { int calls; int stop_after; } CancelProbe;

static bool cancel_after(void* cookie)
{
    CancelProbe* p = (CancelProbe*)cookie;
    return p && ++p->calls >= p->stop_after;
}

static void t23_11_cancellation_stops_the_decode(void)
{
    require_fixture_jbg_mono_jbg();
    const Loader* l = jbig_handler();

    /* Already cancelled before the first byte is read. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    CancelProbe always;
    always.calls     = 0;
    always.stop_after = 1;
    expect(jbig_open("jbg_mono.jbg", true, cancel_after, &always, &ctx, &info) == LOAD_CANCELLED,
           "a JBIG open with an already-cancelled predicate returned another status");
    expect(ctx == NULL, "a cancelled open left a context behind");

    /* Cancelled partway through the stream: the first block is read, the second
       is not. */
    CancelProbe probe;
    probe.calls     = 0;
    probe.stop_after = 2;
    expect(jbig_open("jbg_mono.jbg", true, cancel_after, &probe, &ctx, &info) == LOAD_CANCELLED,
           "a JBIG open cancelled mid-stream was not reported as cancelled");
    expect(ctx == NULL, "a cancelled open left a context behind");
    expect(probe.calls >= 2, "the predicate was consulted %d times", probe.calls);

    /* A decoded picture handed to a cancelled first call keeps no pixels. */
    if (jbig_open("jbg_mono.jbg", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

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

/* --------------------- T23.12 non-streaming hands the picture to the caller */

static void t23_12_non_streaming_hands_the_picture_over(void)
{
    require_fixture_jbg_mono_jbg();
    const Loader* l = jbig_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx;
    LoaderInfo info;
    if (jbig_open("jbg_mono.jbg", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the first frame could not be handed over: %s", util_last_error());
    expect(out.w == 24 && out.h == 18, "the handed-over picture is %dx%d", out.w, out.h);
    expect(test_image_live_buffers() == baseline + 1,
           "a non-streaming JBIG holds %d pixel buffers",
           (int)(test_image_live_buffers() - baseline));

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1, "close() left %d extra buffers",
           (int)(test_image_live_buffers() - baseline));

    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* -------------------------- T23.13 a JBIG on screen is a still picture */

static void t23_13_a_jbig_on_screen_is_a_still(Window* win)
{
    require_fixture_jbg_mono_jbg();
    Frame* f = test_scene(win, "jbg_mono.jbg", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE,
           "jbg_mono.jbg is kind %s", mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "a JBIG picture is treated as multi-frame media");

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 24 && h == 18, "jbg_mono.jbg reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a JBIG picture");

    test_frame_free(f);
}

const Test phase23_jbig_tests[] = {
    UNIT_TEST("T23.1",  "JBIG is routed to the libjbig handler",      t23_1_jbig_is_routed_to_libjbig),
    UNIT_TEST("T23.2",  "open reports the picture size",              t23_2_open_reports_geometry),
    UNIT_TEST("T23.3",  "a bi-level picture decodes pixel by pixel",  t23_3_bi_level_picture_decodes),
    UNIT_TEST("T23.4",  "planes padded to a byte decode whole",       t23_4_padded_planes_decode),
    UNIT_TEST("T23.5",  "several bit planes stack into a gray level", t23_5_multi_plane_picture_decodes),
    UNIT_TEST("T23.6",  "progressive layers end at full size",        t23_6_progressive_layers_decode),
    UNIT_TEST("T23.7",  "stripes and a plain ordering decode whole",  t23_7_stripes_and_plain_order_decode),
    UNIT_TEST("T23.8",  "a picture cut short is reported",            t23_8_a_cut_picture_reports_it),
    UNIT_TEST("T23.9",  "bytes that are no JBIG say so",              t23_9_not_a_jbig_picture_says_so),
    UNIT_TEST("T23.10", "the JBIG header beats the extension",        t23_10_header_beats_extension),
    UNIT_TEST("T23.11", "cancellation stops open and first",          t23_11_cancellation_stops_the_decode),
    UNIT_TEST("T23.12", "non-streaming hands the picture to the caller", t23_12_non_streaming_hands_the_picture_over),
    INTEGRATION_TEST("T23.13", "a JBIG picture shows as a still",     t23_13_a_jbig_on_screen_is_a_still),
    TEST_TABLE_END
};
