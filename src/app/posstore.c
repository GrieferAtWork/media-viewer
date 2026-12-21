#include "definc.h"

#include "posstore.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <windows.h>

#include "../external/sqlite/include/sqlite3.h"

#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
   One sqlite database per store, beside the exe and named after it. Each entry
   in k_migrations is one schema step, run in order; the text of a migration is
   its identity, so a changed migration is a different one. A file whose applied
   migrations do not match this list is deleted and built from scratch.
   doc/posstore.md.
   -------------------------------------------------------------------------- */

/* One row per migration this database ran, in the order it ran. */
static const char* const k_migration_table =
    "CREATE TABLE IF NOT EXISTS schema_migrations ("
    "  migration  TEXT PRIMARY KEY,"
    "  applied_at INTEGER NOT NULL"
    ");";

/* The schema, in the order it was introduced. A new table, column or index is a
   new entry at the end of this list. */
static const char* const k_migrations[] = {
    "CREATE TABLE IF NOT EXISTS play_positions ("
    "  path        TEXT PRIMARY KEY,"
    "  position_ms INTEGER NOT NULL,"
    "  duration_ms INTEGER NOT NULL,"
    "  saved_at    INTEGER NOT NULL"
    ");",

    "CREATE TABLE IF NOT EXISTS text_positions ("
    "  path               TEXT PRIMARY KEY,"
    "  caret_line         INTEGER NOT NULL,"
    "  caret_column       INTEGER NOT NULL,"
    "  first_visible_line INTEGER NOT NULL,"
    "  saved_at           INTEGER NOT NULL"
    ");",

    /* A streamed animation only holds the frame it is showing, so its stop is
       a frame index rather than a millisecond offset. */
    "CREATE TABLE IF NOT EXISTS animation_frames ("
    "  path        TEXT PRIMARY KEY,"
    "  frame_index INTEGER NOT NULL,"
    "  frame_count INTEGER NOT NULL,"
    "  saved_at    INTEGER NOT NULL"
    ");",

    /* The layer visibility a layered file was left with: one character per
       layer, in the order the file lists its layers. */
    "CREATE TABLE IF NOT EXISTS layer_states ("
    "  path        TEXT PRIMARY KEY,"
    "  visibility  TEXT NOT NULL,"
    "  saved_at    INTEGER NOT NULL"
    ");",

    /* A text document is remembered by the line at the top of its pane; the
       caret columns older databases carry are dropped. */
    "ALTER TABLE text_positions DROP COLUMN caret_line;"
    "ALTER TABLE text_positions DROP COLUMN caret_column;"
};

#define MIGRATION_TOTAL (int)countof(k_migrations)

static bool exec_sql(sqlite3* db, const char* sql)
{
    char* err = NULL;
    bool ok = sqlite3_exec(db, sql, NULL, NULL, &err) == SQLITE_OK;
    if (!ok) util_set_error("the position database could not be prepared: %s",
                            err ? err : "unknown error");
    if (err) sqlite3_free(err);
    return ok;
}

/* The file this store writes. With no path set, it is the sidecar named after
   the exe. Caller holds _lock. NULL when that name cannot be built. */
static const char* store_path_locked(PosStore* store)
{
    if (!store->_path) store->_path = heap_module_sidecar("db");
    return store->_path;
}

/* Open the file. NULL when it cannot be opened. */
static sqlite3* open_db(const char* path)
{
    if (!path) { util_set_error("could not name the position database"); return NULL; }

    /* The path is UTF-8; sqlite reads a wide name the way the rest of the app
       hands file names to the OS. */
    wchar_t* wide = wide_from_utf8(path);
    if (!wide) { util_set_error("out of memory for the position database path"); return NULL; }

    sqlite3* db = NULL;
    int rc = sqlite3_open16(wide, &db);
    free(wide);

    if (rc != SQLITE_OK) {
        util_set_error("could not open %s: %s", path_basename(path),
                       db ? sqlite3_errmsg(db) : "sqlite could not open the file");
        if (db) sqlite3_close(db);
        return NULL;
    }

    /* Several stores - one per window - can hold the same file open. */
    sqlite3_busy_timeout(db, 2000);
    return db;
}

/* Run the migrations this file is missing. false when the migrations it ran do
   not match the start of this app's list, or one of them failed. */
