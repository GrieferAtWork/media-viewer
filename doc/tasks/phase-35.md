## Phase 35 — Layer selection in the right-click menu

**Goal:** The right-click menu lists the layers of the current image and the user can
toggle each layer's visibility from it.

**Extra requirements**

- `FrameInfo` in `loader.h` carries
  - optional in-style info: the caller can specify layer visibility; when it does not,
    the decoder uses the visibility given by the file; formats/decoders without layer
    support ignore it.
  - optional out-style info: the available layers and their current visibility (when no
    in-style info is given: their default visibility) as used when composing the produced
    `Image*`.
- Decoders that don't support layers are not touched at all.
- A new right-click-menu entry forms a sub-menu with one item per layer of the current
  image; clicking an item toggles that layer's visibility.
- On opening, layer visibility is as defined by the image file.
- The chosen layer visibility survives a file-changed event or an F5 reload, like pan/zoom
  does; it is reset after navigation, even when the image stayed cached (also like pan/zoom).
- If a reload finds layers gone, added, reordered or renamed — i.e. what `FrameInfo` was
  given disagrees with what the file actually contains — the decoder may reset, fix or
  sanitize the visible-layer state. A decoder must accept meaningless input in `FrameInfo`
  and always produce sane output, falling back to defaults if needed.
- When the format/file provides no layers (no layer info from `FrameInfo`), the right-click-menu
  entry is either disabled or hidden, according to the `?`-operator in `menu-items`.
- By default the entry is identified `layers`, placed between `36."Pan"` and `-, show_in_explorer`,
  with `?` (default layout: `..., 36."Pan":{...}, layers?, -, show_in_explorer, ...`).
- Each sub-menu item shows
  - the layer's name, if the loader provides one; otherwise a fallback name based on the
    layer's index.
  - its current visibility as the entry's icon: blank when hidden, a checkmark when shown.
- The "Layers" entry has a new custom icon.
- Layer support is implemented for `dec_pdn.c/h`. Other decoders are out of scope.

**Tests**

- `T35.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill; don't fill when writing tasks -->
- ...

**Commit.**
