# Some text inputs do not accept typed text

Typing into certain edit controls does nothing; the "Media view-order filter" edit only plays
the system "Ding" beep when text is entered with the cursor placed at the start.

Do not brute-force this: find the actual API misuse. Check the edit's window styles, focus and
the messages forwarded to the control against their documentation, and correct how each API is
called.

## Guidance (applies to every task in `doc/tasks`)

- Nothing custom: use standard Windows APIs for the behaviour required.
- ALWAYS read the API documentation before using or fixing an API call
  (`"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`).
- Add self-test coverage that reproduces the bug and prevents regression
  (settings tests live in `src/app/tests/test_phase15*.c`).
