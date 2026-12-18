#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "fixtures_video.h"
#include "test_phase16.h"
#include "test_phase16_helpers.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../config.h"
#include "../vieworder.h"
#include "../loaderthread.h"
#include "../split.h"
#include "../transform.h"
#include "../textview.h"
#include "../video.h"
#include "../util.h"

#include <stdio.h>
#include <string.h>

/* --------------------------------------------------------------------------
    Phase 16b: what a cached object does when the cursor lands on it.

    A slot holds a Media that decoded without ever being painted. Stepping onto
    it must put it on screen at once: its own view (default zoom, no pan), its
    pane for a text side, its decoder for a video - and nothing from the unit it
    replaced.

    `counts(a, b, c)` is preload-prev-count / preload-next-count / preload-threads.
    -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T16.31 */

/* A step onto a decoded neighbour is a repaint of its own: the navigation
   composites and publishes the scene it put on the pipeline, and the screen
   carries both the media and the background around it. */
static void t16_31_navigation_paints_the_cached_item(Window* win)
{
    const Config* cfg = window_config(win);
    counts(0, 1, 2);
    char* a = still("p16_paint_a.png", 301);
    char* b = still("p16_paint_b.png", 302);
    const char* order[2] = { a, b };

    expect(show_order(win, order, 2, a), "the first unit never came up");
    Media* ahead = test_split_cached_side(un(win), 1);
    expect(ahead != NULL, "the neighbour is not cached");

    int composites = test_render_composite_count(rd(win));
    int commits    = test_render_commit_count(rd(win));

    render_go_next(rd(win));

    expect(test_render_composite_count(rd(win)) > composites,
           "the step onto a decoded neighbour composed nothing");
    expect(test_render_commit_count(rd(win)) > commits, "the scene the step composed was never published");
    expect(!test_render_pending(rd(win)), "the scene the step composed is still staged");
    expect(render_media(rd(win)) == ahead, "the shown media is not the adopted object");

    Frame* f = test_frame_capture(win, rd(win));
    expect(f != NULL, "the screen could not be captured: %s", util_last_error());

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    test_media_display_rect(render_media(rd(win)), &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0, "the shown media covers no area");

    int er = 0, eg = 0, eb = 0, ea = 0;
    fixture_expected_pixel(302, 0, 0, &er, &eg, &eb, &ea);
    expect_region_is(f, x0, y0, x0, y0, er, eg, eb, 255, "the corner of the neighbour's pixels");

    if (x0 > 0)
        expect_region_is(f, 0, 0, x0 - 1, y1, cfg->display_bg[0], cfg->display_bg[1], cfg->display_bg[2], 255,
                         "the display background beside the media");

    test_frame_free(f);
    free(a); free(b);
}

/* -------------------------------------------------------------- T16.32 */

/* The description side of a unit can come out of the cache: the document its
   decode held becomes a pane as the navigation puts it on screen. */
static void t16_32_cached_text_side_gets_its_pane(Window* win)
{
    counts(2, 0, 2);
    test_write_png("p16_pair.png", 16, 16, 311);
    test_write_txt("p16_pair.txt", "the cached description");
    char* image = test_private_path("p16_pair.png");
    char* text  = test_private_path("p16_pair.txt");
    char* start = still("p16_start.png", 312);
    const char* order[3] = { text, image, start };

    expect(show_order(win, order, 3, start), "the first unit never came up");
    Media* cached_image = test_split_cached_side(un(win), -1);
    Media* cached_text  = test_split_cached_side(un(win), -2);
    expect(cached_image != NULL, "the media entry is not cached behind the cursor");
    expect(cached_text != NULL, "the description entry is not cached behind the cursor");

    /* Both decodes are at their end and harvested: the document sits in the
       cached item, with no pane around it. */
    render_poll(rd(win));
    expect(test_media_text_length(cached_text) > 0, "the cached description holds no document");
    expect(textview_handle(media_textview(cached_text)) == NULL, "the cached text opened a pane");

    render_go_prev(rd(win));

    TextView* pane = render_textview(rd(win));
    expect(pane != NULL, "the shown unit has no description pane");
    if (pane) {
        TextDoc doc = test_textview_text(pane);
        expect(doc.data != NULL && strstr(doc.data, "the cached description") != NULL,
               "the pane holds %zu bytes of nothing useful", doc.len);
        free(doc.data);
    }
    expect(split_side_b(un(win)) == cached_text, "the description side is not the cached object");
    expect(split_side_a(un(win)) == cached_image, "the media side is not the cached object");

    free(image); free(text); free(start);
}

