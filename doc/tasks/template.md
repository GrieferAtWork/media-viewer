# Task template

Copy this file to `doc/tasks/phase-<N>.md` and fill in the placeholders. One file per
phase. Move it to `doc/tasks/done/` once its tests pass and the commit is made.

---

## Phase <N> — <short name of the capability>

**Goal:** <one line: what the user can do after this phase that they could not before>.

1. <implementation step: the module, the function, the data — what is built, not why>
2. <next step>
3. <edge case handling: what happens on failure, on empty input, on a mid-operation change>

**Tests**
- `T<N>.1 <name>` — <observable assertion: state, pixel region, or recorded stub call>.
- `T<N>.2 <name>` — <observable assertion>.
- `T<N>.3 <name>` — <failure path: bad input, missing file, closed handle>.
- `T<N>.4 <name>` — <config toggle off ⇒ the feature is inert>.

**Commit.**

---

## Filling rules

- **Steps** are ordered work items, one per line, present tense, no prose. Each step names the
  source file(s) it touches.
- **Tests** are a lower bound, not an upper bound: the implementation may add more. IDs are
  `T<phase>.<number>`, never renumbered, never removed. Function name `test_<phase>_<name>()`
  in `src/app/tests/test_phase<N>.c`.
- Each test states the assertion, not the setup: pixel/state checks via `expect()` /
  `expect_region_is()`, injected input via `ui_click_button()` / `ui_send_key()` /
  `ui_mouse_*()`, explicit waits via `*_wait_*()` — no sleeps, no polls, no wall-clock guesses.
- Side effects (Explorer, external open, audio) are stubbed in selftest mode; assert the
  recorded stub call.
- Cross-phase invariants touched by this phase get a test here too (see
  `doc/tasks/done/phase-0-16-guidelines.md`).
- `**Commit.**` means: `build.bat`, then `test.bat`, then `test.bat --release`, zero failures
  across the whole suite (old tests included), then commit.
- A phase is not done while any test fails; a failing test is fixed in the code, not in the test,
  unless the plan itself changed — record that in `doc/selftest.md`.
