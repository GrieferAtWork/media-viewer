# Media view-order (`src/app/vieworder.c`, `src/app/vieworder.h`,
`src/app/vieworder_explorer.c`, `src/app/vieworder_fallback.c`)

The ordered list of files the viewer walks through, plus one current position.
The list is filled entry by entry and closed once the enumeration is done.

An order is a `ViewOrder` object the caller keeps storage for (`vieworder_init` /
`vieworder_fini`, see `doc/object.md`); any number of orders can live in one process.
`window.c` owns the order belonging to a window and hands it out with
`window_view_order(win)`. Fields are private to `vieworder.c` and are touched only
while the object's own `_lock` (an `SRWLOCK`) is held; functions marked `[lock]`
acquire it, so the UI thread and the enumeration thread cannot overlap inside an
order.

## State and API

| entry point | behaviour |
|---|---|
| `vieworder_init(order, window)` / `vieworder_fini(order)` | prepare the order the caller supplies / stop the walk, close the change event and end the instance |
| `vo_seed(order, paths, count, initial)` | replaces the list with heap copies of `paths` and marks it complete; the cursor lands on `initial` (or index 0 when it is not in the list); returns that index, -1 on failure |
| `vo_rebuild_start(order)` | empties the list for a fresh enumeration |
| `vo_append(order, path)` | adds one entry at the end, marked resolved; -1 when the order is closed or the allocation failed |
| `vo_freeze(order)` | closes the order: no entry is added afterwards |
| `vo_count(order)` / `vo_index(order)` / `vo_current_path(order)` / `vo_path_at(order, i)` / `vo_find(order, path)` / `vo_set_index(order, i)` | list and cursor; `vo_path_at` is the path at position `i`, NULL when out of range |
| `vo_is_resolved(order, i)` | entry `i` exists and was handed over by the enumeration; its file is expected to be there - the flag is cleared when navigation finds it gone |
| `test_vo_wait_resolved(order, i, ms)` / `test_vo_wait_complete(order, ms)` | wait on the order's change event, re-reading the predicate after every wake-up, until it holds or `ms` runs out; `test_vo_wait_complete` then joins the enumeration thread with the same timeout |
| `vo_has_prev(order)` / `vo_has_next(order)` | true when a *resolved* neighbour exists in that direction. A list of one file has no neighbour. The ends wrap onto the opposite end only when **loop view-order** is on **and** the order is complete |
| `vo_move(order, delta)` | advances by `delta`, stepping over entries whose file is gone (they are marked unresolved); returns the new path, NULL when there is no step to take |
| `vo_entry_at(order, dir, offset)` | the path `offset` steps away in direction `dir`, counted the same way as a neighbour: unresolved entries are stepped over, an end wraps only when the order is closed and looping is on; NULL when nothing is there |
| `vo_mark_deleted(order, path)` | clears the resolved flag of the entry holding `path` - the file is gone, so navigation skips it; false when the order has no such entry |
| `vo_rename(order, old_path, new_path)` | writes `new_path` into the entry holding `old_path` and marks it resolved; the cursor keeps its position. When the launched file is the one renamed, `_launched_path` follows it (matched case-insensitively). false when the order has no such entry |
| `test_vo_clear(order)` / `vo_shutdown(order)` | release the list, cursor becomes -1 |

Entries are heap strings owned by the order; callers keep their own copies.

The cursor follows the launched file as soon as it enters the list, so
navigation is possible while the enumeration is still running: Prev works as
soon as an entry before it exists, Next as soon as one after it is appended.
The wrapped end of an unfinished order has no neighbour - the far end is not
known yet. Each change posts a `WM_APP` to the window, so the control bar
re-reads the order as it grows.

## Filtering

`vo_name_matches(name)` is the only filter in the app: a candidate name has to
match the `;`-separated wildcard list of the `view-order-pattern` config
(`*` any run of characters, `?` exactly one, case-insensitive, whitespace
between items ignored). It is applied only while the order is being built - a
file that is opened is displayed whatever its name. The config is read under
`config_rlock()`/`config_runlock()`.

## The Explorer enumeration (`vieworder_explorer.c`)

