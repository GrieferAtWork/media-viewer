## Phase 39 — Remembered layer visibility

**Goal:** The layer selection of a layered file is kept after the file leaves the screen
and put back the next time it is opened; a selection that differs from the file's own is
marked, and the user can restore the file's defaults with a middle-click on the layer
button.

**Extra requirements**

- The layer selection of layered media is saved in the sqlite database when the media goes
  away, the way video/animation timestamps are stored.
- A new config controls the feature, default `true`, in the same style as
  `remember-video-position` and `remember-text-position`.
- With the feature enabled:
  - if the file has layers, `media_destroy()` saves the current layer state:
    - if the layer state was never changed since the file was opened (it still matches the
      file defaults, or a previously saved state — i.e. it is not "dirty"): nothing extra
      happens, no database call
    - if the then-active state matches the file's defaults: the file's record is deleted
      from the database
    - otherwise: the record is upserted
  - when a file of a format that supports layers is loaded — or was preloaded and is
    brought on-screen, which today has code that explicitly resets the layers to the file
    defaults — a saved layer state is used instead of the file's defaults when one exists
  - a saved layer state is applied during the **first** load: no extra recompose
    operation; the layer-visibility overrides are passed to the loader as part of the
    initial load (the API already allows it)
  - all decoders that support layers (PDN/PSD/JXL) are verified to accept visibility
    overrides during an **initial** load, not only during a later recompose
- Wherever the regular layers icon is shown (right-click menu, control bar), a different
  icon is used when the current selection of layers differs from the file default. The
  second icon is the regular layers icon with a blue circle in the top-right corner.
- In the layer menu, each layer shows either a blank icon or a checkmark for its visibility.
  When that status differs from the file's default for that layer, a different icon is shown
  instead: the regular one (blank/checkmark) with the same blue circle.
- A middle-click on the layer button on the control bar runs a new command that resets the
  visibility of all layers to the file defaults. The command can be bound in settings, but
  is unbound by default.

**Tests**

- `T39.1 the store round-trips a layer state` — a saved visibility string comes back layer
  by layer, a second save of the same path leaves one row, and the delete empties it.
- `T39.2 the switch keeps layer states out of the store` — with `remember-layer-visibility`
  off, neither a save nor a read touches the table.
- `T39.3 the mark fills the top-right of its box` — the mark glyph has ink at its reported
  centre and at the corner of the 16-grid, and none in the opposite corners.
- `T39.4 a file nobody touched stores nothing` — `pdn_names.pdn` opens matching its own
  visibility and leaves the screen with no row written.
- `T39.5 a changed selection is written when the item goes away` — one flipped layer is
  stored as `101` when the item is replaced.
- `T39.6 a reopened file composes the remembered visibility` — the same file opened again
  paints the stored layers, its first picture is the composite of them, its loader runs no
  recompose, and the differing layer reports itself as differing from the file.
- `T39.7 a selection put back leaves no record` — a file whose layers were changed and then
  put back to the file's own writes a row and then has it deleted.
- `T39.8 the band button is marked when the layers differ` — the layer button carries no
  mark for a file at its defaults and the mark ink after a flip.
- `T39.9 a middle click puts every layer back` — the middle press on the layer button runs
  `CMD_RESET_LAYERS` once, every layer is painted again, the button loses its mark and
  nothing is stored when the item leaves.
- `T39.10 the menu marks the differing layers` — the `layers` header and its entries carry
  no mark at the file's own visibility, and the header plus the flipped entry carry it after
  a flip.
- `T39.11 the layer list marks its own entries` — the opened list marks exactly the flipped
  entry, and that entry loses its checkmark glyph.
- `T39.12 a remembered selection is marked on the next opening` — the reopened file shows
  the remembered layer, marks it against the file, and its band button carries the mark.
- `T39.13 the reset command is unbound by default and can be bound` — `bind-reset-layers`
  defaults to `none`, its command runs on no key, and pressing the key after binding it
  runs it.

**Commit.**
