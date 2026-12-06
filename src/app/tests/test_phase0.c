#include "../definc.h"
//

#include "test_phase0.h"
#include "test_core.h"
#include "fixtures.h"

#include <string.h>
#include <stdlib.h>

#include "../window.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../config.h"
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
static void expect_png_structure(const char* raw, size_t len, int want_w, int want_h)
{
    const char magic[8] = { (char)0x89, 'P', 'N', 'G', '\r', '\n', '\x1a', '\n' };
    expect(len >= 8 && memcmp(raw, magic, 8) == 0,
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

        expect(pos + 12 + clen <= len,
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
            expect((int)iw == want_w && (int)ih == want_h,
                   "IHDR says %lux%lu, the fixture is %dx%d", iw, ih, want_w, want_h);
        } else if (strcmp(type, "IEND") == 0) {
            saw_iend = 1;
            break;
        }

        chunks++;
        pos += 12 + clen;
    }

    expect(saw_ihdr && saw_iend && chunks >= 2,
           "PNG chunk chain is broken (%d chunk(s), IEND %s)",
           chunks, saw_iend ? "present" : "missing");
}

/* --------------------------------------------------------------- T0.1 */

static void t0_1_negative_probe(void)
{
    Frame* f = frame_capture();
    expect(f != NULL, "frame_capture() returned NULL: %s",
           util_last_error() ? util_last_error() : "no window yet");
    if (!f) return;

    /* A deliberately false assertion must be caught... */
    test_probe_begin();
    expect(0, "deliberately false assertion");
    int caught = test_probe_end();
    expect(caught == 1, "harness did not detect the failing probe (caught=%d)", caught);

    /* ...and a passing one inside a probe must not be counted as a failure. */
    test_probe_begin();
    expect(1, "this assertion passes");
    int false_positives = test_probe_end();
    expect(false_positives == 0,
           "probe counted a passing assertion as a failure (%d)", false_positives);

    /* Pixel probing must notice a wrong colour and dump a PNG. */
    test_probe_begin();
    expect_region_is(f, 0, 0, 3, 3, 255, 0, 0, 255, "top-left corner (impossibly red)");
    int region_caught = test_probe_end();
    expect(region_caught >= 1, "the region probe did not detect the wrong colour");

    char* dump = heap_join_path(selftest_dir(), "fail-T0.1.png");
    int w = 0, h = 0;
    unsigned char* dumped = fixture_decode_rgba(dump, &w, &h);
    expect(dumped != NULL, "failure PNG dump '%s' was not written", dump);
    if (dumped) {
        expect(w == f->w && h == f->h,
               "failure dump is %dx%d but the frame was %dx%d", w, h, f->w, f->h);

        Frame dumped_frame = { w, h, dumped };
        int r, g, b, a, red_found = 0;
        for (int x = 0; x <= 3 && !red_found; ++x)
            if (frame_px(&dumped_frame, x, 0, &r, &g, &b, &a) &&
                r == 255 && g == 0 && b == 0) red_found = 1;
        expect(red_found, "the failure dump does not mark the region in red");
        free(dumped);
    }
    free(dump);

    /* A region outside the frame is an error, not a silently skipped check. */
    test_probe_begin();
    expect_region_is(f, f->w - 1, f->h - 1, f->w + 5, f->h + 5, 0, 0, 0, 255,
                     "region running past the frame edge");
    expect(test_probe_end() == 1,
           "an out-of-frame region was not rejected as a bad assertion");

    frame_free(f);
}

/* --------------------------------------------------------------- T0.2 */

