## Phase 43 — Touchscreen pan and zoom

**Goal:** On a touchscreen the view is moved and scaled directly by the fingers: one finger
drags it, two fingers drag and pinch it, continuously and without steps.

**Extra requirements**

- 1-finger motion = pan.
- 2-finger motion = pan + zoom (similar to the touchpad gesture, but here both fingers act as
  pixel anchors: the finger positions are already screen pixels, so there is no equivalent of
  `touchpad-scale-x` / `touchpad-scale-y`).

**Tests**

- `T43.1 touch contacts are tracked` — a finger down on the window is counted, a second one
  adds to the count, and each lift removes it.
- `T43.2 one finger pans the view with its motion` — a contact that moves 60 px right and
  40 px down moves the media rect by exactly that; lifting the finger changes nothing.
- `T43.3 two fingers pan by the average of their motion` — contacts moving (+100, 0) and
  (-100, +200) between two frames move the media by the average, (0, +100), and leave the
  zoom at 1/1 (the fingers end as far apart as they started).
- `T43.4 pan motion below a pixel is carried over` — with two contacts 800 px apart, one
  stepping one pixel at a time and the other still, the view moves one pixel every second
  step.
- `T43.5 spreading fingers zoom in, pinching zooms out` — contacts 200 apart becoming 400
  apart give 2/1; the matching pinch gives 1/1 and the media is back at its original size.
- `T43.6 the pinch is held about the fingers' midpoint` — spreading contacts symmetrically
  about the media centre doubles it (8x8 → 16x16) with its centre unmoved.
- `T43.7 three fingers move nothing` — three contacts down, all moving, leave the rect and
  the zoom unchanged.
- `T43.8 a hover is no finger, a lifted one ends the pinch` — a pointer without the in-contact
  flag is not counted and moves nothing; after one of two fingers lifts, the remaining finger
  pans by its own motion, not by the average of two.
- `T43.9 a burst of contacts repaints once` — four queued `WM_POINTERUPDATE`s move the media
  240 px and compose the scene exactly once.
- `T43.10 a finger on the media pane pans the media` — pointer messages posted to the pane
  window reach the owning window unmapped, so the contact moves the media by its screen delta.
- `T43.11 a lifted finger stops being a contact` — three down/move/up cycles in a row each
  pan by that finger's own motion, each lift leaves no contact and no zoom.
- `T43.12 a tap on the display runs its binding` — a finger down and up in the display area
  runs what `bind-*` lists as `tap_on_display`.
- `T43.13 two taps at one spot pair into a double tap` — the first tap is only a tap, the
  second at the same point runs the tap command again and the double-tap command once.
- `T43.14 taps far apart are not a pair` — two taps 600 px apart are two taps, no double tap.
- `T43.15 a dragged finger is no tap` — a finger that travels 100 px pans and taps nothing.
- `T43.16 a tap in the band is not on the display` — a tap on the control-bar band matches
  `tap` but not `tap_on_display`.
- `T43.17 a double tap on the split divider` — two taps on the separator between a media file
  and its description run the auto-position command once; a single tap runs nothing.
- `T43.18 the double-tap distance is the double-click rect` — a tap inside the system's
  double-click rectangle of the previous one pairs, one just outside it does not.

**Commit.**
