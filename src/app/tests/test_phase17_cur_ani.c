#include "../application_windows.h"
#include "../definc.h"
//

#include "test_phase17_cursors.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_ico.h"
#include "fixtures_ani.h"

#include <stdio.h>
#include <string.h>
#include <commctrl.h>

#include "../anim.h"
#include "../config.h"
#include "../decoder/dec_ani.h"
#include "../image.h"
#include "../input.h"
#include "../loader.h"
#include "../media.h"
#include "../mediatype.h"
#include "../render.h"
#include "../transform.h"
#include "../ui_bar.h"
#include "../ui_menu.h"
#include "../util.h"
#include "../vieworder.h"
#include "../window.h"

/* --------------------------------------------------------------------------
   Phase 17: Windows cursors.

   cursor_arrow.cur: three entries - 16x16 at 32 bits with an AND mask (seed 1),
   8x8 at 24 bits with a mask (seed 2), 24x24 at 32 bits without one (seed 3);
   the hotspot is (12,12). cursor_png.cur holds two PNG entries. ani_spin.ani:
   three 24x24 frames, three steps, jifRate 6. ani_seq.ani: cFrames 2, cSteps 4,
   seq 0,1,1,0.
   -------------------------------------------------------------------------- */

static const unsigned int kCurSeed32 = 1;

/* ---------------------------------------------------------------- helpers */

static const Loader* icon_handler(void)
{
    const Loader* l = loader_find_format(FMT_ICO);
    expect(l && loader_decoder_ready(l), "the icon handler is not wired up");
    return l;
}

static const Loader* ani_handler(void)
{
    const Loader* l = loader_find_format(FMT_ANI);
    expect(l && loader_decoder_ready(l), "the animated cursor handler is not wired up");
    return l;
}

/* A file from the repository's media folder. */
static char* reference_media_path(const char* name)
{
    char* module = heap_module_dir();
    char* root   = heap_parent_dir(module);
    char* media  = heap_join_path(root, "media");
    char* path   = heap_join_path(media, name);
    free(media);
    free(root);
    free(module);
    return path;
}

/* True when the last error says the file itself is not there. */
static bool reference_absent(void)
{
    const char* err = util_last_error();
    if (!err) return false;
    return strstr(err, "could not open") != NULL ||
           strstr(err, "could not read") != NULL;
}

/* Open `path` through the handler that owns it. */
static LoadStatus handler_open_path(const char* path, const Loader* l, bool streaming,
                                    CancelCheckFn cancel, void* cookie,
                                    LoaderCtx** ctx, LoaderInfo* info)
{
    MediaProbe probe;
    LoadStatus st = LOAD_ERROR;

    memset(info, 0, sizeof(*info));
    *ctx = NULL;

    if (!l || !test_mediatype_probe_file(path, &probe)) {
        const char* why = mediatype_error_text(&probe);
        if (!reference_absent())
            expect(false, "the probe of %s failed: %s", path, why);
        mediatype_probe_fini(&probe);
        return LOAD_ERROR;
    }

    LoaderOptions opts;
    opts.stream_frames = streaming;
    opts.app = test_app();

    ByteSource src;
    if (!source_open(&probe, &src)) {
        expect(false, "the stream of %s could not be opened: %s", path, util_last_error());
        mediatype_probe_fini(&probe);
        return LOAD_ERROR;
    }

    st = l->open(&src, &opts, cancel, cookie, ctx, info);

    mediatype_probe_fini(&probe);
    return st;
}

/* Open a fixture by name. */
static LoadStatus handler_open(const char* fixture, const Loader* l, bool streaming,
                               CancelCheckFn cancel, void* cookie,
                               LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    LoadStatus st = handler_open_path(path, l, streaming, cancel, cookie, ctx, info);
    free(path);
    return st;
}

static bool text_contains(const char* haystack, const char* needle)
{
    return haystack && strstr(haystack, needle) != NULL;
}

static int capture_difference(Window* win, const Frame* a, const Frame* b)
{
    MediaRect r = test_display_rect(win);
    int diff = 0;
    for (int y = r.y0; y < r.y1; ++y) {
        for (int x = r.x0; x < r.x1; ++x) {
            if (x >= a->w || y >= a->h || x >= b->w || y >= b->h) return -1;
            pixel_bgra pa = test_frame_px(a, x, y);
            pixel_bgra pb = test_frame_px(b, x, y);
            if (pixel_bgra_getr(pa) != pixel_bgra_getr(pb) ||
                pixel_bgra_getg(pa) != pixel_bgra_getg(pb) ||
                pixel_bgra_getb(pa) != pixel_bgra_getb(pb)) ++diff;
        }
    }
    return diff;
}

static int menu_index(Window* win, Command cmd)
{
    int parent = -1, index = 0;
    return test_ui_menu_find(window_menu(win), cmd, &parent, &index) ? index : -1;
}

typedef struct CancelProbe { int calls; int stop_after; } CancelProbe;

static bool cancel_after(void* cookie)
{
    CancelProbe* p = (CancelProbe*)cookie;
    return p && ++p->calls >= p->stop_after;
}

/* -------------------------------------- T17.1 a .cur probes as a cursor */

