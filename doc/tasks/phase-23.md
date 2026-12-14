## Phase 23 — JBIG files (`.jbg`, `.jbig`)

**Goal:** A JBIG file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extensions `.jbg` and `.jbig` are accepted.
- The pixels come from libjbig (`src\external\libjbig\lib\libjbig.lib`, built by
  `src\external\libjbig\build.bat`, public header in `src\external\libjbig\include`),
  which is linked into the executable.
- libjbig (JBIG-KIT 1.6) is listed in `src/app/about_licenses.txt`, such that the
  app satisfies requirements from `src\external\libjbig\src\COPYING`.

**Tests**

- `T23.1` — <!-- TODO: Implementer must fill -->
- ...

**Commit.**
