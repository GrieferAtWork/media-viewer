#include "test_phase0.h"
#include "test_core.h"
#include "fixtures.h"

#include <string.h>
#include <stdlib.h>

#include "../window.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../input.h"
#include "../clock.h"
#include "../stubs.h"
#include "../util.h"

/* ------------------------------------------------------------- helpers */

static int count_pixels_equal(const Frame* f, int x0, int y0, int x1, int y1,
                              int r, int g, int b)
{
    int n = 0;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            int pr, pg, pb, pa;
            if (frame_px(f, x, y, &pr, &pg, &pb, &pa) &&
                pr == r && pg == g && pb == b) n++;
        }
    return n;
}

/* PNG chunk-chain sanity: stb compresses IDAT, so the byte count is not
   predictable, but the chunk layout and IHDR dimensions are. */
static void expect_png_structure(const char* raw, size_t len, int want_w, int want_h,
                                 const char* test_id)
{
    const char magic[8] = { (char)0x89, 'P', 'N', 'G', '\r', '\n', '\x1a', '\n' };
    expect(len >= 8 && memcmp(raw, magic, 8) == 0, test_id,
           "written file is not a PNG (%lu bytes read)", (unsigned long)len);

    size_t pos = 8;
    int saw_ihdr = 0, saw_iend = 0, chunks = 0;
    while (pos + 8 <= len) {
        unsigned long clen = ((unsigned long)(unsigned char)raw[pos]     << 24) |
                             ((unsigned long)(unsigned char)raw[pos + 1] << 16) |
                             ((unsigned long)(unsigned char)raw[pos + 2] << 8)  |
                             (unsigned long)(unsigned char)raw[pos + 3];
        char type[5];
        memcpy(type, raw + pos + 4, 4);
        type[4] = '\0';

        expect(pos + 12 + clen <= len, test_id,
               "PNG chunk '%s' claims %lu bytes in a %lu-byte file",
               type, (unsigned long)clen, (unsigned long)len);

        if (strcmp(type, "IHDR") == 0) {
            saw_ihdr = 1;
            unsigned long iw = ((unsigned long)(unsigned char)raw[pos + 8]  << 24) |
                               ((unsigned long)(unsigned char)raw[pos + 9]  << 16) |
                               ((unsigned long)(unsigned char)raw[pos + 10] << 8)  |
                               (unsigned long)(unsigned char)raw[pos + 11];
            unsigned long ih = ((unsigned long)(unsigned char)raw[pos + 12] << 24) |
                               ((unsigned long)(unsigned char)raw[pos + 13] << 16) |
                               ((unsigned long)(unsigned char)raw[pos + 14] << 8)  |
                               (unsigned long)(unsigned char)raw[pos + 15];
            expect((int)iw == want_w && (int)ih == want_h, test_id,
                   "IHDR says %lux%lu, the fixture is %dx%d", iw, ih, want_w, want_h);
        } else if (strcmp(type, "IEND") == 0) {
            saw_iend = 1;
            break;
        }

        chunks++;
        pos += 12 + clen;
    }

    expect(saw_ihdr && saw_iend && chunks >= 2, test_id,
           "PNG chunk chain is broken (%d chunk(s), IEND %s)",
           chunks, saw_iend ? "present" : "missing");
}

/* --------------------------------------------------------------- T0.1 */

