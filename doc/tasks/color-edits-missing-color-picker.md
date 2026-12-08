# Color edits cannot open the standard color picker

Clicking the color preview in a color edit does nothing.

Clicking the preview must open the standard Windows color picker dialog (`ChooseColor` in
`comdlg32.dll`), loaded lazily per the project's `LoadLibrary` convention.

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`).
