## Phase 18 — Fallback view-order: sorting the folder when Explorer has no view

**Goal:** when no Explorer view supplies the view-order, the viewer builds one from
the launched file's own folder in a configurable order (`modified_desc` by default)
instead of treating the file as the only item, and the Explorer-derived order can be
switched off entirely.

Orders the view-order can come from:

| source | when |
|---|---|
| Explorer view | `view-order-from-explorer` is on and a view holding the launched file is found |
| folder walk (`fallback-view-order`) | the Explorer walk finds no view, or `view-order-from-explorer` is off |

`fallback-view-order` values: `none`, `alpha_asc`, `alpha_desc`, `version_asc`,
`version_desc`, `created_asc`, `created_desc`, `modified_asc`, `modified_desc`.
Default: `modified_desc`. `none` is the file standing alone. `alpha_asc` is the order
`FindFirstFileW`/`FindNextFileW` hand back, so its entries reach the order one at a
time; every other value needs the whole listing first.

1. `src/app/config.h` / `src/app/config_keys.c`: `bool view_order_from_explorer;`
   (`"view-order-from-explorer"`, `CFG_BOOL`, default `true`) and `int fallback_view_order;`
   (`"fallback-view-order"`, `CFG_ENUM`, default `"modified_desc"`, ten values in the
   order listed above), both on the `list` tab, section `View order`, sub `Order`.
2. `src/app/vieworder_fallback.h` / `vieworder_fallback.c` (new): the directory walk.
   `bool vo_fallback_order(const char* initial_path, VoOrderSink sink, void* sink_ctx,
   VoCancelCheck cancelled, void* cancelled_ctx)` — `heap_parent_dir(initial_path)` as
   the pattern `<dir>\*`, `FindFirstFileW`/`FindNextFileW`, every name tested with
   `vo_name_matches`. Metadata comes from the `WIN32_FIND_DATAW` the walk already
   returns: `ftCreationTime`, `dwLastWriteTime`, `nFileSizeHigh`/`nFileSizeLow` — no
   second stat call per file.
3. `vo_fallback_order` streaming: read the config under `config_lock()`/`config_unlock()`.
   For `alpha_asc` each kept entry is handed to `sink` as it is found. For every other
   value the entries are collected into a heap array of
   `VoFallbackEntry { char* path; unsigned long long created; unsigned long long modified;
   unsigned long long size; }`, `qsort`ed, then handed to `sink` in sorted order. The
   array is sized from the number of entries actually collected; nothing is capped.
4. `vo_fallback_order` ordering keys: `alpha_*` compares the file name case-insensitively
   (`stricmp`); `version_*` compares it digit-run-aware; `created_*`/`modified_*` compare
   the `FILETIME` as a 64-bit value; `size_*` compares the 64-bit byte count. Every
   comparator falls back to the case-insensitive name, then to the full path, so equal
   keys still give a total order. `_asc` is ascending, `_desc` descending.
5. `src/app/vieworder_fallback.c`: `int vo_version_cmp(const char* a, const char* b)` —
   walk both names; a run of digits in both is compared by length then by digit text
   (no overflow, `007` and `7` are equal values and the shorter run comes first); a
   digit run against a non-digit sorts the digits first; other characters compare
   case-insensitively; the shorter name sorts first when the common prefix is equal.