/* -------------------------------------------------------------- T16.33 */

/* Stepping onto a cached video wakes its decoder: frames arrive right after the
   step, with no reload. */
static void t16_33_cached_video_plays_after_the_step(Window* win)
{
    require_fixture_video_av_mkv();
    counts(0, 1, 2);
    char* image = still("p16_vid_a.png", 321);
    char* video = fixture_path("video_av.mkv");
    const char* order[2] = { image, video };

    expect(show_order(win, order, 2, image), "the first unit never came up");
    Media* cached = test_split_cached_side(un(win), 1);
    expect(cached != NULL, "the video is not cached");

    render_go_next(rd(win));
    Media* shown = split_side_a(un(win));
    expect(shown == cached, "the step built a new object instead of adopting the cached video");

    Video* v = media_video(shown);
    expect(v != NULL, "the shown video has no decoder");
    expect(test_video_wait_frames(v, 1, 2000), "the adopted video decoded no frame");
    expect(media_harvest_frame(shown), "the adopted video produced no frame for the screen");

    free(image); free(video);
}

/* -------------------------------------------------------------- T16.34 */

/* Stepping back to the object that just left the screen: it comes out of the
   prev slot already decoded, and the pane around it is painted again - the
   media of the unit it left does not survive behind it. */
static void t16_34_rotation_back_repaints_the_whole_pane(Window* win)
{
    require_fixture_media1200x600_ppm();
    const Config* cfg = window_config(win);
    counts(1, 1, 2);
    char* little = still("p16_back_little.png", 331);
    char* big    = fixture_path("media1200x600.ppm");
    const char* order[2] = { little, big };

    expect(show_order(win, order, 2, little), "the first unit never came up");
    Media* held = split_side_a(un(win));

    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the wide media never came up");
    expect(test_split_cached_side(un(win), -1) == held, "the leaving object is not in the prev slot");

    render_go_prev(rd(win));
    expect(split_side_a(un(win)) == held, "stepping back built a new object");

    Frame* f = test_frame_capture(win, rd(win));
    expect(f != NULL, "the screen could not be captured: %s", util_last_error());

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    test_media_display_rect(render_media(rd(win)), &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0, "the shown media covers no area");

    int er = 0, eg = 0, eb = 0, ea = 0;
    fixture_expected_pixel(331, 0, 0, &er, &eg, &eb, &ea);
    expect_region_is(f, x0, y0, x0, y0, er, eg, eb, 255, "the corner of the media's pixels");

    if (x0 > 0)
        expect_region_is(f, 0, 0, x0 - 1, y1, cfg->display_bg[0], cfg->display_bg[1], cfg->display_bg[2], 255,
                         "the background beside the media after the rotation");

    test_frame_free(f);
    free(little); free(big);
}

/* -------------------------------------------------------------- T16.35 */

/* A picture that leaves the screen for the slot its entry sits in is not
   cancelled: its decode runs to the end while it sits there, and stepping back
   onto it shows the whole media, never the thumbnail it had reached. */
