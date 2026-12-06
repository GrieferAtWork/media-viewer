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
#include "../util.h"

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
static TextDoc open_text(const char* fixture)
{
    char* path = fixture_path(fixture);
    bool shown = media_load(path);
    free(path);

    TextDoc empty;
    empty.data = NULL;
    empty.len  = 0;
    return shown ? test_textview_text() : empty;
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
static void t11_1_pane_shown(void)
{
    Frame* f = test_scene("notes.txt", 640, 400);

    HWND pane = test_textview_handle();
    expect(pane != NULL, "a .txt media produced no text pane");
    expect(test_control_shown(pane), "the text pane is not visible");
    expect(textview_is_showing(), "the pane is hidden while a text media is current");
    expect(test_textview_line_count() == 4,
           "the pane counts %d lines, not 4", test_textview_line_count());
    expect(test_textview_number_margin() > 0, "the line-number margin has no width");
    expect(!textview_is_focused(), "the pane took focus without being asked");

    test_close_scene(f);
}

/* --------------------------------------------------------------- T11.2 */

/* The pane covers the media area: here the whole client area, since the
   control bar is hidden for a text media. */
static void t11_2_pane_covers_the_media_area(void)
{
    HWND hwnd = window_handle();
    Frame* f = test_scene("text_lf.txt", 640, 400);

    RECT client, pane;
    POINT origin = { 0, 0 };
    GetClientRect(hwnd, &client);
    GetWindowRect(test_textview_handle(), &pane);
    ClientToScreen(hwnd, &origin);

    int left = pane.left - origin.x, top = pane.top - origin.y;
    int w = pane.right - pane.left, h = pane.bottom - pane.top;

    expect(left == 0 && top == 0, "the pane starts at (%d,%d), not at the client origin",
           left, top);
    expect(w == client.right, "the pane is %d px wide, the client is %d px", w, client.right);
    expect(h == client.bottom, "the pane is %d px tall, the client is %d px", h, client.bottom);

    test_close_scene(f);
}

/* --------------------------------------------------------------- T11.3 */

/* LF, CRLF and lone CR all end up as LF. */
static void t11_3_line_endings(void)
{
    static const char* names[] = { "text_lf.txt", "text_crlf.txt", "text_cr.txt" };

    for (int i = 0; i < (int)(sizeof(names) / sizeof(names[0])); ++i)
        expect_document(open_text(names[i]), names[i], k_three_lines,
                        strlen(k_three_lines));
}

/* --------------------------------------------------------------- T11.4 */

/* Every supported encoding yields the same document. */
static void t11_4_encodings(void)
{
    static const char* names[] = {
        "text_lf.txt", "text_utf8bom.txt", "text_utf16le.txt", "text_utf16be.txt",
        "text_utf32le.txt", "text_utf32be.txt"
    };

    for (int i = 0; i < (int)(sizeof(names) / sizeof(names[0])); ++i)
        expect_document(open_text(names[i]), names[i], k_three_lines,
                        strlen(k_three_lines));

    /* CP1252: 0xE9 is é, 0x93/0x94 the curly quotes, 0x80 the euro sign - none
       of them is valid UTF-8, so the file is read as CP1252 and re-encoded. */
    static const char* cp1252_text =
        "caf\303\251 \342\200\234two\342\200\235 \342\202\254\342\200\231\n";
    expect_document(open_text("text_cp1252.txt"), "text_cp1252.txt",
                    cp1252_text, strlen(cp1252_text));
}

/* --------------------------------------------------------------- T11.5 */

/* A focused pane keeps the keystrokes: the application does not navigate.
   Without focus the arrows do. */
static void t11_5_focus_owns_the_keys(void)
{
    Frame* f = test_scene("notes.txt", 640, 400);

    test_textview_focus();
    expect(textview_is_focused(), "the pane could not be given focus");
    if (!textview_is_focused()) { test_close_scene(f); return; }

    int before = test_input_command_exec_count(CMD_NEXT);
    test_ui_send_key(VK_RIGHT);
    expect(test_input_command_exec_count(CMD_NEXT) == before,
           "the view moved while the text pane had focus");

    test_textview_clear_focus();
    test_ui_send_key(VK_RIGHT);
    expect(test_input_command_exec_count(CMD_NEXT) == before + 1,
           "the view did not move once the pane lost focus");

    test_close_scene(f);
}

/* --------------------------------------------------------------- T11.6 */

/* Leaving the text media unloads the pane; coming back creates it again. */
static void t11_6_leaving_and_returning(void)
{
    char* png = fixture_path("seed8.png");
    char* txt = fixture_path("text_lf.txt");

    Frame* f = test_open_scene(640, 400);

    expect(media_load(txt), "the text media did not display");
    ui_invalidate();
    expect(textview_is_showing(), "the pane is not showing a text media");

    expect(media_load(png), "the image media did not display");
    ui_invalidate();
    expect(!textview_is_showing(), "the text pane is still showing for an image");
    expect(test_textview_handle() == NULL, "the pane stayed resident for an image");

    expect(media_load(txt), "the text media did not display a second time");
    ui_invalidate();
    expect(textview_is_showing(), "the pane was not created again for the text item");

    test_close_scene(f);
    free(png);
    free(txt);
}

/* --------------------------------------------------------------- T11.7 */

/* Navigating across a text item in the view order: the arrow moves to it, the
   pane appears, and it never held focus on the way. */
static void t11_7_navigation_over_text(void)
{
    char* png = fixture_path("seed8.png");
    char* txt = fixture_path("text_lf.txt");
    char* bmp = fixture_path("seed8.bmp");

    const char* order[3] = { png, txt, bmp };
    vo_seed(order, 3, png);

    Frame* f = test_open_scene(640, 400);
    expect(media_load(png), "the first item did not display");
    expect(!textview_is_showing(), "a pane is showing for an image");

    int before = test_input_command_exec_count(CMD_NEXT);
    test_ui_send_key(VK_RIGHT);
    expect(test_input_command_exec_count(CMD_NEXT) == before + 1,
           "the right arrow did not run Next");
    expect(test_vo_index() == 1, "the view-order cursor is not on the text item");

    expect(loader_wait_idle(2000), "the loader never came to rest");
    ui_invalidate();

    expect(textview_is_showing(), "the text item produced no pane");
    expect(test_textview_line_count() == 4, "the pane holds %d lines",
           test_textview_line_count());
    expect(!textview_is_focused(), "the pane took focus during navigation");

    test_close_scene(f);
    free(png); free(txt); free(bmp);
}

/* --------------------------------------------------------------- T11.8 */

/* Not everything named .txt is text: the header rules win, and the pane stays
   out of the way. */
static void t11_8_txt_that_is_not_text(void)
{
    char* path = fixture_path("png_named_as_txt.txt");
    bool ok = media_load(path);
    free(path);

    expect(!ok, "a PNG named .txt was displayed as text");
    expect(!textview_is_showing(), "the text pane is showing for a file that is not text");
    expect(media_error_text()[0] != 0, "no error text for the misnamed file");
}

/* --------------------------------------------------------------- T11.9 */

/* An empty file and a shrinking window: nothing crashes. */
static void t11_9_empty_text_and_resize(void)
{
    fixture_write_raw("empty_text.txt", NULL, 0);

    char* path = fixture_path("empty_text.txt");
    expect(media_load(path), "an empty text file did not display");
    free(path);

    expect(test_textview_line_count() == 1, "an empty document counts %d lines",
           test_textview_line_count());

    test_window_set_size_logical(300, 240);
    ui_invalidate();
    expect(textview_is_showing(), "the pane vanished at the smaller size");

    test_window_set_size_logical(640, 400);
    ui_invalidate();
    config_reset();
}

/* -------------------------------------------------------------- T11.10 */

/* A NUL byte is text, not an end: the document keeps it and its length. */
static void t11_10_documents_with_nul_bytes(void)
{
    expect_document(open_text("text_utf8_nul.txt"),    "text_utf8_nul.txt",
                    "a\0b\n", 4);
    expect_document(open_text("text_utf16le_nul.txt"), "text_utf16le_nul.txt",
                    "a\0b\n", 4);
}

/* -------------------------------------------------------------- T11.11 */

/* The focused pane receives the keystrokes. The ones Scintilla consumes itself
   (arrows move the caret) stay there; the ones it does not are reported to the
   parent as SCN_KEY and run the bindings like a key pressed on the window. */
static void t11_11_keys_the_pane_does_not_consume(void)
{
    Frame* f = test_scene("notes.txt", 640, 400);

    HWND pane = test_textview_handle();
    if (!pane) { test_close_scene(f); return; }

    test_textview_focus();
    if (!textview_is_focused()) { test_close_scene(f); return; }

    int next_before = test_input_command_exec_count(CMD_NEXT);
    int pan_before  = test_input_command_exec_count(CMD_PAN_RIGHT);

    SendMessageW(pane, WM_KEYDOWN, (WPARAM)VK_RIGHT, 0);
    expect(test_input_command_exec_count(CMD_NEXT) == next_before,
           "an arrow key the pane consumed reached the application");

    SendMessageW(pane, WM_KEYDOWN, (WPARAM)'D', 0);
    expect(test_input_command_exec_count(CMD_PAN_RIGHT) == pan_before + 1,
           "a key the pane did not consume never reached the application");

    test_textview_clear_focus();
    test_close_scene(f);
}

/* -------------------------------------------------------------- T11.12 */

/* The pointer over the pane sends its mouse messages to the pane. Its window
   procedure takes the extra buttons and runs them as the main window would:
   back and forward navigate, and the press alone is the gesture - the release
   runs nothing. */
static void t11_12_x_buttons_on_the_pane(void)
{
    Frame* f = test_scene("notes.txt", 640, 400);

    HWND pane = test_textview_handle();
    if (!pane) { test_close_scene(f); return; }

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

    test_close_scene(f);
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
    { NULL, NULL, NULL }
};
