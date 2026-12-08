# "Reset to default" button has the wrong enabled state

Two problems with the per-key "Reset to default" button:

- It stays disabled when the current value differs from the key's default.
- Enabling is global instead of per-key: a single key whose staging value differs from the
  saved value enables the reset button for every key.

Enabled state is per key.

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`).
