#include "../definc.h"

#include "test_phase30.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_wbmp.h"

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
   Phase 30 (WBMP): the wbmp reader - routing, the septet header, the bitmap
   bits, row padding, cut and malformed headers, the extension exception,
   cancellation, frame handover, on-screen media.

      wbmp_plain.wbmp        24x16, seed 130.
      wbmp_odd.wbmp          13x7, seed 131: rows end in padding bits.
      wbmp_big.wbmp          200x130, seed 132: both dimensions need two septets.
      wbmp_ext_header.wbmp   16x8, seed 133: a two-septet extended header.
      wbmp_header_only.wbmp  a 4x4 header, no bitmap.
      wbmp_cut.wbmp          20x10 whose bitmap stops after 7 rows.
      wbmp_zero_width.wbmp   a width of 0.
      wbmp_zero_width.bin    the same bytes, no .wbmp name.
      wbmp_six_septets.bin   a width encoded in six septets.
      wbmp_bad_type.wbmp     a type byte of 1 over a well-formed picture.
      not_wbmp.wbmp          eight bytes that are no WBMP.
      wbmp_odd.bin           wbmp_odd.wbmp with an unknown extension.
      wbmp_as_txt.txt        wbmp_odd.wbmp under a text extension.
      wbmp_as_ico.ico        wbmp_odd.wbmp under the .ico extension.
      icon_as_wbmp.wbmp      icon1.ico under the .wbmp extension.
   -------------------------------------------------------------------------- */

/* ------------------------------------------------------------- fixture list */

static const Loader* wbmp_handler(void)
{
    const Loader* l = loader_find_format(FMT_WBMP);
    expect(l && loader_decoder_ready(l), "the wbmp handler is not wired up");
    return l;
}