static bool run_migrations(sqlite3* db)
{
    if (!exec_sql(db, k_migration_table)) return false;

    /* The migrations already run, in the order they ran: the SQL text of a
       migration is its identity, so a changed statement is a different one. */
    int applied = 0;
    sqlite3_stmt* st = NULL;
    if (sqlite3_prepare_v2(db, "SELECT migration FROM schema_migrations ORDER BY rowid",
                           -1, &st, NULL) != SQLITE_OK)
        return false;

    while (sqlite3_step(st) == SQLITE_ROW) {
        const char* ran = (const char*)sqlite3_column_text(st, 0);
        if (applied >= MIGRATION_TOTAL || !ran || strcmp(ran, k_migrations[applied]) != 0) {
            sqlite3_finalize(st);
            return false;
        }
        ++applied;
    }
    sqlite3_finalize(st);

    for (int i = applied; i < MIGRATION_TOTAL; ++i) {
        if (!exec_sql(db, k_migrations[i])) return false;

        if (sqlite3_prepare_v2(db, "INSERT INTO schema_migrations (migration, applied_at)"
                                   " VALUES (?, ?)", -1, &st, NULL) != SQLITE_OK)
            return false;
        sqlite3_bind_text(st, 1, k_migrations[i], -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 2, (sqlite3_int64)time(NULL));
        bool ok = sqlite3_step(st) == SQLITE_DONE;
        sqlite3_finalize(st);
        if (!ok) return false;
    }

    return true;
}

/* Bring the database up: open, migrate. A file whose schema is not this app's is
   deleted and rebuilt. Caller holds _lock. */
static sqlite3* store_db(PosStore* store)
{
    if (store->_db) return store->_db;

    for (int attempt = 0; attempt < 2; ++attempt) {
        sqlite3* db = open_db(store_path_locked(store));
        if (!db) return NULL;

        if (run_migrations(db)) {
            store->_db = db;
            return db;
        }

        sqlite3_close(db);

        /* The last attempt opens a file that was just deleted, so it starts
           with the migrations this app knows. */
        wchar_t* wide = wide_from_utf8(store->_path);
        if (wide) { gle_warnif(!DeleteFileW(wide)); free(wide); }
    }

    return NULL;
}

/* The path that keys a row: the same file written two ways is one row. Caller
   frees it. */
static char* store_key(const char* path)
{
    app_assert(path != NULL);
    return heap_absolute_path(path);
}

void posstore_init(PosStore* store, Config* cfg)
{
    app_assert(store != NULL);
    app_assert(cfg != NULL);

    InitializeSRWLock(&store->_lock);
    store->_path   = NULL;
    store->_config = cfg;
    store->_db     = NULL;
}

void posstore_fini(PosStore* store)
{
    app_assert(store != NULL);

    AcquireSRWLockExclusive(&store->_lock);
    if (store->_db) sqlite3_close(store->_db);
    free(store->_path);
    ReleaseSRWLockExclusive(&store->_lock);

    DBG_memset(store, sizeof(*store));
}

const char* posstore_path(PosStore* store)   // [lock]
{
    app_assert(store != NULL);
    AcquireSRWLockExclusive(&store->_lock);
    const char* path = store_path_locked(store);
    ReleaseSRWLockExclusive(&store->_lock);
    return path;
}

bool posstore_wants_video_positions(Config* cfg)   // [lock]
{
    config_rlock(cfg);
    bool on = cfg->remember_video_position;
    config_runlock(cfg);
    return on;
}

bool posstore_wants_text_positions(Config* cfg)   // [lock]
{
    config_rlock(cfg);
    bool on = cfg->remember_text_position;
    config_runlock(cfg);
    return on;
}

bool posstore_wants_layer_states(Config* cfg)   // [lock]
{
    config_rlock(cfg);
    bool on = cfg->remember_layer_visibility;
    config_runlock(cfg);
    return on;
}

