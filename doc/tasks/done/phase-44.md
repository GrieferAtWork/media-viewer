## Phase 44 — pan navigation

**Goal:** Panning left or right with an enabled input device (touchscreen, mouse or touchpad) shows
the neighbouring media of the view order as a preview beside the current one, and ending the pan at
a point where the pan exposed more of the neighbour than of the current media navigates to that
neighbour.

**Extra requirements**

- Three configs decide which input device(s) the pan-to-navigation gesture works with. Each one,
  when enabled, makes the gesture available for that device; when disabled, that device pans as
  before and never shows a preview nor triggers prev/next.

  - `pan-navigate-touchscreen` (default `true`): touchscreen, as described below.
  - `pan-navigate-mouse` (default `false`): mouse drag with the left button. The
    navigate-to-prev-or-next action is triggered on button-up, provided the threshold is reached.
  - `pan-navigate-touchpad` (default `true`): 2-finger touchpad pan. The navigate-to-prev-or-next
    action is triggered as soon as fewer than 2 (i.e. 0 or 1) fingers are still touching the pad,
    provided the threshold is reached.

- Panning left/right loads the prev/next media file's thumbnail (or the full image when there is no
  thumbnail, or once the full image has been (pre-)loaded) and renders it to the left/right of the
  screen, with its left/right edge lining up with the left/right edge of the display area (or the
  media area, when that one is larger than the display area; see diagrams below).

- A preview is shown **only while the pan is active**, which depends on the input method alone:
  - touchscreen: at least 1 finger touching the screen (1 or 2 fingers make no difference);
  - touchpad: exactly 2 fingers touching the pad;
  - mouse: the left button held down.
  Once that state ends, the preview is gone (and an action *may* be performed; see below).

- The preview's side (prev = left, next = right) and its horizontal position come from the pan
  position only. Finger positions, the number of fingers and the mouse cursor position have no
  effect on it.

- With `pan-beyond-edges=bounded` or `never`:

  ```
  Before:                  And then starting to pan:

  +-----------+    +-----------+      +-----------+    +-----------+
  |   11111   |    |           |      |222   11111|    |222        |
  |   11111   |    |11111111111|      |222   11111|    |22211111111|
  |   11111   |    |           |      |222   11111|    |222        |
  +-----------+    +-----------+      +-----------+    +-----------+
  ```

  - When the media is zoomed so the virtual media area is at least as wide as the display area, the
    prev/next preview lines up exactly with the left/right edge. When it is smaller, the preview
    only starts appearing once the current media is no longer centred.
  - In this mode the media **is** allowed to leave its centre position and even move partially
    off-screen, despite what `pan-beyond-edges=bounded`/`never` normally enforces. If the pan ends
    without a prev/next command being run, it is snapped back to the closest valid position, as per
    `pan-beyond-edges`.

- With `pan-beyond-edges=always`:

  ```
  Before:                  And then starting to pan:          And then panning further:

  +-----------+    +-----------+      +-----------+    +-----------+      +-----------+    +-----------+
  |   11111   |    |           |      |      11111|    |222        |      |222      11|    |222222     |
  |   11111   |    |11111111111|      |      11111|    |22211111111|      |222      11|    |22222211111|
  |   11111   |    |           |      |      11111|    |222        |      |222      11|    |222222     |
  +-----------+    +-----------+      +-----------+    +-----------+      +-----------+    +-----------+
  ```

  - The prev/next item starts being shown once the current media has started going off-screen.
  - Since `pan-beyond-edges=always` lets the media pan beyond the screen edges, it does not snap
    back in-bounds.

- In both configs: if the pan ends with "2" taking up more horizontal display area space than "1",
  the relevant prev/next command is run to bring that neighbour on-screen, where "1" is the current
  media, and "2" is the preview of the prev/next media.

- It is impossible to show both the prev and the next media's previews at once.
- Media previews (re-)use the media preload mechanism. If the prev/next media is not already
  preloaded, it is force-preloaded once its preview needs to be shown. If that preview is no
  longer needed and no action is performed, but can't be put into the cache (because of
  `preload-*-count=0`), it is simply disposed of. If the prev/next command is run, the preview's
  media is re-used, even if it could not be put in cache (because of `preload-*-count=0`).
