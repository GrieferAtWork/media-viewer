# The media pane (Direct3D 11)

Sources: `src/app/gpu.c`, `src/app/gpu_textures.c`, `src/app/gpu.h`,
`src/app/gpu_priv.h`, `src/app/media_composite_device.c`,
`src/app/gpu_shader.hlsl`, `src/app/gpu_shader_code.h`, `src/app/dynlib/d3d11.c`,
`src/tools/shader-embed`.

One `GpuRenderer` per window's `Render`. It owns a `WS_CHILD` window that covers
the window's **display area** — the client area left by the control band, holding
the split panes and the media rect — plus a Direct3D 11 device and a swap chain created on that window's
handle. Only that area is drawn by the device: the control bar, menus, dialogs,
the text pane and the error view of an item that would not load are painted into
the main window's composite buffer as before.

## Coming up and being put aside

`image-gpu-rendering` and `animation-gpu-rendering` (default `none`) and
`video-gpu-rendering` (default `d3d11`) decide per window whether the pane draws the
media rect of a still image, a media whose frames advance, or a video; `none` keeps
the CPU composite for that type. Only the media object on the pane settles which type
applies: its kind, and whether its frames advance. A pane holding no media has no
type of its own and stays with the CPU. `render_gpu_visible(render)` returns the
renderer only while that media's key is `d3d11`, `NULL` when Direct3D cannot be
loaded, the device cannot be created or the swap chain fails - media then go
through the CPU composite and nothing else changes. A pan that previews a neighbour
does not put the pane aside: the preview is queued with the media and drawn in the
same frame (see *A pan preview*).

The renderer is built before a unit goes on the pipeline (`render_show`,
`render_reload`) whenever any media type asks for the device, so a decode starting
on a loader thread finds the device it is going to share already in place. The
renderer stays allocated for the life of the window even when the media on the pane
has its key set to `none`: the pane is then hidden (`gpu_hide`) and the device
picture copied back into ordinary memory (`gpu_picture_image`) so the CPU composite
paints the identical picture.

`render_commit` composites the main window, then — when the pane is active —
`gpu_present` draws the queued frame and presents it.

The pane window comes and goes only when what sits on it changes rendering
config: a media whose key is `none`, or an item showing its error view, puts the
pane aside; everything else that the device can draw — a thumbnail, a media still
decoding, the centred text over it — stays on it.

## The pane window and the swap chain

The pane window covers the display area and **never moves during pan or zoom**.
`gpu_place(area, bg, display)` moves and sizes it only when the area itself
changes: a window resize, a fullscreen toggle, or the band/separator moving. It
records the media background the transparent texels fall into and the display
colour the rest of the area shows, and anchors the checker tiles at the area's
client origin (`area->left`, `area->top`) so the tiles stay put while the media
moves. A pane whose area, backdrop or display colour changed is marked for a
redraw, so it never shows a frame at a place it no longer covers.

A placement never shows the pane window: what the swap chain last presented is
what a visible pane shows, so `gpu_present` is the only thing that reveals it,
after the frame it names has been drawn and presented. A pane that does not fit
the area is placed off and stays hidden until a presentation finds it fitting.

`fit_targets` resizes the swap chain (B8G8R8A8, 2 buffers, flip-discarded) and
the off-screen render target to the pane's size. Every view of the old render
target is released before `ResizeBuffers`, which requires every reference to the
old buffers to be gone; a stale view keeps the texture it looks at alive. The
video processor, its enumerator and its output view belong to that target and
its size, so they go with it and are rebuilt at the next frame that needs one.
`gpu_hide` puts the pane aside and hides its window: while the pane is aside
`gpu_present` presents nothing, a frame it queued earlier included, and the pane
window stays out of sight until a `gpu_queue` hands it one. A media whose picture is not the
device's - a text item, whose pane is the display area - gets its pane hidden
before the composite runs, so nothing covers the text pane.

The pane class is registered with `CS_DBLCLKS`, so a double click on the pane
arrives as `WM_LBUTTONDBLCLK` like it does on the main window.

Mouse messages the pane window receives (`WM_MOUSEMOVE`, the button messages,
`WM_MOUSEWHEEL`, `WM_MOUSEHWHEEL`, `WM_SETCURSOR`, `WM_MOUSELEAVE` and `WM_INPUT`)
and the touch pointer messages (`WM_POINTERDOWN`, `WM_POINTERUPDATE`,
`WM_POINTERUP`, `WM_POINTERLEAVE`) are forwarded to the owner window, the pointer
ones with their coordinates mapped into it and the wheel/raw-device ones unmapped,
so pan, zoom, play/pause and the raw touchpad readings work when the pointer is
over the pane. Pointer leaving is
tracked on the pane while the pointer sits on it, since the window covering its
client area gets no pointer messages of its own (`doc/touchpad.md`).

