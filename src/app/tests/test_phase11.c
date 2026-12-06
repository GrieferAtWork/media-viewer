#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase11.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../input.h"
#include "../config.h"
#include "../vieworder.h"
#include "../loaderthread.h"
#include "../textview.h"
#include "../split.h"
#include "../transform.h"
#include "../ui_bar.h"
#include "../util.h"
#include "../../external/scintilla/include/Scintilla.h"  /* SCNotification, SCN_KEY */

#include <stdio.h>
#include <string.h>

/* --------------------------------------------------------------------------
   Phase 11, part 1: stand-alone text media.

   A .txt file is read whole, decoded (UTF-8, UTF-16/32 little or big endian,
   CP1252) and put into a Scintilla pane that covers the media area. The pane
   is a real child window, so its pixels are not in the composite: the suite
   asserts the pane's handle, its geometry and the document it holds.
   -------------------------------------------------------------------------- */

static const char* k_three_lines = "one\ntwo\nthree\n";

/* Load a fixture synchronously and return the pane's document (heap data,
   caller frees) with an empty document when the item did not display. */
static TextDoc open_text(Window* win, const char* fixture)
{
    char* path = fixture_path(fixture);
    bool shown = render_load(window_render(win), path);
    free(path);

    TextDoc empty;
    empty.data = NULL;
    empty.len  = 0;
    return shown ? test_textview_text(render_textview(window_render(win))) : empty;
}

/* The document is exactly `expected`: same bytes, same length. */
static void expect_document(TextDoc doc, const char* fixture,
                            const char* expected, size_t want)
{
    expect(doc.data != NULL && doc.len == want &&
           memcmp(doc.data, expected, want) == 0,
           "%s reads as %zu bytes, not \"%s\"", fixture, doc.len, expected);
    free(doc.data);
}

/* --------------------------------------------------------------- T11.1 */

/* The pane exists, is visible, holds the document and numbers its lines. */
static void t11_1_pane_shown_body(Window* win)
{
    Frame* f = test_scene(win, "notes.txt", 640, 400);

    HWND pane = textview_handle(render_textview(window_render(win)));
    expect(pane != NULL, "a .txt media produced no text pane");
    expect(test_control_shown(pane), "the text pane is not visible");
    expect(textview_is_showing(render_textview(window_render(win))), "the pane is hidden while a text media is current");
    expect(test_textview_line_count(render_textview(window_render(win))) == 4,
           "the pane counts %d lines, not 4", test_textview_line_count(render_textview(window_render(win))));
    expect(test_textview_number_margin(render_textview(window_render(win))) > 0, "the line-number margin has no width");
    expect(!textview_is_focused(render_textview(window_render(win))), "the pane took focus without being asked");

    test_close_scene(win, f);
}