bool posstore_save_play(PosStore* store, const char* path,
                        int position_ms, int duration_ms)   // [lock]
{
    app_assert(store != NULL);
    app_assert(path != NULL);
    app_assert(position_ms >= 0);
    app_assert(duration_ms >= 0);

    if (!posstore_wants_video_positions(store->_config)) return false;

    AcquireSRWLockExclusive(&store->_lock);
    bool ok = false;
    sqlite3* db = store_db(store);

    if (db) {
        char* key = store_key(path);
        if (key) {
            sqlite3_stmt* st = NULL;
            const char* sql =
                "INSERT INTO play_positions (path, position_ms, duration_ms, saved_at)"
                " VALUES (?, ?, ?, ?)"
                " ON CONFLICT(path) DO UPDATE SET"
                "   position_ms = excluded.position_ms,"
                "   duration_ms = excluded.duration_ms,"
                "   saved_at    = excluded.saved_at";

            if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK) {
                sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(st, 2, position_ms);
                sqlite3_bind_int(st, 3, duration_ms);
                sqlite3_bind_int64(st, 4, (sqlite3_int64)time(NULL));
                ok = sqlite3_step(st) == SQLITE_DONE;
                if (!ok) util_set_error("could not store the position of %s: %s",
                                        path_basename(key), sqlite3_errmsg(db));
                sqlite3_finalize(st);
            }
            free(key);
        }
    }

    ReleaseSRWLockExclusive(&store->_lock);
    return ok;
}

bool posstore_save_text(PosStore* store, const char* path, int top_line)   // [lock]
{
    app_assert(store != NULL);
    app_assert(path != NULL);
    app_assert(top_line >= 0);

    if (!posstore_wants_text_positions(store->_config)) return false;

    AcquireSRWLockExclusive(&store->_lock);
    bool ok = false;
    sqlite3* db = store_db(store);

    if (db) {
        char* key = store_key(path);
        if (key) {
            sqlite3_stmt* st = NULL;
            /* The top line of the document is where every file starts: there is
               nothing to remember, so the row is removed instead of written. */
            const char* sql = top_line > 0
                ? "INSERT INTO text_positions (path, first_visible_line, saved_at)"
                  " VALUES (?, ?, ?)"
                  " ON CONFLICT(path) DO UPDATE SET"
                  "   first_visible_line = excluded.first_visible_line,"
                  "   saved_at           = excluded.saved_at"
                : "DELETE FROM text_positions WHERE path = ?";

            if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK) {
                sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
                if (top_line > 0) {
                    sqlite3_bind_int(st, 2, top_line);
                    sqlite3_bind_int64(st, 3, (sqlite3_int64)time(NULL));
                }
                ok = sqlite3_step(st) == SQLITE_DONE;
                if (!ok) util_set_error("could not store the reading position of %s: %s",
                                        path_basename(key), sqlite3_errmsg(db));
                sqlite3_finalize(st);
            }
            free(key);
        }
    }

    ReleaseSRWLockExclusive(&store->_lock);
    return ok;
}

/* true when `table` has a row for `path`; its columns after the key land in
   `out`, in order. Caller holds _lock and has an open database. */
static bool load_row(sqlite3* db, const char* path, const char* table,
                     int columns, int* out)
{
    char* key = store_key(path);
    if (!key) return false;

    char* sql = heap_format("SELECT * FROM %s WHERE path = ?", table);
    bool found = false;
    if (sql) {
        sqlite3_stmt* st = NULL;
        if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK) {
            sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(st) == SQLITE_ROW) {
                for (int i = 0; i < columns; ++i) out[i] = sqlite3_column_int(st, i + 1);
                found = true;
            }
            sqlite3_finalize(st);
        }
        free(sql);
    }
    free(key);
    return found;
}

bool posstore_load_play(PosStore* store, const char* path, PlayPos* out)   // [lock]
{
    app_assert(store != NULL);
    app_assert(path != NULL);
    app_assert(out != NULL);

    if (!posstore_wants_video_positions(store->_config)) return false;

    AcquireSRWLockExclusive(&store->_lock);
    bool found = false;
    sqlite3* db = store_db(store);

    if (db) {
        int values[2] = {0, 0};
        if (load_row(db, path, "play_positions", 2, values)) {
            /* A position at or past the end means the file was watched to its
               last frame: it starts from the beginning again. */
            if (values[0] > 0 && (values[1] <= 0 || values[0] < values[1])) {
                out->position_ms = values[0];
                out->duration_ms = values[1];
                found = true;
            }
        }
    }

    ReleaseSRWLockExclusive(&store->_lock);
    return found;
}

bool posstore_load_text(PosStore* store, const char* path, int* out_top_line)   // [lock]
{
    app_assert(store != NULL);
    app_assert(path != NULL);
    app_assert(out_top_line != NULL);

    if (!posstore_wants_text_positions(store->_config)) return false;

    AcquireSRWLockExclusive(&store->_lock);
    bool found = false;
    sqlite3* db = store_db(store);

    if (db) {
        int values[1] = {0};
        if (load_row(db, path, "text_positions", 1, values)) {
            /* A pane at the first line needs no stored place. */
            if (values[0] > 0) {
                *out_top_line = values[0];
                found = true;
            }
        }
    }

    ReleaseSRWLockExclusive(&store->_lock);
    return found;
}

