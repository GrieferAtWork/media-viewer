## Phase 38 — Dedicated PSD/PSB decoder (libopenpsd)

**Goal:** A `.psd` or `.psb` file shows the composited picture, and the user turns its
layers on and off exactly like they do for a PDN file: the layer button and the layer menu
list them, a click recomposes the picture.

**Extra requirements**

- The pixels come from libopenpsd (`src\external\libopenpsd`, built by
  `src\external\libopenpsd\build.bat`, headers in `src\external\libopenpsd\include\openpsd`).
- PSD/PSB have their own decoder: the existing route that sends `FMT_PSD` to the stb
  handler is removed, so stb handles no PSD file at all (including its PSD-only flattened
  preview path).
- `.psb` (large-format) files are recognised and decoded as PSD.
- Layers are toggleable the way the PDN handler does it: the visibility the caller passes
  travels in `FrameInfo`, the picture is composited with it, and the handler reports back
  one entry per layer in file order with the visibility it painted and the one the file
  gives.
- The file is read through `psd_stream_create_custom()`: the decoder feeds the library from
  its own stream, so the whole input file never has to stay resident in memory.
- The decoder supplies a thumbnail: the embedded flattened preview plane is handed over
  before the composited picture is ready, and a file with no preview plane simply has no
  thumbnail.
- The decoder has no dependency on stb: no stb header, entry point or library is used by
  it.

**Tests**

- `T38.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill; don't fill when writing tasks -->
- ...

**Commit.**
