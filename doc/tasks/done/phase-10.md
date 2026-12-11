## Phase 10 — Media view-order (Explorer integration)

**Goal:** navigate in the order Explorer shows the files, lazily, and fall back gracefully.

1. `vieworder.c`: STA thread (`CoInitializeEx(..., COINIT_APARTMENTTHREADED)`) → `IShellWindows` → find the view whose selection contains our file → `GetItemObject(SVGIO_ALLVIEW|SVGIO_FLAG_VIEWORDER)` → CIDA → heap-allocated path list. Thread exits when done.
2. **Test source injection:** `vo_seed(array_of_paths)`.
3. Filtering by enabled categories; initial file always kept; lazy population; snapshot frozen once complete.
4. Keep handles/references needed for "Show in Explorer", which (if still open) brings the original explorer window to the front and selects the current file (not testable), or spawns a new window for the containing folder, with the current file pre-selected.
5. Fallback when no Explorer context exists: treat the file as living alone (no siblings).

**Tests**
- `T10.1 filtering` — seeded list with `.exe`, `.png`, `.mp4`, `.txt`; with video disabled the `.mp4` is excluded but the initial file is always present.
- `T10.2 lazy_prev_next` — prev/next stay disabled until the neighbour is resolved (assert per-index resolved flags).
- `T10.3 frozen_snapshot` — after full load, re-enumerating does not change the order (assert snapshot hash).
- `T10.4 gone_sibling` — rename a fixture file mid-run, navigate to it ⇒ skipped, next live item shown, no crash.
- `T10.5 loop_config` — at the first/last item with loop enabled the wrap-around works; with loop disabled the button is disabled.
- `T10.6 origin_folder_recorded` — `test_last_explorer` equals the fixture folder after pressing `U`.
- `T10.7 thread_exits` — after load, the view-order thread has terminated (assert thread handle signalled).
- `T10.8 filtered_initial_file_included` — A file with an extension that is excluded by filtering, is still included in the view-order if it is currently shown.

**Commit.**
