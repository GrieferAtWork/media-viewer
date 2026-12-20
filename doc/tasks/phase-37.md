## Phase 37 — Layers in JPEG XL

**Goal:** A JPEG XL whose codestream is built from layers lists those layers in the layer
menu and the control-bar layer button, and the user toggles them the way they toggle the
layers of any other layered picture. A JPEG XL that has layers and animation at the same
time does both on screen.

**Extra requirements**

- The JPEG XL handler gains layer support, wired to the layering system the way the PDN
  handler is: the visibility the caller passes travels in `FrameInfo`, the picture is
  composited with it, and the handler reports back one entry per layer in file order with
  the visibility it painted and the one the file gives.
- The layers of a JPEG XL are its codestream frames taken uncoalesced; each carries the
  name, blending and cropping the file gives it. A picture composited with every layer
  visible is the frame the file itself displays.
- A JPEG XL supports both animation and layers, unlike PDN. The Loader API and the UI
  already account for that combination — the layer request travels with every frame the
  handler produces — so with an animation playing, the chosen visibility applies to the
  frames as they advance, and the layer list follows the media on screen.
- The layer selection is not reset every frame: while an animation plays, the visibility
  the user picked stays in effect from frame to frame; only navigation puts the file's
  visibility back.

**Tests**

- `T37.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill; don't fill when writing tasks -->
- ...

**Commit.**