static void t0_1_negative_probe(void)
{
    Frame* f = frame_capture();
    expect(f != NULL, "T0.1", "frame_capture() returned NULL: %s",
           util_last_error() ? util_last_error() : "no window yet");
    if (!f) return;

    /* A deliberately false assertion must be caught... */
    test_probe_begin();
    expect(0, "T0.1-probe", "deliberately false assertion");
    int caught = test_probe_end();
    expect(caught == 1, "T0.1",
           "harness did not detect the failing probe (caught=%d)", caught);

    /* ...and a passing one inside a probe must not be counted as a failure. */
    test_probe_begin();
    expect(1, "T0.1-probe", "this assertion passes");
    int false_positives = test_probe_end();
    expect(false_positives == 0, "T0.1",
           "probe counted a passing assertion as a failure (%d)", false_positives);

    /* Pixel-level probing must notice a wrong colour and dump a PNG. */
    test_probe_begin();
    expect_region_is(f, 0, 0, 3, 3, 255, 0, 0, 255, "T0.1-probe-region",
                     "top-left corner (impossibly red)");
    int region_caught = test_probe_end();
    expect(region_caught >= 1, "T0.1",
           "region probe did not detect the wrong colour");

    char* dump = heap_join_path(selftest_dir(), "fail-T0.1-probe-region.png");
    int w = 0, h = 0;
    unsigned char* dumped = fixture_decode_rgba(dump, &w, &h);
    expect(dumped != NULL, "T0.1", "failure PNG dump '%s' was not written", dump);
    if (dumped) {
        expect(w == f->w && h == f->h, "T0.1",
              "failure dump is %dx%d but the frame was %dx%d", w, h, f->w, f->h);

        Frame dumped_frame = { w, h, dumped };
        int r, g, b, a;
        int red_found = 0;
        for (int x = 0; x <= 3 && !red_found; ++x)
            if (frame_px(&dumped_frame, x, 0, &r, &g, &b, &a) &&
                r == 255 && g == 0 && b == 0) red_found = 1;
        expect(red_found, "T0.1", "failure dump does not mark the region in red");
        free(dumped);
    }
    free(dump);

    frame_free(f);
}

/* --------------------------------------------------------------- T0.2 */

static void t0_2_window_and_capture(void)
{
    HWND hwnd = window_handle();
    expect(hwnd != NULL, "T0.2", "the window was not created");
    if (!hwnd) return;

    int w = 0, h = 0;
    window_get_client_size(&w, &h);
    expect(w == 800 && h == 600, "T0.2", "client area is %dx%d, expected 800x600", w, h);

    ui_invalidate();
    Frame* f = frame_capture();
    expect(f != NULL, "T0.2", "frame_capture() failed: %s", util_last_error());
    if (!f) return;

    expect(f->w == w && f->h == h, "T0.2",
           "captured frame is %dx%d but the client area is %dx%d", f->w, f->h, w, h);

    int br = 0, bg = 0, bb = 0;
    render_get_display_background(&br, &bg, &bb);

    int black_pixels = count_pixels_equal(f, 0, 0, w - 1, h - 1, 0, 0, 0);
    expect(w * h - black_pixels > 0, "T0.2", "the captured frame is entirely black");

    expect_region_is(f, 0, 0, 0, 0, br, bg, bb, 255, "T0.2", "display background");

    int bar_h = ui_bar_height();
    int bar_top = h - bar_h;
    expect(bar_h > 0, "T0.2", "the control bar is not visible");

    int kr, kg, kb;
    render_get_bar_background(&kr, &kg, &kb);
    expect_region_is(f, w - 40, bar_top + 4, w - 10, h - 4, kr, kg, kb, 255,
                     "T0.2", "control-bar band");

    /* The placeholder status line must actually render above the bar. */
    int text_pixels = 0;
    for (int y = 0; y < bar_top; ++y)
        for (int x = 0; x < w; ++x) {
            int pr, pg, pb, pa;
            if (frame_px(f, x, y, &pr, &pg, &pb, &pa) &&
                (pr != br || pg != bg || pb != bb)) text_pixels++;
        }
    expect(text_pixels > 20, "T0.2",
           "no status text rendered above the control bar (%d non-background pixels)",
           text_pixels);

    frame_free(f);
}

/* --------------------------------------------------------------- T0.3 */

