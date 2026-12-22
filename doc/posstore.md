# Position store

`src/app/posstore.c`, `src/app/posstore.h`

Where each file was last left: the offset a video stopped at, the frame an
animation stopped on, the top-most visible line of a text document, and which
layers of a layered picture were shown.

## The object

One `PosStore` per window, held inside the window object: `window_create` sets it
up with `posstore_init` and `window_destroy` ends it with `posstore_fini`;
`window_posstore(win)` hands it out. With no path set, the store names its own
file the first time one is needed - the sidecar named after the exe - and that
file is created the first time a position is written, not when the store is set
up. `test_posstore_set_path()` points a store at another file. Every entry point
takes the store's own `SRWLOCK`, so any thread may call them: the UI thread and
the item's loader thread both do.

Rows are keyed on the file's absolute path, resolved with `heap_absolute_path`,
so two spellings of one file are one row.

## The tables

| Table | Columns |
|---|---|
| `schema_migrations` | `migration` (the SQL text, the primary key), `applied_at` |
| `play_positions` | `path`, `position_ms`, `duration_ms`, `saved_at` |
| `text_positions` | `path`, `first_visible_line`, `saved_at` |
| `animation_frames` | `path`, `frame_index`, `frame_count`, `saved_at` |
| `layer_states` | `path`, `visibility` (one `0`/`1` character per layer), `saved_at` |

Lines, columns and frames are 0-based. A video's stop is a millisecond offset; a
streamed animation holds only the frame it is showing, so its stop is a frame
index. A text row exists only for a document whose pane is scrolled past its
first line. A layer row exists only for a picture whose visibility differs from
what the file itself describes; putting the layers back to the file's own deletes
the row.

## Migrations

`k_migrations[]` is the schema as an ordered list of statements. Bringing the
database up:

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
  replaced, and by `media_destroy` before the item is handed to its loader thread):
  the video's `video_position_ms`, else the animation's current frame, else the
  text pane's top line. Writing the top line of a text document (line 1, index 0)
  deletes its row instead of writing one. It runs while the item's window is still
  there, so the write is done before the object that plays the media is closed.
- `media_remember_layers` (called at the same two moments): the visibility of every
  layer of a layered picture. An item whose layers were never touched writes
  nothing; one whose layers came back to the file's own deletes its row; otherwise
  the row is written.

`saved_at` is the unix time of the write.

## When positions are read

- `video_open`: after the container is open, a stored offset is issued as a seek
  before the first frame is handed to the screen.
- `anim_create`: `anim_seek` to the stored frame.
- `media_apply_stage`: after a text document lands in its pane,
  `textview_set_top_line` scrolls to the stored line and puts the caret at its
  start.
- `loader_decode`: before the first picture of a layered file is composed, a stored
  visibility is passed to the decoder as the load's own layer request, so the very
  first picture already shows it. Only a handler with `LOADER_CAP_LAYERS` is asked
  (`doc/loader.md`); for any other media the store is not opened at all. An item
  taken back out of a preload slot gets the same through `media_layers_restore`,
  which recomposes only when the stored state differs from what the item already
  carries.

A stored offset counts only when it is `> 0` and, if the file reports a duration,
strictly less than it; a stored frame only when it is `> 0` and below the frame
count: a run watched to its end starts over. A stored text line counts only when
it is `> 0`; the pane clamps it to the document.

## Config switches

`remember-video-position`, `remember-text-position` and
`remember-layer-visibility` (all `true` by default) gate writes and reads of the
respective kind. With a switch off, the store is never opened and nothing is
written. The self-test suite pins all three to `false` before every test and points every test window's store at `positions.db` in its
private directory (`build\selftest\media\private-<test id>-<thread id>`) through
`test_posstore_set_path()`, so the sidecar beside the exe is never used by a run.