static void t16_35_cached_picture_keeps_decoding(Window* win)
{
    require_fixture_exif_preview_jpg();
    counts(1, 1, 2);
    char* away = still("p16_away.png", 351);
    char* big  = fixture_path("exif_preview.jpg");   /* 1200x900, 32x32 preview */
    const char* order[2] = { away, big };

    expect(show_order(win, order, 2, big), "the first unit never came up");
    Media* held = split_side_a(un(win));

    render_go_prev(rd(win));
    expect(test_render_wait_idle(rd(win), 4000), "the neighbour never came up");
    expect(test_split_cached_side(un(win), 1) == held, "the leaving picture is not in its slot");

    expect(test_media_wait_loaded(held, 8000), "the decode of the cached picture never ended");
    expect(loader_status(media_loader(held)) == LOADER_LOADED,
           "the cached picture's decode was stopped: %s", media_error_text(held));

    int w = 0, h = 0;
    test_media_image_size(held, &w, &h);
    expect(w == 1200 && h == 900, "the cached picture holds %dx%d, the file is 1200x900", w, h);

    render_go_next(rd(win));
    expect(split_side_a(un(win)) == held, "stepping back built a new object");
    expect(!test_media_displayed_is_preview(render_media(rd(win))), "the screen still shows the thumbnail");

    free(away); free(big);
}

/* -------------------------------------------------------------- T16.36 */

/* A video that goes into a slot keeps its decoder: after the round trip it still
   produces frames and audio. */
static void t16_36_cached_video_survives_a_round_trip(Window* win)
{
    require_fixture_video_av_mkv();
    counts(1, 1, 2);
    char* away  = still("p16_away.png", 361);
    char* video = fixture_path("video_av.mkv");
    const char* order[2] = { away, video };

    expect(show_order(win, order, 2, video), "the video never came up");
    Media* shown = split_side_a(un(win));
    Video* first = media_video(shown);
    expect(first != NULL, "the shown video has no decoder");
    expect(test_video_wait_frames(first, 1, 2000), "the video decoded no frame before the step away");
    /* The frame reaches the pane: the item is on screen, so it is held by the slot. */
    render_poll(rd(win));
    expect(media_item_present(shown), "the shown video has nothing on screen");
    ui_invalidate(rd(win));

    render_go_prev(rd(win));
    expect(test_render_wait_idle(rd(win), 4000), "the neighbour never came up");
    Media* held = test_split_cached_side(un(win), 1);
    expect(held != NULL, "the leaving video is not in its slot");
    expect(loader_status(media_loader(held)) != LOADER_FAILED,
           "the step away stopped the video: %s", media_error_text(held));

    render_go_next(rd(win));
    expect(split_side_a(un(win)) == held, "stepping back built a new object");

    Video* back = media_video(held);
    expect(back == first, "the adopted video does not keep the decoder it had");
    expect(test_video_wait_frames(back, 3, 4000), "the video produced no frames after the round trip");
    render_poll(rd(win));
    expect(media_item_present(held), "the round trip put no frame on the screen");
    if (video_has_audio(back))
        expect(test_video_decoded_ms(back) > 0, "the audio stream was not read after the round trip");

    free(away); free(video);
}

/* -------------------------------------------------------------- T16.37 */

/* The view belongs to the media it was built for: a neighbour the cursor lands
   on starts at its own default zoom, not at the zoom of the item left behind. */
static void t16_37_navigation_resets_zoom_and_pan(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    char* first  = still("p16_zoom_first.png", 371);
    char* second = still("p16_zoom_second.png", 372);
    const char* order[2] = { first, second };

    expect(show_order(win, order, 2, first), "the first unit never came up");
    expect(test_split_cached_side(un(win), 1) != NULL, "the neighbour is not cached");

    /* The media has been painted: its view knows its own size. */
    expect(test_media_wait_loaded(split_side_a(un(win)), 2000), "the first item never decoded");
    ui_invalidate(rd(win));

    int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    test_media_display_rect(render_media(rd(win)), &bx0, &by0, &bx1, &by1);
    int base_zoom = transform_zoom_percent(media_view(split_side_a(un(win))));

    Transform* left = media_view(split_side_a(un(win)));
    transform_zoom_ratio(left, 3, 1);
    transform_pan(left, 14, 9);

    render_go_next(rd(win));
    Media* shown = split_side_a(un(win));
    Transform* view = media_view(shown);

    expect(transform_zoom_percent(view) == base_zoom,
           "the neighbour starts at %d%% instead of the default %d%%",
           transform_zoom_percent(view), base_zoom);
    expect(transform_mode(view) == config_default_zoom(cfg, media_kind(shown), media_is_animated(shown)),
           "the neighbour starts with the zoom rule of the item left behind");

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    test_media_display_rect(render_media(rd(win)), &x0, &y0, &x1, &y1);
    expect(x0 == bx0 && y0 == by0 && x1 == bx1 && y1 == by1,
          "the neighbour is placed at (%d,%d)-(%d,%d), the default is (%d,%d)-(%d,%d)",
          x0, y0, x1, y1, bx0, by0, bx1, by1);

    free(first); free(second);
}