static void t0_2_window_and_capture(void)
{
    HWND hwnd = window_handle();
    expect(hwnd != NULL, "the window was not created");
    if (!hwnd) return;

    int dpi = (int)window_dpi();
    int want_w = dpi_scale(config()->logical_w, (UINT)dpi);
    int want_h = dpi_scale(config()->logical_h, (UINT)dpi);

    int w = 0, h = 0;
    window_get_client_size(&w, &h);
    expect(w == want_w && h == want_h,
          "client area is %dx%d, expected the DPI-scaled default %dx%d "
          "(logical %dx%d at %d dpi)", w, h, want_w, want_h,
          config()->logical_w, config()->logical_h, dpi);

    ui_invalidate();
    Frame* f = frame_capture();
    expect(f != NULL, "frame_capture() failed: %s", util_last_error());
    if (!f) return;

    expect(f->w == w && f->h == h,
          "captured frame is %dx%d but the client area is %dx%d", f->w, f->h, w, h);

    const Config* c = config();
    int black_pixels = count_pixels_equal(f, 0, 0, w - 1, h - 1,
                                         c->display_bg[0], c->display_bg[1], c->display_bg[2]);
    expect(w * h - black_pixels > 0, "the captured frame is entirely the background colour");

    expect_region_is(f, 0, 0, 0, 0, c->display_bg[0], c->display_bg[1],
                     c->display_bg[2], 255, "display background");

    int bar_h = ui_bar_height();
    expect(bar_h == dpi_scale(c->bar_height, (UINT)dpi),
          "the bar is %d device pixels tall; config says %d logical at %d dpi",
          bar_h, c->bar_height, dpi);
    expect(bar_h == dpi_scale(c->button_h + 2 * c->bar_pad, (UINT)dpi),
          "the bar (%d px) does not fit a padded row of buttons "
          "(button %d + 2 x pad %d logical)", bar_h, c->button_h, c->bar_pad);

    int bar_top = h - bar_h;
    expect(bar_top > 0, "the control bar fills the whole client area");

    /* The band boundary is exactly ui_bar_height(): bar colour below,
       display background above. */
    expect_region_is(f, w - 40, bar_top, w - 10, h - 1,
                     c->bar_bg[0], c->bar_bg[1], c->bar_bg[2], 255,
                     "control-bar band");
    expect_region_is(f, 0, bar_top - 1, w - 1, bar_top - 1,
                     c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                     "row just above the control bar");

    /* The placeholder status line must actually render above the bar. */
    int text_pixels = 0;
    for (int y = 0; y < bar_top; ++y)
        for (int x = 0; x < w; ++x) {
            int pr, pg, pb, pa;
            if (frame_px(f, x, y, &pr, &pg, &pb, &pa) &&
                (pr != c->display_bg[0] || pg != c->display_bg[1] ||
                 pb != c->display_bg[2])) text_pixels++;
        }
    expect(text_pixels > 20,
           "no status text rendered above the control bar (%d non-background pixels)",
           text_pixels);

    frame_free(f);
}

/* --------------------------------------------------------------- T0.3 */

