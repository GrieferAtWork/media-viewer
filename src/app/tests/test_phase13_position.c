#include "../definc.h"

#include "test_core.h"
#include "test_phase13.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../render.h"
#include "../window.h"
#include "../media.h"
#include "../video.h"
#include "../anim.h"
#include "../textview.h"
#include "../posstore.h"
#include "../config.h"
#include "../util.h"

#include "../../external/sqlite/include/sqlite3.h"

/* --------------------------------------------------------------------------
    Phase 13, part 4: remembered positions. Videos and animations resume at the
    offset they stopped at, text documents at their caret and top line; what is
    remembered lives in a sqlite database beside the exe, built from an ordered
    list of migrations. doc/posstore.md.
    -------------------------------------------------------------------------- */

/* A store of its own, in the self-test directory: one database per test and
   thread. Caller destroys it. */
static PosStore* probe_store(void)
{
    test_posstore_on();
    Config* cfg = app_config(test_app());
    char* path = test_posstore_path();
    PosStore* store = posstore_create(path, cfg);
    free(path);
    return store;
}

/* A row the app's migration list does not know. */
static void plant_foreign_migration(const char* path)
{
    wchar_t* wide = wide_from_utf8(path);
    if (!wide) return;

    sqlite3* db = NULL;
    if (sqlite3_open16(wide, &db) == SQLITE_OK) {
        sqlite3_exec(db, "INSERT INTO schema_migrations (migration, applied_at)"
                         " VALUES ('a table this build does not have', 1)", NULL, NULL, NULL);
        sqlite3_close(db);
    }
    free(wide);
}

/* ------------------------------------ T13.30 a position round trip */

static void t13_30_position_round_trip(void)
{
    require_fixture_anim4_gif();
    require_fixture_notes_txt();
    require_fixture_video10_mkv();
    PosStore* store = probe_store();
    expect(store != NULL, "the position store could not be created: %s", util_last_error());
    if (!store) return;

    expect(test_posstore_clear(store), "the position tables could not be emptied");

    /* Saving and reading the same file by two spellings is one row. */
    expect(posstore_save_play(store, "video10.mkv", 400, 1000),
           "the playback position was not stored: %s", util_last_error());
    expect(test_posstore_play_count(store) == 1, "the playback table holds %d rows, not 1",
           test_posstore_play_count(store));

    PlayPos got;
    expect(posstore_load_play(store, "./video10.mkv", &got),
           "the stored position did not come back: %s", util_last_error());
    expect(got.position_ms == 400 && got.duration_ms == 1000,
           "the stored position came back as %d ms of %d ms", got.position_ms, got.duration_ms);

    /* A run watched to the end starts from the beginning again. */
    expect(posstore_save_play(store, "video10.mkv", 1000, 1000),
           "the finished position was not stored: %s", util_last_error());
    expect(!posstore_load_play(store, "video10.mkv", &got),
           "a position at the end of the file was handed back");

    TextPos written = {5, 3, 20};
    expect(posstore_save_text(store, "notes.txt", &written),
           "the reading position was not stored: %s", util_last_error());
    expect(test_posstore_text_count(store) == 1, "the text table holds %d rows, not 1",
           test_posstore_text_count(store));

    TextPos back;
    expect(posstore_load_text(store, "notes.txt", &back),
           "the stored reading position did not come back: %s", util_last_error());
    expect(back.caret_line == 5 && back.caret_column == 3 && back.first_visible_line == 20,
           "the reading position came back as line %d col %d, top line %d",
           back.caret_line, back.caret_column, back.first_visible_line);

    /* A streamed animation is remembered by frame, not by millisecond. */
    FramePos held = {2, 4};
    expect(posstore_save_frame(store, "anim4.gif", &held),
           "the animation frame was not stored: %s", util_last_error());
    expect(test_posstore_frame_count(store) == 1, "the frame table holds %d rows, not 1",
           test_posstore_frame_count(store));

    FramePos back_frame;
    expect(posstore_load_frame(store, "anim4.gif", &back_frame),
           "the stored frame did not come back: %s", util_last_error());
    expect(back_frame.frame_index == 2 && back_frame.frame_count == 4,
           "the stored frame came back as %d of %d", back_frame.frame_index,
           back_frame.frame_count);

    posstore_destroy(store);
}

