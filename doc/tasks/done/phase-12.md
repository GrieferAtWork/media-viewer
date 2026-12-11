## Phase 12 — Change monitoring of the current file

**Goal:** auto-reload when the displayed file changes.

1. `watch.c`: `ReadDirectoryChangesW` on the current file's directory with a filter for exactly that filename; reload event; explicit `watch_wait_reload(timeout)` used by tests.
2. Re-arm on rename; stop watch when media changes to another directory.

**Tests**
- `T12.1 reload_on_write` — rewrite the fixture with a known new colour, wait for the reload event, assert new pixels.
- `T12.2 only_one_watch` — internal watch list length is exactly 1, and the watched directory is the current media's directory.
- `T12.3 navigation_rearms` — after navigating, the watch target follows the new file.
- `T12.4 monitoring_off` — config disables it ⇒ writing the file produces no reload event (assert no event within the wait timeout path, via a "watch active" flag).
- `T12.5 delete_detected` — deleting the watched file moves to the next item rather than crashing.
- `T12.6 reload_preserves_zoom` — pan/zoom survive an automatic reload.

**Commit.**
