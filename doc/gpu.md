# The media pane (Direct3D 11)

Sources: `src/app/gpu.c`, `src/app/gpu_textures.c`, `src/app/gpu.h`,
`src/app/gpu_priv.h`, `src/app/media_composite_device.c`,
`src/app/gpu_shader.hlsl`, `src/app/gpu_shader_code.h`, `src/app/dynlib/d3d11.c`,
`src/tools/shader-embed`.

One `GpuRenderer` per window's `Render`. It owns a `WS_CHILD` window that covers
the window's **display area** — the media area left by the control band and the
split panes — plus a Direct3D 11 device and a swap chain created on that window's
handle. Only that area is drawn by the device: the control bar, overlays, menus,
dialogs and the text pane are painted into the main window's composite buffer as
before.

## Coming up and being put aside

`gpu-rendering` (default on) decides per window whether the pane is used.
`render_gpu(render)` returns the renderer only while the setting is on, `NULL`
when Direct3D cannot be loaded, the device cannot be created or the swap chain
fails — media then go through the CPU composite and nothing else changes.

The renderer is built once and stays allocated for the life of the window even
when the setting is turned off. Turning the switch off hides the pane (`gpu_hide`)
and copies the device picture back into ordinary memory (`gpu_picture_image`) so
the CPU composite paints the identical picture.

`render_commit` composites the main window, then — when the pane is active —
`gpu_present` draws the queued frame and presents it.

## The pane window and the swap chain

The pane window covers the display area and **never moves during pan or zoom**.
`gpu_place(area, bg, display)` moves and sizes it only when the area itself
changes: a window resize, a fullscreen toggle, or the band/separator moving. It
records the media background the transparent texels fall into and the display
colour the rest of the area shows, and anchors the checker tiles at the area's
client origin (`area->left`, `area->top`) so the tiles stay put while the media
moves. A pane whose area, backdrop or display colour changed is marked for a
redraw, so it never shows a frame at a place it no longer covers.

`fit_targets` resizes the swap chain (B8G8R8A8, 2 buffers, flip-discarded) and
the off-screen render target to the pane's size. Every view of the old render
target is released before `ResizeBuffers`, which requires every reference to the
old buffers to be gone; a stale view keeps the texture it looks at alive.
`gpu_hide` shows no picture and hides the window.

Mouse messages the pane window receives (`WM_MOUSEMOVE`, the button messages,
`WM_MOUSEWHEEL`, `WM_MOUSEHWHEEL`, `WM_SETCURSOR`, `WM_MOUSELEAVE` and `WM_INPUT`)
are forwarded to the owner window, the pointer ones with their coordinates mapped
into it and the wheel/raw-device ones unmapped, so pan, zoom, play/pause and the
raw touchpad readings work when the pointer is over the pane.

## Drawing

`gpu_queue(GpuDraw)` sets the frame the next `gpu_present` draws. A draw names
either a picture the caller holds (`picture`, borrowed: the renderer keeps its own
copy) or a decoder surface the caller keeps alive (`decoder`, `subresource`,
`src_w`, `src_h`). With no source the whole area is painted the display colour.

The drawn region is the media rect `[rect_x0, rect_x1) x [rect_y0, rect_y1)` in
client coordinates, cut from a display grid of `view_w` x `view_h` cells at cells
`[dst_x0, dst_x1) x [dst_y0, dst_y1)`. Pixels of the pane outside the media rect
are the display colour; inside it they are sampled from the grid.

The vertex source is a pre-made three-vertex full-screen triangle; the pixel
shader turns `SV_Position` into the client coordinate, and with `linear` off
computes the source texel with the same integer arithmetic the CPU nearest pass
uses (`dst_x0 + (x - rect_x0)`, times `src_w` over `grid_w`), so the two agree
texel for texel; with `linear` on it samples with the bilinear sampler. Inside the
media rect, transparent texels are blended onto the two-tone checker background.

The shader source is `src/app/gpu_shader.hlsl`; the DXBC blobs in
`src/app/gpu_shader_code.h` are generated from it and are the only form the app
links — `d3dcompiler.dll` is never loaded:

```
cmd /c "tools\shader-embed\shader-embed.exe src\app\gpu_shader.hlsl src\app\gpu_shader_code.h"
```

Direct3D itself comes from `src/app/dynlib/d3d11.h`/`d3d11.c` (`d3d11_require()`),
loaded lazily like the other components and never linked.

## Pictures

A picture is one device texture plus the shader view over it, held as a single
reference-counted `GpuPicture` object. Whoever holds the pointer owns the
references it carries and gives them back with `gpu_picture_destroy`; the count
of pictures still referenced is `gpu_texture_count`.

- `gpu_picture_create(gpu, bits, w, h)` — a copy of opaque pixels, NULL if the
  device refuses it.
- `gpu_picture_from_image(gpu, im)` — the same, taking the image's pixels over;
  the image is left empty only when the picture was made.
- `gpu_picture_copy(gpu, picture)` — a new reference to the same texture.
- `gpu_picture_image(gpu, picture, out)` — a copy back into an `Image`, for the
  CPU composite when the switch is off.
- `gpu_stage_picture(gpu, picture)` — a staging copy whose mapped rows
  (`gpu_stage_bits`, `gpu_stage_pitch`) the CPU refinement pass reads;
  `gpu_stage_end` releases it.

Making and destroying pictures touches only the device and is thread-safe; only
the UI thread draws them. Once a picture is uploaded the ordinary-memory copy is
cleared: nothing keeps a CPU mirror of what the device holds. The loader threads
upload before they report a stage; the UI thread only draws.

## Refinement

The rect the pane shows is built from the cached destination cells: a cell already
averaged is painted with its average, a cell that just came on screen with its
nearest source texel, blended onto the media background (`media_refine_cells_picture`,
`media_refine_start_picture`). The source texture is only sampled by the shader when
no pass can be opened. A cell the cached grid does not cover drops the pass.
`media_refine_finished(refine, &rect)` returns the pass's buffer and the `RECT` it
covers - the rect the pass was opened for - once every cell of it is exact, and the
pane draws that rect whole. While that picture covers the same view, rect and media
background, `media_composite_picture` draws it directly
(`media_refine_result_picture`) instead of rebuilding it; a view, rect or background
change starts a fresh pass.

## Video decoded on the device

With `video-hardware-decode` picking `d3d11va` and a pane renderer present, the
decoder's device context is the pane's device: `av_hwdevice_ctx_alloc` is filled
with `gpu_device(gpu)` (AddRef'd, released when the device context is freed) and
`gpu_ffmpeg_lock`/`gpu_ffmpeg_unlock` guard its use. A frame that comes out as
`AV_PIX_FMT_D3D11` is passed through untouched; the pane draws it through the
D3D11 video processor (`CreateVideoProcessorInputView` on the surface's array
slice, `SetStreamSourceRect`/`SetStreamDestRect`, `VideoProcessorBlt`), so NV12
surfaces are converted by the device and never copied to memory.

## Device lifetime

A decode that shares the pane's device takes a reference to it with
`gpu_share_device` and gives it back with `gpu_release_device`: the loader thread
that took over a retired media item holds one while its body runs, and a hardware
video decoder holds one while its device context is alive. `gpu_destroy` waits
until no reference is left before releasing the device, so a window can be put
aside while its media is still being decoded.

## Idle

Nothing is presented while nothing changes: the pane is only drawn by
`render_commit`, which runs on invalidation, so an idle window does no device work.

## Self-test observables

Under `#ifndef WITHOUT_TESTS`: `gpu_texture_count`, `gpu_upload_count`,
`gpu_video_draw_count`, `gpu_present_count`, `gpu_is_visible`,
`gpu_device_holders` (decodes still using the device),
`gpu_read_pixels` (the pixels the device last drew, BGRA row-major, sized to the
display area) and `gpu_tile_anchor` (the client position the tiles are anchored
at). Phase 42 is the only phase that turns `gpu-rendering` on — every other phase
that resets the config sets it to `false` itself — and the only one that compares
pixels with a tolerance.
