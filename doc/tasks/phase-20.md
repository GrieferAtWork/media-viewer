## Phase 20 — Camera raw through LibRaw (`dec_raw.c/h`)

**Goal:** A camera raw file — any format LibRaw identifies, i.e. `FMT_RAW` — is decoded
into pixels by a LibRaw handler instead of showing a "no decoder" message.

**Extra requirements**

- New decoder `src/app/decoder/dec_raw.c` / `dec_raw.h`.
- The decoder links to the `FMT_RAW` format: the `libraw` loader row routes `FMT_RAW`
  to it.
- The pixels come from `libraw` (`src\external\libraw\lib\libraw.lib`, already built by
  `src\external\libraw\build.bat`; the row's "raw" header probe already uses LibRaw's
  `identify()`).
- LibRaw is listed in `src/app/about_licenses.txt` (dual licence LGPL 2.1 / CDDL 1.0,
  notices in `src\external\libraw\src\LICENSE.LGPL` and `LICENSE.CDDL`).

**Tests**

- `T20.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill -->
- ...

**Commit.**
