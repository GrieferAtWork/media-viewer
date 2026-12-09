# Missing TAB / SHIFT+TAB navigation between inputs

TAB and SHIFT+TAB do not move focus between the editable/clickable inputs in the settings dialog.

Use the standard dialog-manager traversal: give every editable control `WS_TABSTOP` and
create it in the order the fields appear on the panel. No custom focus handling.

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`).
