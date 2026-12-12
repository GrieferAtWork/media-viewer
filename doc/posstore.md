# Position store

`src/app/posstore.c`, `src/app/posstore.h`

Where each file was last left: the offset a video stopped at, the frame an
animation stopped on, and the caret line, caret column and top-most visible line
of a text document.

## The object

One `PosStore` per window, created by `window_create` and released by
`window_destroy`; `window_posstore(win)` hands it out. Its database file is
created the first time a position is written, not when the store is created.
Every entry point takes the store's own `SRWLOCK`, so any thread may call them:
the UI thread and the item's loader thread both do.

The file sits beside the exe and is named after it: `media-viewer-d.db` for the
debug build. Rows are keyed on the file's absolute path, resolved with
`heap_absolute_path`, so two spellings of one file are one row.

## The tables

| Table | Columns |
|---|---|
| `schema_migrations` | `migration` (the SQL text, the primary key), `applied_at` |
| `play_positions` | `path`, `position_ms`, `duration_ms`, `saved_at` |
| `text_positions` | `path`, `caret_line`, `caret_column`, `first_visible_line`, `saved_at` |
| `animation_frames` | `path`, `frame_index`, `frame_count`, `saved_at` |

Lines, columns and frames are 0-based. A video's stop is a millisecond offset; a
streamed animation holds only the frame it is showing, so its stop is a frame
index.

## Migrations

`k_migrations[]` is the schema as an ordered list of statements, terminated by
NULL. Bringing the database up:

1. `schema_migrations` is created if it is missing.
2. Every row of that table is read in the order it was written. The SQL text of
   a migration is its identity: a changed statement is a different migration.
3. Rows that match the start of `k_migrations` and are missing from the file are
   run and recorded.
4. A file with more rows than the app has migrations, or with rows in a
   different order, is deleted and rebuilt from the app's list. The open fails
   twice at most: the second attempt opens the file that was just deleted.

## When positions are written

- `media_remember_position` (called by `split.c` when a side of the pipeline is
  replaced): the video's `video_position_ms`, else the animation's current frame,
  else the text pane's caret and top line. It runs before the replacement item
  is created, so the new object reads the value the old one just wrote.
- `video_destroy` and `anim_destroy` write the same values again as their objects
  are released, which covers the app closing.

`saved_at` is the unix time of the write.

## When positions are read

- `video_open`: after the container is open, a stored offset is issued as a seek
  before the first frame is handed to the screen.
- `anim_create`: `anim_seek` to the stored frame.
- `media_apply_stage`: after a text document lands in its pane,
  `textview_set_view_position` puts the caret and the top line back.

A stored offset counts only when it is `> 0` and, if the file reports a duration,
strictly less than it; a stored frame only when it is `> 0` and below the frame
count: a run watched to its end starts over. Values outside the document are
clamped by the text pane.

## Config switches

`remember-video-position` and `remember-text-position` (both `true` by default)
gate writes and reads of the respective kind. With a switch off, the store is
never opened and nothing is written. The self-test suite pins both to `false`
before every test and points every test window's store at `positions.db` in its
private directory (`build\selftest\media\private-<test id>-<thread id>`) through
`test_posstore_set_path()`, so the sidecar beside the exe is never used by a run.
