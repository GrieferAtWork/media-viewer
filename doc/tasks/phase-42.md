## Phase 42 — Hardware-accelerated media rendering

**Goal:** With a config switch on, the media the viewer shows is drawn and presented by the
GPU: the media pane is painted by the graphics device instead of by the CPU composite, while
everything else (the control bar, the backdrop, the dialogs, the text pane, the "Loading..."
status) stays as it is.

**Extra requirements**

- A new config key turns it on and off; it is on by default, off by default in a selftest run
  (`test_attempt()` overrides it like the other test config keys). Off is exactly the current
  behaviour, pixel for pixel, through the SSE/CPU path.
- Every existing test keeps running on the CPU path: no existing test is changed, and no
  existing test enables the switch. Only the Phase 42 tests enable it.
- The media area is a window of its own under the main window, presented through a Direct3D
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
- The refinement pass stays on the CPU. While it is running, the device draws the nearest
  sample, the same picture the CPU draws today; when the exact area-averaged picture is
  finished it is uploaded and drawn.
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

- `T42.1` — <observable assertion> <!-- TODO: Implementer must fill; don't fill when writing tasks -->
- ...

**Commit.**