static void t0_3_config_seam(void)
{
    int w = 0, h = 0;
    window_get_client_size(&w, &h);
    UINT dpi = window_dpi();

    config_set_colour("display-background", 0x12, 0x34, 0x56);
    config_set_colour("bar-background",     0xFE, 0xDC, 0xBA);
    config_set_colour("text-color",         0x01, 0x02, 0x03);
    ui_invalidate();

    Frame* f = frame_capture();
    expect(f != NULL, "frame_capture() failed: %s", util_last_error());
    if (f) {
        expect_region_is(f, 0, 0, 0, 0, 0x12, 0x34, 0x56, 255,
                         "display background after a config change");
        int bar_top = h - ui_bar_height();
        expect_region_is(f, w - 40, bar_top + 2, w - 10, h - 1,
                         0xFE, 0xDC, 0xBA, 255, "bar colour after a config change");
        frame_free(f);
    }

    /* A taller band moves the boundary; the window is not recreated. */
    config_set_int("bar-height", 80);
    ui_invalidate();
    f = frame_capture();
    if (f) {
        int bar_h = ui_bar_height();
        expect(bar_h == dpi_scale(80, dpi),
               "bar height did not follow the config (%d px, expected %d)",
               bar_h, dpi_scale(80, dpi));
        int bar_top = f->h - bar_h;
        expect_region_is(f, 0, bar_top, f->w - 1, f->h - 1,
                         0xFE, 0xDC, 0xBA, 255, "the taller bar band");
        expect_region_is(f, 0, bar_top - 1, f->w - 1, bar_top - 1,
                         0x12, 0x34, 0x56, 255, "background above the taller bar");
        frame_free(f);
    }

    /* The band can never be smaller than a padded row of buttons. */
    config_set_int("bar-height", 1);
    expect(config()->bar_height == config()->button_h + 2 * config()->bar_pad,
           "a bar height of 1 logical px was not clamped to %d",
           config()->button_h + 2 * config()->bar_pad);

    /* Invalid values are ignored, not applied. */
    config_set_int("bar-height", -5);
    config_set_int("window-width", 0);
    config_set_int("window-height", 0);
    config_set_int("font-size", 0);
    expect(config()->logical_w == 800 && config()->logical_h == 600,
           "rejecting window-width=0 still changed the size to %dx%d",
           config()->logical_w, config()->logical_h);

    /* Fullscreen respects the hide-bar setting. */
    config_reset();
    expect(config()->display_bg[0] == 0x00 &&
           config()->bar_bg[0] == 0x33 &&
           config()->bar_height == 40 &&
           config()->fullscreen_hides_bar == 1,
           "config_reset() did not restore the defaults");

    config_set_bool("fullscreen-hides-bar", 0);
    window_set_fullscreen(1);
    expect(ui_bar_is_visible() == 1,
           "the bar stayed hidden in fullscreen although hiding is disabled");
    window_set_fullscreen(0);
    config_reset();
}

/* --------------------------------------------------------------- T0.4 */

