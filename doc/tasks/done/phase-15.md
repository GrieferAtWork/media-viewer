## Phase 15 — Settings dialog

1. GDI dialog exposing every config key (colour pickers, checkboxes, dropdowns, numeric fields with up/down buttons, etc.).
2. Apply on change: config object updated, dirty flag set, immediate re-render.

**Tests**
- `T15.1 complete_coverage` — the dialog's control list equals the config key list (compare programmatically; guarantees nothing is missing).
- `T15.2 live_apply` — changing the display background in the dialog changes the captured pixels immediately, without restart.
- `T15.3 persistence` — the change is written to the `.ini` and read back identically on a second run.
- `T15.4 invalid_input_reverts` — typing garbage keeps the previous value and records a warning.
- `T15.5 window_position_saved` — moving/resizing the window writes geometry only when `remember_position=true`.

**Commit.**
