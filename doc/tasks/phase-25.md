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

- `T25.1` — the nine JPEG 2000 extensions map to the JPEG 2000 format and the
  libopenjpeg handler is registered as an image decoder.
- `T25.2` — the JP2 signature box and a bare `FF 4F` codestream are both recognised.
- `T25.3` — opening reports the codestream's size, one frame, no looping.
- `T25.4` — an RGB codestream decodes to its colours.
- `T25.5` — a single component is used as the gray level.
- `T25.6` — a fourth component becomes the alpha channel.
- `T25.7` — a multi-tile codestream decodes whole.
- `T25.8` — a bare codestream (no container) decodes.
- `T25.9` — a codestream cut short is reported as a decode failure, not a crash.
- `T25.10` — bytes with no codestream under a `.jp2` name report an error.
- `T25.11` — the codestream header beats a `.txt` extension.
- `T25.12` — cancellation stops `open` and `first` and leaves no pixels behind.
- `T25.13` — non-streaming hands the decoded picture over to the caller.
- `T25.14` — a `.jp2` file on screen renders as a still image (no play controls).
- `T25.15` — a codestream in a `jp2c` box behind other boxes is found.
- `T25.16` — a `jp2c` box whose size is carried in the 64-bit field after a size of 1
  is found.

**Commit.**
