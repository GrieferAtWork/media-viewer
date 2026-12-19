## Phase 33 — DirectDraw Surface files (`.dds`)

**Goal:** A DDS (DirectDraw Surface) file is recognised and shown as an image instead of
producing a "no decoder" message.

**Extra requirements**

- The extension `.dds` is accepted.
- The reference decoder in `src/external/reference-implementations/dds_image` is consulted
  during implementation.
- That reference decoder is listed in `about_license.txt` (`src/app/about_licenses.txt`).

**Tests**

- `T33.1` — every `.dds` name in the format table routes to the reader and the kind is image.
- `T33.2` — the `DDS ` + `7C 00 00 00` magic is conclusive, including under an unknown or `.txt` name; a PNG under a `.dds` name stays a PNG; a truncated header is reported.
- `T33.3` — `open` reports the declared width, height, one frame, one loop and seekability.
- `T33.4` — the channel masks decode RGBA, BGRA, RGB24, 5:6:5, 4:4:4:4 and 10:10:10:2; a format without an alpha mask is opaque.
- `T33.5` — a luminance or alpha format puts its single channel in red, green and blue.
- `T33.6` — BC1 blocks resolve indices 0..3, the transparent index and the midpoint.
- `T33.7` — BC2 stores a 4-bit alpha per texel; the colour stays the block's.
- `T33.8` — BC3 interpolates its two alpha endpoints.
- `T33.9` — a DX10 header names the format; an unknown dxgi code and BC4 report the reason.
- `T33.10` — a surface whose size is not a multiple of 4 keeps its clipped block row and column.
- `T33.11` — only the first mip level of a chain is read.
- `T33.12` — a header with a bad size, flags, pixel-format size, masks or fourcc reports why.
- `T33.13` — a header shorter than 128 bytes reports it.
- `T33.14` — pixel data cut short reports how many rows arrived.
- `T33.15` — cancellation stops the row walk and leaves no buffers.
- `T33.16` — frame 0 is copied while streaming and moved on the last call.
- `T33.17` — a `.dds` on screen is a still image.
- `T33.18` — a block-compressed surface on screen shows pixels.

**Commit.**