/* -------------------------------------------------------------- T16.38 */

/* The description side of a unit is shown whatever way it got there: built
   fresh, adopted out of a slot, or rotated back to. */
static void t16_38_description_side_loads_every_way(Window* win)
{
    counts(2, 1, 2);
    char* image = still("p16_pair.png", 381);
    test_write_txt("p16_pair.txt", "the first line\nthe second line\n");
    char* text  = test_private_path("p16_pair.txt");
    char* other = still("p16_other.png", 382);
    const char* order[3] = { image, text, other };

    expect(show_order(win, order, 3, other), "the first unit never came up");

    render_go_prev(rd(win));
    expect(settle_unit(win, 2000), "the unit never came up");

    TextView* pane = render_textview(rd(win));
    expect(pane != NULL, "the unit has no description pane");
    if (pane) {
        TextDoc doc = test_textview_text(pane);
        expect(doc.data != NULL && doc.len > 0, "the pane holds %zu bytes of nothing", doc.len);
        free(doc.data);
    }

    /* Away and back: the description side comes out of a slot. */
    render_go_next(rd(win));
    expect(settle_unit(win, 2000), "the neighbour never came up");
    render_go_prev(rd(win));
    expect(settle_unit(win, 2000), "the unit never came back up");

    pane = render_textview(rd(win));
    expect(pane != NULL, "the description pane vanished on the way back");
    if (pane) {
        TextDoc doc = test_textview_text(pane);
        expect(doc.data != NULL && doc.len > 0,
               "the pane holds %zu bytes of nothing after the round trip", doc.len);
        free(doc.data);
    }

    free(image); free(text); free(other);
}

/* -------------------------------------------------------------- T16.39 */

/* Stepping from a text item onto a unit whose media side is still decoding: the
    description the cursor left behind does not take over the media pane. */
static void t16_39_text_behind_the_cursor_stays_in_its_pane(Window* win)
{
    require_fixture_notes_txt();
    counts(1, 0, 2);
    char* prose  = fixture_path("notes.txt");
    char* image  = still("p16_pair.png", 391);
    test_write_txt("p16_pair.txt", "the description of the picture\n");
    char* desc   = test_private_path("p16_pair.txt");
    const char* order[3] = { prose, image, desc };

    expect(show_order(win, order, 3, prose), "the first unit never came up");

    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the unit never came up");
    render_poll(rd(win));
    ui_invalidate(rd(win));

    Media* side_a = split_side_a(un(win));
    Media* side_b = split_side_b(un(win));
    expect(side_a != NULL, "the unit has no media side");
    expect(media_kind(side_a) != KIND_TEXT, "the media side is a text item");
    expect(side_b != NULL && media_kind(side_b) == KIND_TEXT, "the unit has no description side");

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    test_media_display_rect(render_media(rd(win)), &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0, "the media pane holds no picture");

    Frame* f = test_frame_capture(win, rd(win));
    expect(f != NULL, "the screen could not be captured: %s", util_last_error());
    int er = 0, eg = 0, eb = 0, ea = 0;
    fixture_expected_pixel(391, 0, 0, &er, &eg, &eb, &ea);
    expect_region_is(f, x0, y0, x0, y0, er, eg, eb, ea, "the corner of the media's pixels");
    test_frame_free(f);

    TextView* pane = render_textview(rd(win));
    expect(pane != NULL, "the unit has no description pane");
    if (pane) {
        TextDoc doc = test_textview_text(pane);
        expect(doc.data != NULL && strstr(doc.data, "the description of the picture") != NULL,
               "the pane holds %zu bytes of the wrong document", doc.len);
        free(doc.data);
    }

    free(prose); free(image); free(desc);
}