static void t0_3_fixture_roundtrip(void)
{
    const int W = 16, H = 12;
    const unsigned int SEED = 42;

    /* Fixtures must land in build\selftest\media, never in the current
       directory: a bare relative path would pollute the repo. */
    char* first = fixture_path("t03_seed.png");
    expect(strstr(first, "selftest") != NULL, "T0.3",
           "fixture path '%s' is not inside the self-test directory", first);
    expect(selftest_media_dir() != NULL && selftest_dir() != NULL, "T0.3",
           "the self-test directories were not initialised");
    free(first);

    expect(fixture_write_png ("t03_seed.png", W, H, SEED), "T0.3", "could not write t03_seed.png");
    expect(fixture_write_bmp ("t03_seed.bmp", W, H, SEED), "T0.3", "could not write t03_seed.bmp");
    expect(fixture_write_ppm ("t03_seed.ppm", W, H, SEED), "T0.3", "could not write t03_seed.ppm");
    expect(fixture_write_pgm ("t03_seed.pgm", W, H, SEED), "T0.3", "could not write t03_seed.pgm");
    expect(fixture_write_tga ("t03_seed.tga", W, H, SEED), "T0.3", "could not write t03_seed.tga");

    /* PNG magic bytes + exact pixels after a write/read round trip. */
    char* png = fixture_path("t03_seed.png");
    size_t len = 0;
    char* raw = heap_read_file(png, &len);
    expect(raw != NULL, "T0.3", "could not read back %s", png);
    if (raw) {
        const char magic[8] = { (char)0x89, 'P', 'N', 'G', '\r', '\n', '\x1a', '\n' };
        expect(len >= 8 && memcmp(raw, magic, 8) == 0, "T0.3",
              "written file is not a PNG (%lu bytes read)", (unsigned long)len);
        expect_png_structure(raw, len, W, H, "T0.3");
        free(raw);
    }

    int w = 0, h = 0;
    unsigned char* rgba = fixture_decode_rgba(png, &w, &h);
    expect(rgba != NULL, "T0.3", "PNG decode failed: %s", util_last_error());
    if (rgba) {
        expect(w == W && h == H, "T0.3", "decoded %dx%d, expected %dx%d", w, h, W, H);

        const int probes[4][2] = { { 0, 0 }, { W - 1, H - 1 }, { 7, 5 }, { 3, 11 } };
        for (int p = 0; p < 4; ++p) {
            int x = probes[p][0], y = probes[p][1];
            int er, eg, eb, ea, ar, ag, ab;
            fixture_expected_pixel(SEED, x, y, &er, &eg, &eb, &ea);
            size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4;
            ar = rgba[i]; ag = rgba[i + 1]; ab = rgba[i + 2];
            expect(ar == er && ag == eg && ab == eb, "T0.3",
                   "pixel (%d,%d) = %d,%d,%d but the seed model says %d,%d,%d",
                   x, y, ar, ag, ab, er, eg, eb);
        }
        free(rgba);
    }

    /* The same seed must round-trip through the other writers. */
    const int px = 4, py = 9;
    int er, eg, eb, ea;
    fixture_expected_pixel(SEED, px, py, &er, &eg, &eb, &ea);

    const char* others[] = { "t03_seed.bmp", "t03_seed.ppm", "t03_seed.pgm", "t03_seed.tga" };
    for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); ++i) {
        char* p = fixture_path(others[i]);
        int dw = 0, dh = 0;
        unsigned char* dec = fixture_decode_rgba(p, &dw, &dh);
        expect(dec != NULL, "T0.3", "could not decode fixture %s: %s",
               p, util_last_error());
        if (dec) {
            expect(dw == W && dh == H, "T0.3", "%s decodes to %dx%d, expected %dx%d",
                   p, dw, dh, W, H);
            size_t off = ((size_t)py * (size_t)dw + (size_t)px) * 4;
            int r = dec[off], g = dec[off + 1], b = dec[off + 2];
            if (strstr(others[i], "pgm")) {
                int gray = (er * 299 + eg * 587 + eb * 114) / 1000;
                expect(r >= gray - 1 && r <= gray + 1, "T0.3",
                       "%s pixel is %d, expected luminance %d", p, r, gray);
            } else {
                expect(r == er && g == eg && b == eb, "T0.3",
                       "%s pixel (%d,%d) = %d,%d,%d, expected %d,%d,%d",
                       p, px, py, r, g, b, er, eg, eb);
            }
            free(dec);
        }
        free(p);
    }
    free(png);
}

/* --------------------------------------------------------------- T0.4 */

