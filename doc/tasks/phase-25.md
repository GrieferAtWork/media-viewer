## Phase 25 — JPEG 2000 files (`.j2c`, `.j2k`, `.jp2`, `.jpf`, `.jpm`, `.jpg2`, `.jpc`, `.jpx`, `.jpt`)

**Goal:** A JPEG 2000 file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extensions `.j2c`, `.j2k`, `.jp2`, `.jpf`, `.jpm`, `.jpg2`, `.jpc`, `.jpx` and `.jpt`
  are accepted.
- The pixels come from libopenjpeg (`src\external\libopenjpeg`, built by
  `src\external\libopenjpeg\build.bat` to `src\external\libopenjpeg\lib\libopenjp2.lib`,
  public header in `src\external\libopenjpeg\include`), which is linked into the
  executable.
- OpenJPEG (2.5.4) is listed in `src/app/about_licenses.txt` as used for these files,
  such that the app satisfies the requirements from `src\external\libopenjpeg\src\LICENSE`.

**Tests**

- `T25.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill -->
- ...

**Commit.**
