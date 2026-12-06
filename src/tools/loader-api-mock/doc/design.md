# Loader interface mock (`src/tools/loader-api-mock/loader_api.h`)

One struct per handler, one opaque context per open file. The consumer drives the
decoder step by step, so a handler never spawns a thread or blocks the UI. The
interface rules live in doc/loader.md; this file covers the mock.

Build/run: `src\tools\loader-api-mock\build.bat` (`debug` adds RTC1, the static
debug CRT and a leak report), then `tools\loader-api-mock\loader-api-mock.exe`.
The binary writes its fixtures (`loop.mock`, `forever.mock`, `still.mockstill`,
`big.mock`, `vector.mockvector`) into the current directory and self-checks 45
assertions.

## Mock specifics

- `open` reads only the header; frames come in row blocks (`MOCK_ROW_BLOCK = 32`).
  Peak memory is one frame plus the retained frame 0, never the file.
- `LOAD_END` belongs to `next` alone: it means "no frame to give", leaves `inout`
  exactly as it was, and repeats until `first` rewinds the frame cursor. An
  out-of-range `seek` index is `LOAD_ERROR`.
- Capability is which pointers exist: `next != NULL` is animated, `raster != NULL`
  is rasterized per paint, a handler is wired when `open && close && (first || raster)`.
  A still image has no `next`; a vector has only `raster`.
- Pixels: `first` with `last_call = true` transfers the frame-0 buffer to `out` and
  keeps nothing; otherwise the loader retains frame 0 and refills `out` in place.
  `next`, `seek` and `raster` leave the caller's Image owning the new frame, refilled
  in place when the dimensions match. The thumbnail sink owns the buffer it is handed.
- Cancel: every entry point that can take time takes `bool (*cancel)(void* cookie)`,
  consulted at each unit of work on the loader thread. A cancelled call returns
  `LOAD_CANCELLED` and sets no error text.
- Threading: the UI thread calls only `raster` (`const LoaderCtx*`, geometry only, no
  I/O); the loader thread calls everything else. Staging is a copy made by the UI.
- Errors: `LOAD_ERROR` puts the message in the calling thread's last-error slot.

## What the demo proves

Each section of `mock_consumer.c` checks one rule:

| Demo section | Rule exercised |
|---|---|
| streaming animation, `loops = 2` | frame 0 displayable immediately, frames arrive one at a time, one buffer reused across the run, END restarts for pass 2 and pauses at its end, restart and seek work |
| `loops = 0` | an endless animation never pauses |
| still image | `next == NULL` - no play/pause, one frame, nothing to seek |
| cancelled mid-decode | the predicate abandons `open` before the header and a decode after 3 work units; staging keeps the previous media, no error text |
| navigated away | two queued loads, only the newest runs |
| caller-cached frames | `last_call = true` transfers frame 0, the loader retains none |
| rasterized per paint | two paints at different zooms from one context, no cached bitmap |