static void t17_1_cur_probe(void)
{
    require_fixture_cursor_arrow_cur();
    require_fixture_cursor_ico();
    char* path = fixture_path("cursor_arrow.cur");
    MediaProbe p;

    expect(test_mediatype_probe_file(path, &p), "the probe of cursor_arrow.cur failed: %s",
           mediatype_error_text(&p));
    expect(p.format == FMT_CUR, "cursor_arrow.cur probed as %s", mediatype_format_name(p.format));
    expect(p.kind == KIND_IMAGE, "a cursor is kind %s", mediatype_kind_name(p.kind));
    expect(p.header.conclusive, "the cursor header is not conclusive: %s", p.header.rule);
    expect(p.from_header, "the cursor was identified by its extension only");
    expect(text_contains(p.detail, "cursor header 00 00 02 00"),
           "the cursor detection does not name the header: %s", p.detail);
    mediatype_probe_fini(&p);

    /* The header decides even when the name says .ico. */
    char* as_ico = fixture_path("cursor.ico");
    test_mediatype_probe_file(as_ico, &p);
    expect(p.format == FMT_CUR && p.kind == KIND_IMAGE && p.from_header,
           "a cursor header named 'cursor.ico' probed as %s", mediatype_format_name(p.format));
    mediatype_probe_fini(&p);
    free(as_ico);

    /* A type-2 header with an empty directory is not a cursor. */
    static const unsigned char empty[] = { 0, 0, 2, 0, 0, 0 };
    mediatype_detect("thing.cur", empty, sizeof empty, &p);
    expect(p.header.format == FMT_UNKNOWN,
           "an empty cursor directory was read as %s", mediatype_format_name(p.header.format));
    mediatype_probe_fini(&p);

    free(path);
}

/* -------------------------------------- T17.2 an .ani probes as ANI */