static void t0_4_fixture_roundtrip(void)
{
    const int W = 16, H = 12;
    const unsigned int SEED = 42;

    /* Fixtures must land in build\selftest\media, never in the current
       directory: a bare relative path would pollute the repo. */
    char* first = fixture_path("t03_seed.png");
    expect(strstr(first, "selftest") != NULL,
           "fixture path '%s' is not inside the self-test directory", first);
    expect(selftest_media_dir() != NULL && selftest_dir() != NULL,
           "the self-test directories were not initialised");
    free(first);

    expect(fixture_write_png ("t03_seed.png", W, H, SEED), "could not write t03_seed.png");
    expect(fixture_write_bmp ("t03_seed.bmp", W, H, SEED), "could not write t03_seed.bmp");
    expect(fixture_write_ppm ("t03_seed.ppm", W, H, SEED), "could not write t03_seed.ppm");
    expect(fixture_write_pgm ("t03_seed.pgm", W, H, SEED), "could not write t03_seed.pgm");
    expect(fixture_write_tga ("t03_seed.tga", W, H, SEED), "could not write t03_seed.tga");

    char* png = fixture_path("t03_seed.png");
    size_t len = 0;
    char* raw = heap_read_file(png, &len);
    expect(raw != NULL, "could not read back %s", png);
    if (raw) {
        expect_png_structure(raw, len, W, H);

        /* A bounded head read returns exactly the requested prefix. */
        size_t hlen = 0;
        char* head = heap_read_file_head(png, 8, &hlen);
        expect(head != NULL && hlen == 8,
               "heap_read_file_head asked for 8 bytes and got %lu",
               (unsigned long)hlen);
        expect(head && memcmp(head, raw, 8) == 0,
               "the head read does not match the start of the file");
        free(head);

        size_t full_len = 0;
        char* big_head = heap_read_file_head(png, len + 100, &full_len);
        expect(big_head && full_len == len,
               "a head read larger than the file returned %lu of %lu bytes",
               (unsigned long)full_len, (unsigned long)len);
        free(big_head);

        free(raw);
    }

    int w = 0, h = 0;
    unsigned char* rgba = fixture_decode_rgba(png, &w, &h);
    expect(rgba != NULL, "PNG decode failed: %s", util_last_error());
    if (rgba) {
        expect(w == W && h == H, "decoded %dx%d, expected %dx%d", w, h, W, H);

        const int probes[4][2] = { { 0, 0 }, { W - 1, H - 1 }, { 7, 5 }, { 3, 11 } };
        for (int p = 0; p < 4; ++p) {
            int x = probes[p][0], y = probes[p][1];
            int er, eg, eb, ea, ar, ag, ab;
            fixture_expected_pixel(SEED, x, y, &er, &eg, &eb, &ea);
            size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4;
            ar = rgba[i]; ag = rgba[i + 1]; ab = rgba[i + 2];
            expect(ar == er && ag == eg && ab == eb,
                   "pixel (%d,%d) = %d,%d,%d but the seed model says %d,%d,%d",
                   x, y, ar, ag, ab, er, eg, eb);
        }
        free(rgba);
    }

    /* The same seed round-trips through the other writers. */
    const int px = 4, py = 9;
    int er, eg, eb, ea;
    fixture_expected_pixel(SEED, px, py, &er, &eg, &eb, &ea);

    const char* others[] = { "t03_seed.bmp", "t03_seed.ppm", "t03_seed.pgm", "t03_seed.tga" };
    for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); ++i) {
        char* p = fixture_path(others[i]);
        int dw = 0, dh = 0;
        unsigned char* dec = fixture_decode_rgba(p, &dw, &dh);
        expect(dec != NULL, "could not decode fixture %s: %s", p, util_last_error());
        if (dec) {
            expect(dw == W && dh == H, "%s decodes to %dx%d, expected %dx%d",
                   p, dw, dh, W, H);
            size_t off = ((size_t)py * (size_t)dw + (size_t)px) * 4;
            int r = dec[off], g = dec[off + 1], b = dec[off + 2];
            if (strstr(others[i], "pgm")) {
                int gray = (er * 299 + eg * 587 + eb * 114) / 1000;
                expect(r >= gray - 1 && r <= gray + 1,
                       "%s pixel is %d, expected luminance %d", p, r, gray);
            } else {
                expect(r == er && g == eg && b == eb,
                       "%s pixel (%d,%d) = %d,%d,%d, expected %d,%d,%d",
                       p, px, py, r, g, b, er, eg, eb);
            }
            free(dec);
        }
        free(p);
    }
    free(png);
}

/* --------------------------------------------------------------- T0.5 */

static void t0_5_capture_is_deterministic(void)
{
    ui_invalidate();

    Frame* a = frame_capture();
    Frame* b = frame_capture();
    expect(a && b, "frame_capture() failed");
    if (!a || !b) { frame_free(a); frame_free(b); return; }

    expect(a->w == b->w && a->h == b->h,
           "consecutive captures have different sizes: %dx%d vs %dx%d",
           a->w, a->h, b->w, b->h);

    size_t bytes = (size_t)a->w * a->h * 4;
    int diff = 0;
    if (a->w == b->w && a->h == b->h)
        for (size_t i = 0; i < bytes; ++i)
            if (a->rgba[i] != b->rgba[i]) diff++;

    expect(diff == 0, "%d of %zu bytes differ between two captures", diff, bytes);

    /* A forced redraw must produce byte-identical output (no flicker). */
    ui_invalidate();
    Frame* c = frame_capture();
    expect(c != NULL, "third capture failed");
    if (c) {
        int diff2 = 0;
        if (c->w == a->w && c->h == a->h)
            for (size_t i = 0; i < bytes; ++i)
                if (a->rgba[i] != c->rgba[i]) diff2++;
        expect(diff2 == 0, "an explicit ui_invalidate() changed %d bytes", diff2);
        frame_free(c);
    }

    frame_free(a);
    frame_free(b);
}

/* --------------------------------------------------------------- T0.6 */

