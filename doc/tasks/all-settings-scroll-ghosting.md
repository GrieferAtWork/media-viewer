# Scrolling the "All settings" tab ghosts controls

Scrolling the "All settings" tab leaves ghost copies of the controls behind: stale control
pixels stay on screen where the controls have moved to.

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`).