static void t17_2_ani_probe(void)
{
    require_fixture_ani_spin_ani();
    require_fixture_notes_txt();
    char* path = fixture_path("ani_spin.ani");
    MediaProbe p;

    expect(test_mediatype_probe_file(path, &p), "the probe of ani_spin.ani failed: %s",
           mediatype_error_text(&p));
    expect(p.format == FMT_ANI, "ani_spin.ani probed as %s", mediatype_format_name(p.format));
    expect(p.kind == KIND_IMAGE, "an animated cursor is kind %s", mediatype_kind_name(p.kind));
    expect(p.header.conclusive, "the ACON header is not conclusive: %s", p.header.rule);
    expect(p.from_header, "the animated cursor was identified by its extension only");
    expect(text_contains(p.detail, "'RIFF' + 'ACON' at offset 8"),
           "the animated cursor detection does not name the header: %s", p.detail);
    mediatype_probe_fini(&p);

    /* A text-looking name holding the container header still reads as ANI. */
    static const unsigned char head[12] = { 'R','I','F','F', 0x40,0,0,0, 'A','C','O','N' };
    mediatype_detect("notes.txt", head, sizeof head, &p);
    expect(p.format == FMT_ANI && p.kind == KIND_IMAGE,
           "an ACON header named 'notes.txt' probed as %s", mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    free(path);
}

/* ------------------------------------ T17.3 both extensions are view-order material */

static void t17_3_extensions_and_pattern(void)
{
    require_fixture_ani_spin_ani();
    require_fixture_cursor_arrow_cur();
    Config* cfg = app_config(test_app());
    int found_cur = 0, found_ani = 0;
    for (int i = 0; i < test_mediatype_supported_extension_count(); ++i) {
        const char* ext = test_mediatype_supported_extension(i);
        if (strcmp(ext, "cur") == 0) found_cur = 1;
        if (strcmp(ext, "ani") == 0) found_ani = 1;
        char* name = heap_format("file.%s", ext);
        expect(vo_name_matches(cfg, name), "the default pattern does not match 'file.%s'", ext);
        free(name);
    }
    expect(found_cur, "the extension table has no 'cur' entry");
    expect(found_ani, "the extension table has no 'ani' entry");

    expect(vo_name_matches(cfg, "cursor_arrow.cur"), "the pattern leaves out 'cursor_arrow.cur'");
    expect(vo_name_matches(cfg, "ani_spin.ani"), "the pattern leaves out 'ani_spin.ani'");

    char* a = fixture_path("cursor_arrow.cur");
    char* b = fixture_path("ani_spin.ani");
    expect(mediatype_format_from_extension(a) == FMT_CUR, "the .cur extension maps to %s",
           mediatype_format_name(mediatype_format_from_extension(a)));
    expect(mediatype_format_from_extension(b) == FMT_ANI, "the .ani extension maps to %s",
           mediatype_format_name(mediatype_format_from_extension(b)));
    free(a);
    free(b);
}

/* ----------------------------------- T17.4 a cursor directory as a still icon */

static void t17_4_cursor_directory_geometry(void)
{
    require_fixture_cursor_arrow_cur();
    const Loader* l = icon_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    if (handler_open("cursor_arrow.cur", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.width  == 24, "the directory's largest entry is %d; it is 24", info.width);
    expect(info.height == 24, "the directory's tallest entry is %d; it is 24", info.height);
    expect(info.frames == 3, "the cursor reports %d frames; the directory has 3", info.frames);
    expect(info.loops == 1, "the cursor reports %d loops", info.loops);
    expect(info.can_seek, "the cursor is not seekable");

    static const int want[3] = { 16, 8, 24 };
    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the first entry of cursor_arrow.cur failed: %s", util_last_error());

    for (int i = 0; i < 3 && st == LOAD_OK; ++i) {
        expect(fi.index == i, "entry %d is reported as index %d", i, fi.index);
        expect(fi.delay_ms == FRAME_DELAY_FOREVER,
              "entry %d is held %d ms; a cursor entry never ends", i, fi.delay_ms);
        expect(out.w == want[i] && out.h == want[i],
              "entry %d is %dx%d; the directory says %dx%d", i, out.w, out.h, want[i], want[i]);
        st = l->next(ctx, &out, &fi, NULL, NULL);
    }

    expect(st == LOAD_END, "after the last entry next() returned %d", (int)st);
    image_fini(&out);
    l->close(ctx);
}

/* -------------------------------- T17.5 the hotspot is not planes or depth */

static void t17_5_hotspot_is_not_read_as_depth(void)
{
    require_fixture_cursor_arrow_cur();
    const Loader* l = icon_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (handler_open("cursor_arrow.cur", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    /* The first record's planes and bit-count bytes hold the hotspot. */
    char* path = fixture_path("cursor_arrow.cur");
    FILE* fp = fopen(path, "rb");
    if (fp) {
        unsigned char rec[16];
        if (fseek(fp, 6, SEEK_SET) == 0 && fread(rec, 1, sizeof rec, fp) == sizeof rec)
            expect(rec[3] == 12 && rec[4] == 12,
                   "the hotspot bytes are %u,%u; the fixture writes 12,12",
                   (unsigned)rec[3], (unsigned)rec[4]);
        fclose(fp);
    }
    free(path);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the 32-bit entry failed: %s", util_last_error());

    if (image_is_valid(&out)) {
        expect(out.w == 16 && out.h == 16, "the entry decodes to %dx%d; it is 16x16",
               out.w, out.h);
        expect(image_has_alpha(&out), "the AND mask of the entry left no transparency");
        for (int y = 0; y < out.h && test_failure_count() <= 8; ++y)
            for (int x = 0; x < out.w; ++x) {
                pixel_bgra got  = test_image_px(&out, x, y);
                pixel_bgra want = fixture_ico_pixel(kCurSeed32, x, y, 32, true);
                expect(got == want,
                       "entry pixel (%d,%d) is %d,%d,%d,%d; the 32-bit entry holds %d,%d,%d,%d",
                       x, y,
                       pixel_bgra_getr(got), pixel_bgra_getg(got),
                       pixel_bgra_getb(got), pixel_bgra_geta(got),
                       pixel_bgra_getr(want), pixel_bgra_getg(want),
                       pixel_bgra_getb(want), pixel_bgra_geta(want));
            }
    }

    image_fini(&out);
    l->close(ctx);
}

/* --------------------------------------- T17.6 a PNG entry in a cursor */

static void t17_6_png_entries_in_a_cursor(void)
{
    require_fixture_cursor_png_cur();
    const Loader* l = icon_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (handler_open("cursor_png.cur", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 2, "cursor_png.cur reports %d frames", info.frames);
    expect(info.width == 20 && info.height == 20, "the PNG entries report %dx%d", info.width, info.height);

    static const int size[2] = { 10, 20 };
    static const unsigned int seed[2] = { 5, 6 };

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    for (int i = 0; i < 2 && st == LOAD_OK; ++i) {
        expect(out.w == size[i] && out.h == size[i],
               "PNG entry %d decodes to %dx%d; the directory says %dx%d",
               i, out.w, out.h, size[i], size[i]);
        pixel_bgra got = test_image_px(&out, 3, 2);
        if (got) {
            pixel_bgra want = fixture_expected_pixel(seed[i], 3, 2);
            expect(pixel_bgra_getr(got) == pixel_bgra_getr(want) &&
                   pixel_bgra_getg(got) == pixel_bgra_getg(want) &&
                   pixel_bgra_getb(got) == pixel_bgra_getb(want),
                   "PNG entry %d pixel (3,2) is %d,%d,%d; the fixture holds %d,%d,%d",
                   i, pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got),
                   pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want));
        }
        st = l->next(ctx, &out, &fi, NULL, NULL);
    }
    expect(st == LOAD_END, "the PNG cursor has more than two entries");

    image_fini(&out);
    l->close(ctx);
}

/* ---------------------------------- T17.7 an empty cursor directory fails */

static void t17_7_empty_directory_fails(void)
{
    require_fixture_cursor_empty_cur();
    const Loader* l = icon_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    LoadStatus st = handler_open("cursor_empty.cur", l, true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "an empty directory opened with status %d", (int)st);
    expect(ctx == NULL, "a failed open left a context behind");
    expect(text_contains(util_last_error(), "directory"),
           "the error does not name the directory: %s", util_last_error());
}

/* ------------------------------------- T17.8 what the ANI header reports */

static void t17_8_ani_header_geometry(void)
{
    require_fixture_ani_sizes_ani();
    require_fixture_ani_spin_ani();
    const Loader* l = ani_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    if (handler_open("ani_spin.ani", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 3, "ani_spin.ani reports %d frames; the header declares 3 steps",
           info.frames);
    expect(info.loops == 0, "an animated cursor reports %d loops", info.loops);
    expect(info.can_seek, "ani_spin.ani is not seekable");
    expect(info.width == 24 && info.height == 24, "the frames report %dx%d; each is 24x24",
           info.width, info.height);
    l->close(ctx);

    if (handler_open("ani_sizes.ani", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;
    expect(info.width == 40 && info.height == 40,
           "the largest entry across the frames is %dx%d; it is 40x40", info.width, info.height);
    l->close(ctx);
}

/* ------------------------------------ T17.9 jifRate gives every step its hold */

static void t17_9_jif_rate_holds_each_step(void)
{
    require_fixture_ani_spin_ani();
    const Loader* l = ani_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (handler_open("ani_spin.ani", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the first step of ani_spin.ani failed: %s", util_last_error());
    for (int i = 0; i < 3 && st == LOAD_OK; ++i) {
        expect(fi.index == i, "step %d is reported as index %d", i, fi.index);
        expect(fi.delay_ms == 100, "step %d is held %d ms; 6 jiffies is 100 ms", i, fi.delay_ms);
        st = l->next(ctx, &out, &fi, NULL, NULL);
    }
    expect(st == LOAD_END, "next() past the last step returned %d", (int)st);

    image_fini(&out);
    l->close(ctx);
}

/* --------------------------------- T17.10 the sequence table maps the steps */

static void t17_10_sequence_maps_steps(void)
{
    require_fixture_ani_seq_ani();
    const Loader* l = ani_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (handler_open("ani_seq.ani", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 4, "ani_seq.ani reports %d frames; the header declares 4 steps",
           info.frames);

    static const int want[4] = { 0, 1, 1, 0 };
    static const unsigned int frame_seed[2] = { 21, 22 };
    Image out;
    Image shown[4];
    image_init(&out, test_app());
    for (int i = 0; i < 4; ++i) image_init(&shown[i], test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    for (int i = 0; i < 4 && st == LOAD_OK; ++i) {
        expect(fi.index == i, "step %d is reported as index %d", i, fi.index);
        expect(out.w == 20 && out.h == 20, "step %d delivers %dx%d; the frames are 20x20",
               i, out.w, out.h);
        image_copy(&shown[i], &out);
        st = l->next(ctx, &out, &fi, NULL, NULL);
    }

    /* Every step shows the frame its sequence entry names. */
    for (int i = 0; i < 4 && test_failure_count() <= 8; ++i) {
        pixel_bgra got    = test_image_px(&shown[i], 5, 6);
        pixel_bgra stored = fixture_ico_pixel(frame_seed[want[i]], 5, 6, 32, true);
        expect(got == stored,
               "step %d shows frame %d: pixel (5,6) is %d,%d,%d,%d; frame %d holds %d,%d,%d,%d",
               i, want[i],
               pixel_bgra_getr(got), pixel_bgra_getg(got),
               pixel_bgra_getb(got), pixel_bgra_geta(got),
               want[i],
               pixel_bgra_getr(stored), pixel_bgra_getg(stored),
               pixel_bgra_getb(stored), pixel_bgra_geta(stored));
    }

    /* Steps 1 and 2 show the same frame: their pixels are identical. */
    for (int y = 0; y < shown[1].h && test_failure_count() <= 8; ++y)
        for (int x = 0; x < shown[1].w; ++x)
            expect(test_image_px(&shown[1], x, y) == test_image_px(&shown[2], x, y),
                   "step 2 differs from step 1 at (%d,%d)", x, y);

    /* The repeat did not read the file again: two frames, two reads. */
    expect(test_ani_step_count(ctx) == 4, "the context holds %d steps", test_ani_step_count(ctx));
    expect(test_ani_blob_reads(ctx) == 2, "the four steps read %d frame blobs",
           test_ani_blob_reads(ctx));
    expect(test_ani_cached_frames(ctx) == 2, "%d frames are held in memory",
           test_ani_cached_frames(ctx));
    expect(test_ani_frame_count(ctx) == 2, "the container holds %d frames",
           test_ani_frame_count(ctx));

    for (int i = 0; i < 4; ++i) image_fini(&shown[i]);
    image_fini(&out);
    l->close(ctx);
}

/* -------------------------------------- T17.11 the rate table per step */

static void t17_11_rate_table_per_step(void)
{
    require_fixture_ani_rate_ani();
    const Loader* l = ani_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (handler_open("ani_rate.ani", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    static const int want[4] = { 100, 200, 100, 300 };
    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    for (int i = 0; i < 4 && st == LOAD_OK; ++i) {
        expect(fi.delay_ms == want[i], "step %d is held %d ms; the rate table says %d jiffies",
               i, fi.delay_ms, want[i] / 10);
        st = l->next(ctx, &out, &fi, NULL, NULL);
    }

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------- T17.12 seeking a step */

static void t17_12_seek_a_step(void)
{
    require_fixture_ani_spin_ani();
    const Loader* l = ani_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (handler_open("ani_spin.ani", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    static const int pick[3] = { 2, 0, 1 };
    Image a, b;
    image_init(&a, test_app());
    image_init(&b, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    for (int i = 0; i < 3; ++i) {
        LoadStatus st = l->seek(ctx, pick[i], &a, &fi, NULL, NULL);
        expect(st == LOAD_OK, "seek to step %d failed: %s", pick[i], util_last_error());
        expect(fi.index == pick[i], "seek to step %d reports index %d", pick[i], fi.index);
        expect(fi.delay_ms == 100, "step %d is held %d ms", pick[i], fi.delay_ms);

        st = l->next(ctx, &b, &fi, NULL, NULL);
        expect(st == LOAD_END || st == LOAD_OK, "next() after a seek returned %d", (int)st);
    }

    LoadStatus st = l->seek(ctx, 3, &a, &fi, NULL, NULL);
    expect(st == LOAD_ERROR, "step 3 of a 3-step animation returned %d", (int)st);
    expect(text_contains(util_last_error(), "3 steps"),
           "the range error does not name the step count: %s", util_last_error());
    expect(text_contains(util_last_error(), "step 3"),
           "the range error does not name the step: %s", util_last_error());

    st = l->seek(ctx, -1, &a, &fi, NULL, NULL);
    expect(st == LOAD_ERROR, "step -1 returned %d", (int)st);

    /* The context still works after the failed seek. */
    st = l->seek(ctx, 1, &a, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the context is unusable after a bad seek: %s", util_last_error());
    expect(fi.index == 1, "the seek after the failure landed on %d", fi.index);

    image_fini(&a);
    image_fini(&b);
    l->close(ctx);
}

/* --------------------------------------- T17.16 a header that does not add up */

static void t17_16_bad_header_fields(void)
{
    require_fixture_ani_bad_head_ani();
    require_fixture_ani_no_flag_ani();
    require_fixture_ani_zero_frames_ani();
    require_fixture_ani_zero_steps_ani();
    static const struct { const char* fixture; const char* needle; } cases[] = {
        { "ani_bad_head.ani",    "36" },
        { "ani_zero_frames.ani", "frames" },
        { "ani_zero_steps.ani",  "steps" },
        { "ani_no_flag.ani",     "icons" }
    };

    const Loader* l = ani_handler();
    for (size_t i = 0; i < countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        LoadStatus st = handler_open(cases[i].fixture, l, true, NULL, NULL, &ctx, &info);
        expect(st == LOAD_ERROR, "%s opened with status %d", cases[i].fixture, (int)st);
        expect(ctx == NULL, "%s left a context behind", cases[i].fixture);
        expect(text_contains(util_last_error(), cases[i].needle),
               "%s: the error does not name the field: %s", cases[i].fixture, util_last_error());
    }
}

/* ----------------------------------------- T17.17 a missing or wrong frame list */

static void t17_17_frame_list_failures(void)
{
    require_fixture_ani_no_frames_ani();
    require_fixture_ani_no_icon_ani();
    const Loader* l = ani_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    LoadStatus st = handler_open("ani_no_frames.ani", l, true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "an ANI without a frame list opened with status %d", (int)st);
    expect(ctx == NULL, "the missing frame list left a context behind");
    expect(text_contains(util_last_error(), "no frame list"),
           "the missing list is described as: %s", util_last_error());

    st = handler_open("ani_no_icon.ani", l, true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "a frame chunk that is not 'icon' opened with status %d", (int)st);
    expect(ctx == NULL, "the bad frame chunk left a context behind");
    expect(text_contains(util_last_error(), "frame chunk"),
           "the bad frame chunk is described as: %s", util_last_error());
}

/* -------------------------------------- T17.18 tables that do not match the header */

static void t17_18_bad_tables(void)
{
    require_fixture_ani_bad_rate_ani();
    require_fixture_ani_bad_seq_ani();
    const Loader* l = ani_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    LoadStatus st = handler_open("ani_bad_seq.ani", l, true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "a sequence index of 2 with 2 frames opened with status %d", (int)st);
    expect(ctx == NULL, "the bad sequence table left a context behind");
    expect(text_contains(util_last_error(), "names frame 2"),
           "the sequence error does not name the index: %s", util_last_error());

    st = handler_open("ani_bad_rate.ani", l, true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "a rate table of 2 entries for 3 steps opened with status %d", (int)st);
    expect(ctx == NULL, "the bad rate table left a context behind");
    expect(text_contains(util_last_error(), "rate table"),
           "the rate error does not name the table: %s", util_last_error());
}

/* -------------------------------------- T17.19 a frame the file cannot supply */

static void t17_19_broken_frame_blobs(void)
{
    require_fixture_ani_bad_cur_ani();
    require_fixture_ani_cut_frame_ani();
    const Loader* l = ani_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    /* A frame whose CUR header is not a directory this viewer reads. */
    LoadStatus st = handler_open("ani_bad_cur.ani", l, true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "a frame with header type 5 opened with status %d", (int)st);
    expect(ctx == NULL, "the bad frame directory left a context behind");
    expect(text_contains(util_last_error(), "type is 5"),
           "the bad frame header is described as: %s", util_last_error());

    /* A frame cut inside its pixels: the directory is intact, the body is not. */
    if (handler_open("ani_cut_frame.ani", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_ERROR, "a truncated frame decoded with status %d", (int)st);
    expect(text_contains(util_last_error(), "truncated"),
           "the truncated frame is described as: %s", util_last_error());

    image_fini(&out);
    l->close(ctx);
}

/* -------------------------------------------- T17.20 cancellation */

static void t17_20_cancellation_stops_the_walk(void)
{
    require_fixture_ani_seq_ani();
    require_fixture_ani_spin_ani();
    const Loader* l = ani_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    CancelProbe probe;
    probe.calls = 0;
    probe.stop_after = 1;

    util_set_error("");   /* a cancelled open must leave nothing behind */
    LoadStatus st = handler_open("ani_spin.ani", l, true, cancel_after, &probe, &ctx, &info);
    expect(st == LOAD_CANCELLED, "a cancelled open returned %d", (int)st);
    expect(ctx == NULL, "a cancelled open handed over a context");
    const char* err = util_last_error();
    expect(err == NULL || err[0] == 0, "a cancelled open set an error: %s", err ? err : "");

    if (handler_open("ani_seq.ani", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    probe.calls = 0;
    probe.stop_after = 1;
    st = l->first(ctx, &out, true, &fi, cancel_after, &probe);
    expect(st == LOAD_CANCELLED, "first() ignored cancellation and returned %d", (int)st);

    probe.calls = 0;
    st = l->next(ctx, &out, &fi, cancel_after, &probe);
    expect(st == LOAD_CANCELLED, "next() ignored cancellation and returned %d", (int)st);

    probe.calls = 0;
    st = l->seek(ctx, 1, &out, &fi, cancel_after, &probe);
    expect(st == LOAD_CANCELLED, "seek() ignored cancellation and returned %d", (int)st);

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------- T17.23 no fixed step limit */

static void t17_23_step_tables_are_heap_allocated(void)
{
    require_fixture_ani_big_ani();
    require_fixture_ani_cut_head_ani();
    const Loader* l = ani_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    if (handler_open("ani_big.ani", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;
    expect(info.frames == 65536, "the 65536-step animation reports %d frames", info.frames);
    expect(test_ani_step_count(ctx) == 65536, "the step table holds %d entries",
           test_ani_step_count(ctx));
    expect(test_ani_frame_count(ctx) == 1, "the container holds %d frames",
           test_ani_frame_count(ctx));
    l->close(ctx);

    /* A head cut before the ACON signature: the extension decides, the probe says so. */
    char* path = fixture_path("ani_cut_head.ani");
    MediaProbe p;
    expect(test_mediatype_probe_file(path, &p), "the probe of ani_cut_head.ani failed: %s",
           mediatype_error_text(&p));
    expect(!p.header.conclusive, "an 8-byte head was called conclusive: %s", p.header.rule);
    expect(p.format == FMT_ANI, "a cut .ani head probes as %s", mediatype_format_name(p.format));
    mediatype_probe_fini(&p);
    free(path);
}

/* ------------------------- T17.24 a shipped animated cursor on disk */

static void t17_24_the_reference_hourglass(void)
{
    const Loader* l = ani_handler();
    char* path   = reference_media_path("hourglass.ani");
    LoaderCtx* ctx;
    LoaderInfo info;

    LoadStatus st = handler_open_path(path, l, true, NULL, NULL, &ctx, &info);
    free(path);

    if (st != LOAD_OK && reference_absent()) return;   /* the file is not in this build */
    expect(st == LOAD_OK, "the reference hourglass.ani did not open: %s", util_last_error());
    if (st != LOAD_OK) return;

    expect(info.frames == 77, "the reference file declares %d steps", info.frames);
    expect(test_ani_step_count(ctx) == 77, "the step table holds %d entries",
           test_ani_step_count(ctx));
    expect(test_ani_frame_count(ctx) == 77, "the frame list holds %d frames",
           test_ani_frame_count(ctx));
    expect(info.loops == 0, "the reference file reports %d loops", info.loops);
    expect(info.width > 0 && info.height > 0, "the frames measure %dx%d",
           info.width, info.height);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));
    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the first step of the reference file failed: %s", util_last_error());
    expect(fi.delay_ms == 33, "jifRate 2 is held for %d ms", fi.delay_ms);
    image_fini(&out);
    l->close(ctx);
}

/* ----------------------------------- T17.25 a 1-bit cursor entry */

static void t17_25_monochrome_cursor_entry(void)
{
    require_fixture_cursor_mono_cur();
    const Loader* l = icon_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    if (handler_open("cursor_mono.cur", l, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 1, "the monochrome cursor reports %d frames", info.frames);
    expect(info.width == 32 && info.height == 32, "its entry measures %dx%d",
           info.width, info.height);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the 1-bit entry failed: %s", util_last_error());
    if (st == LOAD_OK) {
        expect(out.w == 32 && out.h == 32, "the 1-bit entry decodes to %dx%d", out.w, out.h);
        expect(image_has_alpha(&out), "the AND mask of the 1-bit entry left no transparency");
        for (int y = 0; y < out.h && test_failure_count() <= 8; ++y) {
            for (int x = 0; x < out.w; ++x) {
                pixel_bgra got  = test_image_px(&out, x, y);
                pixel_bgra want = fixture_ico_pixel(7u, x, y, 1, true);
                expect(got == want,
                       "entry pixel (%d,%d) is %d,%d,%d,%d; a 1-bit entry holds %d,%d,%d,%d",
                       x, y,
                       pixel_bgra_getr(got), pixel_bgra_getg(got),
                       pixel_bgra_getb(got), pixel_bgra_geta(got),
                       pixel_bgra_getr(want), pixel_bgra_getg(want),
                       pixel_bgra_getb(want), pixel_bgra_geta(want));
            }
        }
    }

    image_fini(&out);
    l->close(ctx);

    /* A shipped monochrome cursor: every entry decodes. */
    char* path = reference_media_path("beam.cur");
    st = handler_open_path(path, l, true, NULL, NULL, &ctx, &info);
    free(path);

    if (st != LOAD_OK && reference_absent()) return;   /* the file is not in this build */
    expect(st == LOAD_OK, "the reference beam.cur did not open: %s", util_last_error());
    if (st != LOAD_OK) return;

    expect(info.frames == 5, "beam.cur has %d entries", info.frames);
    expect(info.width == 128 && info.height == 128, "beam.cur's largest entry is %dx%d",
           info.width, info.height);

    for (int i = 0; i < info.frames; ++i) {
        image_init(&out, test_app());
        memset(&fi, 0, sizeof(fi));
        expect(l->seek(ctx, i, &out, &fi, NULL, NULL) == LOAD_OK,
               "beam.cur entry %d failed: %s", i, util_last_error());
        expect(out.w > 0 && out.h > 0, "beam.cur entry %d decodes to %dx%d", i, out.w, out.h);
        image_fini(&out);
    }

    l->close(ctx);
}

/* -------------------------------- T17.13 an .ani plays like a GIF on screen */

static void t17_13_ani_on_screen(Window* win)
{
    test_bar_on(win);
    require_fixture_ani_spin_ani();
    Frame* f = test_scene(win, "ani_spin.ani", 400, 300);
    Media* m = render_media(window_render(win));
    Anim* anim = media_anim(m);

    expect(media_is_animated(m), "an animated cursor is not treated as animated");
    expect(anim, "the animation did not open");
    if (!anim) { test_frame_free(f); return; }

    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "Play/Pause is missing for an .ani");
    expect(ui_bar_playable(window_bar(win)), "the band says an .ani cannot be played");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "the seek bar is hidden for an .ani");

    HWND bar = ui_bar_control(window_bar(win), SLOT_SEEK);
    int lo = bar ? (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMIN, 0, 0) : -1;
    int hi = bar ? (int)app_SendMessageW(test_app(), bar, TBM_GETRANGEMAX, 0, 0) : -1;
    expect(lo == 0 && hi == 2, "the seek bar spans %d..%d for a three-step animation", lo, hi);

    render_poll(window_render(win));
    ui_invalidate(window_render(win));
    Frame* a = test_frame_capture(win, window_render(win));

    anim_tick(anim, 100);
    expect(test_anim_wait_quiet(anim, 2000), "one 100 ms tick did not settle");
    expect(test_anim_frame_index(anim) == 1, "a 100 ms tick landed on step %d",
           test_anim_frame_index(anim));

    render_poll(window_render(win));
    ui_invalidate(window_render(win));
    Frame* b = test_frame_capture(win, window_render(win));
    expect(capture_difference(win, a, b) > 0, "step 1 looks the same as step 0");
    test_frame_free(a);
    test_frame_free(b);

    test_frame_free(f);
}

/* ------------------------------------ T17.14 looping a forever animation */

static void t17_14_loop_off_and_on(Window* win)
{
    require_fixture_ani_spin_ani();
    Config* cfg = window_config(win);
    Anim* anim;

    /* The second pass resumes at the frame the finished first pass left, so the
       store is switched on; the window already has a database of its own. */
    test_posstore_on();
    PosStore* store = window_posstore(win);
    expect(store != NULL, "the window owns no position store");
    if (store) expect(test_posstore_clear(store), "the position tables could not be emptied");

    test_config_set_bool(cfg, "loop-animations", false);
    Frame* f = test_scene(win, "ani_spin.ani", 400, 300);
    anim = media_anim(render_media(window_render(win)));
    expect(anim, "the animation did not open");
    if (anim) {
        for (int i = 0; i < 3; ++i) { anim_tick(anim, 100); test_anim_wait_quiet(anim, 2000); }
        expect(test_anim_frame_index(anim) == 2, "one pass of three steps ended on step %d",
               test_anim_frame_index(anim));
        anim_tick(anim, 100);
        test_anim_wait_quiet(anim, 2000);
        expect(!anim_playing(anim), "a finished run is still playing");
        expect(test_anim_frame_index(anim) == 2, "the finished run moved to step %d",
               test_anim_frame_index(anim));
    }
    test_frame_free(f);

    test_config_set_bool(cfg, "loop-animations", true);
    f = test_scene(win, "ani_spin.ani", 400, 300);
    anim = media_anim(render_media(window_render(win)));
    if (anim) {
        for (int i = 0; i < 4; ++i) {
            anim_tick(anim, 100);
            test_anim_wait_quiet(anim, 2000);
        }
        expect(test_anim_frame_index(anim) == 0, "past the last step the run wrapped to %d",
               test_anim_frame_index(anim));
        expect(anim_playing(anim), "a forever loop stopped");
    }
    test_frame_free(f);
}

/* ------------------------------------- T17.15 a .cur behaves like an icon */

static void t17_15_cursor_on_screen(Window* win)
{
    test_bar_on(win);
    require_fixture_cursor_arrow_cur();
    Frame* f = test_scene(win, "cursor_arrow.cur", 400, 300);
    Media* m = render_media(window_render(win));

    expect(media_is_animated(m), "a multi-entry cursor is not treated as multi-frame media");
    expect(anim_active(media_anim(m)), "the entries of a cursor are not held by playback");
    expect(!anim_playing(media_anim(m)), "a cursor opened playing");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "Play/Pause is shown for a cursor");
    expect(!ui_bar_playable(window_bar(win)), "ui_bar_playable() is true for a cursor");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "the seek bar is hidden for a cursor");

    expect(menu_index(win, CMD_PLAY_PAUSE) < 0, "the menu offers Play/pause for a cursor");
    expect(menu_index(win, CMD_NEXT_FRAME) < 0, "the menu has a Next frame entry for a cursor");

    int landed[4];
    for (int i = 0; i < 4; ++i) {
        test_press(win, CMD_NEXT_FRAME, 1);
        test_input_pump(win);
        expect(test_anim_wait_quiet(media_anim(m), 2000), "the frame step did not settle");
        landed[i] = test_anim_frame_index(media_anim(m));
        expect(landed[i] == (i + 1) % 3, "the %dth Next frame landed on entry %d", i + 1, landed[i]);
    }

    static const int size[3] = { 16, 8, 24 };
    HWND bar = ui_bar_control(window_bar(win), SLOT_SEEK);
    if (bar) {
        for (int i = 0; i < 3; ++i) {
            app_SendMessageW(test_app(), bar, TBM_SETPOS, TRUE, (LPARAM)i);
            gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL,
                                     MAKEWPARAM(TB_THUMBPOSITION, i), (LPARAM)bar));
            test_input_pump(win);
            expect(test_anim_wait_quiet(media_anim(m), 2000), "the thumb at %d did not settle", i);
            render_poll(window_render(win));
            ui_invalidate(window_render(win));

            int w = 0, h = 0, x0, y0, x1, y1;
            test_media_image_size(m, &w, &h);
            expect(w == size[i] && h == size[i], "entry %d holds %dx%d pixels", i, w, h);
            test_media_display_rect(m, &x0, &y0, &x1, &y1);
            expect(x1 - x0 == size[i] && y1 - y0 == size[i],
                   "entry %d is displayed as %dx%d; 100%% of its own %dx%d is %dx%d",
                   i, x1 - x0, y1 - y0, size[i], size[i], size[i], size[i]);
            expect(transform_zoom_percent(media_view(m)) == 100, "entry %d reads %d%% zoom",
                   i, transform_zoom_percent(media_view(m)));
        }
    }

    test_frame_free(f);
}

/* ------------------------------------- T17.21 streamed vs. cached frames */

static void t17_21_streaming_residency(Window* win)
{
    require_fixture_ani_spin_ani();
    Config* cfg = window_config(win);
    long long baseline;

    test_media_clear(render_media(window_render(win)));
    baseline = test_image_live_buffers();

    test_config_set_bool(cfg, "stream-animations", true);
    Frame* f = test_scene(win, "ani_spin.ani", 400, 300);
    Anim* anim = media_anim(render_media(window_render(win)));
    expect(test_anim_streaming(anim), "a seekable .ani is not streamed");

    for (int i = 0; i < 40; ++i) anim_tick(anim, 10);
    test_anim_wait_quiet(anim, 2000);

    expect(test_anim_playback_buffers(anim) == 2, "a streamed animation accounts for %d frames",
           test_anim_playback_buffers(anim));

    long long held = test_image_live_buffers() - baseline;
    expect(held == 2, "a streamed .ani holds %d pixel buffers", (int)held);
    test_frame_free(f);

    test_config_set_bool(cfg, "stream-animations", false);
    test_media_clear(render_media(window_render(win)));
    baseline = test_image_live_buffers();
    f = test_scene(win, "ani_spin.ani", 400, 300);
    anim = media_anim(render_media(window_render(win)));
    expect(!test_anim_streaming(anim), "stream-animations=false streamed the file anyway");

    for (int i = 0; i < 40; ++i) anim_tick(anim, 10);
    test_anim_wait_quiet(anim, 2000);

    held = test_image_live_buffers() - baseline;
    expect(held == 3, "a full load of three steps holds %d pixel buffers", (int)held);
    expect(test_loader_wait_terminal(media_loader(render_media(window_render(win))), 2000),
           "the .ani decode never came to rest");

    for (int i = 0; i < 40; ++i) anim_tick(anim, 10);
    test_anim_wait_quiet(anim, 2000);
    expect(test_image_live_buffers() - baseline == 3,
           "a second pass holds %d pixel buffers", (int)(test_image_live_buffers() - baseline));
    test_frame_free(f);
}

/* --------------------------- T17.22 a .cur and an .ani in the same order */

static void t17_22_cursors_in_the_view_order(Window* win)
{
    require_fixture_ani_spin_ani();
    require_fixture_cursor_arrow_cur();
    char* a = fixture_path("cursor_arrow.cur");
    char* b = fixture_path("ani_spin.ani");
    const char* order[2] = { a, b };

    Frame* f = test_scene(win, "cursor_arrow.cur", 400, 300);
    vo_seed(window_view_order(win), order, 2, a);

    Media* m = render_media(window_render(win));
    expect(mediatype_format_from_extension(media_current_path(m)) == FMT_CUR,
           "the first item is %s", media_current_path(m));

    MediaRect before = test_display_rect(win);
    test_press(win, CMD_PAN_RIGHT, 1);
    test_input_pump(win);
    int pan_shift = test_display_rect(win).x0 - before.x0;

    test_press(win, CMD_ZOOM_IN, 2);
    test_input_pump(win);
    int zoom_before = transform_zoom_percent(media_view(m));

    test_press(win, CMD_NEXT, 1);
    test_input_pump(win);
    expect(strcmp(split_side_a_path(render_split(window_render(win))), b) == 0,
           "the pipeline moved to \"%s\"", split_side_a_path(render_split(window_render(win))));
    expect(test_media_wait_loaded(split_side_a(render_split(window_render(win))), 2000),
           "the .ani never finished loading");
    ui_invalidate(window_render(win));
    render_poll(window_render(win));

    expect(vo_index(window_view_order(win)) == 1, "the order's cursor is at %d",
           vo_index(window_view_order(win)));
    m = render_media(window_render(win));
    expect(mediatype_format_from_extension(media_current_path(m)) == FMT_ANI,
           "the second item is %s", media_current_path(m));
    expect(media_is_animated(m), "the .ani navigated to is not animated");

    /* The view handling follows the item: the same presses give the same pan shift
       and the same zoom on the animated cursor. */
    MediaRect ani_before = test_display_rect(win);
    test_press(win, CMD_PAN_RIGHT, 1);
    test_input_pump(win);
    int ani_shift = test_display_rect(win).x0 - ani_before.x0;
    expect(ani_shift == pan_shift, "one pan step moved the .ani by %d; the cursor by %d",
           ani_shift, pan_shift);

    test_press(win, CMD_ZOOM_IN, 2);
    test_input_pump(win);
    expect(transform_zoom_percent(media_view(m)) == zoom_before,
           "two zoom steps on the .ani read %d%%; on the cursor they read %d%%",
           transform_zoom_percent(media_view(m)), zoom_before);

    test_press(win, CMD_PREV, 1);
    test_input_pump(win);
    expect(strcmp(split_side_a_path(render_split(window_render(win))), a) == 0,
           "the pipeline moved back to \"%s\"", split_side_a_path(render_split(window_render(win))));
    expect(test_media_wait_loaded(split_side_a(render_split(window_render(win))), 2000),
           "the cursor never finished loading");
    ui_invalidate(window_render(win));
    render_poll(window_render(win));
    expect(vo_index(window_view_order(win)) == 0, "prev left the order at %d",
           vo_index(window_view_order(win)));

    vo_shutdown(window_view_order(win));
    test_frame_free(f);
    free(a);
    free(b);
}

const Test phase17_cursor_tests[] = {
    UNIT_TEST("T17.1",  "a .cur header is recognised as a cursor",              t17_1_cur_probe),
    UNIT_TEST("T17.2",  "a RIFF/ACON header is recognised as an animated cursor", t17_2_ani_probe),
    UNIT_TEST("T17.3",  "cur and ani are view-order material",                  t17_3_extensions_and_pattern),
    UNIT_TEST("T17.4",  "a cursor directory is a set of forever-held entries",   t17_4_cursor_directory_geometry),
    UNIT_TEST("T17.5",  "the hotspot bytes are not read as planes or depth",     t17_5_hotspot_is_not_read_as_depth),
    UNIT_TEST("T17.6",  "a PNG entry in a cursor decodes as a frame",            t17_6_png_entries_in_a_cursor),
    UNIT_TEST("T17.7",  "a cursor with no entries fails to open",                t17_7_empty_directory_fails),
    UNIT_TEST("T17.8",  "the ANI header gives steps, loops and sizes",           t17_8_ani_header_geometry),
    UNIT_TEST("T17.9",  "jifRate holds every step for the same time",            t17_9_jif_rate_holds_each_step),
    UNIT_TEST("T17.10", "the sequence table maps steps to frames, decoded once", t17_10_sequence_maps_steps),
    UNIT_TEST("T17.11", "the rate table gives each step its own delay",          t17_11_rate_table_per_step),
    UNIT_TEST("T17.12", "seek lands on any step, out of range is an error",      t17_12_seek_a_step),
    UNIT_TEST("T17.16", "an ANI header that does not add up fails at open",      t17_16_bad_header_fields),
    UNIT_TEST("T17.17", "a missing or malformed frame list fails at open",       t17_17_frame_list_failures),
    UNIT_TEST("T17.18", "a seq or rate table that does not match fails at open",  t17_18_bad_tables),
    UNIT_TEST("T17.19", "a frame the file cannot supply is an error",            t17_19_broken_frame_blobs),
    UNIT_TEST("T17.20", "cancellation stops open, first, next and seek",         t17_20_cancellation_stops_the_walk),
    UNIT_TEST("T17.23", "the step tables are heap allocated",                    t17_23_step_tables_are_heap_allocated),
    UNIT_TEST("T17.24", "the shipped hourglass.ani opens and plays",             t17_24_the_reference_hourglass),
    UNIT_TEST("T17.25", "a monochrome cursor entry decodes",                     t17_25_monochrome_cursor_entry),
    INTEGRATION_TEST("T17.13", "an animated cursor plays on screen",             t17_13_ani_on_screen),
    INTEGRATION_TEST("T17.14", "looping off ends the run, looping on wraps",     t17_14_loop_off_and_on),
    INTEGRATION_TEST("T17.15", "a cursor has no play state and steps its entries", t17_15_cursor_on_screen),
    INTEGRATION_TEST("T17.21", "streamed and cached animated cursors",           t17_21_streaming_residency),
    INTEGRATION_TEST("T17.22", "a .cur and an .ani navigate with zoom and pan",  t17_22_cursors_in_the_view_order),
    TEST_TABLE_END
};
