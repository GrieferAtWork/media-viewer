# Text inputs do not auto-scroll to follow the caret

When the caret moves past the right edge of a text input, the text does not scroll to keep it
visible.

The standard edit style that provides this is `ES_AUTOHSCROLL`; controls created without it
don't scroll. Find which edit windows are created without it (see `create_control()` in
`src/app/ui_settings_layout.c`) and add the standard style. No custom scrolling or caret
tracking is allowed.

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`).