/* ------------------------------------ T13.31 every migration is recorded */

static void t13_31_migrations_recorded(void)
{
    Config* cfg = app_config(test_app());
    char* path = test_posstore_path();
    PosStore* store = posstore_create(path, cfg);
    expect(store != NULL, "the position store could not be created: %s", util_last_error());
    if (!store) { free(path); return; }

    expect(test_posstore_migration_count(store) == test_posstore_migration_total(),
           "the database recorded %d migrations, not %d",
           test_posstore_migration_count(store), test_posstore_migration_total());

    posstore_destroy(store);

    /* Opening the same file again applies nothing: the count stays put. */
    store = posstore_create(path, cfg);
    expect(store != NULL, "the position store could not be reopened: %s", util_last_error());
    if (store) {
        expect(test_posstore_migration_count(store) == test_posstore_migration_total(),
               "reopening the database added migrations: %d",
               test_posstore_migration_count(store));
        posstore_destroy(store);
    }

    free(path);
}

/* ------------------------------------ T13.32 a foreign database is rebuilt */

static void t13_32_foreign_database_rebuilt(void)
{
    Config* cfg = app_config(test_app());
    test_posstore_on();
    char* path = test_posstore_path();

    /* A file that is not a database at all. */
    expect(heap_write_file(path, "this is not a sqlite file", 22),
           "the probe file could not be written: %s", util_last_error());

    PosStore* store = posstore_create(path, cfg);
    expect(store != NULL, "the position store could not be created: %s", util_last_error());
    if (store) {
        expect(posstore_save_play(store, "probe.mkv", 50, 100),
               "the store could not rebuild the database: %s", util_last_error());
        expect(test_posstore_migration_count(store) == test_posstore_migration_total(),
               "the rebuilt database recorded %d migrations", test_posstore_migration_count(store));
        expect(test_posstore_play_count(store) == 1,
               "the rebuilt database holds %d playback rows", test_posstore_play_count(store));
        posstore_destroy(store);
    }

    /* A database carrying a migration this build does not know: deleted and
       rebuilt, so the remembered positions go with it. */
    store = posstore_create(path, cfg);
    expect(store != NULL, "the position store could not be created: %s", util_last_error());
    if (store) {
        expect(test_posstore_play_count(store) == 1, "the probe row is gone before the test");
        posstore_destroy(store);
        plant_foreign_migration(path);

        store = posstore_create(path, cfg);
        expect(store != NULL, "the position store could not be created: %s", util_last_error());
        if (store) {
            expect(posstore_save_play(store, "probe.mkv", 60, 100),
                   "the store could not rebuild the mismatching database: %s", util_last_error());
            expect(test_posstore_migration_count(store) == test_posstore_migration_total(),
                   "the rebuilt database recorded %d migrations", test_posstore_migration_count(store));
            expect(test_posstore_play_count(store) == 1,
                   "the rebuilt database holds %d playback rows", test_posstore_play_count(store));
            posstore_destroy(store);
        }
    }

    free(path);
}

/* ------------------------------------ T13.33 the toggles decide what is kept */

static void t13_33_toggles_gate_the_store(void)
{
    require_fixture_notes_txt();
    require_fixture_video10_mkv();
    Config* cfg = app_config(test_app());
    PosStore* store = probe_store();
    expect(store != NULL, "the position store could not be created: %s", util_last_error());
    if (!store) return;

    expect(test_posstore_clear(store), "the position tables could not be emptied");

    expect(posstore_wants_video_positions(cfg), "video positions are not switched on for this test");
    expect(posstore_wants_text_positions(cfg),  "text positions are not switched on for this test");

    config_set(cfg, "remember-video-position", "false");
    expect(!posstore_wants_video_positions(cfg), "the config switch did not take effect");
    expect(!posstore_save_play(store, "video10.mkv", 400, 1000),
           "a switched-off store wrote a playback position");
    expect(test_posstore_play_count(store) == 0,
           "the playback table holds %d rows with the switch off",
           test_posstore_play_count(store));

    TextPos pos = {1, 0, 0};
    config_set(cfg, "remember-text-position", "false");
    expect(!posstore_save_text(store, "notes.txt", &pos),
           "a switched-off store wrote a reading position");
    expect(test_posstore_text_count(store) == 0,
           "the text table holds %d rows with the switch off", test_posstore_text_count(store));

    posstore_destroy(store);
}