## Drawing

`gpu_queue(GpuDraw)` sets the frame the next `gpu_present` draws. A draw names
either a picture the caller holds (`picture`, borrowed: the renderer keeps its own
copy) or a decoder surface the caller keeps alive (`decoder`, `subresource`,
`src_w`, `src_h`). With no source the whole display area is painted the display colour.

The drawn region is the media rect `[rect_x0, rect_x1) x [rect_y0, rect_y1)` in
client coordinates, clipped to the pane, cut from a display grid of `view_w` x `view_h`
cells at cells `[dst_x0, dst_x1) x [dst_y0, dst_y1)`: the cells and the rect are cut by
the same clip, so the region never holds a stretch of the grid. The viewport is that
rect, clipped to the pane, so every pixel the quad covers belongs to it; the rest of the
pane is cleared to the display colour before the draw.

The vertex source is a pre-made three-vertex full-screen triangle; the pixel
shader turns `SV_Position` into the grid cell, and with `linear` off computes the
source texel with the same integer arithmetic the CPU nearest pass uses
(`dst_x0 + (x - rect_x0)`, times `src_w` over `grid_w`), so the two agree texel
for texel; with `linear` on it samples with the bilinear sampler. With `area` on
the cell is instead the exact average of the texels it covers, weighted the way
the CPU pass weights them. Transparent texels are blended onto the two-tone
checker background, the tiles anchored to the target's client origin. A draw
into a refinement pass's texture carries no background: there `blend` is off and
the texel's own alpha is written.

The shader source is `src/app/gpu_shader.hlsl`; the DXBC blobs in
`src/app/gpu_shader_code.h` are generated from it and are the only form the app
links — `d3dcompiler.dll` is never loaded:

```
cmd /c "tools\shader-embed\shader-embed.exe src\app\gpu_shader.hlsl src\app\gpu_shader_code.h"
```

Direct3D itself comes from `src/app/dynlib/d3d11.h`/`d3d11.c` (`d3d11_require()`),
loaded lazily like the other components and never linked.

## The text over the media

`gpu_set_overlay(gpu, picture)` centres a picture in the pane over what the media
drew; `NULL` takes it away. It is drawn in the same frame as the media, so a pane
showing a thumbnail and a decode in flight shows both at once.

The picture is lettered by GDI (`media_overlay_picture`) into a DIBSection no
bigger than the glyphs. The text is drawn twice, once over black and once over
white: a texel of coverage `a` over ground `b` reads `a*ink + (1-a)*b`, so each
channel's coverage is `255 + dark - lit` and the texel's alpha the largest of the
three, its RGB the ink premultiplied by it. The overlay is composited with a
blend state of `Src = ONE, Dest = INV_SRC_ALPHA` for colour and alpha alike; the
media draw sets the default opaque blend state again before each frame, so the
overlay state never reaches it. The overlay quad keeps the texture's own alpha
(`blend` off in the shader).

## A pan preview

While a pan stands a view-order neighbour beside the media, the frame the pane
presents carries a `GpuPreview` (`src/app/pannav.h` fills it, `doc/pannav.md`):
`gpu_queue` takes a copy of the neighbour's picture, or of the ink of its name when
it has no picture yet. `gpu_present` draws the strip after the media and before the
overlay: nearest sampling, the media background blended into transparent texels, the
grid anchored at the media pane's origin so the cells match the CPU preview. A strip
running past the pane is clipped to it.

## Pictures

A picture is one device texture plus the shader view over it, held as a single
reference-counted `GpuPicture` object. Whoever holds the pointer owns the
references it carries and gives them back with `gpu_picture_destroy`; the count
of pictures still referenced is `test_gpu_texture_count`.

- `gpu_picture_create(gpu, bits, w, h)` — a copy of opaque pixels, NULL if the
  device refuses it.
- `gpu_picture_from_image(gpu, im)` — the same, taking the image's pixels over;
  the image is left empty only when the picture was made.
- `gpu_picture_copy(gpu, picture)` — a new reference to the same texture.
- `gpu_picture_image(gpu, picture, out)` — a copy back into an `Image`, for the
  CPU composite when the media's type has its `*-gpu-rendering` key set to `none`.
- `gpu_picture_target(gpu, w, h)` — a picture the app draws into rather than
  uploads pixels to: one texture that is both render target and shader source.
  Only the picture made for drawing into carries the render-target view; a copy
  of it carries none.
