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

- `T<N>.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill; don't fill when writing tasks -->
- ...

**Commit.**
