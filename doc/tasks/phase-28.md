## Phase 28 — JPEG XR files (`.jxr`, `.hdp`, `.wdp`)

**Goal:** A JPEG XR file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extensions `.jxr`, `.hdp` and `.wdp` are accepted.
- Decoding uses the provided library in `src\external\libjxr`.
- The use of that library is listed in `src\app\about_licenses.txt`.

**Tests**

- `T28.1` — <observable assertion>. <!-- TODO: Implementer must fill -->
- ...

**Commit.**
