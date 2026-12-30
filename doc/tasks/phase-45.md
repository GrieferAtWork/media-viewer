## Phase 45 — GPU-rendered pan previews

**Goal:** A pan preview is drawn by the graphics device when the media on the pane is drawn by the
device, so the pane is never put aside just because a neighbour is being previewed.

**Extra requirements**

- Pan preview rendering is currently implemented for the CPU only. This phase is the second part:
  rendering it via the GPU (iff the current media is configured to also render via GPU).
- CPU rendering of previews is feature-complete; GPU rendering has to match it in terms of
  semantics.
- When GPU rendering is enabled for the current media item, its pane stays visible for the duration
  of a pan preview being drawn. Currently, the pane is hidden during pan preview, with rendering
  handled by the CPU for that duration. This hand-over should no longer happen (at this point).
- If a navigation happens, the pane continues to stay visible without ever being hidden, unless the
  next media item has a different render config, in which it may be hidden on navigate (see next point).
- In other words: the GPU pane being hidden/shown only happens during an actual navigation event,
  and even then: only once the new media becomes active, and only if the old vs. new media's kind
  have different render configs. This mode-switching behavior already exists when pan navigation
  for the used input device was configured as disabled.
- Special case: a text pane has exactly one render config — Scintilla. It is a library and its
  rendering mode is not configurable, so there is no GPU variant of it to compare against. Preview
  rendering of Scintilla text panes is already implemented and working.

**Tests**

- `T45.1 the pane stays up for a previewing pan` — a mouse pan that shows a neighbour
  leaves the media pane visible over the whole display area, its queued frame carries a
  preview, and a frame is presented; after the release the queued frame carries none.
- `T45.2 the device draws the same preview as the CPU` — the pixels the pane drew during
  a pan are the pixels the CPU composite paints for the same pan state, media, neighbour
  and background strip alike (tolerance 2).
- `T45.3 the strip holds the neighbour sampled nearest` — every pixel of the strip equals
  the texel the nearest kernel picks at its position in the preview's own view grid.
- `T45.4 a transparent preview keeps the checkerboard's phase` — a neighbour drawn with
  transparent pixels shows the checker tiles the display area's top-left anchors, on the
  device.
- `T45.5 the device letters a pictureless neighbour` — an unreadable neighbour produces no
  picture; the device draws its name, and ink covering more than ten pixels of the strip
  appears in the pixels it presents.
- `T45.6 the preview's picture is uploaded once` — repaints that keep the same neighbour
  standing there upload no further picture.
- `T45.7 a text neighbour stands on its own pane` — the device queues no preview for a
  `.txt` neighbour, the media pane stays visible, and the preview's pane window sits above
  the media pane's window in the z order.

**Commit.**
