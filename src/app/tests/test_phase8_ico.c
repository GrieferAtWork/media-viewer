#include "../application_windows.h"
#include "../definc.h"
//

#include "test_phase8_anim.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_ico.h"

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
#include "../ui_menu.h"
#include "../util.h"
#include "../window.h"

/* --------------------------------------------------------------------------
   Phase 8 (icon): the .ico handler.

   icon3.ico: three entries - 16x16 at 32 bits with an AND mask (seed 1),
   8x8 at 24 bits with an AND mask (seed 2), 32x32 at 16 bits without one
   (seed 3). icon1.ico is a single 24x24 entry; iconpng.ico holds two PNG
   entries; icon256.ico has a directory size of 0, which is 256.
   -------------------------------------------------------------------------- */

static const unsigned int kSeed32 = 1;
static const unsigned int kSeed24 = 2;
static const unsigned int kSeed16 = 3;
static const unsigned int kSeedPngA = 5;
static const unsigned int kSeedPngB = 6;
static const unsigned int kSeed256 = 7;

/* ---------------------------------------------------------------- helpers */

static const Loader* ico_handler(void)
{
    const Loader* l = loader_find_format(FMT_ICO);
    expect(l && loader_decoder_ready(l), "the icon handler is not wired up");
    return l;
}

static LoadStatus ico_open(const char* fixture, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = ico_handler();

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

/* The pixel (x,y) of an entry whose seed, bit depth and mask are known. */
static void expect_ico_pixel(const Image* im, int x, int y,
                             unsigned int seed, int bpp, bool mask, const char* what)
{
    expect(image_is_valid(im) && x >= 0 && y >= 0 && x < im->w && y < im->h,
           "%s has no pixel (%d,%d)", what, x, y);

    pixel_bgra got  = test_image_px(im, x, y);
    pixel_bgra want = fixture_ico_pixel(seed, x, y, bpp, mask);
    expect(got == want,
           "%s pixel (%d,%d) is %d,%d,%d,%d; the entry holds %d,%d,%d,%d",
           what, x, y,
           pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got), pixel_bgra_geta(got),
           pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want), pixel_bgra_geta(want));
}

/* Every pixel of the frame matches its entry. */
static void expect_ico_flat(const Image* im, unsigned int seed, int bpp, bool mask,
                            const char* what)
{
    if (!image_is_valid(im)) { expect(false, "%s carries no pixels", what); return; }

    for (int y = 0; y < im->h && test_failure_count() <= 8; ++y)
        for (int x = 0; x < im->w; ++x)
            expect_ico_pixel(im, x, y, seed, bpp, mask, what);
}

static int capture_difference(Window* win, const Frame* a, const Frame* b)
{
    MediaRect r = test_display_rect(win);
    int diff = 0;
    for (int y = r.y0; y < r.y1; ++y) {
        for (int x = r.x0; x < r.x1; ++x) {
            pixel_bgra pa = test_frame_px(a, x, y);
            pixel_bgra pb = test_frame_px(b, x, y);
            if (pixel_bgra_getr(pa) != pixel_bgra_getr(pb) ||
                pixel_bgra_getg(pa) != pixel_bgra_getg(pb) ||
                pixel_bgra_getb(pa) != pixel_bgra_getb(pb)) ++diff;
        }
    }
    return diff;
}

typedef struct CancelProbe { int calls; int stop_after; } CancelProbe;

static bool cancel_after(void* cookie)
{
    CancelProbe* p = (CancelProbe*)cookie;
    return p && ++p->calls >= p->stop_after;
}

static int icon_menu_index(Window* win, Command cmd)
{
    int parent = -1, index = 0;
    return test_ui_menu_find(window_menu(win), cmd, &parent, &index) ? index : -1;
}

/* -------------------------------------- T8.60 the directory's geometry */