- `gpu_paint_target(gpu, target, draw, origin_x, origin_y)` — one quad into a
  target picture, the region given in client coordinates and clipped to the
  target; `origin_x, origin_y` is where the target's first pixel sits on screen.
  The blend with the media background is left out: a target picture holds the
  media's texels, alpha included. A picture is never both the target and the
  source of the same draw.

Making and destroying pictures touches only the device and is thread-safe; only
the UI thread draws them. Once a picture is uploaded the ordinary-memory copy is
cleared: nothing keeps a CPU mirror of what the device holds. The loader threads
upload before they report a stage; the UI thread only draws.

## Refinement

The rect the pane shows is a texture the device owns. `media_refine_pass_picture`
opens the pass: one quad fills every cell with its nearest source texel, and
`media_refine_row_device` averages one row of cells at a time with the shader's
`area` mode until the whole rect holds the exact cell averages. The texture keeps
the media's alpha; the media background is blended when the pane draws it, so
carried-over cells sit on the tiles of the rect they are in, not of the one they
came from. The source texels never come back to the CPU, so a pass costs the
draws only. The shader
walks every texel of a cell's span, so a pass is opened for any grid that
shrinks an axis.

A pass opened for the same picture at the same zoom keeps the cells its old rect
and the new one share: the shared cells are copied from the old pass texture, the
rest start at their nearest texel, and the rows the old pass already averaged are
marked exact, so a pan moves the refined rect and only the newly exposed cells
come from the source. While that texture covers the same view, rect and media
background, `media_composite_picture` draws it directly instead of rebuilding it;
a view, rect or background change starts a fresh pass. `gpu_refresh` presents the
frame again after rows have been averaged into the picture it already names.

`gpu_wait(gpu)` returns once every draw queued on the context has been executed:
it flushes, copies one texel of the render target into a 1x1 staging texture and
maps it, which the driver only answers after that copy - the last command in the
buffer - has run. `render_refine()` fences a band of rows with it, so a pass that
is interrupted leaves the rows it already drew on the device.

## Video decoded on the device

With `video-hardware-decode` picking `d3d11va`, `video-gpu-rendering` set to
`d3d11` and a pane renderer present, the
decoder's device context is the pane's device: `av_hwdevice_ctx_alloc` is filled
with `gpu_device(gpu)` (AddRef'd, released when the device context is freed) and
`gpu_ffmpeg_lock`/`gpu_ffmpeg_unlock` guard its use; the pane's own draws, fence
and swap-chain work take that same lock, so a draw and a decode are never on the
device at once. A frame that comes out as
`AV_PIX_FMT_D3D11` is passed through untouched; the pane draws it through the
D3D11 video processor (`CreateVideoProcessorInputView` on the surface's array
slice, `SetStreamSourceRect`/`SetStreamDestRect`, `VideoProcessorBlt`), so NV12
surfaces are converted by the device and never copied to memory. That processor,
its enumerator and its output view are held for the frame size and the pane size
they were built for and rebuilt when either changes.

## Device lifetime

There is one renderer per window's `Render`. The window's UI thread is the only
one that builds it or puts it aside, and the only one that draws the pane, so
`render_gpu_visible` returns it borrowed for the duration of the call. Anything
that keeps the pointer past that call holds a reference: `render_gpu_hold(render)` takes one at the
moment the pointer is handed out - inside `Render._gpu_lock`, so no destroy can
slip between the hand-out and the first use - and the holder gives it back with
`gpu_release_device` when its device picture or decoder context goes away. Every
loader thread holds one reference for as long as it lives; a media item, its
playback, its refinement pass and each hardware decoder hold one of their own.
Queued stages borrow the reference of the loader that queued them. `gpu_destroy`
waits until none is left, so a window can be put aside while its media is still
being decoded.

## Idle

Nothing is presented while nothing changes: the pane is only drawn by
`render_commit`, which runs on invalidation, so an idle window does no device work.

## Self-test observables

Under `#ifndef WITHOUT_TESTS`: `test_gpu_texture_count`, `test_gpu_upload_count`,
`test_gpu_video_draw_count`, `test_gpu_present_count` (a `long long`),
`test_gpu_is_visible`, `test_gpu_has_preview` (a neighbour is queued with the frame),
`test_gpu_preview_rect` (the strip that neighbour is drawn in),
`test_gpu_device_holders` (holders of the device),
`test_gpu_read_pixels` (the pixels the device last drew, BGRA row-major, sized to the
display area) and `test_gpu_tile_anchor` (the client position the tiles are anchored
at). Phase 42 is the only phase that sets a `*-gpu-rendering` key to `d3d11`: `gpu_on()` sets the
app's `gpu_test_enabled` flag, and `gpu_create()` asserts that the flag is set while
the stubs are active, so a test that leaves the pane on fails instead of taking a
device. The pane is also the only thing compared with a tolerance.
