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
#include "../anim.h"
#include "../media.h"
#include "../clock.h"
#include "../stubs.h"
#include "../util.h"
#include "../image.h"

/* ------------------------------------------------------------- helpers */

static int count_pixels_equal(const Frame* f, int x0, int y0, int x1, int y1,
                              int r, int g, int b)
{
    int n = 0;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            int pr, pg, pb, pa;
            if (test_frame_px(f, x, y, &pr, &pg, &pb, &pa) &&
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
    bool saw_ihdr = false, saw_iend = false; int chunks = 0;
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
            saw_ihdr = true;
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
            saw_iend = true;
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

static void t0_1_negative_probe_body(Window* win)
{
    Frame* f = test_frame_capture(win, window_render(win));
    expect(f != NULL, "test_frame_capture(win) returned NULL: %s",
           util_last_error() ? util_last_error() : "no window yet");
    if (!f) return;

    /* A deliberately false assertion must be caught... */
    test_probe_begin();
    expect(false, "deliberately false assertion");
    int caught = test_probe_end();
    expect(caught == 1, "harness did not detect the failing probe (caught=%d)", caught);

    /* ...and a passing one inside a probe must not be counted as a failure. */
    test_probe_begin();
    expect(true, "this assertion passes");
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

        /* The dump is decoded into RGBA; a Frame holds BGRA. */
        pixels_to_bgra(dumped, (size_t)w * (size_t)h);

        Frame dumped_frame = { w, h, dumped };
        int r, g, b, a;
        bool red_found = false;
        for (int x = 0; x <= 3 && !red_found; ++x)
            if (test_frame_px(&dumped_frame, x, 0, &r, &g, &b, &a) &&
                r == 255 && g == 0 && b == 0) red_found = true;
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

    test_frame_free(f);
}

static void t0_1_negative_probe(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t0_1_negative_probe_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T0.2 */

static void t0_2_window_and_capture_body(Window* win)
{
    HWND hwnd = window_handle(win);
    expect(hwnd != NULL, "the window was not created");
    if (!hwnd) return;

    int dpi = (int)window_dpi(win);
    int want_w = dpi_scale(config()->logical_w, (UINT)dpi);
    int want_h = dpi_scale(config()->logical_h, (UINT)dpi);

    int w = 0, h = 0;
    window_get_client_size(win, &w, &h);
    expect(w == want_w && h == want_h,
          "client area is %dx%d, expected the DPI-scaled default %dx%d "
          "(logical %dx%d at %d dpi)", w, h, want_w, want_h,
          config()->logical_w, config()->logical_h, dpi);

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    expect(f != NULL, "test_frame_capture(win) failed: %s", util_last_error());
    if (!f) return;

    expect(f->w == w && f->h == h,
          "captured frame is %dx%d but the client area is %dx%d", f->w, f->h, w, h);

    const Config* c = config();
    int black_pixels = count_pixels_equal(f, 0, 0, w - 1, h - 1,
                                         c->display_bg[0], c->display_bg[1], c->display_bg[2]);
    expect(w * h - black_pixels > 0, "the captured frame is entirely the background colour");

    expect_region_is(f, 0, 0, 0, 0, c->display_bg[0], c->display_bg[1],
                     c->display_bg[2], 255, "display background");

    int bar_h = ui_bar_height(window_bar(win));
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

    /* The placeholder status line renders above the bar. */
    int text_pixels = 0;
    for (int y = 0; y < bar_top; ++y)
        for (int x = 0; x < w; ++x) {
            int pr, pg, pb, pa;
            if (test_frame_px(f, x, y, &pr, &pg, &pb, &pa) &&
                (pr != c->display_bg[0] || pg != c->display_bg[1] ||
                 pb != c->display_bg[2])) text_pixels++;
        }
    expect(text_pixels > 20,
           "no status text rendered above the control bar (%d non-background pixels)",
           text_pixels);

    test_frame_free(f);
}

static void t0_2_window_and_capture(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t0_2_window_and_capture_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T0.3 */

static void t0_3_config_seam_body(Window* win)
{
    int w = 0, h = 0;
    window_get_client_size(win, &w, &h);
    UINT dpi = window_dpi(win);

    test_config_set_colour("display-background", 0x12, 0x34, 0x56);
    test_config_set_colour("bar-background",     0xFE, 0xDC, 0xBA);
    test_config_set_colour("text-color",         0x01, 0x02, 0x03);
    ui_invalidate(window_render(win));

    Frame* f = test_frame_capture(win, window_render(win));
    expect(f != NULL, "test_frame_capture(win) failed: %s", util_last_error());
    if (f) {
        expect_region_is(f, 0, 0, 0, 0, 0x12, 0x34, 0x56, 255,
                         "display background after a config change");
        int bar_top = h - ui_bar_height(window_bar(win));
        expect_region_is(f, w - 40, bar_top + 2, w - 10, h - 1,
                         0xFE, 0xDC, 0xBA, 255, "bar colour after a config change");
        test_frame_free(f);
    }

    /* A taller band moves the boundary; the window is not recreated. */
    config_set_int("bar-height", 80);
    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));
    if (f) {
        int bar_h = ui_bar_height(window_bar(win));
        expect(bar_h == dpi_scale(80, dpi),
               "bar height did not follow the config (%d px, expected %d)",
               bar_h, dpi_scale(80, dpi));
        int bar_top = f->h - bar_h;
        expect_region_is(f, 0, bar_top, f->w - 1, f->h - 1,
                         0xFE, 0xDC, 0xBA, 255, "the taller bar band");
        expect_region_is(f, 0, bar_top - 1, f->w - 1, bar_top - 1,
                         0x12, 0x34, 0x56, 255, "background above the taller bar");
        test_frame_free(f);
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
           config()->fullscreen_hides_bar,
           "config_reset() did not restore the defaults");

    test_config_set_bool("fullscreen-hides-bar", false);
    window_set_fullscreen(win, true);
    expect(ui_bar_is_visible(window_bar(win)),
           "the bar stayed hidden in fullscreen although hiding is disabled");
    window_set_fullscreen(win, false);
}

static void t0_3_config_seam(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t0_3_config_seam_body(win);
    window_destroy(win);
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
                int gray = (int)fixture_gray_at(SEED, px, py);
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

static void t0_5_capture_is_deterministic_body(Window* win)
{
    ui_invalidate(window_render(win));

    Frame* a = test_frame_capture(win, window_render(win));
    Frame* b = test_frame_capture(win, window_render(win));
    expect(a && b, "test_frame_capture(win) failed");
    if (!a || !b) { test_frame_free(a); test_frame_free(b); return; }

    expect(a->w == b->w && a->h == b->h,
           "consecutive captures have different sizes: %dx%d vs %dx%d",
           a->w, a->h, b->w, b->h);

    size_t bytes = (size_t)a->w * a->h * 4;
    int diff = 0;
    if (a->w == b->w && a->h == b->h)
        for (size_t i = 0; i < bytes; ++i)
            if (a->bgra[i] != b->bgra[i]) diff++;

    expect(diff == 0, "%d of %zu bytes differ between two captures", diff, bytes);

    /* A forced redraw must produce byte-identical output (no flicker). */
    ui_invalidate(window_render(win));
    Frame* c = test_frame_capture(win, window_render(win));
    expect(c != NULL, "third capture failed");
    if (c) {
        int diff2 = 0;
        if (c->w == a->w && c->h == a->h)
            for (size_t i = 0; i < bytes; ++i)
                if (a->bgra[i] != c->bgra[i]) diff2++;
        expect(diff2 == 0, "an explicit ui_invalidate() changed %d bytes", diff2);
        test_frame_free(c);
    }

    test_frame_free(a);
    test_frame_free(b);
}

static void t0_5_capture_is_deterministic(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t0_5_capture_is_deterministic_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T0.6 */

static void t0_6_time_budget(void)
{
    expect(test_budget_would_trip(TEST_BUDGET_MS + 1),
           "the budget check does not trip at %d ms", TEST_BUDGET_MS + 1);
    expect(!test_budget_would_trip(TEST_BUDGET_MS),
           "the budget check trips at exactly the budget (%d ms)", TEST_BUDGET_MS);
    expect(!test_budget_would_trip(0), "the budget check trips on a 0 ms test");

    expect(!test_budget_tripped(),
           "the budget fired although this test took %lld ms", test_elapsed_ms());
    expect(test_elapsed_ms() < TEST_BUDGET_MS / 2,
           "the harness itself is slow: %lld ms so far", test_elapsed_ms());
}

/* --------------------------------------------------------------- T0.7 */

static void t0_7_input_injection_body(Window* win)
{
    expect(ui_bar_control(window_bar(win), SLOT_FULLSCREEN) != NULL,
           "the 'fullscreen' control is not registered with the input layer");
    expect(!test_ui_click_button(win, NULL),
           "clicking a control that does not exist did not fail cleanly");

    /* A press/release without movement is a click, not a drag. */
    int clicks0 = test_input_click_count();
    int drags0  = test_input_drag_count();
    test_ui_mouse_click(win, 30, 40);
    expect(test_input_click_count() == clicks0 + 1,
           "test_ui_mouse_click recorded %d clicks", test_input_click_count() - clicks0);
    expect(test_input_drag_count() == drags0,
           "a stationary press/release was counted as a drag");
    expect(test_input_last_click_x() == 30 && test_input_last_click_y() == 40,
           "the click position was recorded as (%d,%d)",
           test_input_last_click_x(), test_input_last_click_y());

    /* Moving while held down is a drag, and is not a click. */
    test_ui_mouse_drag(win, 10, 20, 70, 80);
    expect(test_input_drag_count() == drags0 + 1,
           "test_ui_mouse_drag recorded %d drags", test_input_drag_count() - drags0);
    expect(test_input_click_count() == clicks0 + 1,
           "the drag was also counted as a click");
    expect(!test_input_drag_active(), "the drag is still active after mouse-up");
    expect(test_input_drag_start_x() == 10 && test_input_drag_start_y() == 20 &&
           test_input_drag_end_x() == 70 && test_input_drag_end_y() == 80,
           "drag recorded as (%d,%d)->(%d,%d)",
           test_input_drag_start_x(), test_input_drag_start_y(),
           test_input_drag_end_x(), test_input_drag_end_y());

    /* Clicking the button dispatches its command. */
    int fullscreen_before = test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN);
    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "BM_CLICK on 'fullscreen' failed");
    expect(test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN) == fullscreen_before + 1,
           "clicking the button did not dispatch CMD_TOGGLE_FULLSCREEN");
    expect(window_is_fullscreen(win), "the window did not enter fullscreen");

    int mw = 0, mh = 0;
    window_monitor_size(win, &mw, &mh);
    int w = 0, h = 0;
    window_get_client_size(win, &w, &h);
    expect(w == mw && h == mh, "fullscreen client is %dx%d, the monitor is %dx%d",
           w, h, mw, mh);
    expect(!ui_bar_is_visible(window_bar(win)), "the control bar is still visible in fullscreen");

    Frame* f = test_frame_capture(win, window_render(win));
    if (f) {
        const Config* c = config();
        expect_region_is(f, 0, h - 1, w - 1, h - 1,
                         c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                         "control bar removed in fullscreen");
        test_frame_free(f);
    }

    /* Leaving fullscreen restores the bar the user had before entering it. */
    test_ui_send_key(win, VK_ESCAPE);
    expect(!window_is_fullscreen(win), "ESC did not leave fullscreen");
    expect(ui_bar_is_visible(window_bar(win)), "the bar did not reappear after fullscreen");
    window_get_client_size(win, &w, &h);
    expect(w == dpi_scale(config()->logical_w, window_dpi(win)) &&
           h == dpi_scale(config()->logical_h, window_dpi(win)),
           "after leaving fullscreen the client is %dx%d", w, h);

    /* Double-click toggles fullscreen through the same dispatch path as F11. */
    int dbl_before = test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN);
    test_ui_mouse_double_click(win, 50, 50);
    expect(window_is_fullscreen(win), "a double-click did not enter fullscreen");
    expect(test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN) == dbl_before + 1,
           "the double-click did not dispatch a fullscreen toggle");

    test_ui_mouse_double_click(win, 50, 50);
    expect(!window_is_fullscreen(win), "a second double-click did not leave fullscreen");
    expect(test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN) == dbl_before + 2,
           "the second double-click did not dispatch a fullscreen toggle");

    test_ui_mouse_move(win, 120, 240);
    expect(test_input_cursor_x() == 120 && test_input_cursor_y() == 240,
           "WM_MOUSEMOVE was not handled (got %d,%d)",
           test_input_cursor_x(), test_input_cursor_y());

    int wheel0 = test_input_wheel_accum();
    test_ui_mouse_wheel(win, 100, 100, 120);
    expect(test_input_wheel_accum() - wheel0 == 120,
           "WM_MOUSEWHEEL delta lost (got %d, expected 120)",
           test_input_wheel_accum() - wheel0);
    /* WM_MOUSEWHEEL carries screen coordinates; the handler must turn them
       back into client coordinates before using them. */
    expect(test_input_cursor_x() == 100 && test_input_cursor_y() == 100,
           "the wheel position is not in client coordinates (got %d,%d)",
           test_input_cursor_x(), test_input_cursor_y());
}

