# Checkbox background is standard Windows gray

Checkbox controls paint their own background in the standard Windows gray.

Only the background colour changes. Do NOT re-introduce the earlier bug where checkboxes
render blank/not at all (see `doc/tasks/archive/checkboxes-blank-until-clicked.md`).

Handle the colour through `WM_CTLCOLORBTN`; check the documentation for exactly which button
styles use the returned brush.

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`).
