## Phase 40 — Session restore after reboot

**Goal:** When Windows relaunches the app after a reboot, it comes back with the media it
was showing, the view-order it had, and the window at the position and state it had.

**Extra requirements**

- `RegisterApplicationRestart()` is called once at app start, before anything interesting
  happens, with a temp filename describing the app's session that is not yet written and
  that contains the app's process ID, so the filename is unique. The registered command
  line is `--restore-session=<temp-file>`.
- `--vo-seed-and-delete=FILE` is removed; `--vo-seed=` is `#ifndef WITHOUT_TESTS`-only.
- A new CLI argument `--restore-session=FILE` loads a session file, and deletes it once
  the load succeeded.
- When settings are applied in settings UI and the `reopen-after-restart` config changes, `RegisterApplicationRestart()`
  or `UnregisterApplicationRestart()` is called respectively.
- `WM_QUERYENDSESSION` no longer calls `RegisterApplicationRestart()`. It writes the session
  file to disk under the filename registered at app start (or when the setting was turned
  on), and does nothing when `reopen-after-restart` is off.
  - The `config_save()` call there does nothing when only the saved window position/state
    changed.
  - When more than the saved window position/state changed, the config is still written, but
    the saved window position/state written are the ones read when the file was opened.
  - Window position/state is saved in the session file: several running instances with
    windows at different positions do not write conflicting saved window positions.
- The session file holds what a view-order seed file holds, and more:
  - Window position/state
    - unlike the saved window position in the config, a snapped window (`IsWindowArranged`)
      saves its current position/size rather than its `rcNormalPosition`
    - the rest is saved as during a regular `remember_position` save: normal vs. maximized,
      and the normal position/size (restored when maximized at the time)
  - The currently displayed media, or the media pair when split-screen is active
  - All files of the current view-order, in that order (the vo-seed part)
- The session file need not be a text file: it may be binary and proprietary, optimised for
  fast reading and writing, and does not need to be human-readable.

**Tests**

- `T40.1 the session file name carries this process's id` — `heap_session_filename()` is
  `<temp>\media-viewer-session-<pid>.bin`, inside the temp directory.
- `T40.2 a session round-trips geometry, media and order` — the written file starts with the
  `MVS1` magic; reading it back gives the same maximized state, origin, client size, shown
  path, no description, and the order entry by entry in order.
- `T40.3 a split unit is recorded as a pair` — the shown path is the media pane's file and the
  description is the text beside it.
- `T40.4 restoring fills the order and shows the media` — into a window whose order and media
  were emptied, `session_restore()` puts the order back (closed, cursor on the shown file) and
  decodes that media.
- `T40.5 the session end writes the session file` — `WM_QUERYENDSESSION` creates the app's
  session file with the order and the shown media, registers no restart, and reading the file
  with `delete_after` removes it.
- `T40.6 no session file when the switch is off` — with `reopen-after-restart` false the
  handler writes nothing.
- `T40.7 the settings dialog arms and disarms the restart` — applying `reopen-after-restart=false`
  unregisters; applying it back registers a command line naming the session file.
- `T40.8 a geometry-only change is not saved at session end` — placement/size notes alone leave
  the `.ini` untouched.
- `T40.9 a saved config keeps the geometry it read` — with another key changed, the `.ini` is
  written, but with the placement loaded from the file rather than the live one.
- `T40.10 a foreign or truncated session is refused` — a file without the magic, and one cut
  after the magic, are rejected; both are deleted when asked.

**Commit.**
