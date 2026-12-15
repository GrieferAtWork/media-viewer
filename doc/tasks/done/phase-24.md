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

- `T24.1` — `.lerc1`/`.lerc2` map to the Lerc format and the liblerc handler is
  registered as an image decoder.
- `T24.2` — opening reports the blob's dimensions, one frame, no looping.
- `T24.3` — interleaved RGB values decode as those colours.
- `T24.4` — an 8-bit sample is used as the gray level as-is.
- `T24.5` — three bands are the three colour planes.
- `T24.6` — a fourth value per pixel becomes the alpha channel.
- `T24.7` — pixels the blob mask marks invalid are transparent.
- `T24.8` — wider data types are scaled from the blob's own value range.
- `T24.9` — a blob written by an older codec version decodes.
- `T24.10` — the Lerc 1.0 blob (`world.lerc1`) decodes, extremes included.
- `T24.11` — a truncated blob is reported as a decode failure, not a crash.
- `T24.12` — bytes with no blob key under a `.lerc2` name report an unknown format.
- `T24.13` — the blob key beats a `.txt` extension.
- `T24.14` — cancellation stops `open` and `first` and leaves no pixels behind.
- `T24.15` — non-streaming hands the decoded picture over to the caller.
- `T24.16` — a `.lerc2` file on screen renders as a still image (no play controls).

**Commit.**
