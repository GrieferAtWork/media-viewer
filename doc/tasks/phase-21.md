## Phase 21 — PCX files (`.pcx`, `.pcc`, `.dcx`)

**Goal:** A PCX file is recognised and shown as an image instead of producing a
"no decoder" message; a multi-page PCX is shown as a sequence of frames.

**Extra requirements**

- The extensions `.pcx`, `.pcc` and `.dcx` are accepted.
- Multi-page files are accepted whatever the extension says.
- Multi-page files behave like `.ico` files: every page is a frame, with no frame
  times, so playback never advances on its own.
- Format details: `doc/references/wikipedia.PCX.txt`.

**Tests**

- `T21.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill -->
- ...

**Commit.**
