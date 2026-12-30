#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "fixtures_video.h"
#include "test_phase16_preload.h"
#include "test_phase16_helpers.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../media_overlay.h"
#include "../config.h"
#include "../vieworder.h"
#include "../loaderthread.h"
#include "../split.h"
#include "../transform.h"
#include "../textview.h"
#include "../video.h"
#include "../stubs.h"
#include "../ui_bar.h"
#include "../util.h"
#include "../watch.h"

#include <stdio.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * Phase 16: the preload cache.

 * The pipeline holds a Media object for the view-order entries around the
 * cursor. A cached object decodes without painting: no composite, no overlay,
 * no pane, no pump. The counts that decide how deep the cache is are pinned to
 * 0 by the harness, so every test here sets them itself.

 * `counts(a, b, c)` is preload-prev-count / preload-next-count / preload-threads.
 * -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T16.1 */

/* The slot ahead of the cursor holds the next entry, decoded, and is not on
 * screen: its loader is terminal, its item is not displayed. */
static void t16_1_next_slot_is_filled_and_decoded(Window* win)
{
    counts(0, 1, 2);
    char* a = still("p16_a.png", 1);
    char* b = still("p16_b.png", 2);
    char* c = still("p16_c.png", 3);
    const char* order[3] = { a, b, c };

    long long baseline = test_image_live_buffers();
    expect(show_order(win, order, 3, a), "the first unit never came up");

    Media* ahead = test_split_cached_side(un(win), 1);
    expect(ahead != NULL, "the slot ahead of the cursor is empty");
    expect(test_loader_status(media_loader(ahead)) == LOADER_LOADED,
           "the cached decode is %d, expected loaded", (int)test_loader_status(media_loader(ahead)));
    expect(!loader_displayed(media_loader(ahead)), "the cached item is marked displayed");
    expect(test_split_cached_path(un(win), 1) && strcmp(test_split_cached_path(un(win), 1), b) == 0,
           "slot +1 does not name the second file");
    expect(test_image_live_buffers() == baseline + 2,
           "%lld buffers are live; the shown item and one cached item hold them",
           (int)(test_image_live_buffers() - baseline));

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T16.2 */

/* With the prev count 0 there is no slot behind the cursor at all, and stepping
 * back builds the media from scratch. */
static void t16_2_prev_slot_empty_by_default(Window* win)
{
    counts(0, 1, 2);
    char* a = still("p16_a.png", 1);
    char* b = still("p16_b.png", 2);
    char* c = still("p16_c.png", 3);
    const char* order[3] = { a, b, c };

    expect(show_order(win, order, 3, b), "the first unit never came up");
    int prev = 0, next = 0;
    expect(test_split_cached_count(un(win), &prev, &next) == 1, "the cache holds %d objects", prev + next);
    expect(prev == 0, "%d objects sit behind the cursor", prev);
    expect(test_split_cached_side(un(win), -1) == NULL, "a slot behind the cursor is filled");

    Media* before = render_media(rd(win));
    render_go_prev(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the stepped-back item never decoded");
    render_poll(rd(win));
    expect(render_media(rd(win)) != before, "stepping back reused an object");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T16.3 */

/* Asking for one entry behind the cursor fills that slot. */
static void t16_3_prev_slot_filled_when_asked(Window* win)
{
    counts(1, 1, 2);
    char* a = still("p16_a.png", 1);
    char* b = still("p16_b.png", 2);
    char* c = still("p16_c.png", 3);
    const char* order[3] = { a, b, c };

    long long baseline = test_image_live_buffers();
    expect(show_order(win, order, 3, b), "the first unit never came up");

    expect(test_split_cached_side(un(win), -1) != NULL, "nothing is cached behind the cursor");
    expect(test_split_cached_path(un(win), -1) &&
           strcmp(test_split_cached_path(un(win), -1), a) == 0, "the prev slot is not the file before the cursor");
    expect(test_split_cached_count(un(win), NULL, NULL) == 2, "two objects are not live");
    expect(test_image_live_buffers() == baseline + 3,
           "%lld buffers are live; the shown item plus two cached ones",
           (int)(test_image_live_buffers() - baseline));

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T16.4 */

/* Three slots ahead hold the three entries after the cursor, in order. */
static void t16_4_deeper_cache_fills_every_slot(Window* win)
{
    counts(0, 3, 3);
    char* a = still("p16_1.png", 11);
    char* b = still("p16_2.png", 12);
    char* c = still("p16_3.png", 13);
    char* d = still("p16_4.png", 14);
    const char* order[4] = { a, b, c, d };

    long long baseline = test_image_live_buffers();
    expect(show_order(win, order, 4, a), "the first unit never came up");

    const char* want[3] = { b, c, d };
    for (int i = 0; i < 3; ++i) {
        Media* m = test_split_cached_side(un(win), i + 1);
        expect(m != NULL, "slot +%d is empty", i + 1);
        expect(test_split_cached_path(un(win), i + 1) &&
               strcmp(test_split_cached_path(un(win), i + 1), want[i]) == 0,
               "slot +%d names a different entry", i + 1);
        expect(test_loader_status(media_loader(m)) == LOADER_LOADED, "slot +%d is still decoding", i + 1);
    }
    expect(test_image_live_buffers() == baseline + 4,
           "%lld buffers are live; four items are decoded", (int)(test_image_live_buffers() - baseline));

    free(a); free(b); free(c); free(d);
}

/* -------------------------------------------------------------- T16.5 */

/* Stepping forward hands the cached object to the pipeline: the shown media is
 * the very object that sat in the slot, and the one the cursor left takes the
 * prev slot. */
static void t16_5_navigation_adopts_the_cached_object(Window* win)
{
    counts(1, 1, 2);
    char* a = still("p16_1.png", 21);
    char* b = still("p16_2.png", 22);
    char* c = still("p16_3.png", 23);
    char* d = still("p16_4.png", 24);
    const char* order[4] = { a, b, c, d };

    long long baseline = test_image_live_buffers();
    expect(show_order(win, order, 4, a), "the first unit never came up");
    expect(settle_unit(win, 2000), "the first unit never settled");
    expect(media_item_present(render_media(rd(win))), "the first unit is not on screen whole");

    Media* ahead  = test_split_cached_side(un(win), 1);
    Media* shown  = render_media(rd(win));
    expect(ahead != NULL && ahead != shown, "nothing was cached ahead of the cursor");

    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the new unit never came up");
    expect(test_split_wait_cached(un(win), 2000), "the forward window never came to rest");
    expect(render_media(rd(win)) == ahead, "the navigation built a new object instead of adopting the cached one");
    /* Three decodes are alive: the shown item, the backdrop in the prev slot and
     * the slot the window slid to. */
    expect(test_image_live_buffers() == baseline + 3,
           "%lld buffers are live after the step; adopting builds none",
           (int)(test_image_live_buffers() - baseline));
    expect(test_split_cached_side(un(win), -1) == shown, "the left-behind object is not in the prev slot");
    expect(test_split_cached_path(un(win), 1) && strcmp(test_split_cached_path(un(win), 1), c) == 0,
           "the forward window did not slide");
    expect(test_split_cached_side(un(win), 2) == NULL, "the next count is one, two slots ahead are filled");

    free(a); free(b); free(c); free(d);
}

/* -------------------------------------------------------------- T16.6 */

/* Two slots each side: after every step two sit behind and two ahead, and the
 * entry that left the window is gone. */
static void t16_6_window_slides_under_counts_2_2(Window* win)
{
    counts(2, 2, 2);
    char* files[10];
    const char* order[10];
    for (int i = 0; i < 10; ++i) {
        char name[32];
        sprintf(name, "p16_slide%d.png", i);
        files[i] = still(name, (unsigned int)(40 + i));
        order[i] = files[i];
    }

    expect(show_order(win, order, 10, order[0]), "the first unit never came up");

    for (int step = 0; step < 5; ++step) {
        int prev = 0, next = 0;
        test_split_cached_count(un(win), &prev, &next);
        expect(prev == 2, "%d objects sit behind the cursor after %d steps", prev, step);
        expect(next == 2, "%d objects sit ahead of it after %d steps", next, step);
        expect(test_split_cached_side(un(win), -3) == NULL, "a third entry behind the cursor is cached");
        expect(test_split_cached_side(un(win), 3) == NULL, "a third entry ahead of it is cached");
        render_go_next(rd(win));
        expect(test_render_wait_idle(rd(win), 2000), "the unit after step %d never came up", step);
        expect(test_split_wait_cached(un(win), 2000), "the window did not refill after step %d", step);
    }

    for (int i = 0; i < 10; ++i) free(files[i]);
}

/* -------------------------------------------------------------- T16.7 */

/* Stepping back shows the file the prev cache held, through that very object,
 * and no backdrop object is left behind. */
static void t16_7_step_back_reuses_the_object(Window* win)
{
    counts(1, 1, 2);
    char* a = still("p16_1.png", 31);
    char* b = still("p16_2.png", 32);
    char* c = still("p16_3.png", 33);
    const char* order[3] = { a, b, c };

    expect(show_order(win, order, 3, a), "the first unit never came up");
    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the second unit never came up");

    Media* behind = test_split_cached_side(un(win), -1);
    expect(behind != NULL, "the object the cursor left is not in the prev slot");
    expect(test_split_has_no_backdrop(un(win)), "a backdrop object is held beside the cache");

    render_go_prev(rd(win));
    expect(render_media(rd(win)) == behind, "stepping back built a new object");
    expect(test_split_cached_side(un(win), -1) != behind, "the adopted object is still in a slot");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T16.8 */

/* The view of an item belongs to the item: neither the neighbour the cursor
 * lands on nor the one it comes back to carries the zoom, pan or rule of the
 * side the cursor left. */
static void t16_8_view_does_not_survive_navigation(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    char* a = still("p16_1.png", 41);
    char* b = still("p16_2.png", 42);
    char* c = still("p16_3.png", 43);
    const char* order[3] = { a, b, c };

    expect(show_order(win, order, 3, a), "the first unit never came up");
    int base = transform_zoom_percent(media_view(render_media(rd(win))));

    Transform* view = media_view(render_media(rd(win)));
    transform_set_mode(view, ZOOM_HUNDRED);
    transform_zoom_ratio(view, 2, 1, false);
    transform_pan(view, 12, 7, false);

    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the second unit never came up");
    expect(transform_zoom_percent(media_view(render_media(rd(win)))) == base,
           "the adopted object took the zoom of the item left behind");
    expect((int)transform_mode(media_view(render_media(rd(win)))) ==
           (int)config_default_zoom(cfg, media_kind(split_side_a(un(win))), media_is_animated(split_side_a(un(win)))),
           "the adopted object took the zoom rule of the item left behind");

    render_go_prev(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the first unit never came back");
    expect(transform_zoom_percent(media_view(render_media(rd(win)))) == base,
           "the item the cursor came back to kept the zoom it had before");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T16.9 */

/* One thread: only the nearest empty slot is started, and the number of cached
 * decodes holding a worker never goes above 1. */
static void t16_9_cap_one_runs_one_nearest_first(Window* win)
{
    counts(0, 4, 1);
    char* a = still("p16_1.png", 51);
    char* b = still("p16_2.png", 52);
    char* c = still("p16_3.png", 53);
    char* d = still("p16_4.png", 54);
    const char* order[4] = { a, b, c, d };

    window_set_size(win, 600, 400);
    test_loader_hold_upcoming(true);   /* every decode starts held */
    vo_seed(window_view_order(win), order, 4, a);
    render_show(rd(win), a);

    expect(test_split_cached_running(un(win)) <= 1, "%d cached decodes run with a cap of 1",
           test_split_cached_running(un(win)));
    expect(test_split_cached_side(un(win), 1) != NULL, "the nearest slot did not start");
    expect(test_split_cached_side(un(win), 2) == NULL, "a slot started while the cap is met");
    expect(test_split_cached_side(un(win), 3) == NULL, "a slot started while the cap is met");

    test_loader_release(media_loader(test_split_cached_side(un(win), 1)));
    test_loader_hold_upcoming(false);
    expect(test_split_wait_cached(un(win), 4000), "the cached decode never ended");
    expect(test_split_cached_running(un(win)) <= 1, "%d workers are held after the decode ended",
           test_split_cached_running(un(win)));
    expect(test_split_cached_side(un(win), 2) != NULL, "the freed worker did not start the next slot");

    free(a); free(b); free(c); free(d);
}

/* -------------------------------------------------------------- T16.10 */

/* Two threads: the cap lets two slots start, the rest wait for a worker. */
static void t16_10_cap_two_runs_two(Window* win)
{
    counts(0, 3, 2);
    char* a = still("p16_1.png", 61);
    char* b = still("p16_2.png", 62);
    char* c = still("p16_3.png", 63);
    char* d = still("p16_4.png", 64);
    const char* order[4] = { a, b, c, d };

    window_set_size(win, 600, 400);
    test_loader_hold_upcoming(true);   /* the two decodes the cap allows stay in flight */
    vo_seed(window_view_order(win), order, 4, a);
    render_show(rd(win), a);

    int prev = 0, next = 0;
    expect(test_split_cached_count(un(win), &prev, &next) == 2,
           "%d of the 3 ahead slots decoded with a cap of 2", prev + next);
    expect(test_split_cached_side(un(win), 1) != NULL, "the nearest slot did not decode");
    expect(test_split_cached_side(un(win), 2) != NULL, "the second nearest slot did not decode");
    expect(test_split_cached_side(un(win), 3) == NULL, "a third slot started past the cap");
    expect(test_split_cached_path(un(win), 3) != NULL, "the waiting slot names no entry");

    test_loader_release(media_loader(test_split_cached_side(un(win), 1)));
    test_loader_release(media_loader(test_split_cached_side(un(win), 2)));
    test_loader_hold_upcoming(false);
    expect(test_split_wait_cached(un(win), 2000), "the two decodes never came to rest");
    prev = 0; next = 0;
    expect(test_split_cached_count(un(win), &prev, &next) == 3,
           "%d of the 3 ahead slots decoded once a worker freed", prev + next);

    free(a); free(b); free(c); free(d);
}

/* -------------------------------------------------------------- T16.11 */

/* A cached video keeps its worker: the loader is its decoder and its pump, so
 * the cap is met for good and the next slot never starts. */
static void t16_11_a_video_claim_meets_the_cap(Window* win)
{
    require_fixture_video_av_mkv();
    counts(0, 2, 1);
    char* shown  = still("p16_1.png", 71);
    char* video  = fixture_path("video_av.mkv");
    char* after  = still("p16_3.png", 73);
    const char* order[3] = { shown, video, after };

    expect(show_order(win, order, 3, shown), "the first unit never came up");

    Media* cached = test_split_cached_side(un(win), 1);
    expect(cached != NULL, "the video was not cached");
    expect(loader_holds_worker(media_loader(cached)), "the cached video released its worker");
    expect(test_split_cached_running(un(win)) == 1, "%d workers are held by cached decodes",
           test_split_cached_running(un(win)));
    expect(test_split_cached_side(un(win), 2) == NULL, "a slot started although the cap is met");

    free(shown); free(video); free(after);
}

/* -------------------------------------------------------------- T16.12 */

/* An animation decoded in full closes its handler, hands the worker back, and
 * the nudge it posts starts the slot behind it. */
static void t16_12_an_animation_claim_ends_and_the_next_starts(Window* win)
{
    require_fixture_anim4_gif();
    Config* cfg = window_config(win);
    counts(0, 2, 1);
    config_set(cfg, "stream-animations", "false");
    char* shown = still("p16_1.png", 81);
    char* anim  = fixture_path("anim4.gif");
    char* after = still("p16_3.png", 83);
    const char* order[3] = { shown, anim, after };

    window_set_size(win, 600, 400);
    vo_seed(window_view_order(win), order, 3, shown);
    render_show(rd(win), shown);

    expect(test_split_wait_cached(un(win), 4000), "the cached animation never finished decoding");
    expect(test_split_cached_side(un(win), 2) != NULL, "the slot after the animation never started");
    expect(test_split_cached_running(un(win)) <= 1, "%d workers are held after the animation ended",
           test_split_cached_running(un(win)));
    expect(test_loader_status(media_loader(test_split_cached_side(un(win), 2))) == LOADER_LOADED,
           "the still after the animation is still decoding");

    free(shown); free(anim); free(after);
}

/* -------------------------------------------------------------- T16.13 */

/* No threads: nothing is cached until navigation puts an object in a slot, and
 * stepping back reuses it without a decode. */
static void t16_13_cap_zero_caches_only_through_navigation(Window* win)
{
    counts(1, 2, 0);
    char* a = still("p16_1.png", 91);
    char* b = still("p16_2.png", 92);
    char* c = still("p16_3.png", 93);
    char* d = still("p16_4.png", 94);
    const char* order[4] = { a, b, c, d };

    expect(show_order(win, order, 4, a), "the first unit never came up");
    expect(test_split_cached_count(un(win), NULL, NULL) == 0, "a slot was filled with no threads");
    expect(test_split_cached_running(un(win)) == 0, "%d decodes run with no threads",
           test_split_cached_running(un(win)));

    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the second unit never came up");
    Media* left = test_split_cached_side(un(win), -1);
    expect(left != NULL, "the item the cursor left is not in the prev slot");
    expect(test_split_cached_path(un(win), 1) &&
           strcmp(test_split_cached_path(un(win), 1), c) == 0, "the forward window is not the right one");
    expect(test_split_cached_side(un(win), 1) == NULL, "a forward slot decoded with no threads");

    render_go_prev(rd(win));
    expect(render_media(rd(win)) == left, "stepping back built a new object");

    free(a); free(b); free(c); free(d);
}

/* -------------------------------------------------------------- T16.14 */

/* With no prev slots the object the cursor leaves is the classic backdrop and is
 * released once the new side paints. */
static void t16_14_cap_zero_without_prev_count_frees_it(Window* win)
{
    counts(0, 2, 0);
    char* a = still("p16_1.png", 101);
    char* b = still("p16_2.png", 102);
    char* c = still("p16_3.png", 103);
    const char* order[3] = { a, b, c };

    long long baseline = test_image_live_buffers();
    expect(show_order(win, order, 3, a), "the first unit never came up");

    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the second unit never came up");
    render_poll(rd(win));
    render_stage(rd(win));
    render_commit(rd(win));
    expect(test_split_has_no_backdrop(un(win)), "the backdrop outlived the side that replaced it");
    expect(test_image_live_buffers() == baseline + 1,
           "%lld buffers are live; only the shown item holds one",
           (int)(test_image_live_buffers() - baseline));

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T16.15 */

/* A cached text item holds its document but opens no pane. */
static void t16_15_text_neighbour_cached_without_pane(Window* win)
{
    require_fixture_notes_txt();
    counts(0, 1, 2);
    char* image = still("p16_img.png", 111);
    char* text  = fixture_path("notes.txt");
    const char* order[2] = { image, text };

    size_t file_len = 0;
    char* raw = heap_read_file(text, &file_len);
    expect(raw != NULL, "the text fixture could not be read");
    free(raw);

    expect(show_order(win, order, 2, image), "the first unit never came up");
    render_poll(rd(win));
    int composites = test_render_composite_count(rd(win));

    Media* cached = test_split_cached_side(un(win), 1);
    expect(cached != NULL, "the text entry is not cached");
    size_t doc_len = test_media_text_length(cached);
    expect(doc_len >= file_len - 1, "the cached document holds %zu of the file's %zu bytes",
           doc_len, file_len);
    expect(test_textview_handle(media_textview(cached)) == NULL, "a cached text item opened a pane");
    expect(test_render_composite_count(rd(win)) == composites, "a cached text item composed a pane");

    free(image); free(text);
}

/* -------------------------------------------------------------- T16.16 */

/* Stepping onto that entry opens the pane holding the document it decoded. */
static void t16_16_text_neighbour_shows_its_document_when_shown(Window* win)
{
    require_fixture_notes_txt();
    counts(0, 1, 2);
    char* image = still("p16_img.png", 121);
    char* text  = fixture_path("notes.txt");
    const char* order[2] = { image, text };

    expect(show_order(win, order, 2, image), "the first unit never came up");

    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the text unit never came up");

    TextView* pane = render_textview(rd(win));
    expect(pane != NULL, "the shown text item has no pane");
    TextDoc doc = test_textview_text(pane);
    expect(doc.data != NULL && doc.len >= strlen("line one\nline two\r\nline three\n") - 1,
           "the pane holds %zu bytes", doc.len);
    expect(strstr(doc.data, "line three") != NULL, "the pane does not hold the cached document");
    free(doc.data);

    free(image); free(text);
}

/* -------------------------------------------------------------- T16.17 */

/* A cached video opens its decoder and produces no frame and no audio. */
static void t16_17_video_neighbour_cached_silently(Window* win)
{
    require_fixture_video_av_mkv();
    counts(0, 1, 2);
    char* image = still("p16_img.png", 131);
    char* video = fixture_path("video_av.mkv");
    const char* order[2] = { image, video };

    long long baseline_buffers = test_image_live_buffers();
    long baseline_audio = test_audio_sample_count();
    expect(show_order(win, order, 2, image), "the first unit never came up");

    Media* cached = test_split_cached_side(un(win), 1);
    expect(cached != NULL, "the video is not cached");
    expect(test_loader_status(media_loader(cached)) == LOADER_LOADED,
           "the cached video's loader is %d", (int)test_loader_status(media_loader(cached)));
    expect(media_video(cached) != NULL, "the cached video has no decoder");
    expect(test_image_live_buffers() == baseline_buffers + 1,
           "%lld buffers beyond the shown item came from a cached video",
           (int)(test_image_live_buffers() - baseline_buffers));
    expect(test_audio_sample_count() == baseline_audio,
           "the cached video sent %ld samples to the sink",
           test_audio_sample_count() - baseline_audio);

    free(image); free(video);
}

/* -------------------------------------------------------------- T16.18 */

/* Stepping onto the cached video shows it with its loader already terminal. */
static void t16_18_video_shown_without_a_wait(Window* win)
{
    require_fixture_video_av_mkv();
    counts(0, 1, 2);
    char* image = still("p16_img.png", 141);
    char* video = fixture_path("video_av.mkv");
    const char* order[2] = { image, video };

    expect(show_order(win, order, 2, image), "the first unit never came up");
    LoaderThread* cached = media_loader(test_split_cached_side(un(win), 1));
    expect(cached != NULL, "the video is not cached");

    render_go_next(rd(win));
    Media* shown = split_side_a(un(win));
    expect(test_loader_status(media_loader(shown)) == LOADER_LOADED,
           "the adopted video's loader is not terminal");
    expect(media_video(shown) != NULL, "the shown video has no decoder");

    free(image); free(video);
}

/* -------------------------------------------------------------- T16.19 */

/* A cached vector keeps its parsed geometry and no raster until it is shown. */
static void t16_19_vector_cached_without_raster(Window* win)
{
    require_fixture_square_svg();
    counts(0, 1, 2);
    char* image = still("p16_img.png", 151);
    char* svg   = fixture_path("square.svg");
    const char* order[2] = { image, svg };

    long long baseline = test_image_live_buffers();
    expect(show_order(win, order, 2, image), "the first unit never came up");
    render_poll(rd(win));

    Media* cached = test_split_cached_side(un(win), 1);
    expect(cached != NULL, "the svg is not cached");
    expect(test_loader_status(media_loader(cached)) == LOADER_LOADED, "the svg decode is not finished");
    expect(media_is_vector(cached), "the cached svg is not a vector");
    expect(!image_is_valid(test_media_vector_raster(cached)), "the cached vector holds a raster");
    expect(test_image_live_buffers() == baseline + 1,
           "%lld buffers beyond the shown item belong to a cached vector",
           (int)(test_image_live_buffers() - baseline));

    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the svg never came up");
    /* The order loops: the still the cursor left is the entry ahead of the cursor,
     * so its slot starts a decode again. The wait proves that decode ended before
     * any buffer is counted. */
    expect(test_split_wait_cached(un(win), 2000), "the forward window never came to rest");

    int composites = test_render_composite_count(rd(win));
    render_stage(rd(win));
    render_commit(rd(win));
    expect(test_render_composite_count(rd(win)) > composites, "the shown svg never composed");

    Media* shown = split_side_a(un(win));
    expect(media_is_vector(shown), "the shown svg lost its geometry");
    expect(!media_has_pixels(shown), "the shown svg holds a decoded bitmap");
    expect(image_is_valid(test_media_vector_raster(shown)), "the shown vector holds no raster");
    expect(test_split_has_no_backdrop(un(win)), "the backdrop outlived the side that replaced it");
    expect(test_split_cached_side(un(win), 1) != NULL, "the wrapped forward slot holds no media");
    expect(test_image_live_buffers() == baseline + 2,
           "%lld buffers are live after the step; the vector's raster and the neighbour's picture",
           (int)(test_image_live_buffers() - baseline));

    free(image); free(svg);
}

/* -------------------------------------------------------------- T16.20 */

/* A cached file that fails to decode shows its error only when the cursor
 * lands on it. */
static void t16_20_cached_error_shown_only_on_navigation(Window* win)
{
    require_fixture_truncated_png();
    counts(0, 1, 2);
    char* image     = still("p16_img.png", 161);
    char* broken    = fixture_path("truncated.png");
    const char* order[2] = { image, broken };

    expect(show_order(win, order, 2, image), "the first unit never came up");
    render_poll(rd(win));

    Media* cached = test_split_cached_side(un(win), 1);
    expect(cached != NULL, "the broken file is not cached");
    expect(test_loader_status(media_loader(cached)) == LOADER_FAILED, "its decode did not end");
    expect(media_error_text(cached)[0] != '\0', "the cached item carries no error text");
    expect(media_error_text(render_media(rd(win)))[0] == '\0', "the shown item reports an error");
    expect(test_render_status_text(rd(win)) != NULL, "the status text for the shown item is gone");

    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the error view never came up");
    render_poll(rd(win));
    render_stage(rd(win));
    render_commit(rd(win));
    expect(media_item_present(render_media(rd(win))), "the error view is not present");
    HWND open = test_media_open_button(media_overlay(render_media(rd(win))));
    HWND retry = test_media_retry_button(media_overlay(render_media(rd(win))));
    expect(open != NULL && app_IsWindow(test_app(), open), "the error view has no Open Externally control");
    expect(retry != NULL && app_IsWindow(test_app(), retry), "the error view has no Retry control");

    free(image); free(broken);
}

/* -------------------------------------------------------------- T16.21 */

/* A cached decode with an embedded preview repaints nothing: the composite and
 * the commit counts stay put and the screen is unchanged. */
static void t16_21_cached_decode_repaints_nothing(Window* win)
{
    require_fixture_exif_preview_jpg();
    counts(0, 1, 2);
    char* shown  = still("p16_img.png", 171);
    char* preview = fixture_path("exif_preview.jpg");
    const char* order[2] = { shown, preview };

    expect(show_order(win, order, 2, shown), "the first unit never came up");

    int composites = test_render_composite_count(rd(win));
    int commits    = test_render_commit_count(rd(win));
    Frame* before  = test_frame_capture(win, rd(win));

    for (int i = 0; i < 4; ++i) render_poll(rd(win));

    expect(test_render_composite_count(rd(win)) == composites, "a cached preview composed a scene");
    expect(test_render_commit_count(rd(win)) == commits, "a cached preview published a scene");
    expect(test_loader_pending_stages(media_loader(test_split_cached_side(un(win), 1))) == 0,
           "the cached decode left stages queued");

    Frame* after = test_frame_capture(win, rd(win));
    int w = 0, h = 0;
    test_render_buffer_size(rd(win), &w, &h);
    int same = 1;
    for (int y = 0; y < h && same; ++y)
        for (int x = 0; x < w; ++x)
            if (before->bgra[(size_t)y * (size_t)w + (size_t)x] !=
                after->bgra[(size_t)y * (size_t)w + (size_t)x]) { same = 0; break; }
    expect(same, "the screen changed while nothing was shown of the cached item");

    test_frame_free(before);
    test_frame_free(after);
    free(shown); free(preview);
}

/* -------------------------------------------------------------- T16.22 */

/* A cached item that is still decoding arms no "Loading..." overlay, and leaves
 * the shown item's overlay state alone. */
static void t16_22_cached_item_arms_no_overlay(Window* win)
{
    counts(0, 1, 2);
    char* shown  = still("p16_img.png", 181);
    char* cached_media = still("p16_next.png", 182);
    const char* order[2] = { shown, cached_media };

    window_set_size(win, 600, 400);
    test_loader_hold_upcoming(true);   /* both decodes start held */
    vo_seed(window_view_order(win), order, 2, shown);
    render_show(rd(win), shown);

    Media* cached = test_split_cached_side(un(win), 1);
    expect(cached != NULL, "the next file is not cached");
    expect(test_loader_wait_running(media_loader(cached), 2000), "the cached decode is not in flight");
    expect(!media_overlay_wanted(cached), "a cached item wants the loading overlay");

    /* The shown decode runs to its end while the cached one stays held: the item
     * on screen ends up whole and carries no overlay, and the cached decode still
     * has none. */
    test_loader_release(media_loader(render_media(rd(win))));
    expect(test_loader_wait_terminal(media_loader(render_media(rd(win))), 2000),
           "the shown decode never finished");
    /* The decode's stage is on the pipeline: an item that paints itself carries no
     * loading overlay. */
    expect(render_apply_stages(rd(win)), "the shown item's stage never reached the pipeline");
    Media* shown_item = render_media(rd(win));
    expect(media_item_present(shown_item), "the shown item is not whole on screen");
    expect(!media_overlay_wanted(shown_item), "the shown item's overlay state changed");
    expect(test_loader_running(media_loader(cached)), "the cached decode finished without being released");
    expect(!media_overlay_wanted(cached), "a held cached decode armed the loading overlay");
    test_loader_release(media_loader(cached));

    free(shown); free(cached_media);
}

/* -------------------------------------------------------------- T16.23 */

/* The adopted item is on screen whole: its loader was terminal before the
 * step, and one composite shows the media, not a preview. */
static void t16_23_promotion_shows_the_full_media(Window* win)
{
    require_fixture_exif_preview_jpg();
    counts(0, 1, 2);
    char* shown   = still("p16_img.png", 191);
    char* preview = fixture_path("exif_preview.jpg");
    const char* order[2] = { shown, preview };

    expect(show_order(win, order, 2, shown), "the first unit never came up");

    LoaderThread* cached = media_loader(test_split_cached_side(un(win), 1));
    expect(cached != NULL, "nothing is cached ahead of the cursor");
    expect(test_loader_status(cached) == LOADER_LOADED, "the cached decode was not terminal at the step");

    render_go_next(rd(win));
    render_stage(rd(win));
    render_commit(rd(win));

    Media* item = render_media(rd(win));
    int w = 0, h = 0;
    test_media_image_size(item, &w, &h);
    expect(w == 1200 && h == 900, "the screen holds a %dx%d preview instead of the media", w, h);

    free(shown); free(preview);
}

/* -------------------------------------------------------------- T16.24 */

/* A cached neighbour's file is rewritten: the watch drops the slot and the next
 * sync rebuilds it from the file on disk. */
static void t16_24_cached_file_change_rebuilds_the_slot(Window* win)
{
    Config* cfg = window_config(win);
    counts(0, 1, 2);
    config_set(cfg, "watch-changes", "true");
    char* shown  = still("p16_img.png", 202);
    char* cached = still("p16_watch.png", 201);
    const char* order[2] = { shown, cached };

    expect(show_order(win, order, 2, shown), "the first unit never came up");
    Media* first = test_split_cached_side(un(win), 1);
    expect(first != NULL, "the neighbour was not cached");
    int old_w = 0, old_h = 0;
    render_poll(rd(win));
    test_media_image_size(first, &old_w, &old_h);
    expect(old_w == 16 && old_h == 16, "the cached picture is %dx%d", old_w, old_h);
    expect(test_watch_count(window_change_manager(win)) >= 1, "showing the unit armed no watch");

    rewrite_still("p16_watch.png", 32, 32, 203);
    expect(test_watch_manager_wait_reload(window_change_manager(win), cached, 2000),
           "the watch never saw the rewrite");
    test_input_pump(win);

    expect(test_split_wait_cached(un(win), 2000), "the rebuilt decode never finished");
    render_poll(rd(win));
    Media* rebuilt = test_split_cached_side(un(win), 1);
    expect(rebuilt != NULL, "the slot was not rebuilt");
    int new_w = 0, new_h = 0;
    test_media_image_size(rebuilt, &new_w, &new_h);
    expect(new_w == 32 && new_h == 32, "the rebuilt slot holds a %dx%d picture", new_w, new_h);

    free(shown); free(cached);
}

/* -------------------------------------------------------------- T16.25 */

/* A deleted entry empties its slot and navigation steps over it. */
static void t16_25_cached_delete_skips_the_slot(Window* win)
{
    counts(0, 3, 3);
    char* a = still("p16_1.png", 211);
    char* b = still("p16_2.png", 212);
    char* c = still("p16_3.png", 213);
    char* d = still("p16_4.png", 214);
    const char* order[4] = { a, b, c, d };

    expect(show_order(win, order, 4, a), "the first unit never came up");
    expect(test_split_cached_side(un(win), 2) != NULL, "the second forward slot is empty");

    vo_mark_deleted(window_view_order(win), c);
    render_poll(rd(win));

    expect(test_split_cached_path(un(win), 2) && strcmp(test_split_cached_path(un(win), 2), d) == 0,
           "the deleted entry is still named by a slot");
    expect(test_split_cached_side(un(win), 2) != NULL, "the slot skipped to the next entry did not start");

    const char* stepped = render_step(rd(win), 1);
    expect(stepped && strcmp(stepped, b) == 0, "the step landed on %s, expected the second file",
           stepped ? stepped : "(nothing)");
    stepped = render_step(rd(win), 1);
    expect(stepped && strcmp(stepped, d) == 0, "the step landed on %s, expected the fourth file",
           stepped ? stepped : "(nothing)");

    free(a); free(b); free(c); free(d);
}

/* -------------------------------------------------------------- T16.26 */

/* Changing the counts takes effect at once, without a reload: raising the
 * forward count fills two slots, lowering it to 0 frees them. */
static void t16_26_settings_counts_take_effect_at_once(Window* win)
{
    Config* cfg = window_config(win);
    counts(0, 0, 2);
    char* files[4];
    const char* order[4];
    for (int i = 0; i < 4; ++i) {
        char name[32];
        sprintf(name, "p16_set%d.png", i);
        files[i] = still(name, (unsigned int)(220 + i));
        order[i] = files[i];
    }

    long long baseline = test_image_live_buffers();
    expect(show_order(win, order, 4, order[0]), "the first unit never came up");
    expect(test_split_cached_count(un(win), NULL, NULL) == 0, "a slot is filled with the counts at 0");

    test_config_set_int(cfg, "preload-next-count", 2);
    render_poll(rd(win));
    expect(test_split_wait_cached(un(win), 2000), "the new slots never decoded");
    expect(test_split_cached_count(un(win), NULL, NULL) == 2, "raising the count filled %d slots",
           test_split_cached_count(un(win), NULL, NULL));

    /* The harvested stages sit in the pipeline's objects: a slot emptied while its
     * decode is still winding down hands those buffers back at once. */
    render_poll(rd(win));

    test_config_set_int(cfg, "preload-next-count", 0);
    render_poll(rd(win));
    expect(test_split_cached_count(un(win), NULL, NULL) == 0, "lowering the count left slots behind");
    expect(test_image_live_buffers() == baseline + 1,
           "%lld buffers are live after the cache was emptied",
           (int)(test_image_live_buffers() - baseline));

    for (int i = 0; i < 4; ++i) free(files[i]);
}

/* -------------------------------------------------------------- T16.27 */

/* An order the walk is still filling: a forward window is as deep as the
 * entries it holds, and reaches the full depth once the walk closes. */
static void t16_27_growing_order_widens_the_window(Window* win)
{
    counts(0, 3, 3);
    char* files[4];
    for (int i = 0; i < 4; ++i) {
        char name[32];
        sprintf(name, "p16_grow%d.png", i);
        files[i] = still(name, (unsigned int)(230 + i));
    }

    window_set_size(win, 600, 400);
    ViewOrder* order = window_view_order(win);
    vo_rebuild_start(order);
    vo_append(order, files[0]);
    vo_set_index(order, 0);
    render_show(rd(win), files[0]);
    test_render_wait_idle(rd(win), 2000);

    expect(test_split_cached_side(un(win), 1) == NULL, "a slot was filled for an entry the order does not hold");

    vo_append(order, files[1]);
    vo_append(order, files[2]);
    render_poll(rd(win));
    expect(test_split_cached_count(un(win), NULL, NULL) == 2,
           "a window of three over three entries holds %d",
           test_split_cached_count(un(win), NULL, NULL));

    vo_append(order, files[3]);
    vo_freeze(order);
    render_poll(rd(win));
    expect(test_split_wait_cached(un(win), 2000), "the deepened window never decoded");
    expect(test_split_cached_count(un(win), NULL, NULL) == 3,
           "the closed order's window holds %d entries",
           test_split_cached_count(un(win), NULL, NULL));

    for (int i = 0; i < 4; ++i) free(files[i]);
}

/* -------------------------------------------------------------- T16.28 */

/* A closed order wraps: at the last entry the forward slots hold the first
 * ones. An order still being walked does not. */
static void t16_28_wrapping_forward_window(Window* win)
{
    Config* cfg = window_config(win);
    counts(0, 2, 2);
    config_set(cfg, "loop-vieworder", "true");
    char* files[4];
    const char* order[4];
    for (int i = 0; i < 4; ++i) {
        char name[32];
        sprintf(name, "p16_loop%d.png", i);
        files[i] = still(name, (unsigned int)(240 + i));
        order[i] = files[i];
    }

    window_set_size(win, 600, 400);
    ViewOrder* vo = window_view_order(win);
    vo_seed(vo, order, 4, order[3]);
    render_show(rd(win), order[3]);
    test_render_wait_idle(rd(win), 2000);

    expect(test_split_cached_path(un(win), 1) &&
           strcmp(test_split_cached_path(un(win), 1), order[0]) == 0, "the window did not wrap forward");
    expect(test_split_cached_path(un(win), 2) &&
           strcmp(test_split_cached_path(un(win), 2), order[1]) == 0, "the wrapped window is the wrong depth");

    /* An open order stops at its end. */
    vo_rebuild_start(vo);
    vo_append(vo, files[2]);
    vo_append(vo, files[3]);
    render_show(rd(win), files[3]);
    test_render_wait_idle(rd(win), 2000);
    expect(test_split_cached_side(un(win), 1) == NULL, "an open order wrapped its forward window");

    for (int i = 0; i < 4; ++i) free(files[i]);
}

/* -------------------------------------------------------------- T16.29 */

/* Starting a cached decode does not hold the UI: render_show returns while it is
 * still in flight and the shown item composites. */
static void t16_29_preload_does_not_block_the_ui(Window* win)
{
    counts(0, 1, 1);
    char* shown = still("p16_img.png", 251);
    char* ahead = still("p16_next.png", 252);
    const char* order[2] = { shown, ahead };

    window_set_size(win, 600, 400);
    test_loader_hold_upcoming(true);   /* the cached decode stays in flight */
    vo_seed(window_view_order(win), order, 2, shown);
    render_show(rd(win), shown);

    LoaderThread* cached = media_loader(test_split_cached_side(un(win), 1));
    expect(cached != NULL, "the next file is not cached");
    expect(test_loader_status(cached) != LOADER_LOADED, "the cached decode ended before render_show returned");

    int composites = test_render_composite_count(rd(win));
    render_stage(rd(win));
    render_commit(rd(win));
    expect(test_render_composite_count(rd(win)) > composites, "the shown item did not composite");

    test_loader_release(cached);
    free(shown); free(ahead);
}

/* -------------------------------------------------------------- T16.30 */

/* Eight slots ahead of the cursor over an order of twelve entries: each one
 * names a distinct file. */
static void t16_30_cache_array_is_the_config_size(Window* win)
{
    counts(0, 8, 8);
    char* files[12];
    const char* order[12];
    for (int i = 0; i < 12; ++i) {
        char name[32];
        sprintf(name, "p16_deep%d.png", i);
        rewrite_still(name, 8, 8, (unsigned int)(260 + i));
        files[i] = test_private_path(name);
        order[i] = files[i];
    }

    expect(show_order(win, order, 12, order[0]), "the first unit never came up");
    for (int i = 1; i <= 8; ++i) {
        const char* path = test_split_cached_path(un(win), i);
        expect(path != NULL, "slot +%d has no entry", i);
        expect(path != order[0], "slot +%d points at the shown file", i);
    }
    expect(test_split_cached_path(un(win), 9) == NULL, "the array is deeper than the config asks");
    expect(test_split_cached_count(un(win), NULL, NULL) == 8, "%d forward slots are filled",
           test_split_cached_count(un(win), NULL, NULL));

    for (int i = 0; i < 12; ++i) free(files[i]);
}

/* -------------------------------------------------------------- T16.46 */

/* The error view's controls belong to the item that painted it: a navigation that
 * parks that item in a cache slot takes them off the screen, and the cursor landing
 * on it again brings them back. */
static void t16_46_error_controls_follow_the_item(Window* win)
{
    require_fixture_truncated_png();
    counts(1, 1, 2);
    char* broken = fixture_path("truncated.png");
    char* next   = still("p16_after_error.png", 31);
    const char* order[2] = { broken, next };

    test_loader_hold_upcoming(true);   /* the neighbour's decode stays in flight */
    window_set_size(win, 600, 400);
    vo_seed(window_view_order(win), order, 2, broken);
    render_show(rd(win), broken);
    test_loader_release(media_loader(render_media(rd(win))));
    expect(settle_unit(win, 2000), "the error view never came up");
    render_stage(rd(win));
    render_commit(rd(win));

    Media* failed = render_media(rd(win));
    HWND open = test_media_open_button(media_overlay(failed));
    HWND retry = test_media_retry_button(media_overlay(failed));
    expect(open && app_IsWindow(test_app(), open) && retry && app_IsWindow(test_app(), retry),
           "the error view has no Open Externally or Retry control");
    expect(test_ui_control_is_shown(open) && test_ui_control_is_shown(retry),
           "the error view's controls are hidden");

    /* The navigation's own repaint still shows the item the cursor left: its side A
     * has no pixels yet, so the parked item paints the display area from its slot. */
    render_go_next(rd(win));
    Media* parked = test_split_cached_side(un(win), -1);
    expect(parked == failed, "the item the cursor left is not in a cache slot");
    expect(render_media(rd(win)) == parked, "the parked item does not paint the display area");
    expect(!test_ui_control_is_shown(open) && !test_ui_control_is_shown(retry),
           "the controls of the item the cursor left are still on screen");

    test_loader_release(media_loader(split_side_a(un(win))));
    expect(settle_unit(win, 2000), "the item ahead never came up");
    render_stage(rd(win));
    render_commit(rd(win));

    render_go_prev(rd(win));
    expect(settle_unit(win, 2000), "the failed item never came back");
    render_stage(rd(win));
    render_commit(rd(win));
    expect(render_media(rd(win)) == failed, "the failed item was rebuilt instead of adopted");
    expect(test_ui_control_is_shown(open) && test_ui_control_is_shown(retry),
           "the error view came back without its controls");

    free(broken); free(next);
}

/* -------------------------------------------------------------- T16.41 */

/* More cached decodes than the parked-worker pool holds: a decode that came to
 * rest leaves its worker in the pool, so none of them keeps a thread the cap
 * still counts. */
static void t16_41_every_cached_worker_returns_to_the_pool(Window* win)
{
    counts(0, 5, 5);
    char* shown  = still("p16_pool_a.png", 271);
    char* files[5];
    const char* order[6];
    order[0] = shown;
    for (int i = 0; i < 5; ++i) {
        char name[32];
        sprintf(name, "p16_pool%d.png", i + 1);
        files[i] = still(name, (unsigned int)(272 + i));
        order[i + 1] = files[i];
    }

    expect(show_order(win, order, 6, shown), "the first unit never came up");
    expect(test_split_cached_count(un(win), NULL, NULL) == 5,
           "%d of the 5 forward slots decoded", test_split_cached_count(un(win), NULL, NULL));
    expect(test_split_cached_running(un(win)) == 0,
           "%d ended cached decodes still hold a worker", test_split_cached_running(un(win)));

    free(shown);
    for (int i = 0; i < 5; ++i) free(files[i]);
}

/* -------------------------------------------------------------- T16.45 */

/* Fifty navigations with no wait in between: workers come back to the pool and
 * are claimed again in the same breath. When the burst settles the cursor is
 * where it started, the cache is filled, every decode in it came to rest and
 * none of them holds a worker. */
static void t16_45_a_navigation_burst_leaves_no_worker_in_between(Window* win)
{
    counts(2, 6, 3);

    const int n = 30;
    char* files[30];
    const char* order[30];
    for (int i = 0; i < n; ++i) {
        char name[32];
        sprintf(name, "p16_burst%d.png", i + 1);
        files[i] = still(name, (unsigned int)(281 + i));
        order[i] = files[i];
    }

    expect(show_order(win, order, n, order[0]), "the first unit never came up");

    for (int i = 0; i < 25; ++i) render_go_next(rd(win));
    for (int i = 0; i < 25; ++i) render_go_prev(rd(win));

    expect(test_render_wait_idle(rd(win), 2000), "the shown unit never came to rest");
    render_apply_stages(rd(win));
    expect(test_split_wait_cached(un(win), 2000), "the cache never came to rest");
    expect(vo_index(window_view_order(win)) == 0, "the cursor ended at step %d",
           vo_index(window_view_order(win)));
    expect(test_split_cached_count(un(win), NULL, NULL) > 0, "the burst left the cache empty");
    expect(test_split_cached_running(un(win)) == 0, "%d ended decodes still hold a worker",
           test_split_cached_running(un(win)));

    for (int i = 0; i < n; ++i) free(files[i]);
}

/* -------------------------------------------------------------- T16.47 */

/* A text file written for this test; the caller frees the path. */
static char* prose(const char* name, const char* body)
{
    char* priv = test_private_name(name);
    fixture_write_txt(priv, body);
    free(priv);
    return test_private_path(name);
}

/* Three pairs in the order. With the forward count at two, the unit on screen
 * uses up none of it: while the first pair is shown the second pair's two files
 * are decoded, and while the second is shown the third pair's are. */
static void t16_47_a_split_unit_leaves_the_slots_full(Window* win)
{
    counts(0, 2, 2);
    char* files[6];
    for (int i = 0; i < 3; ++i) {
        char name[32];
        sprintf(name, "p16_pair%d.png", i + 1);
        files[2 * i] = still(name, (unsigned int)(301 + i));
        sprintf(name, "p16_pair%d.txt", i + 1);
        files[2 * i + 1] = prose(name, "unit text");
    }
    const char* order[6] = { files[0], files[1], files[2], files[3], files[4], files[5] };

    expect(show_order(win, order, 6, files[0]), "the first unit never came up");
    expect(split_active(un(win)), "the first pair did not split: %s", test_split_side_b_error(un(win)));

    Media* next_a = test_split_cached_side(un(win), 1);
    Media* next_b = test_split_cached_side(un(win), 2);
    expect(next_a != NULL && next_b != NULL, "the second pair is not cached (%d objects)",
           test_split_cached_count(un(win), NULL, NULL));
    expect(test_split_cached_path(un(win), 1) && strcmp(test_split_cached_path(un(win), 1), files[2]) == 0,
           "slot +1 holds \"%s\", not the second pair's media file",
           test_split_cached_path(un(win), 1) ? path_basename(test_split_cached_path(un(win), 1)) : "");
    expect(test_split_cached_path(un(win), 2) && strcmp(test_split_cached_path(un(win), 2), files[3]) == 0,
           "slot +2 holds \"%s\", not the second pair's text file",
           test_split_cached_path(un(win), 2) ? path_basename(test_split_cached_path(un(win), 2)) : "");
    expect(test_loader_status(media_loader(next_a)) == LOADER_LOADED, "the cached media file is still decoding");

    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the second unit never came up");
    expect(split_side_a(un(win)) == next_a, "stepping onto the cached pair built a new object");
    expect(split_side_b(un(win)) == next_b, "the cached text side was not adopted");

    expect(test_split_wait_cached(un(win), 2000), "the forward window never came to rest");
    Media* third_a = test_split_cached_side(un(win), 1);
    Media* third_b = test_split_cached_side(un(win), 2);
    expect(third_a != NULL && third_b != NULL, "the third pair was not preloaded while the second was shown");
    expect(test_split_cached_path(un(win), 1) && strcmp(test_split_cached_path(un(win), 1), files[4]) == 0,
           "slot +1 is not the third pair's media file");
    expect(test_split_cached_path(un(win), 2) && strcmp(test_split_cached_path(un(win), 2), files[5]) == 0,
           "slot +2 is not the third pair's text file");
    expect(test_media_wait_loaded(third_a, 4000), "the preloaded media file is still decoding");
    expect(test_media_wait_loaded(third_b, 4000), "the preloaded text file is still decoding");

    render_go_next(rd(win));
    expect(test_render_wait_idle(rd(win), 2000), "the third unit never came up");
    expect(split_side_a(un(win)) == third_a, "the preloaded pair was not adopted");
    expect(split_side_b(un(win)) == third_b, "the preloaded text side was not adopted");

    for (int i = 0; i < 6; ++i) free(files[i]);
}

/* ---------------------------------------------------------------- the table */

const Test phase16_preload_tests[] = {
    INTEGRATION_TEST("T16.1",  "the next slot is filled and decoded",                 t16_1_next_slot_is_filled_and_decoded),
    INTEGRATION_TEST("T16.2",  "no slot behind the cursor by default",                t16_2_prev_slot_empty_by_default),
    INTEGRATION_TEST("T16.3",  "asking for the previous entry caches it",             t16_3_prev_slot_filled_when_asked),
    INTEGRATION_TEST("T16.4",  "a deeper cache fills every slot",                     t16_4_deeper_cache_fills_every_slot),
    INTEGRATION_TEST("T16.5",  "navigation adopts the cached object",                 t16_5_navigation_adopts_the_cached_object),
    INTEGRATION_TEST("T16.6",  "the window slides under counts 2/2",                  t16_6_window_slides_under_counts_2_2),
    INTEGRATION_TEST("T16.7",  "stepping back reuses the held object",                t16_7_step_back_reuses_the_object),
    INTEGRATION_TEST("T16.8",  "zoom, pan and rule do not survive navigation",        t16_8_view_does_not_survive_navigation),
    INTEGRATION_TEST("T16.9",  "a cap of one runs the nearest slot first",            t16_9_cap_one_runs_one_nearest_first),
    INTEGRATION_TEST("T16.10", "a cap of two runs two decodes at once",               t16_10_cap_two_runs_two),
    INTEGRATION_TEST("T16.11", "a cached video's claim meets the cap",                t16_11_a_video_claim_meets_the_cap),
    INTEGRATION_TEST("T16.12", "an animation's claim ends and the next starts",       t16_12_an_animation_claim_ends_and_the_next_starts),
    INTEGRATION_TEST("T16.13", "no threads: only navigation fills a slot",            t16_13_cap_zero_caches_only_through_navigation),
    INTEGRATION_TEST("T16.14", "no prev count: the leaving object is freed",          t16_14_cap_zero_without_prev_count_frees_it),
    INTEGRATION_TEST("T16.15", "a cached text item holds its document, no pane",      t16_15_text_neighbour_cached_without_pane),
    REAL_INTEGRATION_TEST("T16.16", "a shown text item opens its document",                t16_16_text_neighbour_shows_its_document_when_shown),
    INTEGRATION_TEST("T16.17", "a cached video decodes silently",                     t16_17_video_neighbour_cached_silently),
    INTEGRATION_TEST("T16.18", "the cached video is shown without a wait",            t16_18_video_shown_without_a_wait),
    INTEGRATION_TEST("T16.19", "a cached vector keeps geometry, no raster",           t16_19_vector_cached_without_raster),
    INTEGRATION_TEST("T16.20", "a cached error is shown only on navigation",          t16_20_cached_error_shown_only_on_navigation),
    INTEGRATION_TEST("T16.21", "a cached decode repaints nothing",                    t16_21_cached_decode_repaints_nothing),
    INTEGRATION_TEST("T16.22", "a cached item arms no overlay",                       t16_22_cached_item_arms_no_overlay),
    INTEGRATION_TEST("T16.23", "promotion shows the whole media",                     t16_23_promotion_shows_the_full_media),
    INTEGRATION_TEST("T16.24", "a changed cached file rebuilds its slot",             t16_24_cached_file_change_rebuilds_the_slot),
    INTEGRATION_TEST("T16.25", "a deleted entry is skipped by the window",            t16_25_cached_delete_skips_the_slot),
    INTEGRATION_TEST("T16.26", "the counts take effect at once",                      t16_26_settings_counts_take_effect_at_once),
    INTEGRATION_TEST("T16.27", "a growing order widens the window",                   t16_27_growing_order_widens_the_window),
    INTEGRATION_TEST("T16.28", "a closed order wraps the forward window",             t16_28_wrapping_forward_window),
    INTEGRATION_TEST("T16.29", "preloading does not block the UI",                    t16_29_preload_does_not_block_the_ui),
    INTEGRATION_TEST("T16.30", "the cache array is the config size",                  t16_30_cache_array_is_the_config_size),
    INTEGRATION_TEST("T16.41", "an ended cached decode holds no worker",              t16_41_every_cached_worker_returns_to_the_pool),
    INTEGRATION_TEST("T16.45", "a navigation burst claims no worker without a loader", t16_45_a_navigation_burst_leaves_no_worker_in_between),
    INTEGRATION_TEST("T16.46", "error controls follow the item that painted them",    t16_46_error_controls_follow_the_item),
    REAL_INTEGRATION_TEST("T16.47", "a split unit does not use up the forward slots",      t16_47_a_split_unit_leaves_the_slots_full),
    TEST_TABLE_END
};