/* -------------------------------------------------------------- T16.40 */

/* An item that sat in a slot with a zoom and a pan of its own starts clean when
   the cursor steps back onto it. */
static void t16_40_cached_item_starts_clean(Window* win)
{
    counts(2, 2, 2);
    char* a = still("p16_1.png", 61);
    char* b = still("p16_2.png", 62);
    const char* order[2] = { a, b };

    expect(show_order(win, order, 2, a), "the first unit never came up");
    ui_invalidate(rd(win));
    int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    test_media_display_rect(render_media(rd(win)), &bx0, &by0, &bx1, &by1);
    int base = transform_zoom_percent(media_view(split_side_a(un(win))));

    Transform* view = media_view(split_side_a(un(win)));
    transform_zoom_ratio(view, 3, 1);
    transform_pan(view, 21, 13);
    ui_invalidate(rd(win));
    int zx0 = 0, zy0 = 0, zx1 = 0, zy1 = 0;
    test_media_display_rect(render_media(rd(win)), &zx0, &zy0, &zx1, &zy1);
    expect(zx1 - zx0 > bx1 - bx0, "the zoom did not reach the screen");

    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the neighbour never came up");
    render_go_prev(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the first unit never came back");

    Media* back = split_side_a(un(win));
    expect(transform_zoom_percent(media_view(back)) == base,
           "the cached item came back at %d%% instead of %d%%",
           transform_zoom_percent(media_view(back)), base);

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    ui_invalidate(rd(win));
    test_media_display_rect(render_media(rd(win)), &x0, &y0, &x1, &y1);
    expect(x0 == bx0 && y0 == by0 && x1 == bx1 && y1 == by1,
          "the cached item came back at (%d,%d)-(%d,%d), the default is (%d,%d)-(%d,%d)",
          x0, y0, x1, y1, bx0, by0, bx1, by1);

    free(a); free(b);
}

/* -------------------------------------------------------------- T16.42 */

/* Sliding the cursor forward keeps the objects inside the prev window: the entry
   the cache held two slots behind the new cursor is the object it already had,
   not a decode started again. */
static void t16_42_forward_shift_keeps_the_deeper_slot(Window* win)
{
    counts(2, 0, 4);
    char* a = still("p16_42_a.png", 642);
    char* b = still("p16_42_b.png", 643);
    char* c = still("p16_42_c.png", 644);
    const char* order[3] = { a, b, c };

    expect(show_order(win, order, 3, a), "the first unit never came up");
    Media* first = split_side_a(un(win));

    expect(render_step(rd(win), +1) != NULL, "the first step went nowhere");
    expect(settle_unit(win, 2000), "the first neighbour never came up");
    expect(render_step(rd(win), +1) != NULL, "the second step went nowhere");
    expect(settle_unit(win, 2000), "the second neighbour never came up");

    expect(test_split_cached_side(un(win), -2) == first,
           "the entry two slots behind the cursor was decoded again");

    expect(render_step(rd(win), -1) != NULL, "the cursor did not come back to the middle entry");
    expect(settle_unit(win, 2000), "the middle entry did not come back up");
    expect(render_step(rd(win), -1) != NULL, "the cursor did not come back to the first entry");
    expect(settle_unit(win, 2000), "the first entry did not come back up");
    expect(split_side_a(un(win)) == first, "stepping back to it built a new object");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T16.43 */

/* Sliding the cursor back keeps the entries behind it cached: the second step
    left lands on the object the cache already held, with no decode started for
    it on the way. */
static void t16_43_backward_shift_keeps_the_behind_window(Window* win)
{
    counts(2, 2, 4);
    char* a = still("p16_43_a.png", 651);
    char* b = still("p16_43_b.png", 652);
    char* c = still("p16_43_c.png", 653);
    char* d = still("p16_43_d.png", 654);
    char* e = still("p16_43_e.png", 655);
    const char* order[5] = { a, b, c, d, e };

    expect(show_order(win, order, 5, c), "the first unit never came up");
    Media* behind = test_split_cached_side(un(win), -2);
    expect(behind != NULL, "the entry two slots behind the cursor is not cached");

    expect(render_step(rd(win), -1) != NULL, "the first step went nowhere");
    expect(settle_unit(win, 2000), "the first neighbour never came up");
    expect(render_step(rd(win), -1) != NULL, "the second step went nowhere");
    expect(settle_unit(win, 2000), "the second neighbour never came up");
    expect(split_side_a(un(win)) == behind, "stepping onto it decoded it again");

    free(a); free(b); free(c); free(d); free(e);
}

/* -------------------------------------------------------------- T16.44 */

/* The same shift the other way: with two entries ahead of the cursor cached, two
   steps forward land on objects the cache already held. */
static void t16_44_forward_shift_keeps_the_ahead_window(Window* win)
{
    counts(0, 2, 4);
    char* a = still("p16_44_a.png", 661);
    char* b = still("p16_44_b.png", 662);
    char* c = still("p16_44_c.png", 663);
    char* d = still("p16_44_d.png", 664);
    char* e = still("p16_44_e.png", 665);
    const char* order[5] = { a, b, c, d, e };

    expect(show_order(win, order, 5, b), "the first unit never came up");
    Media* ahead = test_split_cached_side(un(win), 2);
    expect(ahead != NULL, "the entry two slots ahead of the cursor is not cached");

    expect(render_step(rd(win), +1) != NULL, "the first step went nowhere");
    expect(settle_unit(win, 2000), "the first neighbour never came up");
    expect(render_step(rd(win), +1) != NULL, "the second step went nowhere");
    expect(settle_unit(win, 2000), "the second neighbour never came up");
    expect(split_side_a(un(win)) == ahead, "stepping onto it decoded it again");

    free(a); free(b); free(c); free(d); free(e);
}

/* ---------------------------------------------------------------- the table */

const Test phase16_cache_tests[] = {
    INTEGRATION_TEST("T16.31", "the step onto a cached item paints it",                t16_31_navigation_paints_the_cached_item),
    INTEGRATION_TEST("T16.32", "a cached description side gets its pane",              t16_32_cached_text_side_gets_its_pane),
    INTEGRATION_TEST("T16.33", "a cached video plays after the step",                  t16_33_cached_video_plays_after_the_step),
    INTEGRATION_TEST("T16.34", "stepping back repaints the pane",                      t16_34_rotation_back_repaints_the_whole_pane),
    INTEGRATION_TEST("T16.35", "a cached picture keeps decoding to full size",         t16_35_cached_picture_keeps_decoding),
    INTEGRATION_TEST("T16.36", "a cached video plays after a round trip",              t16_36_cached_video_survives_a_round_trip),
    INTEGRATION_TEST("T16.37", "navigation resets zoom and pan",                       t16_37_navigation_resets_zoom_and_pan),
    INTEGRATION_TEST("T16.38", "the description side loads every way",                 t16_38_description_side_loads_every_way),
    INTEGRATION_TEST("T16.39", "a cached description does not fill the media pane",    t16_39_text_behind_the_cursor_stays_in_its_pane),
    INTEGRATION_TEST("T16.40", "a cached item comes back at its default zoom",         t16_40_cached_item_starts_clean),
    INTEGRATION_TEST("T16.42", "a forward shift keeps the deeper prev slot",           t16_42_forward_shift_keeps_the_deeper_slot),
    INTEGRATION_TEST("T16.43", "a backward shift keeps the entries behind the cursor", t16_43_backward_shift_keeps_the_behind_window),
    INTEGRATION_TEST("T16.44", "a forward shift keeps the entries ahead of it",        t16_44_forward_shift_keeps_the_ahead_window),
    TEST_TABLE_END
};
