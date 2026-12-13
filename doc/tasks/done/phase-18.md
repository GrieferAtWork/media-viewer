## Phase 18 — Fallback view-order when no explorer window is found

**Goal:** when the viewer cannot read a view order from Explorer, the list of
media around the launched file is built by sorting the folder's files instead of
leaving the file alone, and the sorting is configurable.

**Extra requirements**
- Fallback view-order options: `none` (current behaviour: the image is alone),
  `alpha_asc`, `alpha_desc`, `version_asc`, `version_desc`, `created_asc`,
  `created_desc`, `modified_asc`, `modified_desc`, `size_asc`, `size_desc`.
- `version_*` means version-sort.
- `alpha_asc` is the order `FindNextFile()` returns entries in, so that ordering
  is streamed into the UI thread one entry at a time instead of being pre-loaded,
  sorted and handed over all at once.
- Loading for every alternate sorting still happens in the vo-loader thread: the
  UI is never blocked and the initial image is already displayed.
- Default: `modified_desc`. Existing behaviour maps to `none`.
- `test_attempt` overrides the config so the fallback view-order is `none` for
  every self-test run: tests that assume a lone file keep working unchanged;
  tests that exercise a sorting set it explicitly.
- A bool config enables/disables reading the order from Explorer (default true).
  When disabled, the fallback view-order is always consulted.

**Tests**
- `T18.1` — the two new keys exist, `view-order-fallback` defaults to
  `modified-desc`, `view-order-explorer` to `true`, the names are
  case-insensitive, and every self-test attempt runs with the fallback at
  `none`.
- `T18.2` — an invalid fallback value is rejected, keeps the previous mode and
  warns; `false` selects `none`.
- `T18.3` — `none` hands over no entry at all; a named mode does.
- `T18.4` — `alpha-asc` is the order the directory reports, handed over one
  entry at a time into an order the walk leaves open.
- `T18.5` — `alpha-desc` is that order reversed.
- `T18.6` — `version-asc`/`version-desc` read digits as numbers
  (`img1 < img2 < img10 < img100`).
- `T18.7` — `created-asc`/`created-desc` sort by creation time.
- `T18.8` — `modified-asc`/`modified-desc` sort by the last write; equal times
  fall back to the version-ascending name.
- `T18.9` — `size-asc`/`size-desc` sort by byte count.
- `T18.10` — only names passing the pattern join, the launched file joins
  whatever its name, and every entry is a path under its folder.
- `T18.11` — a subdirectory of the folder is not an entry.
- `T18.12` — with `view-order-explorer = false` the injected source list is
  ignored and the folder walk supplies the order.
- `T18.13` — a walk through `vo_start` lands the cursor on the launched file,
  navigates in the sorted order and enables Prev/Next.

**Commit.**
