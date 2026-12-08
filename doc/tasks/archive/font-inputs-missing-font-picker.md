# Font inputs are edits instead of font-picker buttons

Font fields are text edits. They should be buttons labelled with the current font name, and
clicking one opens the standard Windows font dialog (`ChooseFont` in `comdlg32.dll`).

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`).
