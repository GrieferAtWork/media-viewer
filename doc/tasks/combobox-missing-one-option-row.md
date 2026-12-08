# Select dropdowns are one row too short

Every dropdown is sized for one fewer option than it contains: 3 options get room for 2, so
the drop-down list shows a scrollbar.

Dropdown windows are created in `create_control()` in `src/app/ui_settings_layout.c`.

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`).
