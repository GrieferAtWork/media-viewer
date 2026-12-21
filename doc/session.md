# Session restore after a reboot

A process that is alive when the OS ends its session (a reboot, a shutdown) can be
started again by the restart manager with the command line it registered. Media-viewer
uses that to come back with the state the run had: the window geometry, the media on
screen and the whole view order.

Source: `src/app/session.c`, `src/app/session.h`; the registration and the write are in
`src/app/main.c` and `src/app/window.c`; `RegisterApplicationRestart` /
`UnregisterApplicationRestart` go through `stubs.c`.

## The two halves

| moment | what happens |
|---|---|
| app start (`main.c`) | when `reopen-after-restart` is on, `register_restart()` registers `--restore-session="<session file>"` with `RESTART_NO_CRASH \| RESTART_NO_HANG`. The file name carries this process's id, so concurrent instances never share one |
| settings apply (`dialog/ui_settings.c`) | turning `reopen-after-restart` on registers the restart, turning it off calls `unregister_restart()` |
| session end (`window.c`, `WM_QUERYENDSESSION`) | with `reopen-after-restart` on, `session_write()` writes the session file named at start; with it off, nothing is written. The handler registers nothing - the registration already exists. It then calls `config_save_at_session_end()` and returns `TRUE`; every step is best-effort |
| relaunch (`main.c`) | `--restore-session=FILE` reads the snapshot, deletes the file once the read succeeded, notes its geometry in the config, and seeds the order and the shown media after the window exists. With no such flag, or an unreadable file, the normal startup runs |

`heap_session_filename()` gives `<temp>\media-viewer-session-<pid>.bin`;
`session_file_for(app)` is that, or the path the app was given (self-test builds set
one with `app_set_session_file()`).

## The file

Binary, magic `MVS1`, written in one pass:

| field | contents |
|---|---|
| magic | `MVS1` |
| flags | bit 0: window maximized |
| x, y | restored origin (device px), or the live rectangle of a snapped window |
| client w, h | logical (96 dpi) px, 0 when the window has no client area of its own |
| order count | number of view-order entries |
| shown path | the media-pane file on screen |
| description path | the other half of a split unit; empty without one |
| order paths | one per entry, in order |

Every int is a little-endian int32; every string is its byte count (int32) followed by
UTF-8 bytes. An empty string is a count of 0 and reads back as NULL.

`session_read()` accepts nothing that does not start with the magic and whose fields do
not fit the file; a rejected file is still deleted when `delete_after` is set.
`session_fini()` releases the snapshot.

## Geometry

`window_session_geometry()` reports what the session stores: the origin from
`GetWindowPlacement` (`rcNormalPosition`), or `GetWindowRect` for a snapped
(`IsWindowArranged`) window, whose normal position belongs to the monitor; the show
state; and the client size only while the window is neither maximized nor minimized.

On restore the geometry goes through `config_note_window_placement()` and
`config_note_window_size()`, so it applies only when `remember-position` is on.

## Config at the session end

`config_save_at_session_end()` writes the `.ini` only when a key other than the window
geometry changed. Geometry-only changes are not written at all: they live in the
session file, where several instances cannot conflict. When something else changed,
the file is written with the geometry the model read when it was loaded, never the live
one. `config_is_window_geometry_key()` classifies `window-x`, `window-y`,
`window-maximized`, `window-width` and `window-height`; `config_set_locked()` marks
which of the two dirty flags a change touches.

## Tests

T40.1–T40.10 (`src/app/tests/test_phase40_session.c`): the file name, a full round trip
of geometry + media + order, the split pair, restoring into an empty window, the
session end writing the file and registering nothing, nothing written when the switch
is off, the settings dialog arming and disarming the restart, the config skipping a
geometry-only change and keeping the loaded geometry otherwise, and foreign or
truncated files being refused. See `doc/selftest.md`.
