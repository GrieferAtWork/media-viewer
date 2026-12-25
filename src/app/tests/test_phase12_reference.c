#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase12_watchreload.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../split.h"
#include "../vieworder.h"
#include "../loaderthread.h"
#include "../textview.h"
#include "../anim.h"
#include "../input.h"
#include "../icons.h"
#include "../ui_menu.h"
#include "../reference.h"
#include "../video.h"
#include "../dynlib/ffmpeg.h"
#include "../util.h"
#include "../stubs.h"

#include <stdio.h>
#include <string.h>

/* --------------------------------------------------------------------------
   Phase 12b: "Copy reference".

   The clipboard gets the file's absolute path in double quotes plus where the
   view sits inside it: the frame time for animated media, the playback position
   for a video, the selection or the caret line for text. A split-screen unit
   reports both of its files.

   "text_lf.txt" is "one\ntwo\nthree\n": line 1 spans positions 0..3, line 2
   4..7 and line 3 8..13, so a position fixes a line and a column exactly.
   -------------------------------------------------------------------------- */

/* The absolute path of a fixture in quotes: the reference of a file with no
   position inside it. Heap string; the caller frees it. */
static char* quoted_fixture(const char* name)
{
    char* path = fixture_path(name);
    char* abs  = heap_absolute_path(path);
    char* out  = heap_format("\"%s\"", abs);
    free(path);
    free(abs);
    return out;
}

/* The quoted path of a fixture with the position appended. */
static char* reference_of(const char* name, const char* position)
{
    char* base = quoted_fixture(name);
    char* out  = heap_format("%s%s", base, position ? position : "");
    free(base);
    return out;
}

static void expect_clipboard(const char* want)
{
    const char* got = test_last_clipboard();
    expect(got && strcmp(got, want) == 0,
           "the clipboard holds \"%s\", expected \"%s\"",
           got ? got : "(nothing)", want);
}

static void copy_reference(Window* win)
{
    test_press(win, CMD_COPY_REFERENCE, 1);
}

static int menu_index_of(Window* win, Command cmd)
{
    UIMenu* m = window_menu(win);
    int n = test_ui_menu_item_count(m);
    for (int i = 0; i < n; ++i)
        if (test_ui_menu_item_command(m, i) == cmd) return i;
    return -1;
}

/* Let the pump deliver the frame anim_seek asked for. */
static void settle(Anim* anim)
{
    test_anim_wait_quiet(anim, 1000);
}

/* --------------------------------------------------------------- T12.10 */

/* A still image carries no position: the quoted path is the whole reference. */
static void t12_10_still_image(Window* win)
{
    require_fixture_seed64_png();
    Frame* f = test_scene(win, "seed64.png", 400, 300);

    copy_reference(win);
    char* want = reference_of("seed64.png", NULL);
    expect_clipboard(want);
    free(want);

    test_frame_free(f);
}

/* --------------------------------------------------------------- T12.11 */

/* Animated media: the frame on screen, in seconds under a minute and as
   minutes plus seconds beyond it. slow75.gif holds one frame per second. */
static void t12_11_animation_frame(Window* win)
{
    require_fixture_slow75_gif();
    Frame* f = test_scene(win, "slow75.gif", 400, 300);
    Media* item = render_media(window_render(win));
    Anim*  anim = media_anim(item);
    expect(anim != NULL, "slow75.gif has no playback object");
    if (!anim) { test_frame_free(f); return; }

    anim_set_playing(anim, false);

    for (int frame = 0; frame < 60; frame += 20) {
        anim_seek(anim, frame);
        settle(anim);
        ui_invalidate(window_render(win));

        char position[16];
        snprintf(position, sizeof(position), ":%ds", frame);
        char* want = reference_of("slow75.gif", position);
        copy_reference(win);
        expect_clipboard(want);
        free(want);
    }

    anim_seek(anim, 70);
    settle(anim);
    ui_invalidate(window_render(win));

    char* want = reference_of("slow75.gif", ":1m10s");
    copy_reference(win);
    expect_clipboard(want);
    free(want);

    /* A paused animation on frame 0 still reports 0s. */
    anim_seek(anim, 0);
    settle(anim);
    ui_invalidate(window_render(win));
    want = reference_of("slow75.gif", ":0s");
    copy_reference(win);
    expect_clipboard(want);
    free(want);

    test_frame_free(f);
}

/* --------------------------------------------------------------- T12.12 */