static void t0_6_time_budget(void)
{
    expect(test_budget_would_trip(TEST_BUDGET_MS + 1) == 1,
           "the budget check does not trip at %d ms", TEST_BUDGET_MS + 1);
    expect(test_budget_would_trip(TEST_BUDGET_MS) == 0,
           "the budget check trips at exactly the budget (%d ms)", TEST_BUDGET_MS);
    expect(test_budget_would_trip(0) == 0, "the budget check trips on a 0 ms test");

    expect(test_budget_tripped() == 0,
           "the budget fired although this test took %lld ms", test_elapsed_ms());
    expect(test_elapsed_ms() < TEST_BUDGET_MS / 2,
           "the harness itself is slow: %lld ms so far", test_elapsed_ms());
}

/* --------------------------------------------------------------- T0.7 */

static void t0_7_input_injection(void)
{
    expect(ui_bar_control("fullscreen") != NULL,
           "the 'fullscreen' control is not registered with the input layer");
    expect(ui_click_button("does-not-exist") == 0,
           "clicking an unknown control id did not fail cleanly");

    /* A press/release without movement is a click, not a drag. */
    int clicks0 = input_click_count();
    int drags0  = input_drag_count();
    ui_mouse_click(30, 40);
    expect(input_click_count() == clicks0 + 1,
           "ui_mouse_click recorded %d clicks", input_click_count() - clicks0);
    expect(input_drag_count() == drags0,
           "a stationary press/release was counted as a drag");
    expect(input_last_click_x() == 30 && input_last_click_y() == 40,
           "the click position was recorded as (%d,%d)",
           input_last_click_x(), input_last_click_y());

    /* Moving while held down is a drag, and is not a click. */
    ui_mouse_drag(10, 20, 70, 80);
    expect(input_drag_count() == drags0 + 1,
           "ui_mouse_drag recorded %d drags", input_drag_count() - drags0);
    expect(input_click_count() == clicks0 + 1,
           "the drag was also counted as a click");
    expect(input_drag_active() == 0, "the drag is still active after mouse-up");
    expect(input_drag_start_x() == 10 && input_drag_start_y() == 20 &&
           input_drag_end_x() == 70 && input_drag_end_y() == 80,
           "drag recorded as (%d,%d)->(%d,%d)",
           input_drag_start_x(), input_drag_start_y(),
           input_drag_end_x(), input_drag_end_y());

    /* Clicking the button dispatches its command. */
    int fullscreen_before = input_command_exec_count(CMD_FULLSCREEN);
    expect(ui_click_button("fullscreen") == 1, "BM_CLICK on 'fullscreen' failed");
    expect(input_command_exec_count(CMD_FULLSCREEN) == fullscreen_before + 1,
           "clicking the button did not dispatch CMD_FULLSCREEN");
    expect(window_is_fullscreen() == 1, "the window did not enter fullscreen");

    int mw = 0, mh = 0;
    window_monitor_size(&mw, &mh);
    int w = 0, h = 0;
    window_get_client_size(&w, &h);
    expect(w == mw && h == mh, "fullscreen client is %dx%d, the monitor is %dx%d",
           w, h, mw, mh);
    expect(ui_bar_is_visible() == 0, "the control bar is still visible in fullscreen");

    Frame* f = frame_capture();
    if (f) {
        const Config* c = config();
        expect_region_is(f, 0, h - 1, w - 1, h - 1,
                         c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                         "control bar removed in fullscreen");
        frame_free(f);
    }

    /* Leaving fullscreen restores the bar the user had before entering it. */
    ui_send_key(VK_ESCAPE);
    expect(window_is_fullscreen() == 0, "ESC did not leave fullscreen");
    expect(ui_bar_is_visible() == 1, "the bar did not reappear after fullscreen");
    window_get_client_size(&w, &h);
    expect(w == dpi_scale(config()->logical_w, window_dpi()) &&
           h == dpi_scale(config()->logical_h, window_dpi()),
           "after leaving fullscreen the client is %dx%d", w, h);

    /* Double-click toggles fullscreen through the same dispatch path. */
    int dbl_before = input_command_exec_count(CMD_FULLSCREEN);
    ui_mouse_double_click(50, 50);
    expect(window_is_fullscreen() == 1, "a double-click did not enter fullscreen");
    expect(input_command_exec_count(CMD_FULLSCREEN) == dbl_before + 1,
           "the double-click did not dispatch a fullscreen command");

    int out_before = input_command_exec_count(CMD_EXIT_FULLSCREEN);
    ui_mouse_double_click(50, 50);
    expect(window_is_fullscreen() == 0, "a second double-click did not leave fullscreen");
    expect(input_command_exec_count(CMD_EXIT_FULLSCREEN) == out_before + 1,
           "the second double-click did not dispatch an exit-fullscreen command");

    ui_mouse_move(120, 240);
    expect(input_cursor_x() == 120 && input_cursor_y() == 240,
           "WM_MOUSEMOVE was not handled (got %d,%d)",
           input_cursor_x(), input_cursor_y());

    int wheel0 = input_wheel_accum();
    ui_mouse_wheel(100, 100, 120);
    expect(input_wheel_accum() - wheel0 == 120,
           "WM_MOUSEWHEEL delta lost (got %d, expected 120)",
           input_wheel_accum() - wheel0);
    /* WM_MOUSEWHEEL carries screen coordinates; the handler must turn them
       back into client coordinates before using them. */
    expect(input_cursor_x() == 100 && input_cursor_y() == 100,
           "the wheel position is not in client coordinates (got %d,%d)",
           input_cursor_x(), input_cursor_y());
}