/* ------------------------------------ T13.34 a video resumes where it stopped */

static void t13_34_video_resumes(Window* win)
{
    require_fixture_seed64_png();
    require_fixture_video10_mkv();
    test_posstore_on();
    PosStore* store = window_posstore(win);
    expect(store != NULL, "the window owns no position store");
    if (!store) return;
    expect(test_posstore_clear(store), "the position tables could not be emptied");

    char* video  = fixture_path("video10.mkv");
    char* away   = fixture_path("seed64.png");

    expect(test_render_load(window_render(win), video), "video10.mkv did not come up");
    Video* first = media_video(render_media(window_render(win)));
    expect(first != NULL, "video10.mkv produced no playback object");
    if (!first) { free(video); free(away); return; }

    expect(test_video_wait_terminal(first, 900), "the decoder for video10.mkv never came to rest");
    video_seek(first, 400);
    expect(test_video_wait_seek(first, 400, 900), "the video did not reach 400 ms");

    /* Stepping away stores the offset; the item beyond it is the one that
       releases the video object. */
    expect(test_render_load(window_render(win), away), "seed64.png did not come up");
    PlayPos saved;
    expect(posstore_load_play(store, video, &saved), "leaving the video stored no position");
    expect(saved.position_ms == 400, "the stored position is %d ms, not 400", saved.position_ms);

    /* Coming back starts at that offset. */
    expect(test_render_load(window_render(win), video), "video10.mkv did not come up again");
    Video* again = media_video(render_media(window_render(win)));
    expect(again != NULL, "the video has no playback object after the second load");
    if (again) {
        expect(test_video_wait_terminal(again, 900), "the reopened decoder never came to rest");
        expect(video_position_ms(again) == 400, "the video restarted at %d ms, not 400",
               video_position_ms(again));
    }

    free(video);
    free(away);
}

/* ------------------------------------ T13.35 an animation resumes at its frame */

static void t13_35_animation_resumes(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_seed8_png();
    test_posstore_on();
    PosStore* store = window_posstore(win);
    expect(store != NULL, "the window owns no position store");
    if (!store) return;
    expect(test_posstore_clear(store), "the position tables could not be emptied");

    char* gif  = fixture_path("anim4.gif");
    char* away = fixture_path("seed8.png");

    expect(test_render_load(window_render(win), gif), "anim4.gif did not come up");
    Anim* anim = media_anim(render_media(window_render(win)));
    expect(anim != NULL, "anim4.gif produced no playback object");
    if (!anim) { free(gif); free(away); return; }

    anim_seek(anim, 2);
    expect(test_anim_wait_quiet(anim, 500), "the animation never settled on frame 2");
    expect(test_anim_frame_index(anim) == 2, "the animation sits at frame %d, not 2",
           test_anim_frame_index(anim));
    anim_set_playing(anim, false);   /* the frame that is stored is the one held */

    expect(test_render_load(window_render(win), away), "seed8.png did not come up");
    FramePos saved;
    expect(posstore_load_frame(store, gif, &saved), "leaving the animation stored no frame");
    expect(saved.frame_index == 2, "the stored frame is %d, not 2", saved.frame_index);

    expect(test_render_load(window_render(win), gif), "anim4.gif did not come up again");
    Anim* back = media_anim(render_media(window_render(win)));
    expect(back != NULL, "the reopened animation has no playback object");
    if (back) {
        /* The wait runs the pump and the harvest until the frame the resume
           asked for is the one on screen. */
        expect(test_anim_wait_quiet(back, 500), "the reopened animation never settled");
        expect(test_anim_frame_index(back) == 2, "the animation restarted at frame %d, not 2",
               test_anim_frame_index(back));
    }

    free(gif);
    free(away);
}

