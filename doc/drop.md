# Dropped files

`drop.c`, `drop.h`.

## The target

`window_create()` registers the window as a drop target twice over:

- `DragAcceptFiles(hwnd, TRUE)` — the shell route, which delivers `WM_DROPFILES`.
- `RegisterDragDrop(hwnd, &target._iface)` — the OLE route. `DropTarget` is its own
  object and its first field is the `IDropTarget`, so the object *is* the interface;
  the vtable is a static C struct of the seven `IDropTarget` methods.
  `RegisterDragDrop` needs `OleInitialize()`, which `main()` calls before any window
  exists (`CoInitializeEx` alone always yields `E_OUTOFMEMORY` here).

`WM_DROPFILES` → `drop_shell_files(window, (HDROP)wParam)`. `WM_CLOSE` calls
`drop_target_fini()` before `DestroyWindow`, which revokes the OLE registration;
`window_destroy()` also calls it while the `HWND` is still there.

`DropTarget._effect` holds the effect the current drag may have, computed in
`DragEnter` and echoed by `DragOver`; `DragLeave` clears it.

## What a drop does

`window_open_file(window, path)` is the whole effect: it finishes the render
pipeline, the change watch and the view order, re-initializes them, seeds the
order with the one file, shows it and starts the order walk. The window itself —
its `HWND`, size, position, controls — is untouched.

A drop that carries no usable file (no descriptor, only directories, no contents)
changes nothing and reports `DROPEFFECT_NONE`.

## The shell route

`drop_shell_files()` walks the `HDROP` list with `DragQueryFileW(hdrop, 0xFFFFFFFF,
NULL, 0)` for the count and `DragQueryFileW(hdrop, i, NULL, 0)` for each name's
length, opens the first entry that exists and is not a directory, and calls
`DragFinish()`.

## The OLE route

The formats are looked up by name: `CFSTR_*` constants are not predefined ids, so
`shell_format()` registers them with `RegisterClipboardFormat()` each time.
`DragEnter`/`DragOver` report `DROPEFFECT_COPY` when the data object offers
`CFSTR_HDROP` or `CFSTR_FILEDESCRIPTORW/A`, and `DROPEFFECT_NONE` otherwise.

1. `CFSTR_HDROP` as `TYMED_HGLOBAL` is the same `DROPFILES` block `WM_DROPFILES`
   carries, so `hdrop_first_file()` reads it with `DragQueryFileW` and the file is
   opened under its original path. The medium is released with `ReleaseStgMedium()`.
2. Without it, `CFSTR_FILEDESCRIPTORW` (falling back to `...A`) as `TYMED_HGLOBAL`
   gives a `FILEGROUPDESCRIPTORW/A`. The size is checked against `cItems` before any
   entry is read. Names become UTF-8; the first entry whose attributes lack
   `FILE_ATTRIBUTE_DIRECTORY` is the file.
3. `CFSTR_FILECONTENTS` with `lindex` = that entry's index, asked for as
   `TYMED_ISTREAM | TYMED_HGLOBAL`. A `GetData` failure means there is nothing to
   open.

Only route 2 leaves the viewer with a name and bytes but no path, so the contents
are streamed through a named pipe: `CreateNamedPipeW` with
`PIPE_ACCESS_OUTBOUND`, 64 KiB buffers, `PIPE_UNLIMITED_INSTANCES`, and the name
`\\.\pipe\media-viewer-<pid>\<dropped name>` — pipe names may contain `\`, so
the dropped name stays the basename (characters Windows refuses in it become
`_`). The pipe path is handed to `window_open_file()`; nothing is written to
disk.

The data object belongs to the thread that received the drop: `pipe_drop_path()`
calls `GetData` there and `medium_bits()` collects the medium into a `Buf` —
`buf_append` for the whole `HGLOBAL` block, or `buf_reserve` + `Read` of 64 KiB
straight into the buffer for a stream — stored as `DropFeed._bits`. `CreateThread`
then starts a feeder that touches nothing COM: `ConnectNamedPipe`, `WriteFile` in
64 KiB chunks, counting into `DropFeed._written`, then closing the write end and
`buf_free`ing the buffer.

The `DropTarget` owns the feed: `pipe_drop_path()` calls `feed_end()` first —
closing the previous pipe releases a feeder that never found a reader, then the
thread handle is waited on and closed — and `drop_target_fini()` calls
`feed_end()` again before revoking the registration.
