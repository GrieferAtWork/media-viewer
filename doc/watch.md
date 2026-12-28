# Change watch

`src/app/watch.c` / `src/app/watch.h` — monitoring of directories.

`ReadDirectoryChangesW` reads a directory, so a `ChangeWatch` is one directory: its
handle, its read thread, and the registrations of the files in it somebody cares
about. A registration is an opaque `WatchHandle` - a file name, a callback and its
cookie - and the same file may be registered several times, each with its own
handle. A `ChangeWatch` knows nothing about windows, media or the view order.

A window owns a `ChangeWatchManager` (`window_change_manager()`): the list of the
watches of its directories, one per directory name.

| manager call | what it does |
|---|---|
| `watch_manager_add(manager, path, callback, cookie)` | splits `path` into directory and file name, creates the watch of that directory when there is none, registers the file name there, returns the handle |
| `watch_manager_remove(manager, handle)` | ends that registration; the watch is finalized when its last one goes |
| `test_watch_manager_wait_reload(manager, path, timeout_ms)` | true when a file `path` was noticed within the timeout |

The list is touched by the thread that arms and disarms - the UI thread - never by
a watch thread. Only the registration list of a watch is guarded, by its own lock.

**Callbacks run on the watch thread**, and while that watch's lock is held, so a
callback must not add or remove registrations.

## Who registers what

`media_create()` registers the item's file with its owner window's manager — before its
loader thread starts — and keeps the handle in `Media::_watch`; `media_destroy()`
releases it. Nothing is registered when `watch-changes` is off, so the handle is NULL.

Nothing is armed when there is no path or the directory is not on a disk: the pipe
namespace opens as a handle, but `GetFileType` says it is not a disk, so
`\\.\pipe\...` engages no watch. Navigating to another file in the same directory adds a
registration to the existing watch; only a new directory starts a new session.

## The session

A watch opens its directory with `FILE_LIST_DIRECTORY`, shared read/write/delete,
`FILE_FLAG_BACKUP_SEMANTICS` (required for a directory handle) and
`FILE_FLAG_OVERLAPPED`, and starts one thread for it. That thread reads with
`ReadDirectoryChangesW` filtered to changes in file name, size and last write,
into a 16 KB buffer.

Each entry in a batch is matched against every registration of the directory (name
length checked, case insensitive) and calls all of them. `ERROR_NOTIFY_ENUM_DIR` —
the buffer filled up — names nothing, so every registration of the directory is told
that something changed. One save arrives as several notifications (truncation, each
write, a preliminary `SetEndOfFile`), so a reload may be triggered several times.

Action mapping:

| notification | `WatchAction` |
|---|---|
| `FILE_ACTION_ADDED`, `FILE_ACTION_MODIFIED`, `FILE_ACTION_RENAMED_NEW_NAME` | `WATCH_CHANGED` |
| `FILE_ACTION_REMOVED`, `FILE_ACTION_RENAMED_OLD_NAME` | `WATCH_GONE` |

A notification calls the callbacks and then sets the watch's auto-reset change
event, so a waiter on that event sees what the callbacks saw.

## Ending a watch

The read is issued as overlapped I/O with a manual-reset completion event, so the
thread waits on `{read complete, stop}` instead of sitting inside the OS:

1. `watch_fini()` sets `_stop` and joins the thread.
2. The thread wakes, calls `CancelIoEx` on the `OVERLAPPED` it issued itself (still
   pending or already done — no other issuer to race with) and drains it with
   `GetOverlappedResult(..., TRUE)` so the `OVERLAPPED` isn't freed before the read is
   truly finished.
3. The UI thread closes the thread, both events and the directory handle, and releases
   the registrations.

No handle is ever closed from under a thread that is still reading it.

## What the window makes of a notification

The callback a media item registers posts `WM_CHANGE_WATCH` (`WM_APP + 1`, defined
in `window.h`) to its window: `wParam` the action, `lParam` a heap copy of the
path. The window's loop frees the string and calls `react_to_change`:

- `WATCH_CHANGED` → reload, but only when the path is one of the sides of the unit
  on screen: `input_execute_command(window, CMD_RELOAD)`. The rebuilt media objects
  inherit the view (`media_inherit_view()` → `transform_copy()`), so zoom, pan and
  zoom rule survive. A path that is not a side but sits in a preload slot gets that
  slot emptied (`split_cache_drop()`) and the caches synced (`split_preload_sync()`),
  so the next decode reads the file as it is now (`doc/split.md`).
- `WATCH_GONE` → `vo_mark_deleted()` on the entry, then `render_step(+1)`, else
  `render_step(-1)`, else `render_clear_display()`.

Pending `WM_CHANGE_WATCH` messages are drained before `DestroyWindow()`.

## Test hooks

`test_watch_count()` (watches alive for a window),
`test_watch_manager_registration_count()` (registrations across them),
`test_watch_registration_count(watch)` (registrations of one watch) and
`test_watch_of_directory()` (the watch of a directory, or NULL). The same pointer
before and after a navigation means the watch and its thread were kept.

Tests T12.1–T12.9 (`src/app/tests/test_phase12_watch.c`): reload on a rewrite, one
watch per directory, navigation re-arming, `watch-changes` off, a deleted file moving
the cursor, zoom/pan surviving a reload, a named pipe, a directory keeping its watch,
a watch ending with its last registration. See `doc/selftest.md`.