/* ------------------------------------ T13.36 a text pane resumes at its place */

static void t13_36_text_resumes(Window* win)
{
    require_fixture_scrollpair_txt();
    require_fixture_seed8_png();
    test_posstore_on();
    PosStore* store = window_posstore(win);
    expect(store != NULL, "the window owns no position store");
    if (!store) return;
    expect(test_posstore_clear(store), "the position tables could not be emptied");

    char* text  = fixture_path("scrollpair.txt");   /* 200 lines: far past one screen */
    char* away  = fixture_path("seed8.png");

    window_set_size(win, 640, 400);
    expect(test_render_load(window_render(win), text), "scrollpair.txt did not come up");
    TextView* pane = render_textview(window_render(win));
    expect(pane != NULL, "the text media produced no pane");
    if (!pane) { free(text); free(away); return; }

    test_textview_paint(pane);
    test_textview_scroll_to_line(pane, 120);
    test_textview_set_caret(pane, 972);   /* the start of line 121 (0-based 120) */

    expect(test_textview_first_visible_line(pane) == 120,
           "the pane scrolled to line %d, not 120", test_textview_first_visible_line(pane));

    expect(test_render_load(window_render(win), away), "seed8.png did not come up");
    TextPos saved;
    expect(posstore_load_text(store, text, &saved), "leaving the text stored no position");
    expect(saved.first_visible_line == 120 && saved.caret_line == 120 && saved.caret_column == 0,
           "the stored position is line %d col %d, top line %d",
           saved.caret_line, saved.caret_column, saved.first_visible_line);

    expect(test_render_load(window_render(win), text), "scrollpair.txt did not come up again");
    /* The saved place is put back when the pane is laid out, which a composite
       does: the pipeline is composited before the pane is read. */
    ui_invalidate(window_render(win));
    TextView* back = render_textview(window_render(win));
    expect(back != NULL, "the reopened text media has no pane");
    if (back) {
        test_textview_paint(back);
        expect(test_textview_first_visible_line(back) == 120,
               "the reopened pane starts at line %d, not 120",
               test_textview_first_visible_line(back));
        expect(test_textview_caret_line(back) == 120,
               "the caret came back on line %d, not 120", test_textview_caret_line(back));
    }

    free(text);
    free(away);
}

/* ------------------------------------ T13.37 a closed store keeps nothing */

static void t13_37_off_switch_means_no_file(void)
{
    require_fixture_video10_mkv();
    Config* cfg = app_config(test_app());
    config_set(cfg, "remember-video-position", "false");
    config_set(cfg, "remember-text-position", "false");

    char* path = test_posstore_path();
    PosStore* store = posstore_create(path, cfg);
    expect(store != NULL, "the position store could not be created: %s", util_last_error());
    if (store) {
        expect(!posstore_save_play(store, "video10.mkv", 10, 100),
               "a store with both switches off wrote a row");
        expect(test_posstore_play_count(store) == 0, "the playback table holds %d rows",
               test_posstore_play_count(store));
        posstore_destroy(store);
    }
    free(path);
}

const Test phase13_position_tests[] = {
    UNIT_TEST("T13.30", "positions round trip through the store",       t13_30_position_round_trip),
    UNIT_TEST("T13.31", "every migration is recorded once",             t13_31_migrations_recorded),
    UNIT_TEST("T13.32", "a database this app did not build is rebuilt", t13_32_foreign_database_rebuilt),
    UNIT_TEST("T13.33", "the toggles gate what is stored",              t13_33_toggles_gate_the_store),
    UNIT_TEST("T13.37", "switches off write nothing",                   t13_37_off_switch_means_no_file),
    INTEGRATION_TEST("T13.34", "a video resumes where it stopped",      t13_34_video_resumes),
    INTEGRATION_TEST("T13.35", "an animation resumes at its frame",     t13_35_animation_resumes),
    INTEGRATION_TEST("T13.36", "a text pane resumes at its place",      t13_36_text_resumes),
    TEST_TABLE_END
};
