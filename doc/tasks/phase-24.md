## Phase 24 — Lerc files (`.lerc1`, `.lerc2`)

**Goal:** A `.lerc1` or `.lerc2` file is recognised and shown as an image instead of
producing a "no decoder" message.

**Extra requirements**

- The extensions `.lerc1` and `.lerc2` are accepted.
- The pixels come from liblerc (`src\external\liblerc\lib\liblerc.lib`, built by
  `src\external\liblerc\build.bat`, public header in `src\external\liblerc\include`),
  which is linked into the executable.
- liblerc (Lerc 4.3.1) is listed in `src/app/about_licenses.txt` as used for these
  files, such that the app satisfies requirements from
  `src\external\liblerc\src\LICENSE`.

**Tests**

- `T24.1` — <!-- TODO: Implementer must fill -->
- ...

**Commit.**