static void t8_60_directory_geometry(void)
{
    require_fixture_icon1_ico();
    require_fixture_icon256_ico();
    require_fixture_icon3_ico();
    require_fixture_iconpng_ico();
    static const struct { const char* name; int w, h, frames; } cases[] = {
        { "icon3.ico",   32, 32, 3 },
        { "icon1.ico",   24, 24, 1 },
        { "iconpng.ico", 20, 20, 2 },
        { "icon256.ico", 256, 256, 1 }
    };

    const Loader* l = ico_handler();
    for (size_t i = 0; i < countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        LoadStatus st = ico_open(cases[i].name, true, NULL, NULL, &ctx, &info);

        expect(st == LOAD_OK, "opening %s failed: %s", cases[i].name, util_last_error());
        if (st == LOAD_OK) {
            expect(info.width  == cases[i].w,     "%s reports a %d wide icon; the directory has %d",
                   cases[i].name, info.width, cases[i].w);
            expect(info.height == cases[i].h,     "%s reports a %d high icon; the directory has %d",
                   cases[i].name, info.height, cases[i].h);
            expect(info.frames == cases[i].frames, "%s reports %d frames; the directory has %d",
                   cases[i].name, info.frames, cases[i].frames);
            expect(info.loops == 1,               "%s reports %d loops", cases[i].name, info.loops);
            expect(info.can_seek,                "%s is not seekable", cases[i].name);
            l->close(ctx);
        }
    }
}

/* ------------------------------------ T8.61 entries in order, held forever */

