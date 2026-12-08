# Inputs lock up when a change is invalid

When a change cannot be applied because it is invalid, a warning is shown at the bottom, but
the offending input stops accepting user input, so the problem cannot be fixed.

Inputs must never lock up or refuse input because of what they currently contain. Validation
reports the problem; it never disables or blocks the control.

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`).