/* --------------------------------------------------------------- T0.8 */

static int g_clock_ticks = 0;

static void clock_tick(void* ctx, int delta_ms)
{
    (void)ctx; (void)delta_ms;
    g_clock_ticks++;
}

static void t0_8_clock_and_stubs(void)
{
    expect(clock_live_count() == 0,
           "%d clock(s) live before anything plays (idle CPU would not be 0)",
           clock_live_count());

    Clock* c = clock_create(clock_tick, NULL);
    expect(c != NULL, "clock_create() failed");
    if (!c) return;

    clock_set_active(c);
    clock_resume(c);
    expect(clock_live_count() == 1, "the clock is not registered as live");
    expect(clock_active() == c, "the active clock is not the one created");

    g_clock_ticks = 0;
    clock_advance(c, 40);
    clock_advance(c, 40);
    expect(g_clock_ticks == 2, "the clock fired %d tick(s), expected 2", g_clock_ticks);
    expect(clock_now_ms() == 80, "clock_now_ms() is %lld, expected 80", clock_now_ms());

    clock_pause(c);
    clock_advance(c, 40);
    expect(clock_now_ms() == 80, "a paused clock still advanced (to %lld ms)",
           clock_now_ms());

    clock_delete(c);
    expect(clock_live_count() == 0, "the clock was not removed on delete");
    expect(clock_active() == NULL, "a deleted clock is still active");

    /* The registry has no fixed capacity: more clocks than any plausible
       small table must still be tracked and released. */
    Clock* many[24];
    int created = 0;
    for (int i = 0; i < 24; ++i) {
        many[i] = clock_create(clock_tick, NULL);
        if (many[i]) created++;
    }
    expect(created == 24, "only %d of 24 clocks were created", created);
    expect(clock_live_count() == 24, "the registry reports %d live clocks",
           clock_live_count());
    for (int i = 0; i < created; ++i) clock_delete(many[i]);
    expect(clock_live_count() == 0, "%d clocks remained after deleting them",
           clock_live_count());

    expect(selftest_mode() == 1, "the binary is not in self-test mode");

    open_externally("C:\\selftest\\sample.jpg");
    expect(test_last_open() != NULL &&
           strcmp(test_last_open(), "C:\\selftest\\sample.jpg") == 0,
           "open_externally recorded '%s'", test_last_open() ? test_last_open() : "(null)");

    show_in_explorer("C:\\selftest\\folder");
    expect(test_last_explorer() != NULL &&
           strcmp(test_last_explorer(), "C:\\selftest\\folder") == 0,
           "show_in_explorer recorded '%s'",
           test_last_explorer() ? test_last_explorer() : "(null)");

    short pcm[4] = { 100, -32768, 5, 7 };
    long before = test_audio_sample_count();
    audio_sink_write(pcm, 4);
    expect(test_audio_sample_count() - before == 4,
           "the null audio sink counted %ld samples", test_audio_sample_count() - before);
    expect(test_audio_peak() >= 32768, "audio peak is %d", test_audio_peak());
}

