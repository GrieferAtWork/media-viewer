# "Save" does not close the settings dialog

`SET_ID_SAVE` calls the same path as `SET_ID_APPLY` (`src/app/ui_settings.c`: both go to
`settings_apply()`; Save only adds the .ini write). The dialog stays open after Save.

Save commits the stage, writes the .ini and closes the settings window. Apply commits the stage
and keeps the window open.

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`).
