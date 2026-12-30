#include "../definc.h"
//
#include "test_phase20_raw.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_raw.h"

#include <stdio.h>
#include <string.h>

#include "../loader.h"
#include "../mediatype.h"
#include "../image.h"
#include "../stream.h"
#include "../util.h"
#include "../media.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../window.h"

/* Phase 20 (camera raw): the LibRaw handler's routing, geometry, banded raw
 * plane, embedded preview, cancellation and failure reports. */

/* ---------------------------------------------------------------- helpers */

static const Loader* raw_handler(void)
{
    const Loader* l = loader_find_format(FMT_RAW);
    expect(l && loader_decoder_ready(l), "the libraw handler is not wired up");
    return l;
}

/* Open a fixture through the libraw handler. */
static LoadStatus raw_open(const char* fixture, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = raw_handler();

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
    source_close(&src);   /* adopted by the context, or left here */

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

/* A thumbnail sink that keeps a copy of the pixels it is handed. */
typedef struct ThumbCatch {
    int           count;
    int           w, h;
    unsigned char* px;   /* [0..1] [owned] w*h*4 bytes */
} ThumbCatch;

static void thumb_catch(void* cookie, Image* thumb)
{
    ThumbCatch* t = (ThumbCatch*)cookie;
    app_assert(t != NULL);
    t->count++;
    t->w = thumb->w;
    t->h = thumb->h;
    size_t bytes = (size_t)thumb->w * (size_t)thumb->h * 4;
    t->px = (unsigned char*)malloc(bytes);
    if (t->px) memcpy(t->px, thumb->bgra, bytes);
    image_fini(thumb);   /* the sink owns the buffer */
}

/* ------------------------------------------------- T20.1 raw is routed to libraw */

static void t20_1_camera_raw_is_routed_to_libraw(void)
{
    require_fixture_raw_bands_dng();
    const Loader* l = loader_find_format(FMT_RAW);
    expect(l != NULL, "no handler is registered for camera raw");
    if (!l) return;

    expect(strcmp(l->name, "libraw") == 0, "the raw handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the raw handler is kind %s", mediatype_kind_name(l->kind));
    expect(loader_decoder_ready(l), "the libraw handler is not ready");
    expect(!loader_is_animated(l), "a raw file has a frame walk");
    expect(!loader_is_text(l), "libraw is a text handler");
    expect(l->raster == NULL, "libraw rasterizes a bitmap");
    expect(l->load != NULL, "libraw cannot read an embedded preview");
    expect(l->first != NULL, "libraw has no first frame");

    expect(mediatype_format_from_extension("shot.dng") == FMT_RAW,
           "the extension table does not know 'dng'");
    expect(mediatype_format_from_extension("shot.nef") == FMT_RAW,
           "the extension table does not know 'nef'");

    /* A DNG is a TIFF container: the header settles it as TIFF and the TIFF
     * decoder hands the pages LibRaw decodes to the raw handler. */
    MediaProbe probe;
    char* path = fixture_path("raw_bands.dng");
    expect(test_mediatype_probe_file(path, &probe),
           "the raw fixture is not identified");
    free(path);
    expect(probe.format == FMT_TIFF, "raw_bands.dng is read as %s",
           mediatype_format_name(probe.format));
    expect(probe.kind == KIND_IMAGE, "raw_bands.dng is kind %s",
           mediatype_kind_name(probe.kind));
    mediatype_probe_fini(&probe);
}

/* ---------------------------------------------------- T20.2 the header geometry */

static void t20_2_a_raw_file_open_with_its_geometry(void)
{
    require_fixture_raw_bands_dng();
    require_fixture_raw_plain_dng();
    static const struct { const char* name; int w, h; } cases[] = {
        { "raw_bands.dng", 64, 48 },
        { "raw_plain.dng", 32, 24 },
    };

    for (size_t i = 0; i < countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        LoadStatus st = raw_open(cases[i].name, true, NULL, NULL, &ctx, &info);
        expect(st == LOAD_OK, "opening %s failed: %s", cases[i].name, util_last_error());
        if (st != LOAD_OK) continue;

        expect(info.width  == cases[i].w, "%s reports a %d wide image; the fixture is %d",
               cases[i].name, info.width, cases[i].w);
        expect(info.height == cases[i].h, "%s reports a %d high image; the fixture is %d",
               cases[i].name, info.height, cases[i].h);
        expect(info.frames == 1, "%s reports %d frames", cases[i].name, info.frames);
        expect(info.loops  == 1, "%s reports %d plays", cases[i].name, info.loops);
        expect(!info.can_seek, "%s is addressable by frame index", cases[i].name);

        const Loader* l = raw_handler();
        Image out;
        image_init(&out, test_app());
        FrameInfo fi;
        memset(&fi, 0, sizeof(fi));

        expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
               "the first frame of %s failed: %s", cases[i].name, util_last_error());
        expect(image_is_valid(&out), "%s produced no pixels", cases[i].name);
        expect(out.w == cases[i].w && out.h == cases[i].h,
               "%s decoded to %dx%d", cases[i].name, out.w, out.h);
        expect(!image_has_alpha(&out), "a decoded raw file reports an alpha channel");
        expect(fi.index == 0 && fi.delay_ms == 0,
               "frame 0 of %s is index %d with a %d ms delay", cases[i].name, fi.index, fi.delay_ms);

        image_fini(&out);
        l->close(ctx);
    }
}