Runs on its own STA thread, started by `vo_start(order, initial_path, foreground,
source_paths, source_count)`, where `foreground` is `GetForegroundWindow()`
captured as the first thing `main` does and `source_paths`/`source_count` stand in
for the shell view - NULL/0 in the app, a list in the self-test. `initial_path` is
stored absolute (`heap_absolute_path`), which is the spelling the appended entries
use. It walks `IShellWindows` and finds the view
holding the launched file with
a ladder: the selection of the foreground window, then the selection of any
Explorer window, then the contents of any Explorer window. At most one window
context (browser + view) is alive at a time. `vo_explorer_order(initial_path,
foreground, sink, sink_ctx, cancelled, cancelled_ctx, origin, origin_ctx)` hands
each entry it keeps to `sink(path, sink_ctx)` and the window of the view it found
to `origin(view_window, origin_ctx)`; `vieworder.c` passes `vo_sink_append` and
`vo_sink_origin`, both with the order as context. `cancelled(cancelled_ctx)`
decides whether the walk is still wanted: `vieworder.c` passes `vo_walk_stopped`,
true once the viewer window is gone.

The order is the view's own item list, read with `SVGIO_FLAG_VIEWORDER` through
`IDataObject::GetData` on `CFSTR_SHELLIDLIST`:

- element 0 of the CIDA is the folder the view shows; elements 1..`cidl` are
  **relative** PIDLs, combined with `ILCombine` before their paths are taken
  (`SHCreateItemFromIDList` + `GetDisplayName(SIGDN_FILESYSPATH)`, which returns
  nothing for namespace items such as a search-results folder);
- an item is the launched file when its PIDL is `ILIsEqual` to the parsed path
  **or** it resolves to the target's path - that path is resolved once per call
  and compared with each item, because search-result items are not equal to the
  PIDL `SHParseDisplayName` produces for the same file;
- every CIDA is bounds-checked (`cidl`, `aoffset[i] + 4`) before use;
- a PIDL's path comes from `SHCreateItemFromIDList` +
  `GetDisplayName(SIGDN_FILESYSPATH)`, which needs the DLLs in `preload_dlls`
  (`Windows.System.Launcher.dll`): `preloaded_dlls_init` loads each one from the
  system directory (`GetSystemDirectoryW`) at the start of
  `vo_explorer_order`/`vo_explorer_select`, `preloaded_dlls_release` frees them
  at the end.

Each entry passes `vo_name_matches(path_basename(path))`; the launched file is
handed to the sink whatever its name. `view-order-explorer = false` skips this
enumeration altogether, and so does the self-test, which has no Explorer view:
either way the fallback walk below supplies the order.
Every loop over Explorer windows and over an IDList array stops when the
cancellation check returns true: closing the app ends the enumeration.

`vo_set_origin(order, view_window)` - reached through the walk's `origin`
callback - remembers only the window: a view may be a virtual
folder with no path. `vo_explorer_select(window, file)` re-resolves that window
through `IShellWindows` and selects the file with
`IShellView::SelectItem(item, SVSI_SELECT | SVSI_FOCUSED | SVSI_DESELECTOTHERS)`
- the last flag drops whatever the view had selected before - then brings the
window to the front. Every item selection goes through `select_item(view, window,
item)`, which calls `restore_if_minimized(window)` before `SelectItem`: a
minimized view is not scrolled by `SVSI_ENSUREVISIBLE`, so it has to be shown
first. `restore_if_minimized(window)` reads `GetWindowPlacement` and calls
`ShowWindow(window, SW_RESTORE)` when the show state is
`SW_SHOWMINIMIZED`/`SW_SHOWMINNOACTIVE`, returning true only when the window is
no longer minimized afterwards; the self-test reaches it through the seam
`test_vo_explorer_restore(window)`. Both routes hand the item to
`select_item`, which clones the
PIDL first: it points into the target PIDL or into the locked CIDA, both of which
are released immediately after. The child PIDL comes from one of two routes:

- **fast path:** the view's folder - `IFolderView::GetFolder`, else
  `SHGetIDListFromObject` on the view itself - and `ILFindChild(folder, target)`
  for the item. One call, no item list read; it fails when the target is not a
  direct child of that folder.
- **fallback:** the view's own IDList array, walked as above. Needed for views
  whose items are not children of a plain folder, such as search results.

`show_in_explorer(app, file, origin_window)` (in `stubs.c`) uses that when the window
is still open. Otherwise it opens a temporary apartment with
`CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)` - `S_OK` when the thread was not
apartment-threaded yet (`CoUninitialize` closes it at the end), `S_FALSE` when it
already is - and calls `SHOpenFolderAndSelectItems` with the file's PIDL from
`ILCreateFromPathW`, which selects the item in its containing folder. In the
self-test both are recorded instead of performed.