static void t0_7_input_injection(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t0_7_input_injection_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T0.8 */

static int g_clock_ticks = 0;

static void clock_tick(void* ctx, int delta_ms)
{
    (void)ctx; (void)delta_ms;
    g_clock_ticks++;
}

static void t0_8_clock_and_stubs_body(Window* win)
{
    expect(!test_clock_exists(anim_clock(media_anim(render_media(window_render(win))))),
           "a playback clock exists before anything plays (idle CPU would not be 0)");

    Clock clock;
    clock_init(&clock, win, clock_tick, NULL);
    expect(test_clock_exists(&clock), "the prepared clock does not exist");

    clock_resume(&clock);

    g_clock_ticks = 0;
    clock_advance(&clock, 40);
    clock_advance(&clock, 40);
    expect(g_clock_ticks == 2, "the clock fired %d tick(s), expected 2", g_clock_ticks);
    expect(test_clock_now_ms(&clock) == 80, "test_clock_now_ms() is %lld, expected 80",
           test_clock_now_ms(&clock));

    clock_pause(&clock);
    clock_advance(&clock, 40);
    expect(test_clock_now_ms(&clock) == 80, "a paused clock still advanced (to %lld ms)",
           test_clock_now_ms(&clock));

    clock_fini(&clock);
    expect(test_clock_interval_ms(&clock) == 0 && test_clock_now_ms(&clock) == 0,
           "a finished clock still counts (%d ms interval, %lld ms)",
           test_clock_interval_ms(&clock), test_clock_now_ms(&clock));
    clock_advance(&clock, 40);
    expect(g_clock_ticks == 2, "a finished clock still ticked");

    expect(selftest_mode(), "the binary is not in self-test mode");

    open_externally("C:\\selftest\\sample.jpg");
    expect(test_last_open() != NULL &&
           strcmp(test_last_open(), "C:\\selftest\\sample.jpg") == 0,
           "open_externally recorded '%s'", test_last_open() ? test_last_open() : "(null)");

    show_in_explorer("C:\\selftest\\sample.jpg", NULL);
    expect(test_last_explorer() != NULL &&
           strcmp(test_last_explorer(), "C:\\selftest\\sample.jpg") == 0,
           "show_in_explorer recorded '%s'",
           test_last_explorer() ? test_last_explorer() : "(null)");

    copy_to_clipboard("C:\\selftest\\sample.jpg");
    expect(test_last_clipboard() != NULL &&
           strcmp(test_last_clipboard(), "C:\\selftest\\sample.jpg") == 0,
           "copy_to_clipboard recorded '%s'",
           test_last_clipboard() ? test_last_clipboard() : "(null)");

    short pcm[4] = { 100, -32768, 5, 7 };
    long before = test_audio_sample_count();
    test_audio_sink_write(pcm, 4);
    expect(test_audio_sample_count() - before == 4,
           "the null audio sink counted %ld samples", test_audio_sample_count() - before);
    expect(test_audio_peak() >= 32768, "audio peak is %d", test_audio_peak());
}

static void t0_8_clock_and_stubs(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t0_8_clock_and_stubs_body(win);
    window_destroy(win);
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


/* -------------------------------------------------------------- T0.26 */

/* Two clocks of their own: each counts, pauses and holds its interval on its
   own. */
static void clock_total_tick(void* ctx, int delta_ms)
{
    int* total = (int*)ctx;
    *total += delta_ms;
}

static void t0_26_two_clocks_are_independent_body(Window* win)
{
    int total_a = 0, total_b = 0;
    Clock a, b;
    clock_init(&a, win, clock_total_tick, &total_a);
    clock_init(&b, win, clock_total_tick, &total_b);

    clock_set_interval(&a, 30);
    clock_set_interval(&b, 90);
    clock_resume(&a);
    clock_resume(&b);

    clock_advance(&a, 100);
    clock_advance(&a, 100);
    clock_advance(&b, 60);

    expect(total_a == 200 && total_b == 60,
           "the clocks ticked %d and %d ms of their own", total_a, total_b);
    expect(test_clock_now_ms(&a) == 200 && test_clock_now_ms(&b) == 60,
           "the elapsed times are %lld and %lld",
           test_clock_now_ms(&a), test_clock_now_ms(&b));
    expect(test_clock_interval_ms(&a) == 30 && test_clock_interval_ms(&b) == 90,
           "one clock's interval reached the other: %d and %d",
           test_clock_interval_ms(&a), test_clock_interval_ms(&b));

    clock_pause(&a);
    clock_advance(&a, 100);
    expect(total_a == 200 && total_b == 60, "pausing one clock stopped the other too");

    clock_fini(&a);
    clock_fini(&b);
    expect(test_clock_now_ms(&a) == 0 && test_clock_interval_ms(&a) == 0 &&
           test_clock_now_ms(&b) == 0 && test_clock_interval_ms(&b) == 0,
           "a finished clock still counts or keeps a spacing");
    clock_advance(&a, 100);
    expect(total_a == 200 && total_b == 60, "a finished clock still ticked");
}

static void t0_26_two_clocks_are_independent(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t0_26_two_clocks_are_independent_body(win);
    window_destroy(win);
}

const Test phase0_tests[] = {
    { "T0.1", "harness negative probe", t0_1_negative_probe },
    { "T0.2", "window exists and captures", t0_2_window_and_capture },
    { "T0.3", "config drives the UI", t0_3_config_seam },
    { "T0.4", "fixture factory round trip", t0_4_fixture_roundtrip },
    { "T0.5", "capture is deterministic", t0_5_capture_is_deterministic },
    { "T0.6", "per-test time budget", t0_6_time_budget },
    { "T0.7", "input injection: click vs drag", t0_7_input_injection },
    { "T0.8", "clock lifecycle + stubbed effects", t0_8_clock_and_stubs },
    { "T0.9", "dynamic buffers, reads, errors", t0_9_buffers_and_file_reads },
    { "T0.26", "two clocks count separately", t0_26_two_clocks_are_independent },
    { NULL, NULL, NULL },   /* end of table */
};
