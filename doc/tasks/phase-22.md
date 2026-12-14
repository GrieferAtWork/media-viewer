## Phase 22 — TIFF files (`.tif`, `.tiff`)

**Goal:** A TIFF file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extensions `.tif` and `.tiff` are accepted.
- The pixels come from `libtiff` (`src\external\libtiff\lib\libtiff.lib`, built by
  `src\external\libtiff\build.bat`, public headers in `src\external\libtiff\include\`),
  which is linked into the executable.
- libtiff (4.7.2) is listed in `src/app/about_licenses.txt`, with the notice in
  `src\external\libtiff\src\LICENSE.md`.

**Tests**

- `T22.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill -->
- ...

**Commit.**
