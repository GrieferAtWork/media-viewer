# The media pane (Direct3D 11)

Sources: `src/app/gpu.c`, `src/app/gpu_textures.c`, `src/app/gpu.h`,
`src/app/gpu_priv.h`, `src/app/media_composite_device.c`,
`src/app/gpu_shader.hlsl`, `src/app/gpu_shader_code.h`, `src/app/dynlib/d3d11.c`,
`src/tools/shader-embed`.

One `GpuRenderer` per window's `Render`. It owns a `WS_CHILD` window whose client
area is exactly the media rect, plus a Direct3D 11 device and a swap chain created
on that window's handle. Only the media rect is drawn by the device: the control
bar, backdrops, overlays, menus, dialogs and the text pane are painted into the
main window's composite buffer as before.

## Coming up and being put aside

`gpu-rendering` (default on) decides per window whether the pane is used.
`render_gpu(render)` returns the
renderer only while the setting is on, `NULL` when Direct3D cannot be loaded, the
device cannot be created or the swap chain fails — media then go through the CPU
composite and nothing else changes.

The renderer is built once and stays allocated for the life of the window even
when the setting is turned off, so texture ids handed out earlier stay valid.
Turning the switch off hides the pane (`gpu_hide`) and copies the device picture
back into ordinary memory (`gpu_texture_image`) so the CPU composite paints the
identical picture.

`render_commit` composites the main window, then — when the pane is active —
`gpu_present` draws the queued frame and presents it.

## The pane window and the swap chain

`gpu_place(rect, bg, area_left, area_top)` moves and sizes the pane to the clipped
media rect in client coordinates, records the media background the transparent
texels fall into and the media-area origin the checker tiles are anchored to, and
resizes the swap chain (B8G8R8A8, 2 buffers, flip-discarded). The previous off-screen
render target is released before `ResizeBuffers`, which requires every reference to
the old buffers to be gone. `gpu_hide` shows no
picture and hides the window.

Mouse messages the pane window receives (`WM_MOUSEMOVE`, the button messages,
`WM_MOUSEWHEEL`) are forwarded to the owner window with the coordinates mapped into
it, so pan, zoom and play/pause work when the pointer is over the pane.

Frames are drawn into an off-screen render target of the pane's size, which is
copied to the swap chain's back buffer before `Present`.

## Drawing

`gpu_queue(GpuDraw)` sets the frame the next `gpu_present` draws. A draw names
either a table texture (`texture`) or a decoder surface the caller keeps alive
(`decoder`, `subresource`, `src_w`, `src_h`); with no source the pane is hidden.
The draw's dest rect is the visible part of the view grid (`view_w` x `view_h`),
which is exactly the pane's client area.

The vertex source is a pre-made three-vertex full-screen triangle; the pixel
shader derives the texel coordinate from `SV_Position` and the dest rect's size
passed as the `view_w`/`view_h` uniforms, samples `MediaTex` with the point or
bilinear sampler chosen by
`linear`, and blends transparent texels onto the two-tone checker background.

The shader source is `src/app/gpu_shader.hlsl`; the DXBC blobs in
`src/app/gpu_shader_code.h` are generated from it and are the only form the app
links — `d3dcompiler.dll` is never loaded:

```
cmd /c "tools\shader-embed\shader-embed.exe src\app\gpu_shader.hlsl src\app\gpu_shader_code.h"
```

Direct3D itself comes from `src/app/d3d11.h`/`d3d11.c` (`d3d11_require()`), loaded
lazily like the other components and never linked.

## Textures

Every uploaded picture is one reference-counted entry in `gpu->_textures`; ids are
1-based, 0 is "no texture". A released id is not reused until every older slot is
empty, so an id stays valid while its texture does.

- `gpu_upload(bits, w, h, alpha)` — a texture copy; with `alpha` false every texel
  gets an opaque alpha.
- `gpu_take_image(im)` — upload and clear the Image's buffer.
- `gpu_retain` / `gpu_release` — owners of an entry.
- `media_take_texture` / `media_drop_texture` — the media item's own reference.
- `gpu_stage_texture` — a staging copy of a texture whose mapped rows (`gpu_stage_bits`,
  `gpu_stage_pitch`) the CPU refinement pass reads; `gpu_stage_end` releases it.

Once a picture is uploaded the ordinary-memory copy is cleared: nothing keeps a
CPU mirror of what the device holds. The loader threads upload before they
report a stage; the UI thread only draws.

## Refinement

A downsample drawn by the device first shows the nearest texel. The exact
area-averaged rect is still computed row by row on the CPU
(`media_refine_start_device`, `media_refine_row_device`) from a staged copy of the
source texture; when every row is done the rect is uploaded and the pass keeps the
resulting texture (`media_refine_keep_texture`). While that texture covers the
same view and rect, `media_composite_texture` draws it directly
(`media_refine_result_texture`) instead of sampling the source again; a view or
rect change starts a fresh pass.

## Video decoded on the device

With `video-hardware-decode` picking `d3d11va` and a pane renderer present, the
decoder's device context is the pane's device: `av_hwdevice_ctx_alloc` is filled
with `gpu_device(gpu)` (AddRef'd, released when the device context is freed) and
`gpu_ffmpeg_lock`/`gpu_ffmpeg_unlock` guard its use. A frame that comes out as
`AV_PIX_FMT_D3D11` is passed through untouched; the pane draws it through the D3D11
video processor (`CreateVideoProcessorInputView` on the surface's array slice,
`SetStreamSourceRect`/`SetStreamDestRect`, `VideoProcessorBlt`), so NV12 surfaces
are converted by the device and never copied to memory.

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
`gpu_device_holders` (decodes still using the device) and
`gpu_read_pixels` (the pixels the device last drew, BGRA row-major). Phase 42 is
the only phase that turns `gpu-rendering` on — every other phase that resets the
config sets it to `false` itself — and the only one that compares
pixels with a tolerance.
