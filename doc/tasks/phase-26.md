## Phase 26 — JPEG XL files (`.jxl`)

**Goal:** A JPEG XL file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extension `.jxl` is accepted.
- The pixels come from libjxl (`src\external\libjxl`, built by
  `src\external\libjxl\build.bat` to `src\external\libjxl\lib\libjxl.lib`, public
  headers in `src\external\libjxl\include\jxl`), which is linked into the executable.
- libjxl (v0.13.0) and the libraries vendored under `src\external\libjxl\src\third_party`
  that it uses for this — highway, skcms and brotli — are listed in
  `src/app/about_licenses.txt` as used for these files, such that the app satisfies the
  requirements from `src\external\libjxl\src\LICENSE`, `src\external\libjxl\src\PATENTS`,
  `src\external\libjxl\src\third_party\highway\LICENSE`,
  `src\external\libjxl\src\third_party\skcms\LICENSE` and
  `src\external\libjxl\src\third_party\brotli\LICENSE`.

**Tests**

- `T26.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill -->
- ...

**Commit.**
