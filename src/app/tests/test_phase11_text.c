#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase11_split.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../input.h"
#include "../vieworder.h"
#include "../textview.h"
#include "../util.h"
#include "../../external/scintilla/include/Scintilla.h"  /* SCNotification, SCN_KEY */

#include <stdio.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * Phase 11, part 1: stand-alone text media.

 * A .txt file is read whole, decoded (UTF-8, UTF-16/32 little or big endian,
 * CP1252) and put into a Scintilla pane that covers the display area. The pane
 * is a real child window, so its pixels are not in the composite: the suite
 * asserts the pane's handle, its geometry and the document it holds. A pane is
 * an independent object: two of them live at once, each with its own window,
 * document and notifications, and the Scintilla class exists exactly while one
 * does.
 * -------------------------------------------------------------------------- */

static const char* k_three_lines = "one\ntwo\nthree\n";

/* Decode a fixture on the calling thread and return the document the text
 * handler produced (heap data, caller frees); an empty document when the file
 * is not text. */
static TextDoc open_text(const char* fixture)
{
    Config* cfg = app_config(test_app());
    char* path = fixture_path(fixture);
    MediaStage stage;
    bool decoded = test_loader_decode_now(cfg, path, &stage);
    free(path);

    TextDoc out; out.data = NULL; out.len = 0;
    if (decoded && stage.text.data) {
        out.data = (char*)malloc(stage.text.len + 1);
        if (out.data) {
            memcpy(out.data, stage.text.data, stage.text.len);
            out.data[stage.text.len] = '\0';
            out.len = stage.text.len;
        }
    }
    loader_clear_stage(&stage);
    return out;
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
static void t11_1_pane_shown(Window* win)
{
    require_fixture_notes_txt();
    Frame* f = test_scene(win, "notes.txt", 640, 400);

    HWND pane = test_textview_handle(render_textview(window_render(win)));
    expect(pane != NULL, "a .txt media produced no text pane");
    expect(test_control_shown(pane), "the text pane is not visible");
    expect(test_textview_is_showing(render_textview(window_render(win))), "the pane is hidden while a text media is current");
    expect(test_textview_line_count(render_textview(window_render(win))) == 4,
           "the pane counts %d lines, not 4", test_textview_line_count(render_textview(window_render(win))));
    expect(test_textview_number_margin(render_textview(window_render(win))) > 0, "the line-number margin has no width");
    expect(!textview_is_focused(render_textview(window_render(win))), "the pane took focus without being asked");

    test_frame_free(f);
}

/* --------------------------------------------------------------- T11.2 */

/* The pane covers the display area: here the whole client area, since the
 * control bar is hidden for a text media. */
static void t11_2_pane_covers_the_display_area(Window* win)
{
    require_fixture_text_lf_txt();
    HWND hwnd = window_handle(win);
    Frame* f = test_scene(win, "text_lf.txt", 640, 400);

    RECT client, pane;
    POINT origin = { 0, 0 };
    gle_warnif(!app_GetClientRect(test_app(), hwnd, &client));
    gle_warnif(!app_GetWindowRect(test_app(), test_textview_handle(render_textview(window_render(win))), &pane));
    gle_warnif(!app_ClientToScreen(test_app(), hwnd, &origin));

    int left = pane.left - origin.x, top = pane.top - origin.y;
    int w = pane.right - pane.left, h = pane.bottom - pane.top;

    expect(left == 0 && top == 0, "the pane starts at (%d,%d), not at the client origin",
           left, top);
    expect(w == client.right, "the pane is %d px wide, the client is %d px", w, client.right);
    expect(h == client.bottom, "the pane is %d px tall, the client is %d px", h, client.bottom);

    test_frame_free(f);
}

/* --------------------------------------------------------------- T11.3 */

/* LF, CRLF and lone CR all end up as LF. */
static void t11_3_line_endings(void)
{
    require_fixture_text_cr_txt();
    require_fixture_text_crlf_txt();
    require_fixture_text_lf_txt();
    static const char* names[] = { "text_lf.txt", "text_crlf.txt", "text_cr.txt" };

    for (int i = 0; i < (int)countof(names); ++i)
        expect_document(open_text(names[i]), names[i], k_three_lines,
                        strlen(k_three_lines));
}

/* --------------------------------------------------------------- T11.4 */

/* Every supported encoding yields the same document. */
static void t11_4_encodings(void)
{
    require_fixture_text_cp1252_txt();
    require_fixture_text_lf_txt();
    require_fixture_text_utf16be_txt();
    require_fixture_text_utf16le_txt();
    require_fixture_text_utf32be_txt();
    require_fixture_text_utf32le_txt();
    require_fixture_text_utf8bom_txt();
    static const char* names[] = {
        "text_lf.txt", "text_utf8bom.txt", "text_utf16le.txt", "text_utf16be.txt",
        "text_utf32le.txt", "text_utf32be.txt"
    };

    for (int i = 0; i < (int)countof(names); ++i)
        expect_document(open_text(names[i]), names[i], k_three_lines,
                        strlen(k_three_lines));

    /* CP1252: 0xE9 is é, 0x93/0x94 the curly quotes, 0x80 the euro sign - none
     * of them is valid UTF-8, so the file is read as CP1252 and re-encoded. */
    static const char* cp1252_text =
        "caf\303\251 \342\200\234two\342\200\235 \342\202\254\342\200\231\n";
    expect_document(open_text("text_cp1252.txt"), "text_cp1252.txt",
                    cp1252_text, strlen(cp1252_text));
}

/* --------------------------------------------------------------- T11.5 */

/* A focused pane keeps the keystrokes: the application does not navigate.
 * Without focus the arrows do. */
static void t11_5_focus_owns_the_keys(Window* win)
{
    require_fixture_notes_txt();
    Frame* f = test_scene(win, "notes.txt", 640, 400);

    test_textview_focus(render_textview(window_render(win)));
    expect(textview_is_focused(render_textview(window_render(win))), "the pane could not be given focus");
    if (!textview_is_focused(render_textview(window_render(win)))) { test_frame_free(f); return; }

    int before = test_input_command_exec_count(win, CMD_NEXT);
    test_ui_send_key(win, VK_RIGHT);
    expect(test_input_command_exec_count(win, CMD_NEXT) == before,
           "the view moved while the text pane had focus");

    test_textview_clear_focus(render_textview(window_render(win)));
    test_ui_send_key(win, VK_RIGHT);
    expect(test_input_command_exec_count(win, CMD_NEXT) == before + 1,
           "the view did not move once the pane lost focus");

    test_frame_free(f);
}

/* --------------------------------------------------------------- T11.6 */

/* Leaving the text media unloads the pane; coming back creates it again. */
static void t11_6_leaving_and_returning(Window* win)
{
    require_fixture_seed8_png();
    require_fixture_text_lf_txt();
    char* png = fixture_path("seed8.png");
    char* txt = fixture_path("text_lf.txt");

    Frame* f = test_open_scene(win, 640, 400);

    expect(test_render_load(window_render(win), txt), "the text media did not display");
    ui_invalidate(window_render(win));
    expect(test_textview_is_showing(render_textview(window_render(win))), "the pane is not showing a text media");

    expect(test_render_load(window_render(win), png), "the image media did not display");
    ui_invalidate(window_render(win));
    expect(render_textview(window_render(win)) == NULL, "an image still carries a text pane");

    expect(test_render_load(window_render(win), txt), "the text media did not display a second time");
    ui_invalidate(window_render(win));
    expect(test_textview_is_showing(render_textview(window_render(win))), "the pane was not created again for the text item");

    test_frame_free(f);
    free(png);
    free(txt);
}

/* --------------------------------------------------------------- T11.7 */

/* Navigating across a text item in the view order: the arrow moves to it, the
 * pane appears, and it never held focus on the way. */
static void t11_7_navigation_over_text(Window* win)
{
    require_fixture_seed8_bmp();
    require_fixture_seed8_png();
    require_fixture_text_lf_txt();
    char* png = fixture_path("seed8.png");
    char* txt = fixture_path("text_lf.txt");
    char* bmp = fixture_path("seed8.bmp");

    const char* order[3] = { png, txt, bmp };
    vo_seed(window_view_order(win), order, 3, png);

    Frame* f = test_open_scene(win, 640, 400);
    expect(test_render_load(window_render(win), png), "the first item did not display");
    expect(render_textview(window_render(win)) == NULL, "an image owns a text pane");

    int before = test_input_command_exec_count(win, CMD_NEXT);
    test_ui_send_key(win, VK_RIGHT);
    expect(test_input_command_exec_count(win, CMD_NEXT) == before + 1,
           "the right arrow did not run Next");
    expect(vo_index(window_view_order(win)) == 1, "the view-order cursor is not on the text item");

    expect(test_render_wait_idle(window_render(win), 2000), "the loader never came to rest");
    ui_invalidate(window_render(win));

    expect(test_textview_is_showing(render_textview(window_render(win))), "the text item produced no pane");
    expect(test_textview_line_count(render_textview(window_render(win))) == 4, "the pane holds %d lines",
           test_textview_line_count(render_textview(window_render(win))));
    expect(!textview_is_focused(render_textview(window_render(win))), "the pane took focus during navigation");

    test_frame_free(f);
    free(png); free(txt); free(bmp);
}

/* --------------------------------------------------------------- T11.8 */

/* Not everything named .txt is text: the header rules win, and the pane stays
 * out of the way. */
static void t11_8_txt_that_is_not_text(Window* win)
{
    require_fixture_png_named_as_txt_txt();
    char* path = fixture_path("png_named_as_txt.txt");
    bool ok = test_render_load(window_render(win), path);
    free(path);

    expect(!ok, "a PNG named .txt was displayed as text");
    TextView* pane = render_textview(window_render(win));
    expect(!pane || !test_textview_is_showing(pane), "the text pane is showing for a file that is not text");
    expect(media_error_text(render_media(window_render(win)))[0] != 0, "no error text for the misnamed file");
}

/* --------------------------------------------------------------- T11.9 */

/* An empty file and a shrinking window: nothing crashes. */
static void t11_9_empty_text_and_resize(Window* win)
{
    char* name = test_private_name("empty_text.txt");
    fixture_write_raw(name, NULL, 0);

    char* path = fixture_path(name);
    expect(test_render_load(window_render(win), path), "an empty text file did not display");
    free(path);
    free(name);

    expect(test_textview_line_count(render_textview(window_render(win))) == 1, "an empty document counts %d lines",
           test_textview_line_count(render_textview(window_render(win))));

    test_window_set_size_logical(win, 300, 240);
    ui_invalidate(window_render(win));
    expect(test_textview_is_showing(render_textview(window_render(win))), "the pane vanished at the smaller size");

    test_window_set_size_logical(win, 640, 400);
    ui_invalidate(window_render(win));
}

/* -------------------------------------------------------------- T11.10 */

/* A NUL byte is text, not an end: the document keeps it and its length. */
static void t11_10_documents_with_nul_bytes(void)
{
    require_fixture_text_utf16le_nul_txt();
    require_fixture_text_utf8_nul_txt();
    expect_document(open_text("text_utf8_nul.txt"),    "text_utf8_nul.txt",
                    "a\0b\n", 4);
    expect_document(open_text("text_utf16le_nul.txt"), "text_utf16le_nul.txt",
                    "a\0b\n", 4);
}

/* -------------------------------------------------------------- T11.11 */

/* The focused pane receives the keystrokes. The ones its own key map handles
 * (caret movement) stay there; the ones it does not are reported to the parent
 * as SCN_KEY and run the bindings like a key pressed on the window. The key map
 * reads the modifier state of a physical keyboard, which the harness cannot
 * control: Home is mapped under Shift, Ctrl, Alt and Ctrl+Shift, 'W' under
 * nothing. */
static void t11_11_keys_the_pane_does_not_consume(Window* win)
{
    require_fixture_notes_txt();
    Frame* f = test_scene(win, "notes.txt", 640, 400);

    HWND pane = test_textview_handle(render_textview(window_render(win)));
    if (!pane) { test_frame_free(f); return; }

    test_textview_focus(render_textview(window_render(win)));
    if (!textview_is_focused(render_textview(window_render(win)))) { test_frame_free(f); return; }

    int next_before = test_input_command_exec_count(win, CMD_NEXT);
    int pan_before  = test_input_command_exec_count(win, CMD_PAN_UP);

    app_SendMessageW(test_app(), pane, WM_KEYDOWN, (WPARAM)VK_HOME, 0);
    expect(test_input_command_exec_count(win, CMD_NEXT) == next_before,
           "a key the pane handled itself reached the application");

    app_SendMessageW(test_app(), pane, WM_KEYDOWN, (WPARAM)'W', 0);
    expect(test_input_command_exec_count(win, CMD_PAN_UP) == pan_before + 1,
           "a key the pane did not consume never reached the application");

    test_textview_clear_focus(render_textview(window_render(win)));
    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.12 */

/* The pointer over the pane sends its mouse messages to the pane. Its window
 * procedure takes the extra buttons and runs them as the main window would:
 * back and forward navigate, and the press alone is the gesture - the release
 * runs nothing. */
static void t11_12_x_buttons_on_the_pane(Window* win)
{
    require_fixture_notes_txt();
    require_fixture_other_txt();
    Frame* f = test_scene(win, "notes.txt", 640, 400);

    /* Back/forward navigate, so the order needs a neighbour on each side of the
     * cursor (an open order does not wrap). */
    require_fixture_seed8_png();
    char* here   = fixture_path("notes.txt");
    char* before = fixture_path("other.txt");
    char* after  = fixture_path("seed8.png");
    const char* order[3] = { before, here, after };
    vo_seed(window_view_order(win), order, 3, here);
    free(before);
    free(after);

    HWND pane = test_textview_handle(render_textview(window_render(win)));
    if (!pane) { free(here); test_frame_free(f); return; }

    int prev_before = test_input_command_exec_count(win, CMD_PREV);
    int next_before = test_input_command_exec_count(win, CMD_NEXT);

    WPARAM back  = (WPARAM)(((unsigned)XBUTTON1 << 16) | (unsigned)VK_XBUTTON1);
    WPARAM fwd   = (WPARAM)(((unsigned)XBUTTON2 << 16) | (unsigned)VK_XBUTTON2);

    app_SendMessageW(test_app(), pane, WM_XBUTTONDOWN, back, MAKELONG(120, 120));
    app_SendMessageW(test_app(), pane, WM_XBUTTONUP,   back, MAKELONG(120, 120));
    expect(test_input_command_exec_count(win, CMD_PREV) == prev_before + 1,
           "the back button over the pane did not navigate");
    expect(test_input_command_exec_count(win, CMD_NEXT) == next_before,
           "the button release ran a gesture too");

    /* Navigating replaced the media, so the pane is fetched again: the loader may
     * still be at work, and either way the window that answers is the current one. */
    pane = test_textview_handle(render_textview(window_render(win)));
    expect(pane != NULL, "the neighbour produced no pane to send to");

    app_SendMessageW(test_app(), pane, WM_XBUTTONDOWN, fwd, MAKELONG(120, 120));
    expect(test_input_command_exec_count(win, CMD_NEXT) == next_before + 1,
           "the forward button over the pane did not navigate");

    free(here);
    test_frame_free(f);
}

/* -------------------------------------------------------------- T11.23 */

/* Bytes that are not valid UTF-8 make the whole file CP1252: the é and ÿ of
 * 0xE9 and 0xFF come through as code points, and the pane holds them. */
static void t11_23_invalid_utf8_falls_back_to_cp1252(void)
{
    require_fixture_mixed_utf8_txt();
    static const char* expected = "cafÃ© éÿ\n";
    expect_document(open_text("mixed_utf8.txt"), "mixed_utf8.txt",
                    expected, strlen(expected));
}

/* -------------------------------------------------------------- T11.31 */

/* Panes are independent objects: two of them live at once, each with its own
 * window, its own document, its own place on screen and its own notifications. */
static void t11_31_two_panes_coexist(Window* win)
{
    HWND main = window_handle(win);

    TextView a, b;
    bool a_ok = textview_init(&a, win);
    bool b_ok = textview_init(&b, win);
    expect(a_ok && b_ok, "a second pane could not be made: %s", util_last_error());
    if (!a_ok || !b_ok) { textview_fini(&a); textview_fini(&b); return; }

    HWND ha = test_textview_handle(&a), hb = test_textview_handle(&b);
    expect(ha != NULL && hb != NULL && ha != hb, "the two panes share one window");
    expect(test_textview_instance_count() == 2, "%d panes are alive with two initialized",
           test_textview_instance_count());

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
    gle_warnif(!app_ClientToScreen(test_app(), main, &origin));
    RECT ra, rb;
    gle_warnif(!app_GetWindowRect(test_app(), ha, &ra));
    gle_warnif(!app_GetWindowRect(test_app(), hb, &rb));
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

    int pan_before = test_input_command_exec_count(win, CMD_PAN_RIGHT);
    expect(!textview_handle_notify(&a, (LPARAM)&n), "pane A answered pane B's key");
    expect(test_input_command_exec_count(win, CMD_PAN_RIGHT) == pan_before,
           "pane A ran a key its own window never sent");
    expect(textview_handle_notify(&b, (LPARAM)&n), "pane B did not answer its own key");
    expect(test_input_command_exec_count(win, CMD_PAN_RIGHT) == pan_before + 1,
           "pane B's key never reached the application");

    textview_fini(&a);
    expect(test_textview_is_showing(&b), "finishing one pane took the other off screen");
    expect(test_textview_line_count(&b) == 2, "the surviving pane lost its document");
    expect(test_textview_instance_count() == 1, "%d panes are alive after one was finished",
           test_textview_instance_count());

    textview_fini(&b);
    expect(test_textview_instance_count() == 0, "%d panes are still alive",
           test_textview_instance_count());
}

/* -------------------------------------------------------------- T11.32 */

/* Scintilla's window class is registered with the first pane and unregistered
 * with the last one: it exists exactly while a pane does. */
static bool scintilla_class_registered(HWND parent)
{
    HWND w = app_CreateWindowExW(test_app(), 0, L"Scintilla", L"", WS_CHILD, 0, 0, 1, 1,
                             parent, NULL, NULL, NULL);
    if (!w) return false;
    gle_warnif(!app_DestroyWindow(test_app(), w));
    return true;
}

static void t11_32_the_class_follows_the_panes(Window* win)
{
    HWND main = window_handle(win);
    TextDoc doc; doc.data = (char*)"one\ntwo\n"; doc.len = strlen(doc.data);

    expect(test_textview_instance_count() == 0, "%d panes are alive before one is made",
           test_textview_instance_count());
    expect(!scintilla_class_registered(main), "the class is registered with no pane alive");

    TextView tv;
    bool opened = textview_init(&tv, win);
    expect(opened, "the first pane could not be made: %s", util_last_error());
    if (!opened) return;
    expect(test_textview_instance_count() == 1, "%d panes are alive after one is made",
           test_textview_instance_count());
    expect(textview_set_text(&tv, &doc), "the pane could not hold its document: %s",
           util_last_error());
    expect(test_textview_line_count(&tv) == 3, "the pane counts %d lines",
           test_textview_line_count(&tv));

    TextView other;
    expect(textview_init(&other, win), "a second pane could not be made: %s",
           util_last_error());
    expect(test_textview_instance_count() == 2, "%d panes are alive with two made",
           test_textview_instance_count());
    textview_fini(&other);
    expect(test_textview_instance_count() == 1, "%d panes are alive with one left",
           test_textview_instance_count());
    expect(scintilla_class_registered(main), "the class went away while a pane was alive");

    textview_fini(&tv);
    expect(test_textview_instance_count() == 0, "%d panes are alive after the last one died",
           test_textview_instance_count());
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

const Test phase11_tests[] = {
    REAL_INTEGRATION_TEST("T11.1",  "pane shown for a text media",          t11_1_pane_shown),
    REAL_INTEGRATION_TEST("T11.2",  "pane covers the display area",           t11_2_pane_covers_the_display_area),
    UNIT_TEST("T11.3",  "LF, CRLF and CR normalized",           t11_3_line_endings),
    UNIT_TEST("T11.4",  "six encodings, one document",          t11_4_encodings),
    REAL_INTEGRATION_TEST("T11.5",  "a focused pane owns the keystrokes",   t11_5_focus_owns_the_keys),
    REAL_INTEGRATION_TEST("T11.6",  "pane hidden when the media changes",   t11_6_leaving_and_returning),
    REAL_INTEGRATION_TEST("T11.7",  "navigating across a text item",        t11_7_navigation_over_text),
    INTEGRATION_TEST("T11.8",  "a .txt that is not text",              t11_8_txt_that_is_not_text),
    REAL_INTEGRATION_TEST("T11.9",  "empty text and a resize",              t11_9_empty_text_and_resize),
    UNIT_TEST("T11.10", "NUL bytes stay in the document",       t11_10_documents_with_nul_bytes),
    REAL_INTEGRATION_TEST("T11.11", "keys the pane does not consume",       t11_11_keys_the_pane_does_not_consume),
    REAL_INTEGRATION_TEST("T11.12", "mouse buttons over the pane",          t11_12_x_buttons_on_the_pane),
    UNIT_TEST("T11.23", "invalid UTF-8 is read as CP1252",      t11_23_invalid_utf8_falls_back_to_cp1252),
    REAL_SOLO_INTEGRATION_TEST("T11.31", "two panes live side by side",          t11_31_two_panes_coexist),
    REAL_SOLO_INTEGRATION_TEST("T11.32", "the class follows the live panes",     t11_32_the_class_follows_the_panes),
    TEST_TABLE_END
};
