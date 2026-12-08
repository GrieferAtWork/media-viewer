# Number edits have no up/down arrows

Numeric settings are plain text edits with no stepper.

Use the standard Win32 up-down (spin) control paired with the edit. Read the up-down control
documentation before wiring it.

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`).