static void t8_61_frames_in_order_held_forever(void)
{
    require_fixture_icon3_ico();
    const Loader* l = ico_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (ico_open("icon3.ico", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the first entry of icon3.ico failed: %s", util_last_error());

    for (int i = 0; i < 3 && st == LOAD_OK; ++i) {
        expect(fi.index == i, "entry %d is reported as index %d", i, fi.index);
        expect(fi.delay_ms == FRAME_DELAY_FOREVER,
              "entry %d is held %d ms; an icon entry never ends", i, fi.delay_ms);
        st = l->next(ctx, &out, &fi, NULL, NULL);
    }

    expect(st == LOAD_END, "after the last entry next() returned %d, not LOAD_END", (int)st);

    int before_index = fi.index, before_delay = fi.delay_ms;
    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_END, "next() past the end returned %d", (int)st);
    expect(fi.index == before_index && fi.delay_ms == before_delay,
           "LOAD_END rewrote the frame info to index %d, %d ms", fi.index, fi.delay_ms);

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------- T8.62 every entry keeps its own size */

static void t8_62_entries_keep_their_own_size(void)
{
    require_fixture_icon3_ico();
    const Loader* l = ico_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (ico_open("icon3.ico", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    static const int want[3] = { 16, 8, 32 };

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the first entry failed: %s", util_last_error());
    for (int i = 0; i < 3; ++i) {
        expect(out.w == want[i] && out.h == want[i],
               "entry %d decodes to %dx%d; the directory says %d x %d",
               i, out.w, out.h, want[i], want[i]);
        if (i < 2) expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_OK,
                          "entry %d failed: %s", i + 1, util_last_error());
    }

    /* Seeking lands on the middle entry with its own size. */
    expect(l->seek(ctx, 1, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking entry 1 failed: %s", util_last_error());
    expect(out.w == 8 && out.h == 8, "seek(1) gave a %dx%d frame", out.w, out.h);

    image_fini(&out);
    l->close(ctx);
}

/* -------------------------------- T8.63 a 32-bit entry carries its own alpha */

static void t8_63_32_bit_alpha_from_the_channel(void)
{
    require_fixture_icon3_ico();
    const Loader* l = ico_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (ico_open("icon3.ico", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the 32-bit entry failed: %s", util_last_error());
    expect(image_has_alpha(&out), "a 32-bit entry with a partial alpha reports no alpha");
    expect_ico_flat(&out, kSeed32, 32, true, "icon3.ico entry 0");

    image_fini(&out);
    l->close(ctx);
}

/* --------------------------- T8.64 the AND mask, and 16-bit entries without */

static void t8_64_masks_and_maskless_entries(void)
{
    require_fixture_icon3_ico();
    const Loader* l = ico_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (ico_open("icon3.ico", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    /* The 24-bit entry: transparent wherever the mask bit is set. */
    expect(l->seek(ctx, 1, &out, &fi, NULL, NULL) == LOAD_OK,
           "the 24-bit entry failed: %s", util_last_error());
    expect(image_has_alpha(&out), "an entry with an AND mask reports no alpha");
    expect_ico_flat(&out, kSeed24, 24, true, "icon3.ico entry 1");

    /* The 16-bit entry: no mask, so nothing is transparent. */
    expect(l->seek(ctx, 2, &out, &fi, NULL, NULL) == LOAD_OK,
           "the 16-bit entry failed: %s", util_last_error());
    expect(!image_has_alpha(&out), "an entry with no mask reports alpha");
    expect_ico_flat(&out, kSeed16, 16, false, "icon3.ico entry 2");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------- T8.64b PNG entries decode as frames */

static void t8_65_png_entries_decode_as_frames(void)
{
    require_fixture_iconpng_ico();
    const Loader* l = ico_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (ico_open("iconpng.ico", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 2, "iconpng.ico reports %d frames", info.frames);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the first PNG entry failed: %s", util_last_error());
    expect(out.w == 10 && out.h == 10, "the first PNG entry decodes to %dx%d", out.w, out.h);
    expect_ico_flat(&out, kSeedPngA, 0, false, "iconpng.ico entry 0");

    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_OK,
           "the second PNG entry failed: %s", util_last_error());
    expect(out.w == 20 && out.h == 20, "the second PNG entry decodes to %dx%d", out.w, out.h);
    expect_ico_flat(&out, kSeedPngB, 0, false, "iconpng.ico entry 1");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------- T8.66 a directory size of 0 means 256 */

static void t8_66_a_directory_size_of_zero_is_256(void)
{
    require_fixture_icon256_ico();
    const Loader* l = ico_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (ico_open("icon256.ico", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.width == 256 && info.height == 256,
           "the 0x0 entry reports %dx%d", info.width, info.height);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the 256x256 entry failed: %s", util_last_error());
    expect(out.w == 256 && out.h == 256, "the 0x0 entry decodes to %dx%d", out.w, out.h);
    expect_ico_flat(&out, kSeed256, 8, true, "icon256.ico entry 0");

    image_fini(&out);
    l->close(ctx);
}

/* ----------------------------------------- T8.67 seeking by entry index */

static void t8_67_seek_lands_on_any_entry(void)
{
    require_fixture_icon3_ico();
    const Loader* l = ico_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (ico_open("icon3.ico", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    static const int order[3] = { 2, 0, 1 };
    static const int seeds[3] = { 1, 2, 3 };      /* the entries' seeds */
    static const int bpps[3]  = { 32, 24, 16 };
    static const bool masks[3] = { true, true, false };

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    for (int i = 0; i < 3; ++i) {
        int want = order[i];
        LoadStatus st = l->seek(ctx, want, &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "seeking entry %d failed: %s", want, util_last_error());
        if (st == LOAD_OK) {
            expect(fi.index == want, "seek(%d) reports index %d", want, fi.index);
            expect_ico_flat(&out, (unsigned)seeds[want], bpps[want], masks[want],
                            "icon3.ico after seek");
        }
    }

    /* Seeking continues from wherever it landed. */
    expect(l->seek(ctx, 0, &out, &fi, NULL, NULL) == LOAD_OK, "seek(0) failed: %s", util_last_error());
    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_OK, "next() after seek(0) failed: %s", util_last_error());
    expect(fi.index == 1, "next() after seek(0) gave index %d", fi.index);

    int bad[3] = { 3, -1, 50 };
    for (int i = 0; i < 3; ++i) {
        LoadStatus st = l->seek(ctx, bad[i], &out, &fi, NULL, NULL);
        expect(st == LOAD_ERROR, "seek(%d) returned %d instead of LOAD_ERROR", bad[i], (int)st);
        expect(util_last_error() && strstr(util_last_error(), "the file has 3") != NULL,
               "seek(%d) does not say how many entries the file has: \"%s\"",
               bad[i], util_last_error());
    }

    expect(l->seek(ctx, 2, &out, &fi, NULL, NULL) == LOAD_OK,
           "the rejected seeks broke the context: %s", util_last_error());

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------ T8.68 first() rewinds the entries */

static void t8_68_first_rewinds_to_entry_zero(void)
{
    require_fixture_icon3_ico();
    const Loader* l = ico_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (ico_open("icon3.ico", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    l->first(ctx, &out, false, &fi, NULL, NULL);
    for (int i = 1; i < 3; ++i) l->next(ctx, &out, &fi, NULL, NULL);
    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_END, "walking to the end did not stop");

    for (int pass = 0; pass < 2; ++pass) {
        LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
        expect(st == LOAD_OK, "the replay of entry 0 failed: %s", util_last_error());
        if (st != LOAD_OK) break;
        expect(fi.index == 0, "first() after the end reports index %d", fi.index);
        expect_ico_flat(&out, kSeed32, 32, true, "icon3.ico replayed entry 0");
    }

    image_fini(&out);
    l->close(ctx);
}

/* --------------------------------------- T8.70 headers that are not icons */

static void t8_70_a_directory_that_does_not_add_up(void)
{
    require_fixture_icon_dir_cut_ico();
    require_fixture_icon_empty_ico();
    require_fixture_icon_type0_ico();
    LoaderCtx* ctx;
    LoaderInfo info;

    LoadStatus st = ico_open("icon_type0.ico", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "a type-0 icon opened with status %d", (int)st);
    expect(util_last_error() && strstr(util_last_error(), "type is 0") != NULL,
           "the type-0 icon reports \"%s\"", util_last_error());
    expect(ctx == NULL, "a failed open left a context behind");

    st = ico_open("icon_empty.ico", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "an icon with no entries opened with status %d", (int)st);
    expect(util_last_error() && strstr(util_last_error(), "no images") != NULL,
           "the empty icon reports \"%s\"", util_last_error());
    expect(ctx == NULL, "a failed open left a context behind");

    st = ico_open("icon_dir_cut.ico", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "a cut directory opened with status %d", (int)st);
    expect(util_last_error() && strstr(util_last_error(), "incomplete") != NULL,
           "the cut directory reports \"%s\"", util_last_error());
    expect(ctx == NULL, "a failed open left a context behind");
}

/* -------------------------------- T8.71 an entry the file cannot supply */

static void t8_71_broken_entries_are_errors(void)
{
    require_fixture_icon_far_ico();
    require_fixture_icon_rle_ico();
    require_fixture_icon_rows_ico();
    const Loader* l = ico_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    /* A compressed entry: the header is read, the pixels are not. */
    if (ico_open("icon_rle.ico", true, NULL, NULL, &ctx, &info) == LOAD_OK) {
        LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
        expect(st == LOAD_ERROR, "a run-length encoded entry decoded with status %d", (int)st);
        expect(util_last_error() && strstr(util_last_error(), "compressed") != NULL,
               "the compressed entry reports \"%s\"", util_last_error());
        l->close(ctx);
    }

    /* An entry whose offset lies past the end of the file. */
    if (ico_open("icon_far.ico", true, NULL, NULL, &ctx, &info) == LOAD_OK) {
        LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
        expect(st == LOAD_ERROR, "an entry past the end of the file decoded with status %d", (int)st);
        expect(util_last_error() && strstr(util_last_error(), "truncated") != NULL,
               "the entry past the end reports \"%s\"", util_last_error());
        l->close(ctx);
    }

    /* A header whose height is neither the entry's rows nor rows plus mask. */
    if (ico_open("icon_rows.ico", true, NULL, NULL, &ctx, &info) == LOAD_OK) {
        LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
        expect(st == LOAD_ERROR, "a 18-row entry for a 6-row image decoded with status %d", (int)st);
        expect(util_last_error() && strstr(util_last_error(), "18 rows") != NULL,
               "the 18-row entry reports \"%s\"", util_last_error());
        l->close(ctx);
    }

    image_fini(&out);
}

/* ------------------------------------- T8.72 cancellation stops the decode */

static void t8_72_cancellation_stops_the_decode(void)
{
    require_fixture_icon3_ico();
    const Loader* l = ico_handler();

    {
        CancelProbe probe;
        probe.calls = 0;
        probe.stop_after = 1;

        LoaderCtx* ctx;
        LoaderInfo info;
        LoadStatus st = ico_open("icon3.ico", true, cancel_after, &probe, &ctx, &info);
        expect(st == LOAD_CANCELLED, "open of icon3.ico returned %d, not LOAD_CANCELLED", (int)st);
        expect(ctx == NULL, "a cancelled open left a context behind");
    }

    {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (ico_open("icon3.ico", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        CancelProbe probe;
        probe.calls = 0;
        probe.stop_after = 2;

        LoadStatus st = l->first(ctx, &out, false, &fi, cancel_after, &probe);
        expect(st == LOAD_CANCELLED, "first() of icon3.ico returned %d, not LOAD_CANCELLED", (int)st);

        st = l->first(ctx, &out, false, &fi, NULL, NULL);
        expect(st == LOAD_OK, "the context did not recover from cancellation: %s", util_last_error());

        probe.calls = 0;
        probe.stop_after = 2;
        st = l->next(ctx, &out, &fi, cancel_after, &probe);
        expect(st == LOAD_CANCELLED, "next() of icon3.ico returned %d, not LOAD_CANCELLED", (int)st);

        probe.calls = 0;
        probe.stop_after = 2;
        st = l->seek(ctx, 2, &out, &fi, cancel_after, &probe);
        expect(st == LOAD_CANCELLED, "seek() of icon3.ico returned %d, not LOAD_CANCELLED", (int)st);

        image_fini(&out);
        l->close(ctx);
    }
}

/* -------------------------------------- T8.73 buffers a decode keeps alive */

static void t8_73_streaming_keeps_two_pixel_buffers(void)
{
    require_fixture_icon3_ico();
    const Loader* l = ico_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx;
    LoaderInfo info;
    if (ico_open("icon3.ico", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    /* The context holds entry 0 for the rewind; the caller holds one frame. */
    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "first() failed: %s", util_last_error());
    expect(test_image_live_buffers() == baseline + 2,
           "a streaming icon holds %d pixel buffers after the first entry",
           (int)(test_image_live_buffers() - baseline));

    for (int i = 1; i < info.frames; ++i) {
        st = l->next(ctx, &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "entry %d failed: %s", i, util_last_error());
        expect(test_image_live_buffers() == baseline + 2,
               "entry %d left %d pixel buffers alive", i, (int)(test_image_live_buffers() - baseline));
    }

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1, "close() left %d extra buffers",
           (int)(test_image_live_buffers() - baseline));
    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

static void t8_74_non_streaming_hands_entry_zero_over(void)
{
    require_fixture_icon3_ico();
    const Loader* l = ico_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx;
    LoaderInfo info;
    if (ico_open("icon3.ico", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "first() failed: %s", util_last_error());

    /* With last_call the entry moves to the caller instead of being copied. */
    st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the last first() failed: %s", util_last_error());
    expect(test_image_live_buffers() == baseline + 1,
           "a non-streaming icon holds %d pixel buffers after the first entry",
           (int)(test_image_live_buffers() - baseline));

    for (int i = 1; i < info.frames; ++i) {
        st = l->next(ctx, &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "entry %d failed: %s", i, util_last_error());
    }

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1, "close() left %d extra buffers",
           (int)(test_image_live_buffers() - baseline));
    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* --------------------------------- T8.75 an icon on screen has no play state */

static void t8_75_a_multi_resolution_icon_never_plays(Window* win)
{
    test_bar_on(win);
    require_fixture_icon3_ico();
    Frame* f = test_scene(win, "icon3.ico", 400, 300);

    expect(media_is_animated(render_media(window_render(win))), "a three-entry icon is not treated as multi-frame media");
    expect(anim_active(media_anim(render_media(window_render(win)))), "playback did not take over the icon");
    expect(test_media_frame_count(render_media(window_render(win))) == 3, "the media model counts %d frames", test_media_frame_count(render_media(window_render(win))));
    expect(test_anim_frame_count(media_anim(render_media(window_render(win)))) == 3, "playback counts %d frames", test_anim_frame_count(media_anim(render_media(window_render(win)))));

    expect(!anim_playing(media_anim(render_media(window_render(win)))), "an icon opened playing");
    expect(!anim_playing(media_anim(render_media(window_render(win)))), "an icon that cannot play is playing");
    expect(test_anim_frame_delay(media_anim(render_media(window_render(win)))) == FRAME_DELAY_FOREVER,
           "the frame on screen is held %d ms", test_anim_frame_delay(media_anim(render_media(window_render(win)))));

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "Play/Pause is shown for an icon");
    expect(!ui_bar_playable(window_bar(win)), "ui_bar_playable() is true for media that cannot be played");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "the seek bar is hidden for an icon");
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_SEEK), "the seek bar is disabled for an icon");

    /* The frame entries sit under Play / pause, which an icon cannot carry, so
       the whole sub-menu is left out; the frame keys still work. */
    expect(icon_menu_index(win, CMD_PLAY_PAUSE) < 0, "the menu offers Play/pause for an icon");
    expect(icon_menu_index(win, CMD_NEXT_FRAME) < 0, "the menu has a Next frame entry for an icon");
    expect(icon_menu_index(win, CMD_PREV_FRAME) < 0, "the menu has a Previous frame entry for an icon");

    /* Play/pause does nothing: playback never starts, the frame stays put. */
    test_press(win, CMD_PLAY_PAUSE, 3);
    test_input_pump(win);
    expect(!anim_playing(media_anim(render_media(window_render(win)))), "Play/Pause started an icon");
    expect(!anim_playing(media_anim(render_media(window_render(win)))), "Play started playback for an icon");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "Play/Pause moved the icon to frame %d",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));

    /* The frame commands walk the entries. */
    int landed[4];
    for (int i = 0; i < 4; ++i) {
        test_press(win, CMD_NEXT_FRAME, 1);
        test_input_pump(win);
        expect(test_anim_wait_quiet(media_anim(render_media(window_render(win))), 2000), "the frame step did not settle");
        landed[i] = test_anim_frame_index(media_anim(render_media(window_render(win))));
        expect(landed[i] == (i + 1) % 3, "the %dth Next frame landed on frame %d",
               i + 1, landed[i]);
    }

    test_press(win, CMD_PREV_FRAME, 1);
    test_input_pump(win);
    expect(test_anim_wait_quiet(media_anim(render_media(window_render(win))), 2000), "the step back did not settle");
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 0, "Previous frame went to frame %d",
           test_anim_frame_index(media_anim(render_media(window_render(win)))));

    /* Stepping frames leaves the media paused. */
    expect(!anim_playing(media_anim(render_media(window_render(win)))) && !anim_playing(media_anim(render_media(window_render(win)))), "stepping frames started playback");

    test_frame_free(f);
}

/* ---------------------------------------- T8.76 the seek bar picks an entry */

static void t8_76_seek_bar_spans_the_entries(Window* win)
{
    require_fixture_icon3_ico();
    Frame* f = test_scene(win, "icon3.ico", 400, 300);
    HWND bar = ui_bar_control(window_bar(win), SLOT_SEEK);
    expect(bar, "there is no seek control for a multi-entry icon");
    if (!bar) { test_frame_free(f); return; }

    int lo = (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMIN, 0, 0);
    int hi = (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMAX, 0, 0);
    expect(lo == 0 && hi == 2, "the seek bar spans %d..%d for a three-entry icon", lo, hi);

    static const int pick[3] = { 2, 0, 1 };
    Frame* previous = NULL;
    for (int i = 0; i < 3; ++i) {
        app_SendMessageW(test_app(), bar, TBM_SETPOS, TRUE, (LPARAM)pick[i]);
        gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL,
                                 MAKEWPARAM(TB_THUMBPOSITION, pick[i]), (LPARAM)bar));
        test_input_pump(win);
        expect(test_anim_wait_quiet(media_anim(render_media(window_render(win))), 2000), "the thumb at %d did not settle", pick[i]);

        expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == pick[i], "the thumb at %d selected frame %d",
               pick[i], test_anim_frame_index(media_anim(render_media(window_render(win)))));
        expect(test_ui_bar_seek_position(window_bar(win)) == pick[i], "the bar reports position %d",
               test_ui_bar_seek_position(window_bar(win)));
        expect(!anim_playing(media_anim(render_media(window_render(win)))) && !anim_playing(media_anim(render_media(window_render(win)))), "the thumb started playback");

        render_poll(window_render(win));   /* the entry the thumb picked lands */
        ui_invalidate(window_render(win));
        Frame* g = test_frame_capture(win, window_render(win));
        if (previous) {
            expect(capture_difference(win, previous, g) > 0,
                   "frame %d looks the same as the frame before it", pick[i]);
            test_frame_free(previous);
        }
        previous = g;
    }

    test_frame_free(previous);

    /* A drag of the thumb cannot start a play state the icon does not have. */
    gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL, MAKEWPARAM(TB_THUMBTRACK, 1), (LPARAM)bar));
    gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL, MAKEWPARAM(TB_ENDTRACK, 1), (LPARAM)bar));
    test_input_pump(win);
    expect(test_anim_frame_index(media_anim(render_media(window_render(win)))) == 1, "the drag left frame %d on screen", test_anim_frame_index(media_anim(render_media(window_render(win)))));
    expect(!anim_playing(media_anim(render_media(window_render(win)))) && !anim_playing(media_anim(render_media(window_render(win)))), "the drag released a play state");

    test_frame_free(f);
}

/* ----------------------------------------- T8.77 a single entry is a still */

static void t8_77_a_single_entry_icon_is_a_still_image(Window* win)
{
    require_fixture_icon1_ico();
    Frame* f = test_scene(win, "icon1.ico", 400, 300);

    expect(media_is_animated(render_media(window_render(win))) == false, "a single-entry icon is treated as animated");
    expect(media_anim(render_media(window_render(win))) == NULL, "playback took over a single-entry icon");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "Play/Pause is shown for a single-entry icon");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "the seek bar is shown for a single-entry icon");
    expect(icon_menu_index(win, CMD_NEXT_FRAME) < 0, "a single-entry icon has a Next frame entry");

    test_frame_free(f);
}

/* ------------------ T8.78 every entry is zoomed at its own resolution */

static void t8_78_each_entry_zooms_at_its_own_size(Window* win)
{
    require_fixture_icon3_ico();
    static const int size[3] = { 16, 8, 32 };   /* icon3.ico's entries */
    Frame* f = test_scene(win, "icon3.ico", 400, 300);
    HWND bar = ui_bar_control(window_bar(win), SLOT_SEEK);
    expect(bar, "a multi-entry icon has no seek control");
    if (!bar) { test_frame_free(f); return; }

    Media* m = render_media(window_render(win));
    for (int i = 0; i < 3; ++i) {
        app_SendMessageW(test_app(), bar, TBM_SETPOS, TRUE, (LPARAM)i);
        gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL,
                                 MAKEWPARAM(TB_THUMBPOSITION, i), (LPARAM)bar));
        test_input_pump(win);
        expect(test_anim_wait_quiet(media_anim(m), 2000), "the thumb at %d did not settle", i);
        render_poll(window_render(win));
        ui_invalidate(window_render(win));
        Frame* g = test_frame_capture(win, window_render(win));
        test_frame_free(g);

        int w = 0, h = 0, x0, y0, x1, y1;
        test_media_image_size(m, &w, &h);
        expect(w == size[i] && h == size[i], "entry %d holds %dx%d pixels", i, w, h);
        test_media_display_rect(m, &x0, &y0, &x1, &y1);
        expect(x1 - x0 == size[i] && y1 - y0 == size[i],
               "entry %d is displayed as %dx%d; 100%% of its own %dx%d is %dx%d",
               i, x1 - x0, y1 - y0, size[i], size[i], size[i], size[i]);
        expect(transform_zoom_percent(media_view(m)) == 100,
               "entry %d reads %d%% zoom", i, transform_zoom_percent(media_view(m)));
    }

    test_frame_free(f);
}

const Test phase8_ico_tests[] = {
    UNIT_TEST("T8.60", "the directory gives the sizes and the entry count",   t8_60_directory_geometry),
    UNIT_TEST("T8.61", "entries come in order and are held forever",          t8_61_frames_in_order_held_forever),
    UNIT_TEST("T8.62", "every entry keeps its own size",                      t8_62_entries_keep_their_own_size),
    UNIT_TEST("T8.63", "a 32-bit entry's alpha is its channel",               t8_63_32_bit_alpha_from_the_channel),
    UNIT_TEST("T8.64", "the AND mask paints transparency",                    t8_64_masks_and_maskless_entries),
    UNIT_TEST("T8.65", "a PNG entry decodes as a frame",                      t8_65_png_entries_decode_as_frames),
    UNIT_TEST("T8.66", "a directory size of 0 is 256",                        t8_66_a_directory_size_of_zero_is_256),
    UNIT_TEST("T8.67", "seek lands on any entry, out of range is an error",   t8_67_seek_lands_on_any_entry),
    UNIT_TEST("T8.68", "first() rewinds to the first entry",                  t8_68_first_rewinds_to_entry_zero),
    UNIT_TEST("T8.70", "a header that is not an icon fails to open",          t8_70_a_directory_that_does_not_add_up),
    UNIT_TEST("T8.71", "an entry the file cannot supply is an error",         t8_71_broken_entries_are_errors),
    UNIT_TEST("T8.72", "cancellation stops open, first, next and seek",       t8_72_cancellation_stops_the_decode),
    UNIT_TEST("T8.73", "streaming keeps two pixel buffers",                   t8_73_streaming_keeps_two_pixel_buffers),
    UNIT_TEST("T8.74", "non-streaming hands entry 0 to the caller",           t8_74_non_streaming_hands_entry_zero_over),
    INTEGRATION_TEST("T8.75", "a multi-entry icon has no play state",                t8_75_a_multi_resolution_icon_never_plays),
    INTEGRATION_TEST("T8.76", "the seek bar spans the entries",                      t8_76_seek_bar_spans_the_entries),
    INTEGRATION_TEST("T8.77", "a single-entry icon is a still image",                t8_77_a_single_entry_icon_is_a_still_image),
    INTEGRATION_TEST("T8.78", "each entry is zoomed at its own resolution",          t8_78_each_entry_zooms_at_its_own_size),
    TEST_TABLE_END
};