- If a preview must be shown of a media that has produced no pixels (or text) yet, that media is
  shown as a flat plane with a transparent background and the media's filename in the centre
  (same behaviour as when the currently shown media has produced no pixels/text yet). Because
  the width/height of the media itself is not yet available here, the "flat plane" shown at
  this point has a width/height matching the display area.
- If the prev/next media is a text pane, that pane is shown as the preview.
- If the prev/next media is a split-screen pair, only the part of it that is the direct neighbour
  of the current media(-pair) is shown by the preview: a preview is only ever a single media,
  never a 2-item media-pair.
- When the currently shown media is media-pair (a split-screen unit), the pan, the preview and the
  threshold calculation all concern the media side only; the accompanying text pane is not panned,
  is never replaced by a preview, and does not count towards the horizontal area comparison. If the
  preview is another text pane, it must be rendered *behind* the one already on-screen (meaning it
  is only visible where it overlaps with the media side's display area).
- Video/animation does **NOT** play in a preview: only the first frame (or before that is loaded:
  a potential thumbnail, or if that is not present: the filename) is ever shown.
- Checkerboard alpha in previews is drawn as per usual, with the grid anchored in the top-left of
  the display area.
- The window-move call is only ever made for text pane(s). The window containing rendered frames
  never moves.
- Previews are always vertically centred, with their zoom set as per the default for their
  respective media kind. They move horizontally, as shown in the diagrams above.
- The navigate-to-prev-or-next action is triggered when the pan ends - the last finger leaving the
  touchscreen, the left mouse button released, or fewer than 2 fingers left on the touchpad - and the
  horizontal space taken by the preview is greater than that of the (soon-to-no-longer-be) current
  media.

**Tests**

- `T44.1 the three device gates decide who may pan-navigate` — the defaults are touchscreen on,
  mouse off, touchpad on; flipping any key flips whether that device may preview and navigate.
- `T44.2 a disabled device pans without a preview or a step` — a mouse drag with the mouse gate off
  pans the media, shows no preview, and releasing does not navigate nor snap back.
- `T44.3 the neighbour stands beside the media it leans to` — a pan to one side puts exactly that
  side's neighbour next to the media, inside the display area, vertically centred, and the screen
  changes from the pre-pan picture.
- `T44.4 only the neighbour the pan leans to is shown` — panning left leaves the untouched half of
  the screen exactly the display background.
- `T44.5 more neighbour than media steps onto it` — with the shown preview area larger than the
  media's, releasing navigates to that neighbour.
- `T44.6 a pan below the threshold snaps the media back` — an under-threshold release puts the media
  back at the closest position `pan-beyond-edges` allows.
- `T44.7 pan-beyond-edges=always never snaps back` — an under-threshold release leaves the media
  exactly where the pan left it.
- `T44.8 the pad holds two fingers and steps when one leaves` — a two-finger pad pan previews the
  neighbour; a following single-finger frame ends the gesture and navigates.
- `T44.9 a lifted finger steps onto the neighbour it showed` — touchscreen pointer messages pan,
  preview, and the final pointer-up navigates.
- `T44.10 the preview paints the object the cache holds` — the preview media is the preload cache's
  object for that neighbour, not a new decode.
- `T44.11 a preview nobody steps onto is disposed` — with preload counts 0 the preview decodes,
  holds live pixel buffers while shown, and after a non-navigating release it is gone and its buffers
  are released.
- `T44.12 the step takes over the preview's media object` — after navigating to a preview that could
  not be cached, the media on screen is that same object.
- `T44.13 a pictureless neighbour is a plane with its name` — an undecodable neighbour shows a flat
  plane whose ink is the filename, confined to the plane.
- `T44.14 a text neighbour is a pane at the bottom of the order` — the preview of a .txt neighbour is
  its pane, sitting below the pane already on screen in the z order.
- `T44.15 a split pair pans its media side only` — the description pane keeps its position and stays
  the pane on screen, and only the media side's area counts in the comparison.
- `T44.16 a transparent preview keeps the checkerboard's phase` — every sampled pixel of a
  transparent preview matches the checker tile the display area's top-left anchors.

**Commit.**
