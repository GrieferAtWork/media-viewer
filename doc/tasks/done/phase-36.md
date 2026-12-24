## Phase 36 — Layer toggling from the control bar

**Goal:** When the current media has layers, a control-bar button opens the layer list and
the user toggles a layer with a single click: press the button, drag onto a layer, release.

**Extra requirements**

- The button exists only when the current media has layers, i.e. whenever the `layers`
  entry of the right-click menu is enabled/shown.
- It is spaced apart from all other buttons and sits at the very end of the control bar:
  with the bottom/start defaults it is the bottom-right item, with a big empty space to its
  left between it and the other buttons. For other layouts, mirror/rotate/flip accordingly.
- The button uses the layers icon.
- A mouse-left-down on it opens a menu whose contents are identical to the `layers`
  sub-menu of the right-click menu.
- The menu always faces towards the centre of the window. With the bottom/start defaults:
  its right edge is aligned to the right side of the button and its bottom edge to the
  mouse pointer. For other layouts, mirror/rotate/flip accordingly.
- A mouse-down event is also sent to the menu as it is shown, so the press starts a drag
  operation **within** the menu, and the menu is given focus. The user moves the mouse over
  the layer to toggle while the left button is still pressed and releases there.
- Flow 1 (single press): mouse-down on the layer button → mouse-move onto the layer →
  mouse-up over the layer: that layer is toggled.
- Flow 2 (full click) must also work: mouse-down + mouse-up on the layer button leaves the
  menu visible; moving the mouse over a layer and toggling it closes the menu.
- The menu closes only when one of its options is toggled, or when the user clicks
  somewhere outside it (display area, another button, etc. - i.e. the menu loses focus).
  That click-elsewhere event is not consumed by the menu.

**Tests**

- `T36.1 the layer button comes with layered media` — the band carries the `SLOT_LAYERS`
  control, shown and enabled, only while the media on screen has layers; a PNG carries
  none. The button's glyph is `CMD_ICON_LAYERS`.
- `T36.2 the layer button stands apart at the end of the band` — for every band position
  (bottom/top/left/right) and alignment (start/end) the button is flush with the far end
  of the band and every other control is at least `UI_BAR_LAYER_GAP_LOGICAL` away from it
  along the band.
- `T36.3 the press lists every layer of the media` — pressing the button opens the list;
  its entry count, labels and glyphs are exactly those of the `layers` sub-menu.
- `T36.4 the list faces the centre of the window` — along the band the list's edge lines
  up with the button's edge facing away from the other controls; across the band it starts
  at the press point and grows inwards; the box stays inside the client area.
- `T36.5 a release over an entry flips that layer` — press the button, move onto an entry
  (it is highlighted), release there: the layer's visibility is flipped, the list closes
  and the recomposed picture matches the layers with that one hidden.
- `T36.6 a release on the button keeps the list open` — press and release on the button
  leaves the list standing; a click on an entry then flips that layer and closes the list.
- `T36.7 a press elsewhere closes the list and is not eaten` — a press on another band
  button closes the list and still runs that button's command; a press in the display area
  closes it and still counts as a click there.
- `T36.8 the highlighted entry follows the pointer` — moving over each entry highlights it,
  moving out of the box highlights none.
- `T36.9 the list follows the media on screen` — loading another file rebuilds the entries
  of the open list (their count and names).
- `T36.10 a narrow band drops the layer button` — a band too short for everything drops the
  layer button first, keeping the navigation controls.
- `T36.11 a list too big for the window still opens` — with a window too short for the list
  beside the band, pressing the button still opens it, hanging out of the window.

**Commit.**