/* --------------------------------------------------------------- T0.9 */

static void t0_9_buffers_and_file_reads(void)
{
    /* An empty file is data, not an error. */
    char* empty = fixture_path("t09_empty.bin");
    expect(heap_write_file(empty, "", 0), "could not create the empty fixture");
    size_t len = 1;
    char* content = heap_read_file(empty, &len);
    expect(content != NULL, "reading an empty file reported an error: %s",
           util_last_error());
    expect(content && len == 0 && content[0] == '\0',
           "the empty file read as %lu bytes starting with %d",
           (unsigned long)len, content ? (unsigned char)content[0] : -1);
    free(content);

    char* missing = heap_read_file("C:\\definitely\\not\\here\\nope.bin", &len);
    expect(missing == NULL, "reading a missing file returned data instead of NULL");
    expect(util_last_error() && util_last_error()[0] != '\0',
           "the missing-file error message is empty");
    free(empty);

    /* Formatting allocates exactly what it needs: no truncation at any size. */
    char* long_text = heap_format("%s", "abcdefghij");
    expect(long_text && strlen(long_text) == 10, "heap_format truncated a short string");
    free(long_text);

    Buf big; buf_init(&big);
    for (int i = 0; i < 5000; ++i) buf_append_str(&big, "0123456789");
    char* taken = buf_take(&big);
    expect(taken != NULL && strlen(taken) == 50000,
           "the growable buffer produced %lu bytes, expected 50000",
           taken ? (unsigned long)strlen(taken) : 0);
    free(taken);

    /* Per-slot error strings: each owner keeps its own message. */
    char* slot_a = NULL, *slot_b = NULL;
    error_set(&slot_a, "loader A failed: %d", 1);
    error_set(&slot_b, "loader B failed: %d", 2);
    expect(strcmp(error_get(slot_a), "loader A failed: 1") == 0,
           "slot A holds '%s'", error_get(slot_a));
    expect(strcmp(error_get(slot_b), "loader B failed: 2") == 0,
           "slot B holds '%s'", error_get(slot_b));
    error_clear(&slot_a);
    expect(error_get(slot_a)[0] == '\0', "error_clear did not empty slot A");
    free(slot_a);
    free(slot_b);
}


void register_phase0_tests(void)
{
    test_register("T0.1", "harness negative probe",           t0_1_negative_probe);
    test_register("T0.2", "window exists and captures",       t0_2_window_and_capture);
    test_register("T0.3", "config drives the UI",             t0_3_config_seam);
    test_register("T0.4", "fixture factory round trip",       t0_4_fixture_roundtrip);
    test_register("T0.5", "capture is deterministic",         t0_5_capture_is_deterministic);
    test_register("T0.6", "per-test time budget",             t0_6_time_budget);
    test_register("T0.7", "input injection: click vs drag",   t0_7_input_injection);
    test_register("T0.8", "clock lifecycle + stubbed effects",t0_8_clock_and_stubs);
    test_register("T0.9", "dynamic buffers, reads, errors",   t0_9_buffers_and_file_reads);
}