/* Text: the caret line while the pane is focused, the bare name when it is not. */
static void t12_12_text_caret_line(Window* win)
{
    require_fixture_text_lf_txt();
    Frame* f = test_scene(win, "text_lf.txt", 600, 400);
    TextView* pane = render_textview(window_render(win));
    expect(pane != NULL, "the text item has no pane");
    if (!pane) { test_frame_free(f); return; }

    copy_reference(win);
    char* bare = reference_of("text_lf.txt", NULL);
    expect_clipboard(bare);

    test_textview_focus(pane);
    /* A freshly loaded document leaves the caret at the end of the text: the
       empty line after the last newline. */
    expect(textview_caret_line(pane) == 4, "the caret of a fresh document is on line %d",
           textview_caret_line(pane));

    test_textview_set_caret(pane, 4);          /* the 't' of "two": line 2, column 1 */
    expect(textview_caret_line(pane) == 2, "the caret moved to line %d", textview_caret_line(pane));
    copy_reference(win);
    char* want = reference_of("text_lf.txt", ":2");
    expect_clipboard(want);
    free(want);

    test_textview_clear_focus(pane);
    expect(textview_caret_line(pane) == 0, "a pane without focus reports caret line %d",
           textview_caret_line(pane));
    copy_reference(win);
    expect_clipboard(bare);

    free(bare);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T12.13 */

/* A selection: the two ends as 1-based line/column pairs, earlier end first. */
static void t12_13_text_selection(Window* win)
{
    require_fixture_text_lf_txt();
    Frame* f = test_scene(win, "text_lf.txt", 600, 400);
    TextView* pane = render_textview(window_render(win));
    expect(pane != NULL, "the text item has no pane");
    if (!pane) { test_frame_free(f); return; }

    int l1, c1, l2, c2;
    expect(!textview_selection_range(pane, &l1, &c1, &l2, &c2),
           "an empty selection reports the range %d:%d-%d:%d", l1, c1, l2, c2);

    test_textview_select(pane, 2, 9);          /* "e\ntwo\n" -> line 1 col 3 to line 3 col 2 */
    expect(textview_selection_range(pane, &l1, &c1, &l2, &c2), "the selection was not seen");
    expect(l1 == 1 && c1 == 3 && l2 == 3 && c2 == 2,
           "the selection reads %d:%d-%d:%d, expected 1:3-3:2", l1, c1, l2, c2);

    /* The selection reaches the clipboard whichever end the caret is on. */
    copy_reference(win);
    char* want = reference_of("text_lf.txt", ":1:3-3:2");
    expect_clipboard(want);

    test_textview_select(pane, 9, 2);
    copy_reference(win);
    expect_clipboard(want);

    /* A selection outranks the caret: the pane is focused and the caret sits at
       the selection's end. */
    test_textview_focus(pane);
    copy_reference(win);
    expect_clipboard(want);
    free(want);

    test_frame_free(f);
}

/* --------------------------------------------------------------- T12.14 */

/* A split-screen unit: "<media>, <text>". */
static void t12_14_media_pair(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    Frame* f = test_scene(win, "pair.png", 700, 400);

    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");
    const char* order[2] = { media, text };

    vo_seed(window_view_order(win), order, 2, media);
    render_show(window_render(win), media);
    test_render_wait_idle(window_render(win), 2000);
    ui_invalidate(window_render(win));

    expect(split_active(render_split(window_render(win))), "the unit is not shown side by side");

    TextView* pane = render_textview(window_render(win));
    expect(pane != NULL, "the unit has no text pane");

    char* media_ref = quoted_fixture("pair.png");
    char* text_ref  = reference_of("pair.txt", ":2:1-2:7");
    char* want = heap_format("%s, %s", media_ref, text_ref);

    /* From the media entry: the media side first. */
    if (pane) test_textview_select(pane, 15, 21);      /* "the sec" -> line 2, columns 1..7 */
    copy_reference(win);
    expect_clipboard(want);

    /* From the text entry: still the media side first. */
    render_show(window_render(win), text);
    test_render_wait_idle(window_render(win), 2000);
    ui_invalidate(window_render(win));
    pane = render_textview(window_render(win));
    if (pane) test_textview_select(pane, 15, 21);

    copy_reference(win);
    expect_clipboard(want);

    free(want);
    free(media_ref);
    free(text_ref);
    free(media);
    free(text);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T12.15 */

/* The entry, its glyph and its key. */
static void t12_15_menu_and_key(Window* win)
{
    require_fixture_seed8_png();
    Frame* f = test_scene(win, "seed8.png", 400, 300);

    int at = menu_index_of(win, CMD_COPY_REFERENCE);
    expect(at >= 0, "the context menu has no \"Copy reference\" entry");
    if (at >= 0) {
        expect(strcmp(test_ui_menu_item_text(window_menu(win), at), "Copy reference") == 0,
               "the entry reads \"%s\"", test_ui_menu_item_text(window_menu(win), at));
        expect(test_ui_menu_invoke(window_menu(win), at), "the entry could not be invoked");

        char* want = reference_of("seed8.png", NULL);
        expect_clipboard(want);
        free(want);
    }

    /* Its glyph is its own, not the one "Copy filename" uses. */
    static unsigned char a[32 * 32], b[32 * 32];
    expect(test_icon_mask(CMD_COPY_REFERENCE, 32, a), "the command has no glyph");
    expect(test_icon_mask(CMD_COPY_FILENAME,  32, b), "\"Copy filename\" has no glyph");
    bool same = true;
    for (int i = 0; i < 32 * 32; ++i) if (a[i] != b[i]) { same = false; break; }
    expect(!same, "\"Copy reference\" is drawn with the \"Copy filename\" glyph");

    /* ctrl+shift+c runs it; ctrl+c still runs the plain copy. */
    int refs  = test_input_command_exec_count(win, CMD_COPY_REFERENCE);
    int names = test_input_command_exec_count(win, CMD_COPY_FILENAME);
    test_ui_send_key_combo(win, 'C', KEY_MOD_SHIFT);
    expect(test_input_command_exec_count(win, CMD_COPY_REFERENCE) == refs,
           "shift+c alone ran the reference command");
    test_ui_send_key_combo(win, 'C', KEY_MOD_CTRL | KEY_MOD_SHIFT);
    expect(test_input_command_exec_count(win, CMD_COPY_REFERENCE) == refs + 1,
           "ctrl+shift+c ran %d reference commands",
           test_input_command_exec_count(win, CMD_COPY_REFERENCE) - refs);
    expect(test_input_command_exec_count(win, CMD_COPY_FILENAME) == names,
           "ctrl+shift+c also ran the plain copy");

    test_frame_free(f);
}

/* --------------------------------------------------------------- T12.29 */

/* A video: its playback position, in seconds under a minute and as minutes plus
   seconds beyond it. A seek sets the position at once, so the reference needs no
   decoded picture. */
static void t12_29_video_position(Window* win)
{
    require_fixture_video_long_mkv();
    Frame* f = test_scene(win, "video_long.mkv", 400, 300);
    Media* item  = render_media(window_render(win));
    Video* video = media_video(item);
    expect(video != NULL, "video_long.mkv has no playback object");
    if (!video) { test_frame_free(f); return; }

    video_set_playing(video, false);

    static const int ms[4]        = { 0, 45000, 59999, 60000 };
    static const char* where[4]   = { ":0s", ":45s", ":59s", ":1m0s" };
    for (int i = 0; i < 4; ++i) {
        video_seek(video, ms[i]);
        expect(video_position_ms(video) == ms[i], "the seek to %d ms sits at %d ms",
               ms[i], video_position_ms(video));

        char* want = reference_of("video_long.mkv", where[i]);
        copy_reference(win);
        expect_clipboard(want);
        free(want);
    }

    /* Playback moves the position, and so does a step of one frame. */
    video_seek(video, 3000);
    video_set_playing(video, true);
    video_tick(video, 1200);
    char* want = reference_of("video_long.mkv", ":4s");
    copy_reference(win);
    expect_clipboard(want);
    free(want);

    test_frame_free(f);
}

/* --------------------------------------------------------------- T12.30 */

/* A video whose decoder gave up carries no position: the quoted path is the
   whole reference. Opening the cut-off MKV makes FFmpeg report the damage, so
   its messages are captured and compared instead of reaching the console. */
static void t12_30_video_without_picture(Window* win)
{
    require_fixture_broken_mkv();
    /* FFmpeg reads the 256-byte header in packets: two packets run past the end
       of the file and one header element is seen twice. */
    static const char* ffmpeg_says =
        "Truncating packet of size 13 to 7\n"
        "Duplicate element\n"
        "Truncating packet of size 74 to 38\n";

    test_ffmpeg_capture_logs(true);

    Frame* f = test_scene(win, "broken.mkv", 400, 300);
    Media* item  = render_media(window_render(win));
    Video* video = media_video(item);
    expect(video != NULL, "broken.mkv is not a video item");
    if (video) expect(video_failed(video), "broken.mkv decoded after all");

    char* log = test_ffmpeg_log_text();
    expect(strcmp(log, ffmpeg_says) == 0, "FFmpeg said \"%s\", not the truncation report", log);
    free(log);

    test_ffmpeg_capture_logs(false);

    copy_reference(win);
    char* want = reference_of("broken.mkv", NULL);
    expect_clipboard(want);
    free(want);

    test_frame_free(f);
}

const Test phase12_reference_tests[] = {
    INTEGRATION_TEST("T12.10", "a still image copies its quoted path",            t12_10_still_image),
    INTEGRATION_TEST("T12.11", "animated media carry the frame's time",           t12_11_animation_frame),
    REAL_INTEGRATION_TEST("T12.12", "text copies the caret line only while focused",   t12_12_text_caret_line),
    REAL_INTEGRATION_TEST("T12.13", "a text selection copies its line/column range",   t12_13_text_selection),
    REAL_INTEGRATION_TEST("T12.14", "a media pair copies \"<media>, <text>\"",         t12_14_media_pair),
    INTEGRATION_TEST("T12.15", "the menu entry, its glyph and ctrl+shift+c",      t12_15_menu_and_key),
    INTEGRATION_TEST("T12.29", "a video carries its playback position",           t12_29_video_position),
    INTEGRATION_TEST("T12.30", "a video that failed to decode carries no position", t12_30_video_without_picture),
    TEST_TABLE_END
};
