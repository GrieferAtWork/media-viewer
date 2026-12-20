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
  somewhere outside it (media area, another button, etc. - i.e. the menu loses focus).
  That click-elsewhere event is not consumed by the menu.

**Tests**

- `T36.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill; don't fill when writing tasks -->
- ...

**Commit.**