static void t0_4_capture_is_deterministic(void)
{
    ui_invalidate();

    Frame* a = frame_capture();
    Frame* b = frame_capture();
    expect(a && b, "T0.4", "frame_capture() failed");
    if (!a || !b) { frame_free(a); frame_free(b); return; }

    expect(a->w == b->w && a->h == b->h, "T0.4",
           "consecutive captures have different sizes: %dx%d vs %dx%d",
           a->w, a->h, b->w, b->h);

    size_t bytes = (size_t)a->w * a->h * 4;
    int diff = 0;
    if (a->w == b->w && a->h == b->h)
        for (size_t i = 0; i < bytes; ++i)
            if (a->rgba[i] != b->rgba[i]) diff++;

    expect(diff == 0, "T0.4", "%d of %zu bytes differ between two captures",
           diff, bytes);

    /* A forced redraw must produce byte-identical output (no flicker). */
    ui_invalidate();
    Frame* c = frame_capture();
    expect(c != NULL, "T0.4", "third capture failed");
    if (c) {
        int diff2 = 0;
        if (c->w == a->w && c->h == a->h)
            for (size_t i = 0; i < bytes; ++i)
                if (a->rgba[i] != c->rgba[i]) diff2++;
        expect(diff2 == 0, "T0.4", "explicit ui_invalidate() changed %d bytes", diff2);
        frame_free(c);
    }

    frame_free(a);
    frame_free(b);
}

/* --------------------------------------------------------------- T0.5 */

static void t0_5_time_budget(void)
{
    expect(test_budget_would_trip(TEST_BUDGET_MS + 1) == 1, "T0.5",
           "budget check does not trip at %d ms", TEST_BUDGET_MS + 1);
    expect(test_budget_would_trip(TEST_BUDGET_MS) == 0, "T0.5",
           "budget check trips at exactly the budget (%d ms)", TEST_BUDGET_MS);
    expect(test_budget_would_trip(0) == 0, "T0.5", "budget check trips on a 0 ms test");

    expect(test_budget_tripped() == 0, "T0.5",
           "the budget fired although this test took %lld ms", test_elapsed_ms());
    expect(test_elapsed_ms() < TEST_BUDGET_MS / 2, "T0.5",
           "the harness itself is slow: %lld ms so far", test_elapsed_ms());
}

/* --------------------------------------------------------------- T0.6 */

static void t0_6_input_injection(void)
{
    expect(ui_bar_control("fullscreen") != NULL, "T0.6",
           "the 'fullscreen' control is not registered with the input layer");
    expect(ui_click_button("does-not-exist") == 0, "T0.6",
           "clicking an unknown control id did not fail cleanly");

    int before = input_command_exec_count(CMD_FULLSCREEN);
    expect(ui_click_button("fullscreen") == 1, "T0.6", "BM_CLICK on 'fullscreen' failed");
    expect(input_command_exec_count(CMD_FULLSCREEN) == before + 1, "T0.6",
           "clicking the button did not dispatch CMD_FULLSCREEN");
    expect(window_is_fullscreen() == 1, "T0.6", "the window did not enter fullscreen");

    int mw = 0, mh = 0;
    window_monitor_size(&mw, &mh);
    int w = 0, h = 0;
    window_get_client_size(&w, &h);
    expect(w == mw && h == mh, "T0.6",
           "fullscreen client is %dx%d, the monitor is %dx%d", w, h, mw, mh);

    expect(ui_bar_is_visible() == 0, "T0.6", "the control bar is still visible in fullscreen");
    Frame* f = frame_capture();
    if (f) {
        int br, bg, bb;
        render_get_display_background(&br, &bg, &bb);
        expect_region_is(f, 0, h - 1, w - 1, h - 1, br, bg, bb, 255, "T0.6",
                         "control bar removed in fullscreen");
        frame_free(f);
    }

    ui_send_key(VK_ESCAPE);
    expect(window_is_fullscreen() == 0, "T0.6", "ESC did not leave fullscreen");
    window_get_client_size(&w, &h);
    expect(w == 800 && h == 600, "T0.6",
           "after leaving fullscreen the client is %dx%d, expected 800x600", w, h);

    ui_mouse_move(120, 240);
    expect(input_cursor_x() == 120 && input_cursor_y() == 240, "T0.6",
           "WM_MOUSEMOVE was not handled (got %d,%d)", input_cursor_x(), input_cursor_y());

    int wheel0 = input_wheel_accum();
    ui_mouse_wheel(100, 100, 120);
    expect(input_wheel_accum() - wheel0 == 120, "T0.6",
           "WM_MOUSEWHEEL delta lost (got %d, expected 120)",
           input_wheel_accum() - wheel0);

    ui_mouse_drag(10, 20, 70, 80);
    expect(input_drag_active() == 0, "T0.6", "the drag is still active after mouse-up");
    expect(input_drag_start_x() == 10 && input_drag_start_y() == 20 &&
           input_drag_end_x() == 70 && input_drag_end_y() == 80, "T0.6",
           "drag recorded as (%d,%d)->(%d,%d)",
           input_drag_start_x(), input_drag_start_y(),
           input_drag_end_x(), input_drag_end_y());
}

