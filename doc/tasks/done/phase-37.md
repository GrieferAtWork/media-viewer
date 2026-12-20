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

- `T37.1 every frame of a codestream is a named layer` — decoding `jxl_layers.jxl` reports
  three entries in file order, named "Bottom", "Middle", "Top", each painted and each
  `file_visible`.
- `T37.2 all layers painted give the picture the file shows` — every pixel of the composite
  matches the pixel the frames blend to with all of them visible.
- `T37.3 a layer left out leaves the one below it` — the request that hides the middle layer
  yields that composite, and the report says which layers were painted.
- `T37.4 a layer blends only inside its crop` — `jxl_layers_add.jxl` composites the added
  frame over the base inside its 5x5 crop, outside it the base alone; hiding the added
  frame gives the base picture.
- `T37.5 a request past the last layer is taken sensibly` — five entries for a three-frame
  codestream compose the three frames; a negative count paints them all; a one-frame
  codestream reports no layers.
- `T37.6 an animation composites every frame with the request` — each frame of
  `jxl_layers_anim.jxl` decoded with a visibility request matches the blend of the frames
  up to it with that visibility, and reports the layers it walked.
- `T37.7 the layer menu lists a JPEG XL's layers` — a one-frame codestream has no "Layers"
  entry; `jxl_layers.jxl` has one with three entries named by the file, each with the
  painted glyph and reading visible.
- `T37.8 a layer click recomposes a JPEG XL` — invoking a layer entry flips the item's
  visibility, recomposes on the loader, keeps the same item, and the picture on screen is
  the composite without that layer.
- `T37.9 an animation keeps its layers while frames advance` — after the run walks its
  frames the item carries all three named layers; flipping one recomposes the frame on
  screen and the same visibility holds when the run moves to another frame.
- `T37.10 the band button lists the frames of a run` — the band carries the layer button for
  `jxl_layers_anim.jxl`; pressing it opens a list with one entry per frame named by the
  file, and a flip recomposes the frame shown.

**Commit.**
