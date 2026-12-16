## Phase 27 — farbfeld files (`.ff`)

**Goal:** A farbfeld file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extension `.ff` is accepted.
- Layout:

  | Bytes | Description |
  |---|---|
  | 8 | `"farbfeld"` magic value |
  | 4 | 32-Bit BE unsigned integer (width) |
  | 4 | 32-Bit BE unsigned integer (height) |
  | [2222] | 4x16-Bit BE unsigned integers [RGBA] / pixel, row-major |

- The magic is the literal 8-byte ascii string `farbfeld`.
- Pixel channels are decoded as `betoh16(CHANNEL) / 257`.

**Tests**

- `T27.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill -->

**Commit.**