bool posstore_save_frame(PosStore* store, const char* path, const FramePos* pos)   // [lock]
{
    app_assert(store != NULL);
    app_assert(path != NULL);
    app_assert(pos != NULL);
    app_assert(pos->frame_index >= 0);
    app_assert(pos->frame_count >= 0);

    if (!posstore_wants_video_positions(store->_config)) return false;

    AcquireSRWLockExclusive(&store->_lock);
    bool ok = false;
    sqlite3* db = store_db(store);

    if (db) {
        char* key = store_key(path);
        if (key) {
            sqlite3_stmt* st = NULL;
            const char* sql =
                "INSERT INTO animation_frames (path, frame_index, frame_count, saved_at)"
                " VALUES (?, ?, ?, ?)"
                " ON CONFLICT(path) DO UPDATE SET"
                "   frame_index = excluded.frame_index,"
                "   frame_count = excluded.frame_count,"
                "   saved_at    = excluded.saved_at";

            if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK) {
                sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(st, 2, pos->frame_index);
                sqlite3_bind_int(st, 3, pos->frame_count);
                sqlite3_bind_int64(st, 4, (sqlite3_int64)time(NULL));
                ok = sqlite3_step(st) == SQLITE_DONE;
                if (!ok) util_set_error("could not store the frame of %s: %s",
                                        path_basename(key), sqlite3_errmsg(db));
                sqlite3_finalize(st);
            }
            free(key);
        }
    }

    ReleaseSRWLockExclusive(&store->_lock);
    return ok;
}

bool posstore_load_frame(PosStore* store, const char* path, FramePos* out)   // [lock]
{
    app_assert(store != NULL);
    app_assert(path != NULL);
    app_assert(out != NULL);

    if (!posstore_wants_video_positions(store->_config)) return false;

    AcquireSRWLockExclusive(&store->_lock);
    bool found = false;
    sqlite3* db = store_db(store);

    if (db) {
        int values[2] = {0, 0};
        if (load_row(db, path, "animation_frames", 2, values)) {
            /* Frame 0 is where the run starts anyway; a frame index at or past
               the last frame belongs to a finished run. */
            if (values[0] > 0 && values[0] < values[1]) {
                out->frame_index = values[0];
                out->frame_count = values[1];
                found = true;
            }
        }
    }

    ReleaseSRWLockExclusive(&store->_lock);
    return found;
}

bool posstore_save_layers(PosStore* store, const char* path,
                          const LayerState* layers, int count)   // [lock]
{
    app_assert(store != NULL);
    app_assert(path != NULL);
    app_assert(layers != NULL);
    app_assert(count > 0);

    if (!posstore_wants_layer_states(store->_config)) return false;

    char* text = (char*)heap_alloc((size_t)count + 1);
    if (!text) { util_set_error("out of memory for the layer states"); return false; }
    for (int i = 0; i < count; ++i) text[i] = layers[i].visible ? '1' : '0';
    text[count] = '\0';

    AcquireSRWLockExclusive(&store->_lock);
    bool ok = false;
    sqlite3* db = store_db(store);

    if (db) {
        char* key = store_key(path);
        if (key) {
            sqlite3_stmt* st = NULL;
            const char* sql =
                "INSERT INTO layer_states (path, visibility, saved_at)"
                " VALUES (?, ?, ?)"
                " ON CONFLICT(path) DO UPDATE SET"
                "   visibility = excluded.visibility,"
                "   saved_at   = excluded.saved_at";

            if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK) {
                sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(st, 2, text, count, SQLITE_TRANSIENT);
                sqlite3_bind_int64(st, 3, (sqlite3_int64)time(NULL));
                ok = sqlite3_step(st) == SQLITE_DONE;
                if (!ok) util_set_error("could not store the layers of %s: %s",
                                        path_basename(key), sqlite3_errmsg(db));
                sqlite3_finalize(st);
            }
            free(key);
        }
    }

    free(text);
    ReleaseSRWLockExclusive(&store->_lock);
    return ok;
}