/* --------------------------------------------------------------- T0.7 */

static int g_clock_ticks = 0;

static void clock_tick(void* ctx, int delta_ms)
{
    (void)ctx; (void)delta_ms;
    g_clock_ticks++;
}

static void t0_7_clock_and_stubs(void)
{
    expect(clock_live_count() == 0, "T0.7",
           "%d clock(s) live before anything plays (idle CPU would not be 0)",
           clock_live_count());

    Clock* c = clock_create(clock_tick, NULL);
    expect(c != NULL, "T0.7", "clock_create() failed");
    if (!c) return;

    clock_set_active(c);
    clock_resume(c);
    expect(clock_live_count() == 1, "T0.7", "the clock is not registered as live");
    expect(clock_active() == c, "T0.7", "the active clock is not the one created");

    g_clock_ticks = 0;
    clock_advance(c, 40);
    clock_advance(c, 40);
    expect(g_clock_ticks == 2, "T0.7", "the clock fired %d tick(s), expected 2", g_clock_ticks);
    expect(clock_now_ms() == 80, "T0.7", "clock_now_ms() is %lld, expected 80", clock_now_ms());

    clock_pause(c);
    clock_advance(c, 40);
    expect(clock_now_ms() == 80, "T0.7",
           "a paused clock still advanced (to %lld ms)", clock_now_ms());

    clock_delete(c);
    expect(clock_live_count() == 0, "T0.7", "the clock was not removed on delete");
    expect(clock_active() == NULL, "T0.7", "a deleted clock is still active");

    expect(selftest_mode() == 1, "T0.7", "the binary is not in self-test mode");

    open_externally("C:\\selftest\\sample.jpg");
    expect(test_last_open() != NULL &&
           strcmp(test_last_open(), "C:\\selftest\\sample.jpg") == 0,
           "T0.7", "open_externally recorded '%s'",
           test_last_open() ? test_last_open() : "(null)");

    show_in_explorer("C:\\selftest\\folder");
    expect(test_last_explorer() != NULL &&
           strcmp(test_last_explorer(), "C:\\selftest\\folder") == 0,
           "T0.7", "show_in_explorer recorded '%s'",
           test_last_explorer() ? test_last_explorer() : "(null)");

    short pcm[4] = { 100, -32768, 5, 7 };
    long before = test_audio_sample_count();
    audio_sink_write(pcm, 4);
    expect(test_audio_sample_count() - before == 4, "T0.7",
           "the null audio sink counted %ld samples", test_audio_sample_count() - before);
    expect(test_audio_peak() >= 32768, "T0.7", "audio peak is %d", test_audio_peak());
}

void register_phase0_tests(void)
{
    test_register("T0.1", "harness negative probe",            t0_1_negative_probe);
    test_register("T0.2", "window exists and captures",        t0_2_window_and_capture);
    test_register("T0.3", "fixture factory round trip",        t0_3_fixture_roundtrip);
    test_register("T0.4", "capture is deterministic",          t0_4_capture_is_deterministic);
    test_register("T0.5", "per-test time budget",              t0_5_time_budget);
    test_register("T0.6", "programmatic input injection",      t0_6_input_injection);
    test_register("T0.7", "clock lifecycle + stubbed effects", t0_7_clock_and_stubs);
}
