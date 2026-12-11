## Phase 3 — Format detection + extensible loader registry

**Goal:** decide "what is this file" from extension and header, and route it to a handler.

1. `mediatype.c`: table of (extension set, magic byte rule) → `MediaKind` {IMAGE, TEXT, VIDEO, UNKNOWN}. Header sniffing implemented as a pure function over the first 64 bytes.
2. `loader.c`: `loader_find(kind)` → handler struct (open, load_frame, close, capabilities: supports_animation?, has_thumbnail?, etc.). Adding a format = adding one struct.
3. Explicit precedence rule: **header wins over extension** (extension only used when header is inconclusive).
4. Loaders and media-types are not runtime-extensible, but hard-coded.

**Tests** (pure header unit tests, no file I/O — fast and total)
- `T3.1 magic_table` — one case per supported format: `BM`, `PNG 89 50 4E 47 0D 0A 1A 0A`, JPEG `FF D8 FF`, GIF `GIF87a`/`GIF89a`, PPM `P3,P6`, PGM `P2,P5`, (PBM `P1,P4` unsupported for now), TGA signature, PSD `8BPS`, MP4 `....ftyp`, MKV `0x1A45DFA4`, AVI `RIFF...AVI`, FLV `FLV`, SVG `<svg` / `<?xml`, plain text heuristic.
- `T3.2 header_beats_extension` — file named `.txt` whose bytes are a PNG ⇒ IMAGE.
- `T3.3 unknown` — random bytes ⇒ UNKNOWN with an error string usable by the error view.
- `T3.4 truncated_headers` — 3-byte file, 0-byte file, 1-byte file each return a specific error, never crash.
- `T3.5 disabled_categories` — video disabled by config ⇒ video kinds map to "unsupported" (but the *initial* file is never filtered — tested later).

**Commit.**