6. `src/app/vieworder.c` `view_order_thread`: when `view-order-from-explorer` is on the
   Explorer walk runs as before (the self-test's `source_paths` stand in for the view).
   When it is off the walk is skipped and the order comes from `vo_fallback_order`; the
   origin view is still recorded when one is found, so "Show in Explorer" keeps working.
   When the walk reports no view, `vo_fallback_order` runs instead of the
   "the launched file stands alone" append. `none`, a directory that cannot be opened,
   and a cancelled walk all leave the file alone. The launched file is passed to the
   sink whatever its name, at its sorted position; for `alpha_asc` that is the position
   `FindNextFile` reaches it at. `vo_freeze` closes the order once the walk ends, so the
   order never changes after loading, whichever source it came from.
7. Self-test seam (`#ifndef WITHOUT_TESTS` in `vieworder_fallback.h`):
   `bool test_vo_fallback_capture(const char* dir, int order_kind, char*** out_paths,
   int* out_count)` runs the walk into a heap array of paths with the cancellation check
   always false, so the sort can be asserted without a window.
8. Fixtures: `src/app/tests/fixtures_vieworder.c` gains
   `fixture_write_named(dir, name, size_bytes)` and `fixture_set_times(path,
   created_ms, modified_ms)` (`SetFileTimeW` on a file created in the test's temp
   directory). Registered in `fixtures.c` before the first assertion.
9. Existing tests that rely on the file-alone fallback (`T10.4`, `T10.6`, `T7.x` nav
   tests that open a lone file in a folder with other media) set
   `fallback-view-order` to `none` before the walk, or assert the new default order.
   Record the change in `doc/selftest.md`.
10. Docs: `doc/vieworder.md` (the fallback walk, the two configs, the sort keys),
    `doc/config.md` (two rows, default `modified_desc`), `doc/index.md`,
    `doc/selftest.md`.

**Tests** — `src/app/tests/test_phase18_fallback_order.c`, table
`phase18_fallback_tests[]` registered in `tests/test_core.c`. Fixture folders stay at
the smallest size that proves the claim; the largest is the 1025-entry folder of
`T18.18`.

- `T18.1` — `fallback-view-order = none` on a folder with 3 matching files: the order
  holds only the launched file, the order is closed, and `vo_has_prev`/`vo_has_next`
  are both false.
- `T18.2` — `alpha_asc` on a fixture folder (`zebra.png`, `apple.png`, `Mango.png`)
  equals the `FindNextFile` sequence captured by `test_vo_fallback_capture`, entries
  arriving in that order through the sink (sink call count equals entry count before
  the sort step runs).
- `T18.3` — `alpha_desc` is `alpha_asc` reversed; `Mango.png` and `mango.png` tie on
  name and are ordered by full path.
- `T18.4` — `version_asc`: `img1.png`, `img2.png`, `img10.png`, `img9.png` sort as
  1, 2, 9, 10; `v007` and `v7` tie numerically, the shorter digit run first.
- `T18.5` — `version_desc` is `version_asc` reversed; `a10b` precedes `a1c` (digits
  before letters at the first difference).
- `T18.6` — `created_asc`/`created_desc` follow the `SetFileTimeW` values written by
  the fixture, oldest first and newest first respectively.
- `T18.7` — `modified_asc`/`modified_desc` follow `dwLastWriteTime`; a file whose
  creation is newer than another's modification is ordered by modification, not by
  creation.
- `T18.8` — `size_asc`/`size_desc` order by byte count; two files of the same size are
  ordered by name.
- `T18.9` — ties: identical timestamps and sizes give a stable order — name, then path;
  two runs of the same walk produce the same list.
- `T18.10` — the `view-order-pattern` filter still applies to the fallback walk: a
  `.dat` in the folder is not in the order; the launched `.dat` is, whatever its name.
- `T18.11` — the launched file sits at its sorted position, not at the end: opening
  `img2.png` from a folder of `img1..img5` puts the cursor at index 1 after the walk
  (`modified_desc` fixture with known times), and Prev/Next land on the neighbours the
  sort produced.
- `T18.12` — default: a freshly built config reports `fallback-view-order` =
  `modified_desc` and `view-order-from-explorer` = `true`; a folder with three files of
  known modification times yields the newest first.
- `T18.13` — `view-order-from-explorer = false`: a `vo_start` given a `source_paths`
  stand-in of two paths takes its order from the folder walk instead, in
  `fallback-view-order` order.
- `T18.14` — `view-order-from-explorer = false` keeps "Show in Explorer": the origin
  window is recorded when the walk finds a view, and the recorded stub call is checked.
- `T18.15` — streaming: the capture seam records the sink calls in call order. With
  `alpha_asc` and a 4-entry fixture the sink sees the four entries one at a time, in
  walk order. With `modified_desc` and the same fixture it sees nothing until the
  collection loop has ended, then all four in sorted order.
- `T18.16` — the initial image is on screen before the fallback walk finishes:
  `vo_start` returns, the render pipeline still holds the launched unit, and the
  control bar's Prev/Next stay clickable as the list grows.
- `T18.17` — cancellation: the seam's cancel check reports cancelled once 2 entries of
  a 6-entry fixture reach the sink; the walk stops, the order holds exactly those 2,
  matching the first 2 of the captured list, and a third append is refused
  (`test_vo_thread_exited`).
- `T18.18` — no fixed limits: a 1025-entry fixture folder sorts without truncation
  (`test_vo_fallback_capture` count = 1025); an entry name longer than 255 characters
  is kept whole.
- `T18.19` — a launched path whose directory cannot be opened (a bare file name in the
  root of a non-existent path, or the folder removed first) leaves the file alone with
  no error text set.
- `T18.20` — deleted entries are skipped the same way: with `alpha_asc`, `vo_mark_deleted`
  on a middle entry makes `vo_move` step over it; renaming an entry keeps its position.
- `T18.21` — `loop-vieworder` wraps at the ends of a fallback-built order once it is
  closed, and does not wrap while it is still growing.
- `T18.22` — `--vo-seed=<file>` still replaces the order verbatim and never runs the
  fallback walk.
- `T18.23` — both keys appear in the settings dialog's `View order` section, their
  defaults are written to and read back from the `.ini`, and an invalid enum value is
  rejected with the value list in the warning.

**Commit.**
