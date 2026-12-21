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

- `T40.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill; don't fill when writing tasks -->
- ...

**Commit.**
