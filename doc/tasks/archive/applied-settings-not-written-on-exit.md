# Apply/Save changes are not written to the .ini on exit

`config_apply()` (`src/app/config.c`) counts the keys that moved into the live model but only
sets `g_dirty` when `config_normalize()` reports a change. Applying a staging copy therefore
leaves the config clean, so `config_write()` returns early on exit and nothing is saved.

Applying a stage marks the config dirty whenever any staged value differs from the live model.
The dirty flag is cleared only by a successful write.

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`; dirty-flag checks use
  `test_config_dirty()` in `src/app/config.c`).
