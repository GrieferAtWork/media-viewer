# Change watch

`src/app/watch.c` / `src/app/watch.h` — monitoring of directories.

`ReadDirectoryChangesW` reads a directory, so a `ChangeWatch` is one directory: its
handle, its read thread, and the registrations of the files in it somebody cares
about. A registration is an opaque `WatchHandle` - a file name, a callback and its
cookie - and the same file may be registered several times, each with its own
handle. A `ChangeWatch` knows nothing about windows, media or the view order.

A window owns a `ChangeWatchManager` (`window_change_manager()`): the hash table of
the watches of its directories, keyed by directory name.

| manager call | what it does |
|---|---|
| `watch_manager_add(manager, path, callback, cookie)` | splits `path` into directory and file name, creates the watch of that directory when there is none, registers the file name there, returns the handle |
| `watch_manager_remove(manager, handle)` | ends that registration; the watch is finalized when its last one goes |
| `watch_manager_wait_reload(manager, path, timeout_ms)` | true when a file `path` was noticed within the timeout |

The table is touched by the thread that arms and disarms - the UI thread - never by
a watch thread. Only the registration list of a watch is guarded, by its own lock.

**Callbacks run on the watch thread**, and while that watch's lock is held, so a
callback must not add or remove registrations.

## Who registers what

| event | what happens |
|---|---|
| `media_create()` | registers the item's file with its owner window's manager - before its loader thread starts - and keeps the handle in `Media::_watch`; nothing is registered when `watch-changes` is off, so the handle is NULL |
| `media_destroy()` | releases that handle |
| `window_create()` | `watch_manager_init()` |
| `window_destroy()` | `render_fini()` first - the items release their registrations - then `watch_manager_fini()` |

Nothing is armed when `watch-changes` is off, when there is no path, or when the
directory is not on a disk: the pipe namespace opens as a handle, but
`GetFileType` says it is not a disk, so `\\.\pipe\...` engages no watch. Navigating
to another file in the same directory adds a registration to the watch that is
already there; only a new directory starts a new session.

## The session

A watch opens its directory with `FILE_LIST_DIRECTORY`, shared read/write/delete,
`FILE_FLAG_BACKUP_SEMANTICS` (required for a directory handle) and
`FILE_FLAG_OVERLAPPED`, and starts one thread for it. That thread reads with
`ReadDirectoryChangesW` filtered to changes in file name, size and last write,
into a 16 KB buffer.

Each entry in a batch is matched against every registration of the directory
(name length checked, case insensitive) and calls all of them.
`ERROR_NOTIFY_ENUM_DIR` - the buffer filled up - names nothing, so every
registration of the directory is told that something changed. Saving one file
arrives as several notifications - the truncation of an `fopen(... "wb")`, each
write changing the size and/or a preliminary `SetEndOfFile()` - it all depends
on how the program doing the saving was written. So what one would think of as
"one" save actually materializes as the many smaller steps it is made of.

Action mapping:

| notification | `WatchAction` |
|---|---|
| `FILE_ACTION_ADDED`, `FILE_ACTION_MODIFIED`, `FILE_ACTION_RENAMED_NEW_NAME` | `WATCH_CHANGED` |
| `FILE_ACTION_REMOVED`, `FILE_ACTION_RENAMED_OLD_NAME` | `WATCH_GONE` |

A notification calls the callbacks and then sets the watch's auto-reset change
event, so a waiter on that event sees what the callbacks saw.

## Ending a watch

The stop is never a race. The read is issued as overlapped I/O with a manual-reset
completion event, so the thread waits on `{read complete, stop}` rather than sitting
inside the OS:

1. `watch_fini()` sets `_stop` and joins the thread.
2. The thread wakes on the stop event, calls `CancelIoEx` with the `OVERLAPPED` it
   issued itself (it is either still pending or already done - the cancel cannot
   race with another issuer), and drains it with `GetOverlappedResult(..., TRUE)` so
   the `OVERLAPPED` is not freed before the read is truly finished.
3. The UI thread then closes the thread, both events and the directory handle, and
   releases the registrations.

No handle is ever closed from under a thread that is still reading it.

## What the window makes of a notification

The callback a media item registers posts `WM_CHANGE_WATCH` (`WM_APP + 1`, defined
in `window.h`) to its window: `wParam` the action, `lParam` a heap copy of the
path. The window's loop frees the string and calls `react_to_change`:

- `WATCH_CHANGED` → reload, but only when the path is one of the sides of the unit
  on screen: `input_execute_command(window, CMD_RELOAD)`. The rebuilt media objects
  inherit the view (`media_inherit_view()` → `transform_copy()`), so zoom, pan and
  zoom rule survive.
- `WATCH_GONE` → `vo_mark_deleted()` on the entry, then `render_step(+1)`, else
  `render_step(-1)`, else `render_clear_display()`.

Pending `WM_CHANGE_WATCH` messages are drained before `DestroyWindow()`.

## Test hooks

`test_watch_count()` (watches alive for a window),
`test_watch_registration_count()` (registrations across them) and
`test_watch_of_directory()` (the watch of a directory, or NULL). The same pointer
before and after a navigation means the watch and its thread were kept.

Tests: `src/app/tests/test_phase12_watch.c` - T12.1 (a rewritten file reloads),
T12.2 (one live watch, on the media file and its directory), T12.3 (navigation
re-arms), T12.4 (`watch-changes` off arms nothing), T12.5 (a deleted file moves the
cursor), T12.6 (the reload keeps zoom and pan), T12.7 (a named pipe engages no
watch), T12.8 (a directory keeps its watch when only the file changes), T12.9 (a
watch ends with its last registration).
