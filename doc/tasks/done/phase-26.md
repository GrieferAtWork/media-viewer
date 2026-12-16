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

- `T26.1` — `.jxl` maps to the JPEG XL format, kind image, and the registry entry for
  it has a handler with `open`, `load`, `first`, `next`, `seek` and `close`.
- `T26.2` — the `FF 0A` codestream marker and the 12-byte container signature box are
  both recognised as JPEG XL.
- `T26.3` — opening reports the codestream's size, one frame and no looping.
- `T26.4` — an RGB codestream decodes to its colours.
- `T26.5` — a single-component codestream is used as the gray level.
- `T26.6` — a fourth component becomes the alpha channel.
- `T26.7` — a codestream wrapped in a container decodes to the same pixels.
- `T26.8` — a codestream cut short reports a decode failure instead of pixels: the
  signature-only file fails at `open`, the file cut inside the first frame fails at
  `first`.
- `T26.9` — bytes that match no JPEG XL rule under a `.jxl` name report an error.
- `T26.10` — a codestream header beats a `.txt` extension.
- `T26.11` — cancellation stops `open` and `first` and leaves no pixels behind.
- `T26.12` — a still reports `FRAME_DELAY_FOREVER`, `next` is `LOAD_END`, and the
  decoded pixels are the ones the caller passed in.
- `T26.13` — the preview pass runs on a codestream carrying no preview: no thumbnail
  is handed over, the image still decodes.
- `T26.14` — a `.jxl` file on screen renders as a still image (no play controls).
- `T26.15` — a codestream carrying a preview hands that preview over as a thumbnail;
  the full frame still decodes afterwards.
- `T26.16` — an animation delivers its frames in file order with the delay from the
  frame header, ends with `LOAD_END`, and replays identically through `first`.
- `T26.17` — `seek` lands on the requested frame, walking on from a seek continues
  where the seek stopped, and an index past the last frame reports an error.
- `T26.18` — an animated `.jxl` file on screen is multi-frame media and shows the
  Play/Pause control.

The fixtures are encoded by the vendored libjxl encoder (`libjxlenc.lib`), so
animations and embedded previews have fixtures too.

**Commit.**
