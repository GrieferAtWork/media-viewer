## Phase 29 — AVIF files (`.avif`, `.avifs`)

**Goal:** An AVIF file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extensions `.avif` and `.avifs` are accepted.
- Decoding uses the provided library in `src\external\libavif`.
- The use of that library, and of `libdav1d` which it uses, is listed in
  `src\app\about_licenses.txt`.
- All AVIF features are supported: animation, alpha, and any file codec inside the
  container decoded to BGRA.

**Tests**

- `T29.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill -->
- ...

**Commit.**
