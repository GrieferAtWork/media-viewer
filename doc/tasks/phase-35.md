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

- `T35.1 the reader names its layers` — `dec_pdn` reports one `LayerState` per layer, in
  file order, with the name from `Layer+properties.name` (NULL when the file has none) and
  the visibility the file gives.
- `T35.2 a requested visibility is composited` — a `FrameInfo` request hides the layers it
  marks invisible; the picture matches the composite of the visible layers only.
- `T35.3 a meaningless request still decodes` — a request longer than the layer count, a
  shorter one, and a negative count all decode; the reported list is the file's layers and
  unmentioned layers keep the file's visibility.
- `T35.4 media without layers reports none` — a handler with no layers leaves the request
  array and count untouched and reports none.
- `T35.5 the Layers entry appears with layers` — the entry is absent for a layerless image,
  present for a layered one with the `CMD_ICON_LAYERS` glyph, and its sub-menu has one entry
  per layer, all enabled.
- `T35.6 the sub-menu names and marks every layer` — entries carry the layer name or the
  `Layer N` fallback, and the tick glyph where the layer is visible, none where it is not.
- `T35.7 a layer click composites the layer out` — invoking a layer entry hides it, the
  recomposed picture matches the file with that layer left out, and invoking it again
  restores it.
- `T35.8 a reload keeps the chosen visibility` — `CMD_RELOAD` after a toggle rebuilds the
  item with the same visibility.
- `T35.9 navigation resets the visibility` — navigating to another file and back decodes the
  layered file again: the layers read as the file describes them, not as the user left them.

**Commit.**