bool posstore_load_layers(PosStore* store, const char* path, LayerVis* out)   // [lock]
{
    app_assert(store != NULL);
    app_assert(path != NULL);
    app_assert(out != NULL);

    out->visible = NULL;
    out->count   = 0;

    if (!posstore_wants_layer_states(store->_config)) return false;

    AcquireSRWLockExclusive(&store->_lock);
    bool found = false;
    sqlite3* db = store_db(store);

    if (db) {
        char* key = store_key(path);
        if (key) {
            sqlite3_stmt* st = NULL;
            if (sqlite3_prepare_v2(db, "SELECT visibility FROM layer_states WHERE path = ?",
                                   -1, &st, NULL) == SQLITE_OK) {
                sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
                if (sqlite3_step(st) == SQLITE_ROW) {
                    const char* text = (const char*)sqlite3_column_text(st, 0);
                    int n = text ? (int)strlen(text) : 0;
                    bool* bits = (bool*)heap_alloc_zero((size_t)(n > 0 ? n : 1) * sizeof(bool));
                    if (bits) {
                        for (int i = 0; i < n; ++i) bits[i] = (text[i] == '1');
                        out->visible = bits;
                        out->count   = n;
                        found = true;
                    }
                }
                sqlite3_finalize(st);
            }
            free(key);
        }
    }

    ReleaseSRWLockExclusive(&store->_lock);
    return found;
}

bool posstore_delete_layers(PosStore* store, const char* path)   // [lock]
{
    app_assert(store != NULL);
    app_assert(path != NULL);

    AcquireSRWLockExclusive(&store->_lock);
    bool ok = false;
    sqlite3* db = store_db(store);

    if (db) {
        char* key = store_key(path);
        if (key) {
            sqlite3_stmt* st = NULL;
            if (sqlite3_prepare_v2(db, "DELETE FROM layer_states WHERE path = ?",
                                   -1, &st, NULL) == SQLITE_OK) {
                sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
                ok = sqlite3_step(st) == SQLITE_DONE;
                sqlite3_finalize(st);
            }
            free(key);
        }
    }

    ReleaseSRWLockExclusive(&store->_lock);
    return ok;
}

#ifndef WITHOUT_TESTS
static int count_rows(PosStore* store, const char* table)   // [lock]
{
    AcquireSRWLockExclusive(&store->_lock);
    int count = 0;
    sqlite3* db = store_db(store);

    if (db) {
        char* sql = heap_format("SELECT COUNT(*) FROM %s", table);
        if (sql) {
            sqlite3_stmt* st = NULL;
            if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK) {
                if (sqlite3_step(st) == SQLITE_ROW) count = sqlite3_column_int(st, 0);
                sqlite3_finalize(st);
            }
            free(sql);
        }
    }

    ReleaseSRWLockExclusive(&store->_lock);
    return count;
}

int test_posstore_play_count(PosStore* store)      { return count_rows(store, "play_positions"); }
int test_posstore_text_count(PosStore* store)      { return count_rows(store, "text_positions"); }
int test_posstore_frame_count(PosStore* store)     { return count_rows(store, "animation_frames"); }
int test_posstore_layer_count(PosStore* store)     { return count_rows(store, "layer_states"); }
int test_posstore_migration_count(PosStore* store) { return count_rows(store, "schema_migrations"); }

int test_posstore_migration_total(void) { return MIGRATION_TOTAL; }

bool test_posstore_clear(PosStore* store)   // [lock]
{
    app_assert(store != NULL);
    AcquireSRWLockExclusive(&store->_lock);
    bool ok = false;
    sqlite3* db = store_db(store);

    if (db) {
        char* err = NULL;
        ok = sqlite3_exec(db,
                          "DELETE FROM play_positions;"
                          "DELETE FROM text_positions;"
                          "DELETE FROM animation_frames;"
                          "DELETE FROM layer_states;",
                          NULL, NULL, &err) == SQLITE_OK;
        if (err) sqlite3_free(err);
    }

    ReleaseSRWLockExclusive(&store->_lock);
    return ok;
}

bool test_posstore_set_path(PosStore* store, const char* path)   // [lock]
{
    app_assert(store != NULL);
    app_assert(path != NULL);
    app_assert(path[0] != '\0');

    AcquireSRWLockExclusive(&store->_lock);
    char* copy = heap_strdup(path);
    bool ok = copy != NULL;
    if (ok) {
        if (store->_db) sqlite3_close(store->_db);
        store->_db = NULL;
        free(store->_path);
        store->_path = copy;
    }
    ReleaseSRWLockExclusive(&store->_lock);
    return ok;
}
#endif // !WITHOUT_TESTS
