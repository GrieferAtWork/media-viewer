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
- `T18.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill -->
- ...

**Commit.**
