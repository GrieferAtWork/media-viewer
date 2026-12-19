#include "../definc.h"
//
 
#include "test_phase27.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_ff.h"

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
   Phase 27 (farbfeld): the farbfeld reader - routing, geometry, the RGBA
   samples, the alpha channel, 16-bit scaling, headers without pixels, cut
   pixel data, a foreign file, cancellation, frame handover, on-screen media.

     ff_rgb.ff       40x30 RGBA (alpha 255), seed 80.
     ff_alpha.ff     20x16 RGBA, seed 81, alpha from fixture_alpha_at.
     ff_16bit.ff     8x8, samples that 257 does not divide.
     ff_header_only.ff  a 4x4 header and no pixel data.
     ff_zero_size.ff    a header declaring a width of 0.
     ff_cut.ff          ff_rgb.ff with its last row missing.
     not_ff.ff          sixteen bytes that are no farbfeld header.
     ff_as_txt.txt      ff_rgb.ff under a text extension.
   -------------------------------------------------------------------------- */

/* ------------------------------------------------------------- fixture list */

static const Loader* ff_handler(void)
{
    const Loader* l = loader_find_format(FMT_FF);
    expect(l && loader_decoder_ready(l), "the farbfeld handler is not wired up");
    return l;
}

/* Open a fixture through the farbfeld reader. */
static LoadStatus ff_open(const char* fixture, bool streaming,
                          CancelCheckFn cancel, void* cookie,
                          LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = ff_handler();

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
static bool ff_decode_fixture(const char* fixture, Image* out)
{
    const Loader* l = ff_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    FrameInfo fi;

    expect(ff_open(fixture, true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "%s could not be opened: %s", fixture, util_last_error());
    if (!ctx) return false;

    bool ok = (l->first(ctx, out, true, &fi, NULL, NULL) == LOAD_OK);
    if (!ok) expect(false, "%s produced no frame: %s", fixture, util_last_error());
    l->close(ctx);
    return ok;
}

static void pixel_of(const Image* im, int x, int y, int* r, int* g, int* b, int* a)
{
    pixel_bgra px = im->bgra[(size_t)y * (size_t)im->w + (size_t)x];
    *b = pixel_bgra_getb(px);
    *g = pixel_bgra_getg(px);
    *r = pixel_bgra_getr(px);
    *a = pixel_bgra_geta(px);
}

/* Every pixel of a seeded fixture is fixture_ff_pixel's colour. */
static void expect_ff_pixels(const Image* im, const FfSpec* spec, const char* what)
{
    expect(im->w > 0 && im->h > 0, "%s decoded to %dx%d", what, im->w, im->h);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            int r, g, b, a;
            pixel_of(im, x, y, &r, &g, &b, &a);
            int wr, wg, wb, wa;
            fixture_ff_pixel(spec, x, y, &wr, &wg, &wb, &wa);

            expect(r == wr && g == wg && b == wb && a == wa,
                   "%s pixel %d,%d is %d,%d,%d,%d; the file says %d,%d,%d,%d",
                   what, x, y, r, g, b, a, wr, wg, wb, wa);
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

/* ------------------- T27.1 .ff is routed to the farbfeld reader */

static void t27_1_ff_is_routed_to_the_farbfeld_reader(void)
{
    const Loader* l = ff_handler();
    expect(strcmp(l->name, "farbfeld reader") == 0, "the farbfeld handler is called %s",
           l->name);
    expect(l->kind == KIND_IMAGE, "the farbfeld handler's kind is %s",
           mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the farbfeld handler has no open/close");
    expect(l->first != NULL, "the farbfeld handler has no first frame");
    expect(l->next == NULL, "the farbfeld handler walks frames it cannot have");
    expect(l->seek == NULL, "the farbfeld handler seeks frames it cannot have");
    expect(l->load == NULL, "the farbfeld handler reads no embedded preview");
    expect(l->text == NULL, "the farbfeld handler reads text");
    expect(l->raster == NULL, "a farbfeld picture is rasterized on demand");
    expect(!loader_is_text(l), "the farbfeld handler is a text handler");
    expect(!loader_is_animated(l), "the farbfeld reader reports an animated format");

    expect(mediatype_format_from_extension("a.ff") == FMT_FF, ".ff is not farbfeld");
    expect(mediatype_format_from_extension("A.FF") == FMT_FF,
           ".FF (upper case) is not farbfeld");
    expect(mediatype_format_from_extension("a.ffr") == FMT_UNKNOWN,
           ".ffr is a known format");
    expect(mediatype_kind_of_format(FMT_FF) == KIND_IMAGE, "farbfeld is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_FF)));
    expect(strcmp(mediatype_format_name(FMT_FF), "farbfeld") == 0,
           "the format name is %s", mediatype_format_name(FMT_FF));
}

/* ---------------- T27.2 the `farbfeld` magic identifies the picture */

static void t27_2_the_farbfeld_magic_is_recognised(void)
{
    require_fixture_ff_16bit_ff();
    require_fixture_ff_alpha_ff();
    require_fixture_ff_rgb_ff();
    static const struct { const char* name; int w, h; } cases[] = {
        { "ff_rgb.ff",   40, 30 },
        { "ff_alpha.ff", 20, 16 },
        { "ff_16bit.ff", 8,  8  },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        char* path = fixture_path(cases[i].name);
        MediaProbe p;
        expect(test_mediatype_probe_file(path, &p),
               "%s could not be probed: %s", cases[i].name, mediatype_error_text(&p));
        free(path);

        expect(p.format == FMT_FF, "%s is read as %s", cases[i].name,
               mediatype_format_name(p.format));
        expect(p.from_header, "%s was identified by its extension, not its header",
               cases[i].name);
        expect(strstr(p.header.rule, "farbfeld") != NULL, "the rule that matched is '%s'",
               p.header.rule);
        expect(p.kind == KIND_IMAGE, "%s is kind %s", cases[i].name,
               mediatype_kind_name(p.kind));
        expect(p.head_len >= 16, "%s sniffed only %u header bytes", cases[i].name,
               (unsigned)p.head_len);
        expect(p.head[0] == 'f' && p.head[1] == 'a' && p.head[7] == 'd',
               "%s' head does not start with the magic", cases[i].name);
        mediatype_probe_fini(&p);
    }
}

/* ---------------- T27.3 open reports the geometry of every fixture */

static void t27_3_open_reports_geometry(void)
{
    require_fixture_ff_16bit_ff();
    require_fixture_ff_alpha_ff();
    require_fixture_ff_rgb_ff();
    const Loader* l = ff_handler();
    static const struct { const char* name; int w, h; } cases[] = {
        { "ff_rgb.ff",   40, 30 },
        { "ff_alpha.ff", 20, 16 },
        { "ff_16bit.ff", 8,  8  },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        expect(ff_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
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

/* ---------------- T27.4 a farbfeld picture decodes to its pixels */

static void t27_4_a_farbfeld_picture_decodes(void)
{
    require_fixture_ff_rgb_ff();
    Image im;
    image_init(&im, test_app());
    if (!ff_decode_fixture("ff_rgb.ff", &im)) return;

    expect(im.w == 40 && im.h == 30, "ff_rgb.ff decoded to %dx%d", im.w, im.h);
    expect(!image_has_alpha(&im), "ff_rgb.ff carries alpha it does not have");
    expect_ff_pixels(&im, &FF_RGB, "ff_rgb.ff");
    image_fini(&im);
}

/* ---------------- T27.5 the fourth channel is the alpha channel */

static void t27_5_the_fourth_channel_is_alpha(void)
{
    require_fixture_ff_alpha_ff();
    Image im;
    image_init(&im, test_app());
    if (!ff_decode_fixture("ff_alpha.ff", &im)) return;

    expect(image_has_alpha(&im), "ff_alpha.ff is reported as opaque");
    expect_ff_pixels(&im, &FF_ALPHA, "ff_alpha.ff");

    int r = 0, g = 0, b = 0, a = 0;
    pixel_of(&im, 0, 0, &r, &g, &b, &a);
    expect(a == (int)fixture_alpha_at(FF_ALPHA.seed, 0, 0), "pixel 0,0 has alpha %d", a);
    image_fini(&im);
}

/* ---------------- T27.6 a 16-bit sample becomes sample / 257 */

static void t27_6_16_bit_samples_scale_by_257(void)
{
    require_fixture_ff_16bit_ff();
    Image im;
    image_init(&im, test_app());
    if (!ff_decode_fixture("ff_16bit.ff", &im)) return;

    expect_ff_pixels(&im, &FF_16BIT, "ff_16bit.ff");

    /* At least one channel of the picture is not a multiple of 257, so the
       division truncates instead of rounding. */
    bool truncated = false;
    for (int y = 0; y < im.h && !truncated; ++y) {
        for (int x = 0; x < im.w && !truncated; ++x) {
            for (int ch = 0; ch < 4; ++ch) {
                unsigned int s = fixture_ff_sample(&FF_16BIT, x, y, ch);
                if (s % 257u != 0) truncated = true;
            }
        }
    }
    expect(truncated, "the fixture holds no sample 257 fails to divide exactly");

    expect(image_has_alpha(&im), "ff_16bit.ff is reported as opaque");
    image_fini(&im);
}

/* ---------------- T27.7 a header with no pixels is reported */

static void t27_7_a_header_without_pixels_reports(void)
{
    require_fixture_ff_header_only_ff();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(ff_open("ff_header_only.ff", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "ff_header_only.ff opened as a farbfeld picture");
    expect(strstr(util_last_error(), "farbfeld") != NULL,
           "the error for ff_header_only.ff is \"%s\"", util_last_error());
    expect(strstr(util_last_error(), "ends after 0 of its 4 rows") != NULL,
           "the error for ff_header_only.ff is \"%s\"", util_last_error());
    expect(ctx == NULL, "a header without pixels left a context behind");
}

/* ---------------- T27.8 pixel data cut short says how far it got */

static void t27_8_cut_pixel_data_reports_it(void)
{
    require_fixture_ff_cut_ff();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(ff_open("ff_cut.ff", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "ff_cut.ff opened as a farbfeld picture");
    expect(strstr(util_last_error(), "farbfeld") != NULL,
           "the error for ff_cut.ff is \"%s\"", util_last_error());
    expect(strstr(util_last_error(), "ends after 29 of its 30 rows") != NULL,
           "the error for ff_cut.ff is \"%s\"", util_last_error());
    expect(ctx == NULL, "a cut picture left a context behind");
}

/* ---------------- T27.9 a header declaring no pixels is rejected */

static void t27_9_a_header_of_zero_size_is_rejected(void)
{
    require_fixture_ff_zero_size_ff();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(ff_open("ff_zero_size.ff", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "ff_zero_size.ff opened as a farbfeld picture");
    expect(strstr(util_last_error(), "farbfeld") != NULL,
           "the error for ff_zero_size.ff is \"%s\"", util_last_error());
    expect(strstr(util_last_error(), "0x4") != NULL,
           "the error for ff_zero_size.ff is \"%s\"", util_last_error());
    expect(ctx == NULL, "a zero-sized header left a context behind");
}

/* ---------------- T27.10 bytes that are no header say so */

static void t27_10_not_a_farbfeld_header_says_so(void)
{
    require_fixture_not_ff_ff();
    char* path = fixture_path("not_ff.ff");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "not_ff.ff could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_FF, "not_ff.ff is read as %s",
           mediatype_format_name(p.format));
    expect(!p.from_header, "not_ff.ff's bytes identified it as farbfeld");
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(ff_open("not_ff.ff", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "not_ff.ff opened as a farbfeld picture");
    expect(strstr(util_last_error(), "farbfeld magic") != NULL,
           "the error for not_ff.ff is \"%s\"", util_last_error());
    expect(ctx == NULL, "a foreign file left a context behind");
}

/* ---------------- T27.11 a farbfeld header beats a text extension */

static void t27_11_a_farbfeld_header_beats_the_extension(void)
{
    require_fixture_ff_as_txt_txt();
    char* path = fixture_path("ff_as_txt.txt");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "ff_as_txt.txt could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_FF, "ff_as_txt.txt is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "ff_as_txt.txt was identified by its extension");
    expect(p.kind == KIND_IMAGE, "ff_as_txt.txt is kind %s",
           mediatype_kind_name(p.kind));
    mediatype_probe_fini(&p);

    Image im;
    image_init(&im, test_app());
    if (ff_decode_fixture("ff_as_txt.txt", &im)) {
        expect(im.w == 40 && im.h == 30, "ff_as_txt.txt decoded to %dx%d", im.w, im.h);
        expect_ff_pixels(&im, &FF_RGB, "ff_as_txt.txt");
    }
    image_fini(&im);
}

/* ---------------- T27.12 cancellation stops the reader mid-picture */

static void t27_12_cancellation_stops_the_decode(void)
{
    require_fixture_ff_rgb_ff();
    long long baseline = test_image_live_buffers();

    /* Already cancelled: open does not read a byte. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    CancelCounter done; done.calls = 0; done.stop_at = 1;
    LoadStatus st = ff_open("ff_rgb.ff", true, counter_cancel, &done, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a cancelled open returned %d", (int)st);
    expect(ctx == NULL, "a cancelled open left a context behind");

    /* Cancelled partway through the rows. */
    CancelCounter mid; mid.calls = 0; mid.stop_at = 10;
    ctx = NULL;
    st = ff_open("ff_rgb.ff", true, counter_cancel, &mid, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a decode cut mid-picture returned %d", (int)st);
    expect(mid.calls == 10, "the decode was cut on its %d-th check", mid.calls);
    expect(ctx == NULL, "a cancelled decode left a context behind");
    expect(test_image_live_buffers() == baseline, "the cancelled decode left %d buffers",
           (int)(test_image_live_buffers() - baseline));
}

/* ------------- T27.13 a still is held forever and keeps no next frame */

static void t27_13_a_still_is_held_and_has_no_next(void)
{
    require_fixture_ff_rgb_ff();
    const Loader* l = ff_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (ff_open("ff_rgb.ff", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out; image_init(&out, test_app());
    FrameInfo fi;

    /* Not the last call, streaming on: the context keeps frame 0, the caller
       gets a copy. */
    expect(l->first(ctx, &out, false, &fi, NULL, NULL) == LOAD_OK,
           "the first frame of ff_rgb.ff failed: %s", util_last_error());
    expect(fi.index == 0, "the first frame is numbered %d", fi.index);
    expect(fi.delay_ms == FRAME_DELAY_FOREVER, "a farbfeld still is held %d ms",
           fi.delay_ms);
    expect_ff_pixels(&out, &FF_RGB, "ff_rgb.ff");

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "ff_rgb.ff could not be replayed: %s", util_last_error());
    expect_ff_pixels(&out, &FF_RGB, "the replayed frame");

    expect(l->next == NULL, "a farbfeld still has a frame to walk to");
    expect(l->seek == NULL, "a farbfeld still has frames to seek between");

    image_fini(&out);
    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ---------------- T27.14 a farbfeld picture on screen is a still */

static void t27_14_a_farbfeld_on_screen_is_a_still(Window* win)
{
    require_fixture_ff_alpha_ff();
    Frame* f = test_scene(win, "ff_alpha.ff", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE,
           "ff_alpha.ff is kind %s", mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "a farbfeld still is treated as multi-frame media");

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 20 && h == 16, "ff_alpha.ff reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a farbfeld still");

    test_frame_free(f);
}

const Test phase27_ff_tests[] = {
    UNIT_TEST("T27.1", ".ff is routed to the farbfeld reader",             t27_1_ff_is_routed_to_the_farbfeld_reader),
    UNIT_TEST("T27.2", "the farbfeld magic identifies the picture",        t27_2_the_farbfeld_magic_is_recognised),
    UNIT_TEST("T27.3", "open reports the geometry of every fixture",       t27_3_open_reports_geometry),
    UNIT_TEST("T27.4", "a farbfeld picture decodes to its pixels",         t27_4_a_farbfeld_picture_decodes),
    UNIT_TEST("T27.5", "the fourth channel is the alpha channel",          t27_5_the_fourth_channel_is_alpha),
    UNIT_TEST("T27.6", "a 16-bit sample becomes sample / 257",             t27_6_16_bit_samples_scale_by_257),
    UNIT_TEST("T27.7", "a header with no pixel data is reported",          t27_7_a_header_without_pixels_reports),
    UNIT_TEST("T27.8", "pixel data cut short says how far it got",         t27_8_cut_pixel_data_reports_it),
    UNIT_TEST("T27.9", "a header declaring no pixels is rejected",         t27_9_a_header_of_zero_size_is_rejected),
    UNIT_TEST("T27.10", "bytes that are no farbfeld header say so",        t27_10_not_a_farbfeld_header_says_so),
    UNIT_TEST("T27.11", "a farbfeld header beats a text extension",        t27_11_a_farbfeld_header_beats_the_extension),
    UNIT_TEST("T27.12", "cancellation stops the decode",                   t27_12_cancellation_stops_the_decode),
    UNIT_TEST("T27.13", "a still is held forever and has no next frame",   t27_13_a_still_is_held_and_has_no_next),
    INTEGRATION_TEST("T27.14", "a farbfeld picture shows as a still",      t27_14_a_farbfeld_on_screen_is_a_still),
    TEST_TABLE_END
};