/* Open a fixture through the wbmp reader. */
static LoadStatus wbmp_open(const char* fixture, bool streaming,
                            CancelCheckFn cancel, void* cookie,
                            LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = wbmp_handler();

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
static bool wbmp_decode_fixture(const char* fixture, Image* out)
{
    const Loader* l = wbmp_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    FrameInfo fi;

    expect(wbmp_open(fixture, true, NULL, NULL, &ctx, &info) == LOAD_OK,
           "%s could not be opened: %s", fixture, util_last_error());
    if (!ctx) return false;

    bool ok = (l->first(ctx, out, true, &fi, NULL, NULL) == LOAD_OK);
    if (!ok) expect(false, "%s produced no frame: %s", fixture, util_last_error());
    l->close(ctx);
    return ok;
}

static void pixel_of(const Image* im, int x, int y, int* r, int* g, int* b, int* a)
{
    size_t i = ((size_t)y * (size_t)im->w + (size_t)x) * 4;
    *b = im->bgra[i];
    *g = im->bgra[i + 1];
    *r = im->bgra[i + 2];
    *a = im->bgra[i + 3];
}

/* Every pixel of a seeded fixture is the black or white its bitmap bit says. */
static void expect_wbmp_pixels(const Image* im, const WbmpSpec* spec, const char* what)
{
    expect(im->w == spec->w && im->h == spec->h, "%s decoded to %dx%d", what, im->w, im->h);

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            int r, g, b, a;
            pixel_of(im, x, y, &r, &g, &b, &a);
            int v = (int)fixture_wbmp_bit(spec, x, y) * 255;

            expect(r == v && g == v && b == v,
                   "%s pixel %d,%d is %d,%d,%d; the bitmap bit says %d",
                   what, x, y, r, g, b, v);
            expect(a == 255, "%s pixel %d,%d has alpha %d", what, x, y, a);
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

/* ---------------- T30.1 .wbmp is routed to the wbmp reader */

static void t30_1_wbmp_is_routed_to_the_reader(void)
{
    const Loader* l = wbmp_handler();
    expect(strcmp(l->name, "wbmp reader") == 0, "the wbmp handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the wbmp handler's kind is %s",
           mediatype_kind_name(l->kind));
    expect(l->open != NULL && l->close != NULL, "the wbmp handler has no open/close");
    expect(l->first != NULL, "the wbmp handler has no first frame");
    expect(l->next == NULL, "the wbmp handler walks frames");
    expect(l->seek == NULL, "the wbmp handler addresses a frame by index");
    expect(l->load == NULL, "the wbmp handler reads no embedded preview");
    expect(l->text == NULL, "the wbmp handler reads text");
    expect(l->raster == NULL, "a wbmp picture is not rasterized on demand");
    expect(!loader_is_text(l), "the wbmp handler is a text handler");
    expect(!loader_is_animated(l), "the wbmp reader reports an animated format");

    expect(mediatype_format_from_extension("a.wbmp") == FMT_WBMP, ".wbmp is not WBMP");
    expect(mediatype_format_from_extension("A.WBMP") == FMT_WBMP,
           ".WBMP (upper case) is not WBMP");
    expect(mediatype_format_from_extension("a.wbm") == FMT_UNKNOWN, ".wbm is a known format");
    expect(mediatype_kind_of_format(FMT_WBMP) == KIND_IMAGE, "WBMP is kind %s",
           mediatype_kind_name(mediatype_kind_of_format(FMT_WBMP)));
    expect(strcmp(mediatype_format_name(FMT_WBMP), "wbmp") == 0,
           "the format name is %s", mediatype_format_name(FMT_WBMP));
}

/* ------------- T30.2 the septet header identifies the picture */

static void t30_2_the_septet_header_is_recognised(void)
{
    require_fixture_wbmp_big_wbmp();
    require_fixture_wbmp_ext_header_wbmp();
    require_fixture_wbmp_odd_bin();
    require_fixture_wbmp_odd_wbmp();
    require_fixture_wbmp_plain_wbmp();
    static const struct { const char* name; int w, h; } cases[] = {
        { "wbmp_plain.wbmp",      24, 16 },
        { "wbmp_odd.wbmp",        13,  7 },
        { "wbmp_big.wbmp",      200, 130 },
        { "wbmp_ext_header.wbmp", 16,  8 },
        { "wbmp_odd.bin",         13,  7 },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        char* path = fixture_path(cases[i].name);
        MediaProbe p;
        expect(test_mediatype_probe_file(path, &p),
               "%s could not be probed: %s", cases[i].name, mediatype_error_text(&p));
        free(path);

        expect(p.format == FMT_WBMP, "%s is read as %s: %s", cases[i].name,
               mediatype_format_name(p.format), mediatype_error_text(&p));
        expect(p.from_header, "%s was identified by its extension", cases[i].name);
        expect(p.kind == KIND_IMAGE, "%s is kind %s", cases[i].name,
               mediatype_kind_name(p.kind));
        expect(!strstr(mediatype_error_text(&p), "truncated"),
               "%s's header was reported truncated: %s", cases[i].name,
               mediatype_error_text(&p));
        mediatype_probe_fini(&p);
    }
}

/* ---------------- T30.3 open reports the geometry of every fixture */

static void t30_3_open_reports_geometry(void)
{
    require_fixture_wbmp_big_wbmp();
    require_fixture_wbmp_ext_header_wbmp();
    require_fixture_wbmp_odd_wbmp();
    require_fixture_wbmp_plain_wbmp();
    static const struct { const char* name; const WbmpSpec* spec; } cases[] = {
        { "wbmp_plain.wbmp",      &WBMP_PLAIN },
        { "wbmp_odd.wbmp",        &WBMP_ODD },
        { "wbmp_big.wbmp",        &WBMP_BIG },
        { "wbmp_ext_header.wbmp", &WBMP_EXT },
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        expect(wbmp_open(cases[i].name, true, NULL, NULL, &ctx, &info) == LOAD_OK,
               "%s could not be opened: %s", cases[i].name, util_last_error());
        if (!ctx) continue;

        const WbmpSpec* spec = cases[i].spec;
        expect(info.width == spec->w && info.height == spec->h,
               "%s reports %dx%d, the header says %dx%d", cases[i].name,
               info.width, info.height, spec->w, spec->h);
        expect(info.frames == 1, "%s reports %d frames", cases[i].name, info.frames);
        expect(info.loops == 1, "%s loops %d times", cases[i].name, info.loops);
        expect(info.can_seek, "%s cannot be seeked", cases[i].name);
        wbmp_handler()->close(ctx);
    }
}

/* ---------------- T30.4 a picture decodes to black and white */

static void t30_4_a_picture_decodes_to_black_and_white(void)
{
    require_fixture_wbmp_plain_wbmp();
    Image im;
    image_init(&im, test_app());
    if (wbmp_decode_fixture("wbmp_plain.wbmp", &im)) {
        expect_wbmp_pixels(&im, &WBMP_PLAIN, "wbmp_plain.wbmp");
        expect(!image_has_alpha(&im), "a wbmp picture carries alpha");
    }
    image_fini(&im);
}

/* ------------------- T30.5 a row ends in padding bits, not pixels */

static void t30_5_a_row_ends_in_padding_bits(void)
{
    require_fixture_wbmp_odd_wbmp();
    Image im;
    image_init(&im, test_app());
    if (wbmp_decode_fixture("wbmp_odd.wbmp", &im)) {
        expect_wbmp_pixels(&im, &WBMP_ODD, "wbmp_odd.wbmp");

        /* The 13 bits of a row live in two bytes: the last three are padding,
           so the picture still has 13 pixels and no more. */
        expect(im.w == 13, "wbmp_odd.wbmp has %d columns", im.w);
        expect(image_byte_count(&im) == (size_t)13 * 7 * 4,
               "wbmp_odd.wbmp holds %u pixels",
               (unsigned)(image_byte_count(&im) / 4));
    }
    image_fini(&im);
}

/* ---------------- T30.6 dimensions of several septets are read */

static void t30_6_multi_septet_dimensions_are_read(void)
{
    require_fixture_wbmp_big_wbmp();
    require_fixture_wbmp_ext_header_wbmp();
    Image im;
    image_init(&im, test_app());
    if (wbmp_decode_fixture("wbmp_big.wbmp", &im))
        expect_wbmp_pixels(&im, &WBMP_BIG, "wbmp_big.wbmp");
    image_fini(&im);

    /* A two-septet extended header is skipped; the picture still decodes. */
    image_init(&im, test_app());
    if (wbmp_decode_fixture("wbmp_ext_header.wbmp", &im))
        expect_wbmp_pixels(&im, &WBMP_EXT, "wbmp_ext_header.wbmp");
    image_fini(&im);
}

/* ---------------- T30.7 a bitmap that never starts is reported */

static void t30_7_a_bitmap_that_never_starts_reports(void)
{
    require_fixture_wbmp_header_only_wbmp();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(wbmp_open("wbmp_header_only.wbmp", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "wbmp_header_only.wbmp opened as a picture");
    expect(strstr(util_last_error(), "wbmp") != NULL,
           "the error for wbmp_header_only.wbmp is \"%s\"", util_last_error());
    expect(ctx == NULL, "a header-only file left a context behind");
}

/* ---------------- T30.8 a bitmap cut mid-file is reported */

static void t30_8_a_cut_bitmap_reports(void)
{
    require_fixture_wbmp_cut_wbmp();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(wbmp_open("wbmp_cut.wbmp", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "wbmp_cut.wbmp opened as a picture");
    expect(strstr(util_last_error(), "7 of its 10 rows") != NULL,
           "the error for wbmp_cut.wbmp is \"%s\"", util_last_error());
    expect(ctx == NULL, "a cut bitmap left a context behind");
}

/* ---------------- T30.9 a bad header says what is wrong with it */

static void t30_9_a_bad_header_reports(void)
{
    require_fixture_wbmp_bad_type_wbmp();
    require_fixture_wbmp_six_septets_bin();
    require_fixture_wbmp_zero_width_bin();
    require_fixture_wbmp_zero_width_wbmp();
    LoaderCtx* ctx = NULL;
    LoaderInfo info;

    /* A width of 0: the .wbmp name identifies the file, the reader refuses it. */
    expect(wbmp_open("wbmp_zero_width.wbmp", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "wbmp_zero_width.wbmp opened as a picture");
    expect(strstr(util_last_error(), "width has a leading zero septet") != NULL,
           "the error for wbmp_zero_width.wbmp is \"%s\"", util_last_error());
    expect(ctx == NULL, "a zero-size header left a context behind");

    /* A type byte other than 0. */
    expect(wbmp_open("wbmp_bad_type.wbmp", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "wbmp_bad_type.wbmp opened as a picture");
    expect(strstr(util_last_error(), "type byte is 1") != NULL,
           "the error for wbmp_bad_type.wbmp is \"%s\"", util_last_error());
    expect(ctx == NULL, "a bad type byte left a context behind");

    char* path = fixture_path("wbmp_zero_width.bin");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "wbmp_zero_width.bin could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format != FMT_WBMP, "wbmp_zero_width.bin is read as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    path = fixture_path("wbmp_six_septets.bin");
    expect(test_mediatype_probe_file(path, &p),
           "wbmp_six_septets.bin could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format != FMT_WBMP, "wbmp_six_septets.bin is read as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);
}

/* ---------------- T30.10 bytes named .wbmp that are none */

static void t30_10_not_a_wbmp_says_so(void)
{
    require_fixture_not_wbmp_wbmp();
    char* path = fixture_path("not_wbmp.wbmp");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "not_wbmp.wbmp could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_WBMP, "not_wbmp.wbmp is read as %s",
           mediatype_format_name(p.format));
    expect(!p.from_header, "not_wbmp.wbmp's bytes identified it as WBMP");
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(wbmp_open("not_wbmp.wbmp", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "not_wbmp.wbmp opened as a picture");
    expect(strstr(util_last_error(), "wbmp") != NULL,
           "the error for not_wbmp.wbmp is \"%s\"", util_last_error());
    expect(ctx == NULL, "a foreign file left a context behind");
}

/* ---------------- T30.11 the .wbmp name beats another header */

static void t30_11_the_wbmp_name_beats_another_header(void)
{
    require_fixture_icon_as_wbmp_wbmp();
    require_fixture_wbmp_as_ico_ico();
    char* path = fixture_path("icon_as_wbmp.wbmp");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "icon_as_wbmp.wbmp could not be probe: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_WBMP, "icon_as_wbmp.wbmp is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "icon_as_wbmp.wbmp was identified by its extension");
    mediatype_probe_fini(&p);

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    expect(wbmp_open("icon_as_wbmp.wbmp", true, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "icon_as_wbmp.wbmp opened as a picture");
    expect(strstr(util_last_error(), "wbmp") != NULL,
           "the error for icon_as_wbmp.wbmp is \"%s\"", util_last_error());
    expect(ctx == NULL, "an icon under a wbmp name left a context behind");

    /* WBMP bytes whose name belongs to another format: the structure decides. */
    path = fixture_path("wbmp_as_ico.ico");
    expect(test_mediatype_probe_file(path, &p),
           "wbmp_as_ico.ico could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_WBMP, "wbmp_as_ico.ico is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "wbmp_as_ico.ico was identified by its extension");
    mediatype_probe_fini(&p);
}

/* ---------------- T30.12 WBMP bytes beat a text extension */

static void t30_12_wbmp_bytes_beat_a_text_extension(void)
{
    require_fixture_wbmp_as_txt_txt();
    char* path = fixture_path("wbmp_as_txt.txt");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p),
           "wbmp_as_txt.txt could not be probed: %s", mediatype_error_text(&p));
    free(path);
    expect(p.format == FMT_WBMP, "wbmp_as_txt.txt is read as %s",
           mediatype_format_name(p.format));
    expect(p.from_header, "wbmp_as_txt.txt was identified by its extension");
    expect(p.kind == KIND_IMAGE, "wbmp_as_txt.txt is kind %s",
           mediatype_kind_name(p.kind));
    mediatype_probe_fini(&p);

    Image im;
    image_init(&im, test_app());
    if (wbmp_decode_fixture("wbmp_as_txt.txt", &im))
        expect_wbmp_pixels(&im, &WBMP_ODD, "wbmp_as_txt.txt");
    image_fini(&im);
}

/* ---------------- T30.13 cancellation stops the decode */

static void t30_13_cancellation_stops_the_decode(void)
{
    require_fixture_wbmp_big_wbmp();
    require_fixture_wbmp_plain_wbmp();
    long long baseline = test_image_live_buffers();

    /* Already cancelled: open reads no header. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    CancelCounter done; done.calls = 0; done.stop_at = 1;
    LoadStatus st = wbmp_open("wbmp_plain.wbmp", true, counter_cancel, &done, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a decode cancelled at the start returned %d", (int)st);
    expect(done.calls == 1, "a decode cancelled at the start checked %d times", done.calls);
    expect(ctx == NULL, "a decode cancelled at the start left a context behind");

    /* Cancelled while the bitmap is being read: the header costs one check, the
       first row the second. */
    done.calls = 0; done.stop_at = 2;
    st = wbmp_open("wbmp_plain.wbmp", true, counter_cancel, &done, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a decode cut mid-bitmap returned %d", (int)st);
    expect(done.calls == 2, "the bitmap read was cut on its %d-th check", done.calls);
    expect(ctx == NULL, "a cancelled read left a context behind");

    /* Cancelled before the first frame is handed over. */
    if (wbmp_open("wbmp_big.wbmp", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;
    done.calls = 0; done.stop_at = 1;
    Image out; image_init(&out, test_app());
    FrameInfo fi;
    expect(wbmp_handler()->first(ctx, &out, true, &fi, counter_cancel, &done) == LOAD_CANCELLED,
           "the frame handover ignored the cancellation");
    expect(done.calls == 1, "the frame handover stopped after %d checks", done.calls);
    image_fini(&out);
    wbmp_handler()->close(ctx);

    expect(test_image_live_buffers() == baseline, "the cancelled decodes left %d buffers",
           (int)(test_image_live_buffers() - baseline));
}

/* ---------- T30.14 a still is held forever and keeps no next frame */

static void t30_14_a_still_is_held_and_has_no_next(void)
{
    require_fixture_wbmp_plain_wbmp();
    const Loader* l = wbmp_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    if (wbmp_open("wbmp_plain.wbmp", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out; image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, false, &fi, NULL, NULL) == LOAD_OK,
           "the first frame of wbmp_plain.wbmp failed: %s", util_last_error());
    expect(fi.index == 0, "the first frame is numbered %d", fi.index);
    expect(fi.delay_ms == FRAME_DELAY_FOREVER, "a wbmp still is held %d ms", fi.delay_ms);
    expect_wbmp_pixels(&out, &WBMP_PLAIN, "wbmp_plain.wbmp");

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "wbmp_plain.wbmp could not be replayed: %s", util_last_error());
    expect_wbmp_pixels(&out, &WBMP_PLAIN, "the replayed frame");

    expect(l->next == NULL, "a still wbmp has a next-frame walker");

    image_fini(&out);
    l->close(ctx);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ---------------- T30.15 a wbmp on screen is a still image */

static void t30_15_a_wbmp_on_screen_is_a_still(Window* win)
{
    require_fixture_wbmp_plain_wbmp();
    Frame* f = test_scene(win, "wbmp_plain.wbmp", 400, 300);
    Media* item = render_media(window_render(win));

    expect(media_kind(item) == KIND_IMAGE,
           "wbmp_plain.wbmp is kind %s", mediatype_kind_name(media_kind(item)));
    expect(!media_is_animated(item), "a wbmp picture is treated as multi-frame media");
    expect(test_media_format(item) == FMT_WBMP, "wbmp_plain.wbmp is read as %s",
           mediatype_format_name(test_media_format(item)));

    int w = 0, h = 0;
    media_natural_size(item, &w, &h);
    expect(w == 24 && h == 16, "wbmp_plain.wbmp reports a natural size of %dx%d", w, h);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a wbmp still");

    test_frame_free(f);
}

const Test phase30_wbmp_tests[] = {
    UNIT_TEST("T30.1",  ".wbmp is routed to the wbmp reader",          t30_1_wbmp_is_routed_to_the_reader),
    UNIT_TEST("T30.2",  "the septet header identifies the picture",    t30_2_the_septet_header_is_recognised),
    UNIT_TEST("T30.3",  "open reports the geometry of every fixture",  t30_3_open_reports_geometry),
    UNIT_TEST("T30.4",  "a picture decodes to black and white",        t30_4_a_picture_decodes_to_black_and_white),
    UNIT_TEST("T30.5",  "a row ends in padding bits, not pixels",      t30_5_a_row_ends_in_padding_bits),
    UNIT_TEST("T30.6",  "dimensions of several septets are read",      t30_6_multi_septet_dimensions_are_read),
    UNIT_TEST("T30.7",  "a bitmap that never starts is reported",      t30_7_a_bitmap_that_never_starts_reports),
    UNIT_TEST("T30.8",  "a bitmap cut mid-file is reported",           t30_8_a_cut_bitmap_reports),
    UNIT_TEST("T30.9",  "a bad header says what is wrong with it",     t30_9_a_bad_header_reports),
    UNIT_TEST("T30.10", "bytes named .wbmp that are none",            t30_10_not_a_wbmp_says_so),
    UNIT_TEST("T30.11", "the .wbmp name beats another header",         t30_11_the_wbmp_name_beats_another_header),
    UNIT_TEST("T30.12", "wbmp bytes beat a text extension",            t30_12_wbmp_bytes_beat_a_text_extension),
    UNIT_TEST("T30.13", "cancellation stops the decode",               t30_13_cancellation_stops_the_decode),
    UNIT_TEST("T30.14", "a still is held forever and has no next frame", t30_14_a_still_is_held_and_has_no_next),
    INTEGRATION_TEST("T30.15", "a wbmp on screen is a still",          t30_15_a_wbmp_on_screen_is_a_still),
    TEST_TABLE_END
};