/* ------------------------------------------------ T20.3 the raw plane is decoded */

static void t20_3_each_band_of_the_raw_plane_is_one_colour(void)
{
    require_fixture_raw_bands_dng();
    const int w = 64, h = 48, bands = 4;
    const Loader* l = raw_handler();

    LoaderCtx* ctx;
    LoaderInfo info;
    LoadStatus st = raw_open("raw_bands.dng", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_OK, "opening raw_bands.dng failed: %s", util_last_error());
    if (st != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "raw_bands.dng failed: %s", util_last_error());

    pixel_bgra band_px[8];
    memset(band_px, 0, sizeof(band_px));
    for (int b = 0; b < bands; ++b) {
        int x = w / 2, y = b * (h / bands) + (h / bands) / 2;
        if (x >= out.w || y >= out.h) {
            expect(false, "band %d has no pixel (%d,%d)", b, x, y);
            continue;
        }
        band_px[b] = test_image_px(&out, x, y);
    }

    for (int b = 0; b < bands; ++b) {
        int y0 = b * (h / bands), y1 = (b + 1) * (h / bands) - 1;
        if (y0 >= out.h) continue;
        if (y1 >= out.h) y1 = out.h - 1;
        expect_image_close(&out, 0, y0, out.w - 1, y1, band_px[b], 0,
                           "band %d of raw_bands.dng is not its flat colour", b);
    }

    /* Band values rise with the raw samples, so the decoded bands do too. */
    for (int b = 1; b < bands; ++b) {
        bool rise = pixel_bgra_getr(band_px[b]) > pixel_bgra_getr(band_px[b - 1]) &&
                    pixel_bgra_getg(band_px[b]) > pixel_bgra_getg(band_px[b - 1]) &&
                    pixel_bgra_getb(band_px[b]) > pixel_bgra_getb(band_px[b - 1]);
        if (!rise) {
            expect(false, "band %d is not brighter than band %d: (%d,%d,%d) against (%d,%d,%d)",
                   b, b - 1,
                   pixel_bgra_getr(band_px[b]), pixel_bgra_getg(band_px[b]),
                   pixel_bgra_getb(band_px[b]),
                   pixel_bgra_getr(band_px[b - 1]), pixel_bgra_getg(band_px[b - 1]),
                   pixel_bgra_getb(band_px[b - 1]));
            Frame f = test_frame_view(out.bgra, out.w, out.h);
            test_failure_image(&f, 0, 0, out.w - 1, out.h - 1, w / 2,
                               b * (h / bands) + (h / bands) / 2);
        }
    }

    /* Not a flat fill: the decoded plane has more than one distinct colour. */
    expect(band_px[0] != band_px[bands - 1], "every band decoded to the same colour");
    if (test_failure_count()) {
        Frame f = test_frame_view(out.bgra, out.w, out.h);
        test_failure_image(&f, 0, 0, out.w - 1, out.h - 1, 0, 0);
    }

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------------- T20.4 the embedded preview */

static void t20_4_a_bitmap_preview_is_shown_as_a_thumbnail(void)
{
    require_fixture_raw_bands_dng();
    const Loader* l = raw_handler();

    LoaderCtx* ctx;
    LoaderInfo info;
    LoadStatus st = raw_open("raw_bands.dng", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_OK, "opening raw_bands.dng failed: %s", util_last_error());
    if (st != LOAD_OK) return;

    ThumbCatch catch_;
    memset(&catch_, 0, sizeof(catch_));

    expect(l->load(ctx, thumb_catch, &catch_, NULL, NULL) == LOAD_OK,
           "reading the preview of raw_bands.dng failed: %s", util_last_error());
    expect(catch_.count == 1, "the preview of raw_bands.dng arrived %d times", catch_.count);
    expect(catch_.w == 16 && catch_.h == 12, "the preview is %dx%d; the fixture is 16x12",
           catch_.w, catch_.h);

    if (catch_.px) {
        pixel_bgra* got  = (pixel_bgra*)malloc((size_t)catch_.w * (size_t)catch_.h * sizeof(pixel_bgra));
        pixel_bgra* want = (pixel_bgra*)malloc((size_t)catch_.w * (size_t)catch_.h * sizeof(pixel_bgra));
        if (!got || !want) {
            expect(false, "out of memory for the preview comparison");
        } else {
            for (int y = 0; y < catch_.h; ++y) {
                for (int x = 0; x < catch_.w; ++x) {
                    const unsigned char* p = catch_.px + ((size_t)y * (size_t)catch_.w + (size_t)x) * 4;
                    got[(size_t)y * (size_t)catch_.w + (size_t)x]  = pixel_bgra_rd(p);
                    want[(size_t)y * (size_t)catch_.w + (size_t)x] = fixture_expected_pixel(301, x, y);
                }
            }
            Frame f = test_frame_view(got, catch_.w, catch_.h);
            Frame e = test_frame_view(want, catch_.w, catch_.h);
            expect_region_like(&f, 0, 0, catch_.w - 1, catch_.h - 1, &e, 0, 0, 0,
                               "the preview of raw_bands.dng is not the fixture's picture");
        }
        free(got);
        free(want);
    }

    free(catch_.px);
    l->close(ctx);
}

static void t20_5_a_raw_file_without_a_preview_has_no_thumbnail(void)
{
    require_fixture_raw_plain_dng();
    const Loader* l = raw_handler();

    LoaderCtx* ctx;
    LoaderInfo info;
    LoadStatus st = raw_open("raw_plain.dng", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_OK, "opening raw_plain.dng failed: %s", util_last_error());
    if (st != LOAD_OK) return;

    ThumbCatch catch_;
    memset(&catch_, 0, sizeof(catch_));

    expect(l->load(ctx, thumb_catch, &catch_, NULL, NULL) == LOAD_OK,
           "reading the preview of raw_plain.dng failed: %s", util_last_error());
    expect(catch_.count == 0, "raw_plain.dng delivered %d previews", catch_.count);

    free(catch_.px);
    l->close(ctx);
}

/* --------------------------------------------------- T20.6 cancellation stops it */

static void t20_6_cancellation_stops_the_decode(void)
{
    require_fixture_raw_bands_dng();
    const Loader* l = raw_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    LoadStatus st;

    /* Cancelled before anything is read. */
    CancelProbe before = { 0, 1 };
    st = raw_open("raw_bands.dng", true, cancel_after, &before, &ctx, &info);
    expect(st == LOAD_CANCELLED, "open with the cancel flag set returned %d", (int)st);

    /* Cancelled while the file is being read into memory. */
    CancelProbe during = { 0, 2 };
    st = raw_open("raw_bands.dng", true, cancel_after, &during, &ctx, &info);
    expect(st == LOAD_CANCELLED, "reading with the cancel flag set returned %d", (int)st);

    /* Cancelled inside the library: the predicate answers LibRaw's progress
     * callback, so the postprocessing stops mid-decode. */
    st = raw_open("raw_bands.dng", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_OK, "opening raw_bands.dng failed: %s", util_last_error());
    if (st != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    CancelProbe unpack = { 0, 1 };
    st = l->first(ctx, &out, true, &fi, cancel_after, &unpack);
    expect(st == LOAD_CANCELLED, "first() with the cancel flag set returned %d", (int)st);
    expect(!image_is_valid(&out), "a cancelled raw decode produced pixels");

    CancelProbe preview = { 0, 1 };
    st = l->load(ctx, NULL, NULL, cancel_after, &preview);
    expect(st == LOAD_CANCELLED, "load() with the cancel flag set returned %d", (int)st);

    image_fini(&out);
    l->close(ctx);

    /* A fresh context decodes normally. */
    Image frame;
    image_init(&frame, test_app());
    st = raw_open("raw_bands.dng", true, NULL, NULL, &ctx, &info);
    if (st != LOAD_OK) return;
    st = l->first(ctx, &frame, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the uncancelled decode of raw_bands.dng failed: %s", util_last_error());
    expect(image_is_valid(&frame), "the uncancelled decode of raw_bands.dng produced no pixels");
    image_fini(&frame);
    l->close(ctx);
}

/* --------------------------------------------- T20.7 a cut short raw file fails */

static void t20_7_a_truncated_raw_file_reports_why(void)
{
    require_fixture_raw_short_dng();
    const Loader* l = raw_handler();

    LoaderCtx* ctx;
    LoaderInfo info;
    LoadStatus st = raw_open("raw_short.dng", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_OK, "the header of a truncated raw file could not be read: %s",
           util_last_error());
    if (st != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_ERROR, "the missing raw plane decoded with status %d", (int)st);
    expect(util_last_error() != NULL && util_last_error()[0] != '\0',
           "the failure carries no message");
    expect(!image_is_valid(&out), "a truncated raw file produced pixels");

    image_fini(&out);
    l->close(ctx);
}

/* --------------------------------------------- T20.8 frame 0 handover bookkeeping */

static void t20_8_non_streaming_hands_frame_zero_to_the_caller(void)
{
    require_fixture_raw_bands_dng();
    const Loader* l = raw_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx;
    LoaderInfo info;
    LoadStatus st = raw_open("raw_bands.dng", false, NULL, NULL, &ctx, &info);
    expect(st == LOAD_OK, "opening raw_bands.dng failed: %s", util_last_error());
    if (st != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, false, &fi, NULL, NULL) == LOAD_OK,
           "first() failed: %s", util_last_error());
    expect(test_image_live_buffers() == baseline + 1,
           "a cached raw decode holds %d pixel buffers; only the caller's should remain",
           (int)(test_image_live_buffers() - baseline));

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1, "close() left %d extra buffers",
           (int)(test_image_live_buffers() - baseline));
    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ------------------------------------------------- T20.9 the window shows a raw */

static void t20_9_a_raw_file_shows_in_the_window(Window* win)
{
    require_fixture_raw_bands_dng();
    Frame* f = test_scene(win, "raw_bands.dng", 400, 300);
    Media* m = render_media(window_render(win));

    expect(media_can_display(m), "raw_bands.dng did not load: %s", media_error_text(m));
    expect(media_kind(m) == KIND_IMAGE, "raw_bands.dng is kind %s",
           mediatype_kind_name(media_kind(m)));
    expect(!media_is_animated(m), "a raw file is treated as animated");

    int w = 0, h = 0;
    media_natural_size(m, &w, &h);
    expect(w == 64 && h == 48, "the window sees raw_bands.dng as %dx%d", w, h);
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a raw file");
    test_frame_free(f);
}

const Test phase20_raw_tests[] = {
    UNIT_TEST("T20.1", "camera raw is routed to the libraw handler",   t20_1_camera_raw_is_routed_to_libraw),
    UNIT_TEST("T20.2", "a raw file opens with the header geometry",    t20_2_a_raw_file_open_with_its_geometry),
    UNIT_TEST("T20.3", "each band of the raw plane decodes to a colour", t20_3_each_band_of_the_raw_plane_is_one_colour),
    UNIT_TEST("T20.4", "an embedded bitmap preview becomes a thumbnail", t20_4_a_bitmap_preview_is_shown_as_a_thumbnail),
    UNIT_TEST("T20.5", "a raw file without a preview has no thumbnail", t20_5_a_raw_file_without_a_preview_has_no_thumbnail),
    UNIT_TEST("T20.6", "cancellation stops open, load and first",      t20_6_cancellation_stops_the_decode),
    UNIT_TEST("T20.7", "a truncated raw file reports why it failed",   t20_7_a_truncated_raw_file_reports_why),
    UNIT_TEST("T20.8", "non-streaming hands frame 0 to the caller",    t20_8_non_streaming_hands_frame_zero_to_the_caller),
    INTEGRATION_TEST("T20.9", "a raw file shows as a still image",     t20_9_a_raw_file_shows_in_the_window),
    TEST_TABLE_END
};