static void t11_1_pane_shown(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_1_pane_shown_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T11.2 */

/* The pane covers the media area: here the whole client area, since the
   control bar is hidden for a text media. */
static void t11_2_pane_covers_the_media_area_body(Window* win)
{
    HWND hwnd = window_handle(win);
    Frame* f = test_scene(win, "text_lf.txt", 640, 400);

    RECT client, pane;
    POINT origin = { 0, 0 };
    GetClientRect(hwnd, &client);
    GetWindowRect(textview_handle(render_textview(window_render(win))), &pane);
    ClientToScreen(hwnd, &origin);

    int left = pane.left - origin.x, top = pane.top - origin.y;
    int w = pane.right - pane.left, h = pane.bottom - pane.top;

    expect(left == 0 && top == 0, "the pane starts at (%d,%d), not at the client origin",
           left, top);
    expect(w == client.right, "the pane is %d px wide, the client is %d px", w, client.right);
    expect(h == client.bottom, "the pane is %d px tall, the client is %d px", h, client.bottom);

    test_close_scene(win, f);
}

static void t11_2_pane_covers_the_media_area(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_2_pane_covers_the_media_area_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T11.3 */

/* LF, CRLF and lone CR all end up as LF. */
static void t11_3_line_endings_body(Window* win)
{
    static const char* names[] = { "text_lf.txt", "text_crlf.txt", "text_cr.txt" };

    for (int i = 0; i < (int)(sizeof(names) / sizeof(names[0])); ++i)
        expect_document(open_text(win, names[i]), names[i], k_three_lines,
                        strlen(k_three_lines));
}

static void t11_3_line_endings(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_3_line_endings_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T11.4 */

/* Every supported encoding yields the same document. */
static void t11_4_encodings_body(Window* win)
{
    static const char* names[] = {
        "text_lf.txt", "text_utf8bom.txt", "text_utf16le.txt", "text_utf16be.txt",
        "text_utf32le.txt", "text_utf32be.txt"
    };

    for (int i = 0; i < (int)(sizeof(names) / sizeof(names[0])); ++i)
        expect_document(open_text(win, names[i]), names[i], k_three_lines,
                        strlen(k_three_lines));

    /* CP1252: 0xE9 is é, 0x93/0x94 the curly quotes, 0x80 the euro sign - none
       of them is valid UTF-8, so the file is read as CP1252 and re-encoded. */
    static const char* cp1252_text =
        "caf\303\251 \342\200\234two\342\200\235 \342\202\254\342\200\231\n";
    expect_document(open_text(win, "text_cp1252.txt"), "text_cp1252.txt",
                    cp1252_text, strlen(cp1252_text));
}

static void t11_4_encodings(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_4_encodings_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T11.5 */

/* A focused pane keeps the keystrokes: the application does not navigate.
   Without focus the arrows do. */
static void t11_5_focus_owns_the_keys_body(Window* win)
{
    Frame* f = test_scene(win, "notes.txt", 640, 400);

    test_textview_focus(render_textview(window_render(win)));
    expect(textview_is_focused(render_textview(window_render(win))), "the pane could not be given focus");
    if (!textview_is_focused(render_textview(window_render(win)))) { test_close_scene(win, f); return; }

    int before = test_input_command_exec_count(CMD_NEXT);
    test_ui_send_key(win, VK_RIGHT);
    expect(test_input_command_exec_count(CMD_NEXT) == before,
           "the view moved while the text pane had focus");

    test_textview_clear_focus(render_textview(window_render(win)));
    test_ui_send_key(win, VK_RIGHT);
    expect(test_input_command_exec_count(CMD_NEXT) == before + 1,
           "the view did not move once the pane lost focus");

    test_close_scene(win, f);
}

static void t11_5_focus_owns_the_keys(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_5_focus_owns_the_keys_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T11.6 */

/* Leaving the text media unloads the pane; coming back creates it again. */
static void t11_6_leaving_and_returning_body(Window* win)
{
    char* png = fixture_path("seed8.png");
    char* txt = fixture_path("text_lf.txt");

    Frame* f = test_open_scene(win, 640, 400);

    expect(render_load(window_render(win), txt), "the text media did not display");
    ui_invalidate(window_render(win));
    expect(textview_is_showing(render_textview(window_render(win))), "the pane is not showing a text media");

    expect(render_load(window_render(win), png), "the image media did not display");
    ui_invalidate(window_render(win));
    expect(!textview_is_showing(render_textview(window_render(win))), "the text pane is still showing for an image");
    expect(textview_handle(render_textview(window_render(win))) == NULL, "the pane stayed resident for an image");

    expect(render_load(window_render(win), txt), "the text media did not display a second time");
    ui_invalidate(window_render(win));
    expect(textview_is_showing(render_textview(window_render(win))), "the pane was not created again for the text item");

    test_close_scene(win, f);
    free(png);
    free(txt);
}

static void t11_6_leaving_and_returning(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_6_leaving_and_returning_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T11.7 */

/* Navigating across a text item in the view order: the arrow moves to it, the
   pane appears, and it never held focus on the way. */
static void t11_7_navigation_over_text_body(Window* win)
{
    char* png = fixture_path("seed8.png");
    char* txt = fixture_path("text_lf.txt");
    char* bmp = fixture_path("seed8.bmp");

    const char* order[3] = { png, txt, bmp };
    vo_seed(window_view_order(win), order, 3, png);

    Frame* f = test_open_scene(win, 640, 400);
    expect(render_load(window_render(win), png), "the first item did not display");
    expect(!textview_is_showing(render_textview(window_render(win))), "a pane is showing for an image");

    int before = test_input_command_exec_count(CMD_NEXT);
    test_ui_send_key(win, VK_RIGHT);
    expect(test_input_command_exec_count(CMD_NEXT) == before + 1,
           "the right arrow did not run Next");
    expect(test_vo_index(window_view_order(win)) == 1, "the view-order cursor is not on the text item");

    expect(test_render_wait_idle(window_render(win), 2000), "the loader never came to rest");
    ui_invalidate(window_render(win));

    expect(textview_is_showing(render_textview(window_render(win))), "the text item produced no pane");
    expect(test_textview_line_count(render_textview(window_render(win))) == 4, "the pane holds %d lines",
           test_textview_line_count(render_textview(window_render(win))));
    expect(!textview_is_focused(render_textview(window_render(win))), "the pane took focus during navigation");

    test_close_scene(win, f);
    free(png); free(txt); free(bmp);
}

static void t11_7_navigation_over_text(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_7_navigation_over_text_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T11.8 */

/* Not everything named .txt is text: the header rules win, and the pane stays
   out of the way. */
static void t11_8_txt_that_is_not_text_body(Window* win)
{
    char* path = fixture_path("png_named_as_txt.txt");
    bool ok = render_load(window_render(win), path);
    free(path);

    expect(!ok, "a PNG named .txt was displayed as text");
    expect(!textview_is_showing(render_textview(window_render(win))), "the text pane is showing for a file that is not text");
    expect(media_error_text(render_media(window_render(win)))[0] != 0, "no error text for the misnamed file");
}

static void t11_8_txt_that_is_not_text(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_8_txt_that_is_not_text_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T11.9 */

/* An empty file and a shrinking window: nothing crashes. */
static void t11_9_empty_text_and_resize_body(Window* win)
{
    fixture_write_raw("empty_text.txt", NULL, 0);

    char* path = fixture_path("empty_text.txt");
    expect(render_load(window_render(win), path), "an empty text file did not display");
    free(path);

    expect(test_textview_line_count(render_textview(window_render(win))) == 1, "an empty document counts %d lines",
           test_textview_line_count(render_textview(window_render(win))));

    test_window_set_size_logical(win, 300, 240);
    ui_invalidate(window_render(win));
    expect(textview_is_showing(render_textview(window_render(win))), "the pane vanished at the smaller size");

    test_window_set_size_logical(win, 640, 400);
    ui_invalidate(window_render(win));
}

static void t11_9_empty_text_and_resize(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_9_empty_text_and_resize_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.10 */

/* A NUL byte is text, not an end: the document keeps it and its length. */
static void t11_10_documents_with_nul_bytes_body(Window* win)
{
    expect_document(open_text(win, "text_utf8_nul.txt"),    "text_utf8_nul.txt",
                    "a\0b\n", 4);
    expect_document(open_text(win, "text_utf16le_nul.txt"), "text_utf16le_nul.txt",
                    "a\0b\n", 4);
}

static void t11_10_documents_with_nul_bytes(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_10_documents_with_nul_bytes_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.11 */

/* The focused pane receives the keystrokes. The ones its own key map handles
   (caret movement) stay there; the ones it does not are reported to the parent
   as SCN_KEY and run the bindings like a key pressed on the window. The key map
   reads the modifier state of a physical keyboard, which the harness cannot
   control: Home is mapped under Shift, Ctrl, Alt and Ctrl+Shift, 'W' under
   nothing. */
static void t11_11_keys_the_pane_does_not_consume_body(Window* win)
{
    Frame* f = test_scene(win, "notes.txt", 640, 400);

    HWND pane = textview_handle(render_textview(window_render(win)));
    if (!pane) { test_close_scene(win, f); return; }

    test_textview_focus(render_textview(window_render(win)));
    if (!textview_is_focused(render_textview(window_render(win)))) { test_close_scene(win, f); return; }

    int next_before = test_input_command_exec_count(CMD_NEXT);
    int pan_before  = test_input_command_exec_count(CMD_PAN_UP);

    SendMessageW(pane, WM_KEYDOWN, (WPARAM)VK_HOME, 0);
    expect(test_input_command_exec_count(CMD_NEXT) == next_before,
           "a key the pane handled itself reached the application");

    SendMessageW(pane, WM_KEYDOWN, (WPARAM)'W', 0);
    expect(test_input_command_exec_count(CMD_PAN_UP) == pan_before + 1,
           "a key the pane did not consume never reached the application");

    test_textview_clear_focus(render_textview(window_render(win)));
    test_close_scene(win, f);
}

static void t11_11_keys_the_pane_does_not_consume(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_11_keys_the_pane_does_not_consume_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.12 */

/* The pointer over the pane sends its mouse messages to the pane. Its window
   procedure takes the extra buttons and runs them as the main window would:
   back and forward navigate, and the press alone is the gesture - the release
   runs nothing. */
static void t11_12_x_buttons_on_the_pane_body(Window* win)
{
    Frame* f = test_scene(win, "notes.txt", 640, 400);

    HWND pane = textview_handle(render_textview(window_render(win)));
    if (!pane) { test_close_scene(win, f); return; }

    int prev_before = test_input_command_exec_count(CMD_PREV);
    int next_before = test_input_command_exec_count(CMD_NEXT);

    WPARAM back  = (WPARAM)(((unsigned)XBUTTON1 << 16) | (unsigned)VK_XBUTTON1);
    WPARAM fwd   = (WPARAM)(((unsigned)XBUTTON2 << 16) | (unsigned)VK_XBUTTON2);

    SendMessageW(pane, WM_XBUTTONDOWN, back, MAKELONG(120, 120));
    SendMessageW(pane, WM_XBUTTONUP,   back, MAKELONG(120, 120));
    expect(test_input_command_exec_count(CMD_PREV) == prev_before + 1,
           "the back button over the pane did not navigate");
    expect(test_input_command_exec_count(CMD_NEXT) == next_before,
           "the button release ran a gesture too");

    SendMessageW(pane, WM_XBUTTONDOWN, fwd, MAKELONG(120, 120));
    expect(test_input_command_exec_count(CMD_NEXT) == next_before + 1,
           "the forward button over the pane did not navigate");

    test_close_scene(win, f);
}

static void t11_12_x_buttons_on_the_pane(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_12_x_buttons_on_the_pane_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------------------
   Phase 11, part 2: the split-screen unit.

   A media file and the .txt of the same name directly beside it in the view
   order is one unit: the media in one pane of the media area, the description
   in the other. The pane is a child window, so its pixels are not in the
   composite - its geometry comes from its HWND, the media half from pixels.
   -------------------------------------------------------------------------- */

static void media_area(Window* win, int* w, int* bottom)
{
    int h;
    window_get_client_size(win, w, &h);
    *bottom = h - ui_bar_height(window_bar(win));
}

/* The text pane's rect in client coordinates. false when there is no pane. */
static bool pane_rect(Window* win, int* x, int* y, int* w, int* h)
{
    HWND pane = textview_handle(render_textview(window_render(win)));
    HWND main = window_handle(win);
    if (!pane || !main) return false;

    RECT r;
    if (!GetWindowRect(pane, &r)) return false;

    POINT origin = { 0, 0 };
    ClientToScreen(main, &origin);

    *x = r.left - origin.x;
    *y = r.top - origin.y;
    *w = r.right - r.left;
    *h = r.bottom - r.top;
    return true;
}

/* Queue an item through the loader and let every stage land: one composite
   pass harvests one stage. Returns the captured screen. */
static Frame* load_unit(Window* win, const char* media_name, const char* text_name)
{
    char* media = fixture_path(media_name);
    char* text  = fixture_path(text_name);
    const char* order[2] = { media, text };
    if (render_media(window_render(win))) transform_reset(media_view(render_media(window_render(win))));   /* the view starts at the pinned zoom */
    vo_seed(window_view_order(win), order, 2, media);
    render_show(window_render(win), media);
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));

    free(media);
    free(text);
    return test_frame_capture(win, window_render(win));
}

/* The four corners of the media's screen rect hold the fixture's corner pixels. */
static void expect_media_corners(Window* win, const Frame* f, unsigned int seed)
{
    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0, "the media occupies no screen rect");

    int w = x1 - x0, h = y1 - y0;
    int r, g, b, a;

    fixture_expected_pixel(seed, 0, 0, &r, &g, &b, &a);
    expect_region_is(f, x0, y0, x0, y0, r, g, b, a, "the media's top-left corner");

    fixture_expected_pixel(seed, w - 1, 0, &r, &g, &b, &a);
    expect_region_is(f, x1 - 1, y0, x1 - 1, y0, r, g, b, a, "the media's top-right corner");

    fixture_expected_pixel(seed, 0, h - 1, &r, &g, &b, &a);
    expect_region_is(f, x0, y1 - 1, x0, y1 - 1, r, g, b, a, "the media's bottom-left corner");

    fixture_expected_pixel(seed, w - 1, h - 1, &r, &g, &b, &a);
    expect_region_is(f, x1 - 1, y1 - 1, x1 - 1, y1 - 1, r, g, b, a, "the media's bottom-right corner");
}

/* -------------------------------------------------------------- T11.13 */

/* Adjacent files of the same name: the media in the left half, the description
   pane filling the right one. */
static void t11_13_a_pair_is_one_unit_body(Window* win)
{
    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");
    char* other = fixture_path("seed8.bmp");
    const char* order[3] = { media, text, other };

    window_set_size(win, 800, 600);
    vo_seed(window_view_order(win), order, 3, media);
    render_show(window_render(win), media);
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    expect(split_active(render_split(window_render(win))), "pair.png and pair.txt are not a unit: %s",
           test_split_side_b_error(render_split(window_render(win))));
    expect(strcmp(split_side_a_path(render_split(window_render(win))), media) == 0, "the media side is \"%s\"",
           split_side_a_path(render_split(window_render(win))) ? split_side_a_path(render_split(window_render(win))) : "(none)");
    expect(strcmp(split_side_b_path(render_split(window_render(win))), text) == 0, "the text side is \"%s\"",
           split_side_b_path(render_split(window_render(win))) ? split_side_b_path(render_split(window_render(win))) : "(none)");
    expect(split_item_in_unit(render_split(window_render(win)), media) && split_item_in_unit(render_split(window_render(win)), other) == false,
           "the unit holds the wrong files");

    int w, bottom;
    media_area(win, &w, &bottom);
    int half = w / 2;

    PaneRect pane, tp;
    expect(split_rects(render_split(window_render(win)), w, bottom, &pane, &tp), "the unit produced no panes");
    expect(pane.x == 0 && pane.y == 0 && pane.w == half && pane.h == bottom,
           "the media pane is (%d,%d) %dx%d, not (0,0) %dx%d",
           pane.x, pane.y, pane.w, pane.h, half, bottom);

    int px, py, pw, ph;
    expect(pane_rect(win, &px, &py, &pw, &ph), "the pane's geometry cannot be read");
    expect(px == half && py == 0 && pw == w - half && ph == bottom,
          "the text pane is (%d,%d) %dx%d, not (%d,0) %dx%d",
          px, py, pw, ph, half, w - half, bottom);

    const Config* c = config();
    expect_region_is(f, half, 0, w - 1, bottom - 1, c->display_bg[0], c->display_bg[1],
                     c->display_bg[2], 255, "the area the text pane covers");
    expect_media_corners(win, f, 31);

    test_close_scene(win, f);
    free(media); free(text); free(other);
}

static void t11_13_a_pair_is_one_unit(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_13_a_pair_is_one_unit_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.14 */

/* Only adjacent files of the same stem pair. A .txt further away, a different
   name, or a layout of none leaves the media alone. */
static void t11_14_names_that_do_not_pair_body(Window* win)
{
    /* The .txt is beside the media but has a different name. */
    Frame* f = load_unit(win, "lonely.png", "other.txt");
    expect(!split_active(render_split(window_render(win))), "lonely.png and other.txt were paired");
    expect(split_side_b_path(render_split(window_render(win))) == NULL, "a non-pair still has a description side");
    test_close_scene(win, f);
    /* Same name, one entry in between. */
    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");
    char* extra = fixture_path("seed8.bmp");
    const char* order[3] = { media, extra, text };
    window_set_size(win, 800, 600);
    vo_seed(window_view_order(win), order, 3, media);
    render_show(window_render(win), media);
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));

    expect(!split_active(render_split(window_render(win))), "a .txt two entries away was paired");
    expect(!textview_is_showing(render_textview(window_render(win))), "a pane appeared for an unpaired .txt");
    test_close_scene(win, f);

    /* A real pair with the layout switched off. */
    config_set("split-layout", "none");
    f = load_unit(win, "pair.png", "pair.txt");
    expect(!split_active(render_split(window_render(win))), "a pair split with the layout none");
    expect(!textview_is_showing(render_textview(window_render(win))), "the pane survived a layout of none");
    test_close_scene(win, f);

    /* The stem match is case-insensitive. */
    f = load_unit(win, "PairCaps.PNG", "paircaps.txt");
    expect(split_active(render_split(window_render(win))), "PairCaps.PNG and paircaps.txt are not a unit");
    test_close_scene(win, f);

    free(media); free(text); free(extra);
}

static void t11_14_names_that_do_not_pair(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_14_names_that_do_not_pair_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.15 */

/* The order fills in lazily: the pair splits only once the .txt is in it. */
static void t11_15_split_waits_for_the_neighbour_body(Window* win)
{
    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");

    window_set_size(win, 800, 600);
    vo_rebuild_start(window_view_order(win));
    expect(vo_append(window_view_order(win), media) == 0, "the media entry was not appended");
    expect(vo_set_index(window_view_order(win), 0), "the cursor could not be placed on the media");

    render_show(window_render(win), media);
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 3; ++i) ui_invalidate(window_render(win));

    expect(!split_active(render_split(window_render(win))), "the pair split before the .txt was in the order");
    expect(vo_count(window_view_order(win)) == 1, "the order holds %d entries", vo_count(window_view_order(win)));

    expect(vo_append(window_view_order(win), text) == 1, "the .txt was not appended");
    test_input_pump(win);
    ui_invalidate(window_render(win));
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));

    expect(split_active(render_split(window_render(win))), "the pair did not split once both entries were known");
    expect(strcmp(split_side_b_path(render_split(window_render(win))), text) == 0, "the text side is \"%s\"",
           split_side_b_path(render_split(window_render(win))) ? split_side_b_path(render_split(window_render(win))) : "(none)");
    expect(textview_is_showing(render_textview(window_render(win))), "the late neighbour produced no pane");

    test_close_scene(win, test_frame_capture(win, window_render(win)));
    free(media);
    free(text);
}

static void t11_15_split_waits_for_the_neighbour(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_15_split_waits_for_the_neighbour_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.16 */

/* Each layout puts the two panes where the table says, and the media's corner
   pixels stay inside the media pane. */
static void t11_16_the_five_layouts_body(Window* win)
{
    static const char* layouts[] = { "left-right", "right-left", "top-bottom",
                                     "bottom-top", "none" };

    for (int i = 0; i < (int)(sizeof(layouts) / sizeof(layouts[0])); ++i) {
        window_set_size(win, 800, 600);
        config_set("split-layout", layouts[i]);
        Frame* f = load_unit(win, "pair.png", "pair.txt");

        int w, bottom;
        media_area(win, &w, &bottom);
        PaneRect pane, tp;
        bool split = split_rects(render_split(window_render(win)), w, bottom, &pane, &tp);

        if (strcmp(layouts[i], "none") == 0) {
            expect(!split, "%s produced panes anyway", layouts[i]);
            expect(pane.w == w && pane.h == bottom, "%s leaves the media pane %dx%d",
                   layouts[i], pane.w, pane.h);
            expect(!textview_is_showing(render_textview(window_render(win))), "%s shows a text pane", layouts[i]);
        } else {
            expect(split, "%s produced no panes", layouts[i]);
            int half = w / 2, halfh = bottom / 2;
            bool horizontal = layouts[i][0] == 'l' || layouts[i][0] == 'r';
            int mw = horizontal ? half : w;
            int mh = horizontal ? bottom : halfh;
            int tw = horizontal ? w - half : w;
            int th = horizontal ? bottom : bottom - halfh;

            expect(pane.w == mw && pane.h == mh, "%s makes the media pane %dx%d, not %dx%d",
                   layouts[i], pane.w, pane.h, mw, mh);
            expect(tp.w == tw && tp.h == th, "%s makes the text pane %dx%d, not %dx%d",
                  layouts[i], tp.w, tp.h, tw, th);

            int px, py, pw, ph;
            expect(pane_rect(win, &px, &py, &pw, &ph), "%s: the pane's geometry cannot be read",
                   layouts[i]);
            expect(px == tp.x && py == tp.y && pw == tp.w && ph == tp.h,
                  "%s: the pane is at (%d,%d) %dx%d, the layout says (%d,%d) %dx%d",
                  layouts[i], px, py, pw, ph, tp.x, tp.y, tp.w, tp.h);

            int x0, y0, x1, y1;
            test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
            expect(x0 >= pane.x && x1 <= pane.x + pane.w &&
                   y0 >= pane.y && y1 <= pane.y + pane.h,
                   "%s: the media at (%d,%d)-(%d,%d) crosses the separator",
                   layouts[i], x0, y0, x1, y1);

            const Config* c = config();
            expect_region_is(f, tp.x, tp.y, tp.x + tp.w - 1, tp.y + tp.h - 1,
                             c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                             "the area the text pane covers");
            expect_media_corners(win, f, 31);
        }

        test_close_scene(win, f);
    }
}

static void t11_16_the_five_layouts(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_16_the_five_layouts_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.17 */

/* A press on the separator drags it: the ratio lands in the config and the
   panes move with it. A press that is not on the separator pans instead. */
static void t11_17_the_separator_is_draggable_body(Window* win)
{
    window_set_size(win, 800, 600);
    Frame* f = load_unit(win, "pair.png", "pair.txt");

    int w, bottom;
    media_area(win, &w, &bottom);
    int b = w / 2;

    input_handle_mouse_down(win, b + 100, bottom / 2);
    expect(!test_input_separator_drag(), "a press 100 px away grabbed the separator");
    input_handle_mouse_up(win, b + 100, bottom / 2);

    input_handle_mouse_down(win, b, bottom / 2);
    expect(test_input_separator_drag(), "the separator was not grabbed at its boundary");

    input_handle_mouse_move(win, b + 200, bottom / 2);
    input_handle_mouse_up(win, b + 200, bottom / 2);
    expect(!test_input_separator_drag(), "the drag is still active after the release");

    expect(config()->split_separator == 0.75, "the separator sits at %g, not 0.75",
           config()->split_separator);

    PaneRect pane, tp;
    split_rects(render_split(window_render(win)), w, bottom, &pane, &tp);
    expect(tp.x == 600 && tp.w == 200, "the text pane is (%d, %dx%d), not (600, 200x%d)",
           tp.x, tp.w, tp.h, bottom);

    int px, py, pw, ph;
    expect(pane_rect(win, &px, &py, &pw, &ph) && px == 600 && pw == 200,
           "the pane is at (%d,%d) %dx%d, not at (600,0) 200x%d", px, py, pw, ph, bottom);

    test_close_scene(win, f);
}

static void t11_17_the_separator_is_draggable(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_17_the_separator_is_draggable_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.18 */

/* Prev/next step over the pair as one item. */
static void t11_18_the_pair_is_one_step_body(Window* win)
{
    char* first  = fixture_path("seed8.png");
    char* media  = fixture_path("pair.png");
    char* text   = fixture_path("pair.txt");
    char* last   = fixture_path("seed8.bmp");
    const char* order[4] = { first, media, text, last };

    window_set_size(win, 800, 600);
    vo_seed(window_view_order(win), order, 4, first);
    render_show(window_render(win), first);
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 3; ++i) ui_invalidate(window_render(win));

    expect(test_vo_index(window_view_order(win)) == 0, "the cursor starts at entry %d", test_vo_index(window_view_order(win)));

    render_go_next(window_render(win));
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    expect(test_vo_index(window_view_order(win)) == 1, "next landed on entry %d, not the media", test_vo_index(window_view_order(win)));
    expect(strcmp(media_current_path(render_media(window_render(win))), media) == 0, "the media on screen is \"%s\"",
           media_current_path(render_media(window_render(win))));
    expect(split_active(render_split(window_render(win))), "the pair did not split");

    render_go_next(window_render(win));
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    expect(test_vo_index(window_view_order(win)) == 3, "next landed on entry %d instead of stepping over the pair",
           test_vo_index(window_view_order(win)));
    expect(strcmp(media_current_path(render_media(window_render(win))), last) == 0, "the media on screen is \"%s\"",
           media_current_path(render_media(window_render(win))));

    render_go_prev(window_render(win));
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    expect(test_vo_index(window_view_order(win)) == 1 || test_vo_index(window_view_order(win)) == 2,
           "prev landed on entry %d, outside the pair", test_vo_index(window_view_order(win)));
    expect(split_active(render_split(window_render(win))), "returning to the pair did not split");
    expect(strcmp(media_current_path(render_media(window_render(win))), media) == 0, "the media side is \"%s\"",
           media_current_path(render_media(window_render(win))));

    test_close_scene(win, test_frame_capture(win, window_render(win)));
    free(first); free(media); free(text); free(last);
}

static void t11_18_the_pair_is_one_step(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_18_the_pair_is_one_step_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.19 */

/* A line longer than the pane wraps; the wrapped rows are not new logical
   lines, so the numbers stay 1..N. */
static void t11_19_a_long_line_wraps_body(Window* win)
{
    window_set_size(win, 800, 600);
    config_set("split-separator", "0.25");
    Frame* f = load_unit(win, "wrappair.png", "wrappair.txt");

    expect(test_textview_wraps_words(render_textview(window_render(win))), "the pane does not wrap words");

    int lines = test_textview_line_count(render_textview(window_render(win)));
    expect(lines == 2, "the long line plus its newline counts %d logical lines", lines);

    int px, py, pw, ph;
    expect(pane_rect(win, &px, &py, &pw, &ph), "the pane's geometry cannot be read");
    test_textview_paint(render_textview(window_render(win)));
    int wide_rows = test_textview_display_lines(render_textview(window_render(win)));
    expect(wide_rows > lines, "a %d px wide pane shows the long line as %d rows",
           pw, wide_rows);

    config_set("split-separator", "0.9");
    ui_invalidate(window_render(win));
    expect(pane_rect(win, &px, &py, &pw, &ph), "the pane's geometry cannot be read");
    test_textview_paint(render_textview(window_render(win)));
    int thin_rows = test_textview_display_lines(render_textview(window_render(win)));
    expect(thin_rows > wide_rows, "a %d px wide pane shows %d rows, not more than %d",
           pw, thin_rows, wide_rows);
    expect(test_textview_line_count(render_textview(window_render(win))) == lines, "the numbers still count %d lines",
           test_textview_line_count(render_textview(window_render(win))));

    config_set("split-separator", "0.5");
    test_close_scene(win, f);
}

static void t11_19_a_long_line_wraps(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_19_a_long_line_wraps_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.20 */

/* Scrolling works when the document is taller than the pane and does nothing
   when it is not. */
static void t11_20_scrolling_a_long_document_body(Window* win)
{
    window_set_size(win, 800, 600);
    config_set("split-layout", "top-bottom");
    Frame* f = load_unit(win, "scrollpair.png", "scrollpair.txt");

    int px, py, pw, ph;
    expect(pane_rect(win, &px, &py, &pw, &ph), "the pane's geometry cannot be read");
    expect(test_textview_line_count(render_textview(window_render(win))) == 201, "the document has %d lines",
           test_textview_line_count(render_textview(window_render(win))));

    test_textview_scroll_to_line(render_textview(window_render(win)), 80);
    expect(test_textview_first_visible_line(render_textview(window_render(win))) == 80,
           "the pane scrolled to line %d, not 80", test_textview_first_visible_line(render_textview(window_render(win))));

    test_textview_scroll_to_line(render_textview(window_render(win)), 0);
    expect(test_textview_first_visible_line(render_textview(window_render(win))) == 0, "the pane did not return to the top");

    test_close_scene(win, f);

    /* A document that fits: the scroll request has nowhere to go. */
    f = load_unit(win, "pair.png", "pair.txt");
    test_textview_scroll_to_line(render_textview(window_render(win)), 50);
    expect(test_textview_first_visible_line(render_textview(window_render(win))) == 0,
           "a three-line document scrolled to line %d",
           test_textview_first_visible_line(render_textview(window_render(win))));
    test_close_scene(win, f);
}

static void t11_20_scrolling_a_long_document(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_20_scrolling_a_long_document_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.21 */

/* The number margin is as wide as the largest line number. */
static void t11_21_the_number_margin_grows_body(Window* win)
{
    Frame* f = load_unit(win, "pair.png", "pair.txt");
    int few = test_textview_number_margin(render_textview(window_render(win)));
    expect(few > 0, "the margin for 2 lines has width %d", few);
    test_close_scene(win, f);

    f = load_unit(win, "scrollpair.png", "scrollpair.txt");
    int many = test_textview_number_margin(render_textview(window_render(win)));
    expect(many > few, "the margin for 200 lines is %d px, the one for 2 lines is %d px",
           many, few);
    test_close_scene(win, f);
}

static void t11_21_the_number_margin_grows(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_21_the_number_margin_grows_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.22 */

/* The caret line is highlighted in a colour the document itself does not use,
   and the caret moves through the document. */
static void t11_22_the_current_line_is_highlighted_body(Window* win)
{
    Frame* f = load_unit(win, "pair.png", "pair.txt");

    expect(test_textview_line_highlight_on(render_textview(window_render(win))), "the caret line is not highlighted");
    expect(test_textview_highlight_colour(render_textview(window_render(win))) != test_textview_document_colour(render_textview(window_render(win))),
           "the highlight colour %d equals the document colour %d",
           test_textview_highlight_colour(render_textview(window_render(win))), test_textview_document_colour(render_textview(window_render(win))));

    /* The caret ends up at the end of the document after the text is inserted. */
    expect(test_textview_caret_line(render_textview(window_render(win))) == 2, "the caret starts on line %d",
           test_textview_caret_line(render_textview(window_render(win))));

    test_textview_send_command(render_textview(window_render(win)), SCI_HOME);
    expect(test_textview_caret_column(render_textview(window_render(win))) == 0, "Home left the caret in column %d",
           test_textview_caret_column(render_textview(window_render(win))));
    test_textview_send_command(render_textview(window_render(win)), SCI_LINEUP);
    expect(test_textview_caret_line(render_textview(window_render(win))) == 1, "the caret moved up to line %d",
           test_textview_caret_line(render_textview(window_render(win))));
    test_textview_send_command(render_textview(window_render(win)), SCI_LINEUP);
    expect(test_textview_caret_line(render_textview(window_render(win))) == 0, "the caret moved up to line %d",
           test_textview_caret_line(render_textview(window_render(win))));
    test_textview_send_command(render_textview(window_render(win)), SCI_CHARRIGHT);
    expect(test_textview_caret_column(render_textview(window_render(win))) == 1, "the caret is in column %d, not 1",
           test_textview_caret_column(render_textview(window_render(win))));
    test_textview_send_command(render_textview(window_render(win)), SCI_LINEEND);
    expect(test_textview_caret_column(render_textview(window_render(win))) == 14, "End left the caret in column %d",
           test_textview_caret_column(render_textview(window_render(win))));

    test_close_scene(win, f);
}

static void t11_22_the_current_line_is_highlighted(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_22_the_current_line_is_highlighted_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.23 */

/* Bytes that are not valid UTF-8 make the whole file CP1252: the é and ÿ of
   0xE9 and 0xFF come through as code points, and the pane holds them. */
static void t11_23_invalid_utf8_falls_back_to_cp1252_body(Window* win)
{
    static const char* expected = "cafÃ© éÿ\n";
    expect_document(open_text(win, "mixed_utf8.txt"), "mixed_utf8.txt",
                    expected, strlen(expected));
}

static void t11_23_invalid_utf8_falls_back_to_cp1252(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_23_invalid_utf8_falls_back_to_cp1252_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.24 */

/* Wheel-zoom acts on the media pane: a pointer over the description is clamped
   to the media pane, and the media never crosses the separator. */
static void t11_24_zoom_stays_in_the_media_pane_body(Window* win)
{
    window_set_size(win, 800, 600);
    config_set("split-layout", "left-right");
    config_set("split-separator", "0.5");
    Frame* f = load_unit(win, "pair.png", "pair.txt");

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    int before = x1 - x0;
    test_frame_free(f);

    input_handle_mouse_wheel(win, 700, 300, WHEEL_DELTA);

    int w, bottom;
    media_area(win, &w, &bottom);
    PaneRect pane, tp;
    split_rects(render_split(window_render(win)), w, bottom, &pane, &tp);

    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));

    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 > before, "the wheel did not zoom: the media is still %d px wide",
           x1 - x0);
    expect(x0 >= pane.x && x1 <= pane.x + pane.w &&
           y0 >= pane.y && y1 <= pane.y + pane.h,
           "the zoomed media (%d,%d)-(%d,%d) leaves the media pane %dx%d",
           x0, y0, x1, y1, pane.w, pane.h);

    const Config* c = config();
    expect_region_is(f, tp.x + tp.w - 1, tp.y + tp.h - 1, tp.x + tp.w - 1, tp.y + tp.h - 1,
                     c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                     "the far corner of the description pane");

    test_close_scene(win, f);
}

static void t11_24_zoom_stays_in_the_media_pane(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_24_zoom_stays_in_the_media_pane_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.25 */

/* A press on the media hands the keyboard back to the application: the pane
   loses focus and the arrows navigate again. */
static void t11_25_a_media_click_clears_the_pane_focus_body(Window* win)
{
    Frame* f = load_unit(win, "pair.png", "pair.txt");

    test_textview_focus(render_textview(window_render(win)));
    expect(textview_is_focused(render_textview(window_render(win))), "the pane could not be given focus");

    int w, bottom;
    media_area(win, &w, &bottom);
    PaneRect pane, tp;
    expect(split_rects(render_split(window_render(win)), w, bottom, &pane, &tp), "the unit produced no panes");

    int cx = pane.x + pane.w / 2, cy = pane.y + pane.h / 2;
    test_ui_mouse_down(win, cx, cy);
    test_ui_mouse_up(win, cx, cy);

    expect(!textview_is_focused(render_textview(window_render(win))), "the press on the media left the focus in the pane");

    int before = test_input_command_exec_count(CMD_NEXT);
    test_ui_send_key(win, VK_RIGHT);
    expect(test_input_command_exec_count(CMD_NEXT) == before + 1,
           "the arrow key did not reach the application after the press");

    test_close_scene(win, f);
}

static void t11_25_a_media_click_clears_the_pane_focus(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_25_a_media_click_clears_the_pane_focus_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.26 */

/* The pointer over the separator is the resize cursor of the split axis; the
   window's arrow everywhere else. */
static void t11_26_the_separator_shows_the_resize_cursor_body(Window* win)
{
    window_set_size(win, 800, 600);
    config_set("split-layout", "left-right");
    config_set("split-separator", "0.5");
    Frame* f = load_unit(win, "pair.png", "pair.txt");

    int w, bottom;
    media_area(win, &w, &bottom);
    int b = w / 2;

    expect(input_cursor_at(win, b, bottom / 2) == LoadCursor(NULL, IDC_SIZEWE),
           "the pointer on a left-right separator is not the horizontal resize cursor");
    expect(input_cursor_at(win, b - 100, bottom / 2) == LoadCursor(NULL, IDC_ARROW),
           "the pointer over the media is not the arrow");
    expect(input_cursor_at(win, w - 1, bottom / 2) == LoadCursor(NULL, IDC_ARROW),
           "the pointer over the description is not the arrow");

    config_set("split-layout", "top-bottom");
    int tb = (int)(config()->split_separator * bottom + 0.5);
    expect(input_cursor_at(win, w / 2, tb) == LoadCursor(NULL, IDC_SIZENS),
           "the pointer on a top-bottom separator is not the vertical resize cursor");

    /* The window procedure answers WM_SETCURSOR with the same shape. */
    HWND hwnd = window_handle(win);
    POINT p;
    if (GetCursorPos(&p)) {
        ScreenToClient(hwnd, &p);
        HCURSOR want = input_cursor_at(win, p.x, p.y);
        PostMessageW(hwnd, WM_SETCURSOR, (WPARAM)hwnd, MAKELONG(HTCLIENT, WM_MOUSEMOVE));
        test_input_pump(win);
        expect(GetCursor() == want, "WM_SETCURSOR did not set the cursor for the pointer");
    }

    test_close_scene(win, f);
}

static void t11_26_the_separator_shows_the_resize_cursor(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_26_the_separator_shows_the_resize_cursor_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.27 */

/* With the layout "none" a pair is two ordinary items: no unit, no pane beside
   the media, and the arrows step through the files one by one. */
static void t11_27_none_layout_keeps_the_files_apart_body(Window* win)
{
    window_set_size(win, 800, 600);
    expect(config_set("split-layout", "none"), "the layout none was rejected");

    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");
    const char* order[2] = { media, text };

    vo_seed(window_view_order(win), order, 2, media);
    render_show(window_render(win), media);
    test_render_wait_idle(window_render(win), 2000);
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    expect(!split_active(render_split(window_render(win))), "the pair split with the layout none");
    expect(!split_item_in_unit(render_split(window_render(win)), media), "the media belongs to a unit");
    expect(!split_item_in_unit(render_split(window_render(win)), text), "the .txt belongs to a unit");

    int w, bottom;
    media_area(win, &w, &bottom);
    PaneRect pane, tp;
    expect(!split_rects(render_split(window_render(win)), w, bottom, &pane, &tp), "layout none still divided the area");
    expect(pane.x == 0 && pane.y == 0 && pane.w == w && pane.h == bottom,
           "the media pane is (%d,%d) %dx%d, not the whole area %dx%d",
           pane.x, pane.y, pane.w, pane.h, w, bottom);
    expect_media_corners(win, f, 31);

    render_go_next(window_render(win));
    test_render_wait_idle(window_render(win), 2000);
    ui_invalidate(window_render(win));
    expect(strcmp(media_current_path(render_media(window_render(win))), text) == 0, "the next item is \"%s\"",
           media_current_path(render_media(window_render(win))) ? media_current_path(render_media(window_render(win))) : "(none)");
    expect(textview_is_showing(render_textview(window_render(win))), "the .txt item produced no pane");

    int px, py, pw, ph;
    expect(pane_rect(win, &px, &py, &pw, &ph), "the pane's geometry cannot be read");
    expect(px == 0 && py == 0 && pw == w && ph == bottom,
           "the pane is (%d,%d) %dx%d, not the whole media area", px, py, pw, ph);

    test_close_scene(win, f);
    free(media);
    free(text);
}

static void t11_27_none_layout_keeps_the_files_apart(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_27_none_layout_keeps_the_files_apart_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.28 */

/* The description is queued ahead of the media: it is decoded while the large
   media file is still being read. */
static void t11_28_the_description_is_read_first_body(Window* win)
{
    window_set_size(win, 800, 600);

    char* media = fixture_path("huge.ppm");   /* 8000x2000: far past 10 ms */
    char* text  = fixture_path("huge.txt");
    const char* order[2] = { media, text };

    vo_seed(window_view_order(win), order, 2, media);
    render_show(window_render(win), media);

    Media* media_item = split_side_a(render_split(window_render(win)));
    Media* text_item  = split_side_b(render_split(window_render(win)));

    expect(media_item != NULL, "the media item was not created: %s", util_last_error());
    expect(text_item  != NULL, "the unit produced no description item");
    if (!media_item || !text_item) { free(media); free(text); return; }

    /* Both decodes run at once; the small one is read while the large one is
       still being decoded. */
    expect(test_loader_wait_terminal(media_loader(text_item), 4000), "the description never finished");
    expect(test_loader_status(media_loader(text_item)) == LOADER_LOADED, "the description ended with status %d",
           (int)test_loader_status(media_loader(text_item)));
    expect(loader_running(media_loader(media_item)), "the media finished before its description was read");

    expect(test_loader_wait_terminal(media_loader(media_item), 6000), "the media never finished");
    expect(test_loader_status(media_loader(media_item)) == LOADER_LOADED, "the media ended with status %d",
           (int)test_loader_status(media_loader(media_item)));

    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    expect(split_active(render_split(window_render(win))), "the pair did not split");
    expect(textview_is_showing(render_textview(window_render(win))), "the description produced no pane");
    test_close_scene(win, f);

    free(media);
    free(text);
}

static void t11_28_the_description_is_read_first(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_28_the_description_is_read_first_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.29 */

/* split-text-pattern decides which neighbour counts as the description. */
static void t11_29_the_pattern_decides_the_description_body(Window* win)
{
    window_set_size(win, 800, 600);

    /* .md matches the default pattern. */
    Frame* f = load_unit(win, "mdpair.png", "mdpair.md");
    expect(split_active(render_split(window_render(win))), "mdpair.png and mdpair.md are not a unit: %s",
           test_split_side_b_error(render_split(window_render(win))));
    expect(split_side_b_path(render_split(window_render(win))) && strcmp(path_basename(split_side_b_path(render_split(window_render(win)))), "mdpair.md") == 0,
           "the description side is \"%s\"", split_side_b_path(render_split(window_render(win))) ? split_side_b_path(render_split(window_render(win))) : "(none)");
    TextDoc doc = test_textview_text(render_textview(window_render(win)));
    expect(doc.data && doc.len == 15 && memcmp(doc.data, "# heading\nbody\n", 15) == 0,
           "the pane holds \"%s\"", doc.data ? doc.data : "(empty)");
    free(doc.data);
    test_close_scene(win, f);

    /* A pattern naming only .txt leaves the .md as an ordinary neighbour. */
    config_set("split-text-pattern", "*.txt");
    f = load_unit(win, "mdpair.png", "mdpair.md");
    expect(!split_active(render_split(window_render(win))), "the .md paired although the pattern names only .txt");
    test_close_scene(win, f);

    /* A list of wildcards; the spacing around each entry is ignored. */
    config_set("split-text-pattern", " *.md ;  *.text ");
    f = load_unit(win, "mdpair.png", "mdpair.md");
    expect(split_active(render_split(window_render(win))), "the pattern *.md did not match mdpair.md");
    test_close_scene(win, f);

    /* ? is exactly one character: mdpair.md is longer. */
    config_set("split-text-pattern", "?.md");
    f = load_unit(win, "mdpair.png", "mdpair.md");
    expect(!split_active(render_split(window_render(win))), "the pattern ?.md matched the nine-character mdpair.md");
    test_close_scene(win, f);
}

static void t11_29_the_pattern_decides_the_description(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_29_the_pattern_decides_the_description_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.30 */

/* A .md on its own is read by the text loader: the pane covers the media area. */
static void t11_30_a_markdown_file_is_text_body(Window* win)
{
    Frame* f = test_scene(win, "mdpair.md", 640, 400);

    expect(textview_is_showing(render_textview(window_render(win))), "a .md produced no text pane");
    TextDoc doc = test_textview_text(render_textview(window_render(win)));
    expect(doc.data != NULL && doc.len == 15 && memcmp(doc.data, "# heading\nbody\n", 15) == 0,
           "the .md reads as \"%s\"", doc.data ? doc.data : "(empty)");
    free(doc.data);

    test_close_scene(win, f);
}

static void t11_30_a_markdown_file_is_text(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_30_a_markdown_file_is_text_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.31 */

/* Panes are independent objects: two of them live at once, each with its own
   window, its own document, its own place on screen and its own notifications. */
static void t11_31_two_panes_coexist_body(Window* win)
{
    HWND main = window_handle(win);

    TextView a, b;
    bool a_ok = textview_init(&a, win);
    bool b_ok = textview_init(&b, win);
    expect(a_ok && b_ok, "a second pane could not be made: %s", util_last_error());
    if (!a_ok || !b_ok) { textview_fini(&a); textview_fini(&b); return; }

    HWND ha = textview_handle(&a), hb = textview_handle(&b);
    expect(ha != NULL && hb != NULL && ha != hb, "the two panes share one window");
    expect(textview_instance_count() == 2, "%d panes are alive with two initialized",
           textview_instance_count());

    TextDoc d1; d1.data = (char*)"one\ntwo\nthree\n"; d1.len = strlen(d1.data);
    TextDoc d2; d2.data = (char*)"alpha\n";           d2.len = strlen(d2.data);
    expect(textview_set_text(&a, &d1), "pane A could not hold its document: %s",
           util_last_error());
    expect(textview_set_text(&b, &d2), "pane B could not hold its document: %s",
           util_last_error());
    expect(test_textview_line_count(&a) == 4, "pane A counts %d lines",
           test_textview_line_count(&a));
    expect(test_textview_line_count(&b) == 2, "pane B counts %d lines",
           test_textview_line_count(&b));

    textview_layout(&a, 0, 0, 200, 100);
    textview_layout(&b, 240, 0, 300, 150);

    POINT origin = { 0, 0 };
    ClientToScreen(main, &origin);
    RECT ra, rb;
    GetWindowRect(ha, &ra);
    GetWindowRect(hb, &rb);
    expect(ra.left - origin.x == 0 && ra.top - origin.y == 0 &&
           ra.right - ra.left == 200 && ra.bottom - ra.top == 100,
           "pane A is not at (0,0) 200x100");
    expect(rb.left - origin.x == 240 && rb.top - origin.y == 0 &&
           rb.right - rb.left == 300 && rb.bottom - rb.top == 150,
           "pane B is not at (240,0) 300x150");

    test_textview_focus(&b);
    expect(textview_is_focused(&b), "pane B was not given focus");
    expect(!textview_is_focused(&a), "pane A claims a focus it does not have");

    /* A notification from one pane reaches only that pane. */
    SCNotification n;
    memset(&n, 0, sizeof(n));
    n.nmhdr.hwndFrom = hb;
    n.nmhdr.code     = SCN_KEY;
    n.ch             = 'D';

    int pan_before = test_input_command_exec_count(CMD_PAN_RIGHT);
    expect(!textview_handle_notify(&a, (LPARAM)&n), "pane A answered pane B's key");
    expect(test_input_command_exec_count(CMD_PAN_RIGHT) == pan_before,
           "pane A ran a key its own window never sent");
    expect(textview_handle_notify(&b, (LPARAM)&n), "pane B did not answer its own key");
    expect(test_input_command_exec_count(CMD_PAN_RIGHT) == pan_before + 1,
           "pane B's key never reached the application");

    textview_fini(&a);
    expect(textview_is_showing(&b), "finishing one pane took the other off screen");
    expect(test_textview_line_count(&b) == 2, "the surviving pane lost its document");
    expect(textview_instance_count() == 1, "%d panes are alive after one was finished",
           textview_instance_count());

    textview_fini(&b);
    expect(textview_instance_count() == 0, "%d panes are still alive",
           textview_instance_count());
}

static void t11_31_two_panes_coexist(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_31_two_panes_coexist_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T11.32 */

/* Scintilla's window class is registered with the first pane and unregistered
   with the last one: it exists exactly while a pane does. */
static bool scintilla_class_registered(HWND parent)
{
    HWND w = CreateWindowExW(0, L"Scintilla", L"", WS_CHILD, 0, 0, 1, 1,
                             parent, NULL, NULL, NULL);
    if (!w) return false;
    DestroyWindow(w);
    return true;
}

static void t11_32_the_class_follows_the_panes_body(Window* win)
{
    HWND main = window_handle(win);
    TextDoc doc; doc.data = (char*)"one\ntwo\n"; doc.len = strlen(doc.data);

    expect(textview_instance_count() == 0, "%d panes are alive before one is made",
           textview_instance_count());
    expect(!scintilla_class_registered(main), "the class is registered with no pane alive");

    TextView tv;
    bool opened = textview_init(&tv, win);
    expect(opened, "the first pane could not be made: %s", util_last_error());
    if (!opened) return;
    expect(textview_instance_count() == 1, "%d panes are alive after one is made",
           textview_instance_count());
    expect(textview_set_text(&tv, &doc), "the pane could not hold its document: %s",
           util_last_error());
    expect(test_textview_line_count(&tv) == 3, "the pane counts %d lines",
           test_textview_line_count(&tv));

    TextView other;
    expect(textview_init(&other, win), "a second pane could not be made: %s",
           util_last_error());
    expect(textview_instance_count() == 2, "%d panes are alive with two made",
           textview_instance_count());
    textview_fini(&other);
    expect(textview_instance_count() == 1, "%d panes are alive with one left",
           textview_instance_count());
    expect(scintilla_class_registered(main), "the class went away while a pane was alive");

    textview_fini(&tv);
    expect(textview_instance_count() == 0, "%d panes are alive after the last one died",
           textview_instance_count());
    expect(!scintilla_class_registered(main), "the class stayed registered with no pane");

    /* Making a pane registers the class again, and the pane works. */
    TextView again;
    expect(textview_init(&again, win), "a pane could not be made after the release: %s",
           util_last_error());
    expect(textview_set_text(&again, &doc) &&
           test_textview_line_count(&again) == 3,
           "the pane made after the release does not hold its document: %s",
           util_last_error());
    textview_fini(&again);
}

static void t11_32_the_class_follows_the_panes(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t11_32_the_class_follows_the_panes_body(win);
    window_destroy(win);
}

const Test phase11_tests[] = {
    { "T11.1", "pane shown for a text media",        t11_1_pane_shown },
    { "T11.2", "pane covers the media area",         t11_2_pane_covers_the_media_area },
    { "T11.3", "LF, CRLF and CR normalized",         t11_3_line_endings },
    { "T11.4", "six encodings, one document",        t11_4_encodings },
    { "T11.5", "a focused pane owns the keystrokes", t11_5_focus_owns_the_keys },
    { "T11.6", "pane hidden when the media changes", t11_6_leaving_and_returning },
    { "T11.7", "navigating across a text item",      t11_7_navigation_over_text },
    { "T11.8", "a .txt that is not text",            t11_8_txt_that_is_not_text },
    { "T11.9", "empty text and a resize",            t11_9_empty_text_and_resize },
    { "T11.10", "NUL bytes stay in the document",    t11_10_documents_with_nul_bytes },
    { "T11.11", "keys the pane does not consume",    t11_11_keys_the_pane_does_not_consume },
    { "T11.12", "mouse buttons over the pane",       t11_12_x_buttons_on_the_pane },
    { "T11.13", "a media and its .txt are one unit", t11_13_a_pair_is_one_unit },
    { "T11.14", "names that do not pair",            t11_14_names_that_do_not_pair },
    { "T11.15", "the split waits for the neighbour", t11_15_split_waits_for_the_neighbour },
    { "T11.16", "five layouts, two panes",           t11_16_the_five_layouts },
    { "T11.17", "the separator is draggable",        t11_17_the_separator_is_draggable },
    { "T11.18", "the pair is one navigation step",   t11_18_the_pair_is_one_step },
    { "T11.19", "a long line wraps",                 t11_19_a_long_line_wraps },
    { "T11.20", "scrolling a long description",      t11_20_scrolling_a_long_document },
    { "T11.21", "the number margin grows",           t11_21_the_number_margin_grows },
    { "T11.22", "the caret line is highlighted",     t11_22_the_current_line_is_highlighted },
    { "T11.23", "invalid UTF-8 is read as CP1252",   t11_23_invalid_utf8_falls_back_to_cp1252 },
    { "T11.24", "zoom stays inside the media pane",  t11_24_zoom_stays_in_the_media_pane },
    { "T11.25", "a press on the media frees the pane", t11_25_a_media_click_clears_the_pane_focus },
    { "T11.26", "the separator shows a resize cursor", t11_26_the_separator_shows_the_resize_cursor },
    { "T11.27", "the layout none keeps files apart",  t11_27_none_layout_keeps_the_files_apart },
    { "T11.28", "the description is read first",      t11_28_the_description_is_read_first },
    { "T11.29", "the pattern picks the description",  t11_29_the_pattern_decides_the_description },
    { "T11.30", "a .md is read as text",              t11_30_a_markdown_file_is_text },
    { "T11.31", "two panes live side by side",        t11_31_two_panes_coexist },
    { "T11.32", "the class follows the live panes",   t11_32_the_class_follows_the_panes },
    { NULL, NULL, NULL }
};
