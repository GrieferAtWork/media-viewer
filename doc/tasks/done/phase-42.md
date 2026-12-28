## Phase 42 — Hardware-accelerated media rendering

**Goal:** With a config switch on, the media the viewer shows is drawn and presented by the
GPU: the media pane is painted by the graphics device instead of by the CPU composite, while
everything else (the control bar, the backdrop, the dialogs, the text pane) stays
as it is; the "Loading..." text of a media the device draws is lettered by the pane.

**Extra requirements**

- A new config key turns it on and off; it is on by default. Off is exactly the current
  behaviour, pixel for pixel, through the SSE/CPU path.
- Every existing test keeps running on the CPU path: a test that resets the config sets the
  key to `false` itself. Only the Phase 42 tests enable it.
- The display area is a window of its own under the main window, presented through a Direct3D
  swap chain created on that window's handle. The band, backdrop, overlays, menus, the About
  and Settings windows, and the Scintilla text pane are not touched.
- Pan, zoom and scaling of the media are done by the device: no CPU sampling of the media for
  the on-screen picture.
- The Direct3D library is taken lazily on first use, like the other `dynlib` components; no
  DirectX library is linked. The device is taken only when it can be taken: when it cannot be
  created, or the swap chain cannot be made, the switch falls back to the CPU path without an
  error that stops the app.
- A video whose decoder runs on the GPU keeps its frames on the GPU: they are not copied back
  to memory before being drawn.
- The refinement pass stays on the CPU. The rect the pane shows is built from the
  cached destination cells: averaged cells as they are, cells that just came on screen
  from their nearest source texel. When the pass is finished the exact area-averaged
  rect is uploaded and drawn.
- A media item's pixels live in one place. Once they are uploaded to the device, the copy in
  ordinary memory is released; nothing keeps a CPU mirror of what the device holds.
- An animation with `animation-streaming` off uploads each of its frames once and keeps them
  on the device: a frame revisited is drawn from the texture it already has, never decoded or
  uploaded again.
- The threads that decode media upload what they produced before they finish, so a frame is
  already on the device when the loader thread reports it; the UI thread only draws.
- Pixel comparisons in the Phase 42 tests only may allow a tolerance; every other test
  compares exact values as before.
- Care must be taken to account for the asynchronous part of `media_destroy()`.
- The 0% CPU (and now: GPU) usage rule is retained while nothing is happening.

**Tests**

- `T42.1` — with the switch off (the self-test default) the composite is the ordinary CPU picture, pixel for pixel.
- `T42.2` — with the switch on the pane is a child window of the main window covering the display area, its own swap chain exists, and the pane is hidden whenever nothing is drawn in it.
- `T42.3` — a 1:1 view of a still image read back from the swap chain equals the file's own pixels; the picture was uploaded once.
- `T42.4` — the device-drawn media rect and the backdrop around it match the CPU composite (transparent pixels blend onto the same checkerboard).
- `T42.5` — after the upload the media keeps no ordinary-memory copy of the picture and holds exactly one texture.
- `T42.6` — panning and zooming an already-uploaded picture draw it again without a second upload.
- `T42.7` — a downsample first drawn from the nearest texel is replaced, once the averaging pass is done, by the exact averaged rect the CPU would have produced.
- `T42.8` — with animation streaming off, walking a four-frame animation produces four textures and four uploads; walking the run again uploads nothing.
- `T42.9` — while the "Loading..." text is on screen the pane is visible and the text is lettered by the pane, centred in it.
- `T42.10` — turning the switch off mid-session leaves the identical picture, read back from the CPU composite with no tolerance.
- `T42.11` — an item navigated away while its loader thread is still working leaves no texture behind.
- `T42.12` — a video decoded with `d3d11va` hands the pane its decoder surface: nothing is copied back to memory, and the swap chain shows frames.
- `T42.13` — an upscaled, downscaled and panned view read from the device equals the CPU picture at an exact ratio; the pane never moves during the pan.
- `T42.14` — resizing the window resizes the pane to the new media rect and its swap chain with it, and the picture still matches the CPU composite.
- `T42.15` — a paused video frame decoded in memory is uploaded and drawn by the pane.
- `T42.16` — mouse messages sent to the pane window reach the main window's input handling: a drag pans, the wheel zooms.
- `T42.17` — navigating to another media shows the new picture on the device, at the pane's position, with the expected texels.
- `T42.18` — a window destroyed while its media's decode is still in flight puts its pane aside only after the decode let go of the device.
- `T42.20`–`T42.24`, `T42.47` — panning: the pane stays on the display area, every step draws the media's own pixels through it, an alpha-less media never lets the backdrop through, a pan presents the pane once and leaves no pixel buffers or textures behind.
- `T42.25`–`T42.26` — zoom steps and layer toggles draw the view with the right aspect and never flicker the pane.
- `T42.27`–`T42.32` — mouse messages the pane receives reach the window: the back/forward buttons navigate, the middle button arms the zoom gesture, a double click toggles fullscreen, a drag pans, and a raw `WM_INPUT` posting reaches the touchpad hook.
- `T42.33`–`T42.36` — the checkerboard is anchored to the display area and does not move while the media pans or is dragged; an alpha media panned step by step and a layer toggled mid-draw match the CPU composite.
- `T42.37`–`T42.40` — a long pan uploads no extra textures, a drag lets go of every texture it took, a playing video advances on the pane, and a video frame always covers the media background.
- `T42.41`–`T42.43` — a refinement pass interrupted and resumed still covers the rect it was opened for, cached cells carried over by a pan paint it whole, and a pan at the same zoom keeps the refined picture and samples only the cells it exposes.
- `T42.51` — a media rect running past the edge of its pane is clipped to the pane: the pane's picture matches the CPU composite's for the same area.

**Commit.**