## The fallback order (`vieworder_fallback.c`)

When no Explorer view order is available — `view-order-explorer = false`, no
shell view found, or the self-test — `vo_fallback_order(cfg, initial_path, sink,
sink_ctx, cancelled, cancelled_ctx)` walks the folder of the launched file with
`FindFirstFileW`/`FindNextFileW` on the same vo-loader thread and hands every
entry to the sink one at a time, in the order chosen by `view-order-fallback`:

| mode | order |
|---|---|
| `none` (self-test default) | nothing is walked; the launched file stands alone |
| `alpha-asc` | the order the directory reports the entries in, streamed as it comes |
| `alpha-desc` | that order reversed |
| `version-asc` / `version-desc` | `StrCmpLogicalW` on the basename (digits read as numbers), Explorer's own comparison; `ascii_version_cmp` when `shlwapi.dll` cannot be bound |
| `created-asc` / `created-desc` | creation time |
| `modified-asc` / `modified-desc` | last write |
| `size-asc` / `size-desc` | byte count |

Default: `modified-desc`.

Directories and `.`/`..` are not entries. Only names passing `vo_name_matches`
join, plus the launched file whatever its name. Every mode but the two alpha
modes collects the entries (with `GetFileAttributesExW` for the time/size keys),
sorts them with `qsort`, and then feeds them to the sink one by one; equal keys
fall back to a version-ascending name, so the order is fixed. `cancelled` is
checked before every entry, so closing the window ends the walk. The order is not
closed by the walk: `vieworder.c` freezes it after the last entry.

Ties aside, `alpha-asc` never sorts: it is the raw directory order, which is why
it needs no collection step.



## Seed files

The order can be handed to another process as plain text: one path per line.

| entry point | behaviour |
|---|---|
| `heap_temp_path()` (`util.c`) | `GetTempPathW` as a heap UTF-8 string, ending in `\` |
| `heap_vo_seed_filename()` | `<temp>\media-viewer-seed-<pid>.txt` |
| `app_set_seed_file(app, path)` / `app_seed_file(app)` (self-test builds) | a seed file of the app's own; unset by default |
| `vo_write_seed_file(path)` | writes one line per entry the list holds at that moment, in order. A still-running enumeration is neither waited for nor closed by the write |
| `vo_seed_from_file(path, initial, delete_after)` | replaces the order with the file's lines, verbatim: no filtering, no path resolution, no existence check. The line terminator (`\n`, with an optional preceding `\r`) is the only thing removed; an empty line is skipped. The order is closed and the cursor lands on `initial` (index 0 when it is absent). `delete_after` removes the file once it has been read in full. false when the file cannot be read or holds no path |

`WM_QUERYENDSESSION` in `window.c` uses them when `reopen-after-restart` is on:
the order is written to the app's seed file - `app_seed_file()` when the app has
one, `heap_vo_seed_filename()` otherwise - and the process registers
`"--vo-seed-and-delete=<seed>" "<file on screen>"` with
`RegisterApplicationRestart(..., RESTART_NO_CRASH | RESTART_NO_HANG)`
(`register_restart` in `stubs.c`). An order with no entries writes no seed file:
the command line then holds only the quoted file on screen. The handler also
calls `config_save()`, which writes nothing when the config is clean. Every step
is best-effort: a failure is ignored and the handler returns `TRUE`.

`--vo-seed=<file>` and `--vo-seed-and-delete=<file>` (`src/app/cli.c`) make the
viewer take its order from such a file instead of enumerating Explorer; when the
file cannot be read the normal enumeration runs.


## Tests

T3.5 (wildcards, default pattern covers every supported extension), T5.5/T5.8
(navigation via `vo_move` on a seeded list), T10.1–T10.10 (pattern filter, lazy
growth, closed order, always-included launched file, deleted siblings, loop
boundaries, "Show in Explorer", thread exit, neighbours while growing, a closed
window ending the enumeration), T10.20 (two orders are independent objects),
T10.11–T10.16 (seed files), T17.3 (`*.cur` and `*.ani` are pattern material),
T17.22 (a `.cur` and an `.ani` navigate with prev/next), T18.1–T18.13 (the
fallback modes, the Explorer switch, the folder walk end to end). See
`doc/selftest.md`.
