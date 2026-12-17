# Task template

Copy to `doc/tasks/phase-<N>.md`, one file per phase. Move to `doc/tasks/done/` once its
tests pass and the commit is made.

---

## Phase <N> — <short name of the capability>

**Goal:** <what the user can do after this phase>.

**Extra requirements**

- <requirement exactly as the user stated it>

**Tests**

- `T<N>.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill; don't fill when writing tasks -->
- ...

**Commit.**

---

## Filling rules

- Brief as possible: the goal, plus only the extra requirements the user gave.
- No implementation layout: no filenames, modules, structs, function names, or code
  placement.
- Add nothing the user did not ask for: no edge-case rules, no design choices, no reasoning.
- Tests are filled during implementation
- Side effects (Explorer, external open, audio, interaction with other processes) are stubbed
  in selftest mode; assert the recorded stub call.
- `**Commit.**` means: `test.bat`, then `test.bat --release`, zero failures across the
  whole suite, then commit.
