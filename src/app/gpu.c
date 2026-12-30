#include "definc.h"
#include "application_windows.h"

#include "gpu.h"
#include "gpu_priv.h"

#include <stdlib.h>
#include <string.h>

#include "window.h"
#include "application.h"
#include "stubs.h"
#include "util.h"
#include "dynlib/d3d11.h"
#include "gpu_shader_code.h"
#include "image.h"

/* --------------------------------------------------------------------------
 * The media pane of one window: a child window that covers the window's display
 * area, presented through a Direct3D 11 swap chain. Every picture the device
 * shows is drawn into one off-screen render target of the pane's size, which is
 * copied to the swap chain's back buffer before Present. Pictures are COM
 * objects the app holds by reference; decoder surfaces are handed to the draw
 * directly and belong to the caller. doc/gpu.md.
 * -------------------------------------------------------------------------- */

/* Take the device the pane shares with a hardware decoder for one of the pane's
 * own context or swap-chain calls. */
static void device_lock(GpuRenderer* gpu)   { EnterCriticalSection(&gpu->_device_lock); }
static void device_unlock(GpuRenderer* gpu) { LeaveCriticalSection(&gpu->_device_lock); }

/* The second checkerboard tile: the configured media background shifted by 64
 * levels, away from whichever edge it is closest to. */
color_bgr partner_colour(color_bgr cl)
{
    pixel_channel v;
    v = color_bgr_getb(cl); cl = color_bgr_withb(cl, v + 64 <= 255 ? v + 64 : v - 64);
    v = color_bgr_getg(cl); cl = color_bgr_withg(cl, v + 64 <= 255 ? v + 64 : v - 64);
    v = color_bgr_getr(cl); cl = color_bgr_withr(cl, v + 64 <= 255 ? v + 64 : v - 64);
    return cl;
}

void colour_to_rgba(color_bgr rgb, float* out)
{
    out[0] = (float)color_bgr_getr(rgb) / 255.0f;
    out[1] = (float)color_bgr_getg(rgb) / 255.0f;
    out[2] = (float)color_bgr_getb(rgb) / 255.0f;
    out[3] = 1.0f;
}

void pane_hide(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    if (!gpu->_visible) return;
    /* ShowWindow returns the visibility it left behind, not an error code. */
    app_ShowWindow(window_app(gpu->_owner_window), gpu->_pane, SW_HIDE);
    gpu->_visible = false;
}

/* The pane window shows whatever the swap chain last presented, so it is only
 * made visible by a presentation, never by a placement. */
/* Showing or moving a child window lifts it over its siblings; the media pane
 * covers the whole display area, so every pane standing on it has to come back
 * above it. */
static void pane_to_bottom(GpuRenderer* gpu)
{
    if (!gpu->_pane) return;
    gle_warnif(!app_SetWindowPos(window_app(gpu->_owner_window), gpu->_pane, HWND_BOTTOM,
                                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE));
}

static void pane_show(GpuRenderer* gpu)
{
    if (gpu->_visible) return;
    app_ShowWindow(window_app(gpu->_owner_window), gpu->_pane, SW_SHOW);
    pane_to_bottom(gpu);
    gpu->_visible = true;
}

/* Make the render target and the swap-chain buffers the pane's size. Runs only
 * when the pane window is resized. */
bool fit_targets(GpuRenderer* gpu, int w, int h)
{
    app_assert(gpu != NULL);
    if (w <= 0 || h <= 0) return false;
    if (gpu->_target && gpu->_width == w && gpu->_height == h) return true;

    device_lock(gpu);

    /* The swap chain's buffers cannot be resized while one of them is still
     * referenced. */
    if (gpu->_back) { gpu->_back->lpVtbl->Release(gpu->_back); gpu->_back = NULL; }

    HRESULT hr = gpu->_chain->lpVtbl->ResizeBuffers(gpu->_chain, 0, (UINT)w, (UINT)h,
                                                    DXGI_FORMAT_B8G8R8A8_UNORM, 0);
    if (FAILED(hr)) {
        char* why = win_error_text((unsigned long)hr);
        util_set_error("could not resize the media pane's swap chain (error %s)", why);
        free(why);
        device_unlock(gpu);
        return false;
    }

    /* Every view of the render target goes before the target itself: a view left
     * over keeps the texture it looks at alive. The processor and its enumerator
     * belong to the target's size, so they go with it; a processor kept over a
     * replaced target has no output view to blit into. */
    if (gpu->_processor_out)  { gpu->_processor_out->lpVtbl->Release(gpu->_processor_out);  gpu->_processor_out = NULL; }
    if (gpu->_processor)      { gpu->_processor->lpVtbl->Release(gpu->_processor);          gpu->_processor = NULL; }
    if (gpu->_processor_enum) { gpu->_processor_enum->lpVtbl->Release(gpu->_processor_enum); gpu->_processor_enum = NULL; }
    DBG_memset(&gpu->_processor_size, sizeof gpu->_processor_size);
    if (gpu->_target_view)   { gpu->_target_view->lpVtbl->Release(gpu->_target_view);     gpu->_target_view = NULL; }
    if (gpu->_target)        { gpu->_target->lpVtbl->Release(gpu->_target);               gpu->_target = NULL; }

    ID3D11Texture2D* back = NULL;
    if (FAILED(gpu->_chain->lpVtbl->GetBuffer(gpu->_chain, 0, &g_iid_texture2d,
                                              (void**)&back)) || !back) {
        util_set_error("could not reach the media pane's back buffer");
        device_unlock(gpu);
        return false;
    }
    gpu->_back = back;

    D3D11_TEXTURE2D_DESC desc;
    memset(&desc, 0, sizeof desc);
    desc.Width       = (UINT)w;
    desc.Height      = (UINT)h;
    desc.MipLevels   = 1;
    desc.ArraySize   = 1;
    desc.Format      = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count   = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage       = D3D11_USAGE_DEFAULT;
    desc.BindFlags   = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    if (FAILED(gpu->_device->lpVtbl->CreateTexture2D(gpu->_device, &desc, NULL,
                                                     &gpu->_target)) || !gpu->_target) {
        util_set_error("could not allocate the media pane's render target");
        device_unlock(gpu);
        return false;
    }
    if (FAILED(gpu->_device->lpVtbl->CreateRenderTargetView(gpu->_device, (ID3D11Resource*)gpu->_target,
                                                            NULL, &gpu->_target_view)) ||
        !gpu->_target_view) {
        util_set_error("could not view the media pane's render target");
        gpu->_target->lpVtbl->Release(gpu->_target);
        gpu->_target = NULL;
        device_unlock(gpu);
        return false;
    }

    gpu->_width  = w;
    gpu->_height = h;
    device_unlock(gpu);
    return true;
}

/* ------------------------------------------------------------ presentation */

void gpu_place(GpuRenderer* gpu, const RECT* area, const MediaBg* bg, color_bgr display)
{
    app_assert(gpu != NULL);
    app_assert(area != NULL);
    app_assert(bg != NULL);

    int w = area->right - area->left;
    int h = area->bottom - area->top;

    /* fit_targets changes _width/_height, so the placement is decided first. */
    bool moved = gpu->_origin_x != area->left || gpu->_origin_y != area->top ||
                 gpu->_width != w || gpu->_height != h;

    if (w <= 0 || h <= 0 || !fit_targets(gpu, w, h)) {
        gpu->_placed = false;
        pane_hide(gpu);
        return;
    }
    gpu->_placed = true;

    /* The pane is the display area: it moves only when the area does, never
     * while the media pans or zooms. */
    if (moved) {
        gle_warnif(!app_MoveWindow(window_app(gpu->_owner_window), gpu->_pane, area->left, area->top, w, h, TRUE));
        pane_to_bottom(gpu);
    }

    if (gpu->_origin_x   != area->left || gpu->_origin_y   != area->top ||
        gpu->_background.tile != bg->tile ||
        gpu->_background.rgb  != bg->rgb  ||
        gpu->_background.mode != bg->mode ||
        gpu->_display         != display)
        gpu->_pending_new = true;

    gpu->_origin_x   = area->left;
    gpu->_origin_y   = area->top;
    gpu->_background = *bg;
    gpu->_display    = display;
}

void gpu_hide(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    gpu->_aside = true;
    pane_hide(gpu);
}

/* Put the pane aside for the window's teardown before its media is retired: the
 * device outlives every decode that still holds a reference to it, and the
 * references held at this moment are the ones the wait below has to let go. */
void gpu_aside(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    gpu->_aside = true;
#ifndef WITHOUT_TESTS
    if (gpu->_holders > 0) window_app(gpu->_owner_window)->pane_waits++;
#endif // !WITHOUT_TESTS
}

/* The video processor turns a decoder surface into the render target in one
 * pass, scaling as it goes. */
static bool prepare_processor(GpuRenderer* gpu, int in_w, int in_h)
{
    if (!gpu->_video_device || !gpu->_video_context || !gpu->_target) return false;
    if (gpu->_processor && gpu->_processor_size.in_w  == in_w &&
        gpu->_processor_size.in_h  == in_h &&
        gpu->_processor_size.out_w == gpu->_width &&
        gpu->_processor_size.out_h == gpu->_height)
        return true;

    if (gpu->_processor_out) { gpu->_processor_out->lpVtbl->Release(gpu->_processor_out); gpu->_processor_out = NULL; }
    if (gpu->_processor)     { gpu->_processor->lpVtbl->Release(gpu->_processor);         gpu->_processor = NULL; }
    if (gpu->_processor_enum){ gpu->_processor_enum->lpVtbl->Release(gpu->_processor_enum); gpu->_processor_enum = NULL; }
    DBG_memset(&gpu->_processor_size, sizeof gpu->_processor_size);

    D3D11_VIDEO_PROCESSOR_CONTENT_DESC content;
    memset(&content, 0, sizeof content);
    content.InputFrameFormat  = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    content.InputFrameRate.Numerator  = 0;
    content.InputFrameRate.Denominator = 1;
    content.OutputFrameRate.Numerator  = 0;
    content.OutputFrameRate.Denominator = 1;
    content.InputWidth      = (UINT)in_w;
    content.InputHeight     = (UINT)in_h;
    content.OutputWidth     = (UINT)gpu->_width;
    content.OutputHeight    = (UINT)gpu->_height;
    content.Usage           = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;

    if (FAILED(gpu->_video_device->lpVtbl->CreateVideoProcessorEnumerator(gpu->_video_device,
                                                          &content, &gpu->_processor_enum)) ||
        !gpu->_processor_enum)
        return false;

    if (FAILED(gpu->_video_device->lpVtbl->CreateVideoProcessor(gpu->_video_device,
                                gpu->_processor_enum, 0, &gpu->_processor)) || !gpu->_processor)
        return false;

    D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC out_desc;
    memset(&out_desc, 0, sizeof out_desc);
    out_desc.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
    out_desc.Texture2D.MipSlice = 0;

    if (FAILED(gpu->_video_device->lpVtbl->CreateVideoProcessorOutputView(gpu->_video_device,
                                (ID3D11Resource*)gpu->_target, gpu->_processor_enum, &out_desc,
                                &gpu->_processor_out)) ||
        !gpu->_processor_out) {
        gpu->_processor->lpVtbl->Release(gpu->_processor);
        gpu->_processor = NULL;
        return false;
    }

    gpu->_processor_size.in_w  = in_w;
    gpu->_processor_size.in_h  = in_h;
    gpu->_processor_size.out_w = gpu->_width;
    gpu->_processor_size.out_h = gpu->_height;
    return true;
}

/* The frame the next gpu_present draws. A draw with no source leaves the display
 * area at its background colour. */
void gpu_queue(GpuRenderer* gpu, const GpuDraw* draw)
{
    app_assert(gpu != NULL);
    app_assert(draw != NULL);

    /* The renderer owns its own copy of the pictures the draw names. */
    if (gpu->_pending_picture)
        gpu_picture_destroy(gpu, gpu->_pending_picture);
    gpu->_pending_picture = draw->picture ? gpu_picture_copy(gpu, draw->picture) : NULL;

    if (gpu->_preview_picture) gpu_picture_destroy(gpu, gpu->_preview_picture);
    if (gpu->_preview_name)    gpu_picture_destroy(gpu, gpu->_preview_name);

    gpu->_preview_picture = draw->preview.picture ? gpu_picture_copy(gpu, draw->preview.picture) : NULL;
    gpu->_preview_name    = draw->preview.name    ? gpu_picture_copy(gpu, draw->preview.name)    : NULL;

    gpu->_pending = *draw;
    gpu->_pending.picture          = gpu->_pending_picture;
    gpu->_pending.preview.picture  = gpu->_preview_picture;
    gpu->_pending.preview.name     = gpu->_preview_name;

    /* A frame to draw puts the pane back over the display area. */
    gpu->_aside = false;
    gpu->_pending_new = true;
}

/* The video processor scales a decoder surface into the media rect. */
static void draw_decoder(GpuRenderer* gpu, const GpuDraw* draw,
                         int rx0, int ry0, int rx1, int ry1, int src_w, int src_h)
{
#ifndef WITHOUT_TESTS
    ++gpu->_video_draws;
#endif // !WITHOUT_TESTS
    if (!prepare_processor(gpu, src_w, src_h)) return;

    D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC view;
    memset(&view, 0, sizeof view);
    view.FourCC        = 0;   /* the resource's own format */
    view.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipSlice   = 0;
    view.Texture2D.ArraySlice = (UINT)draw->subresource;

    ID3D11VideoProcessorInputView* input = NULL;
    if (FAILED(gpu->_video_device->lpVtbl->CreateVideoProcessorInputView(
            gpu->_video_device, (ID3D11Resource*)draw->decoder, gpu->_processor_enum, &view,
            &input)) || !input) return;

    D3D11_RECT src_rect, dst_rect;
    src_rect.left  = (LONG)((long long)draw->dst_x0 * src_w / draw->view_w);
    src_rect.top   = (LONG)((long long)draw->dst_y0 * src_h / draw->view_h);
    src_rect.right = (LONG)((long long)draw->dst_x1 * src_w / draw->view_w);
    src_rect.bottom = (LONG)((long long)draw->dst_y1 * src_h / draw->view_h);
    dst_rect.left   = (LONG)rx0;
    dst_rect.top    = (LONG)ry0;
    dst_rect.right  = (LONG)rx1;
    dst_rect.bottom = (LONG)ry1;

    gpu->_video_context->lpVtbl->VideoProcessorSetStreamSourceRect(
        gpu->_video_context, gpu->_processor, 0, TRUE, &src_rect);
    gpu->_video_context->lpVtbl->VideoProcessorSetStreamDestRect(
        gpu->_video_context, gpu->_processor, 0, TRUE, &dst_rect);

    D3D11_VIDEO_PROCESSOR_STREAM stream;
    memset(&stream, 0, sizeof stream);
    stream.Enable            = TRUE;
    stream.OutputIndex       = 0;
    stream.InputFrameOrField = (UINT)draw->subresource;
    stream.pInputSurface     = input;

    gle_warnif(gpu->_video_context->lpVtbl->VideoProcessorBlt(
        gpu->_video_context, gpu->_processor, gpu->_processor_out, 0, 1, &stream) != S_OK);
    input->lpVtbl->Release(input);
}

/* One triangle over the draw's rect of `rt`: the media rect of the pane, or a
 * band of a refinement pass texture. `origin_x, origin_y` is the client position
 * of the target's first pixel, which the checker tiles are anchored to. With
 * `blend` off the transparent texels keep their alpha: the backdrop of a pass
 * texture is applied when the pane draws it. */
static void draw_picture(GpuRenderer* gpu, ID3D11RenderTargetView* rt,
                         const GpuDraw* draw, const GpuPicture* picture,
                         int rx0, int ry0, int rx1, int ry1, int src_w, int src_h,
                         int origin_x, int origin_y, bool blend)
{
    GpuUniforms uniforms;
    memset(&uniforms, 0, sizeof uniforms);
    uniforms.rect_x0  = rx0;
    uniforms.rect_y0  = ry0;
    uniforms.tile     = gpu->_background.tile;
    uniforms.origin_x = origin_x;
    uniforms.origin_y = origin_y;
    uniforms.grid_w   = draw->view_w;
    uniforms.grid_h   = draw->view_h;
    uniforms.src_w    = src_w;
    uniforms.src_h    = src_h;
    uniforms.dst_x0   = draw->dst_x0;
    uniforms.dst_y0   = draw->dst_y0;
    uniforms.area     = draw->area ? 1 : 0;
    uniforms.blend    = blend ? 1 : 0;
    uniforms.nearest  = (draw->linear || draw->area) ? 0 : 1;
    colour_to_rgba(gpu->_background.rgb, uniforms.bg_a);
    colour_to_rgba(partner_colour(gpu->_background.rgb), uniforms.bg_b);

    ID3D11SamplerState* sampler = draw->linear ? gpu->_linear : gpu->_nearest;

    gpu->_context->lpVtbl->OMSetRenderTargets(gpu->_context, 1, &rt, NULL);
    gpu->_context->lpVtbl->OMSetBlendState(gpu->_context, NULL, NULL, 0xffffffff);

    /* The viewport is the rect: the shader only sees the pixels it paints. */
    D3D11_VIEWPORT vp;
    vp.TopLeftX = (FLOAT)rx0;
    vp.TopLeftY = (FLOAT)ry0;
    vp.Width    = (FLOAT)(rx1 - rx0);
    vp.Height   = (FLOAT)(ry1 - ry0);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    gpu->_context->lpVtbl->RSSetViewports(gpu->_context, 1, &vp);

    gpu->_context->lpVtbl->UpdateSubresource(gpu->_context, (ID3D11Resource*)gpu->_uniforms, 0,
                                             NULL, &uniforms, 0, 0);
    gpu->_context->lpVtbl->VSSetConstantBuffers(gpu->_context, 0, 1, &gpu->_uniforms);
    gpu->_context->lpVtbl->PSSetConstantBuffers(gpu->_context, 0, 1, &gpu->_uniforms);
    gpu->_context->lpVtbl->VSSetShader(gpu->_context, gpu->_vs, NULL, 0);
    gpu->_context->lpVtbl->PSSetShader(gpu->_context, gpu->_ps, NULL, 0);
    gpu->_context->lpVtbl->PSSetShaderResources(gpu->_context, 0, 1, &picture->view);
    gpu->_context->lpVtbl->PSSetSamplers(gpu->_context, 0, 1, &sampler);

    UINT stride = sizeof(float) * 2;
    UINT offset = 0;
    gpu->_context->lpVtbl->IASetInputLayout(gpu->_context, gpu->_quad_layout);
    gpu->_context->lpVtbl->IASetVertexBuffers(gpu->_context, 0, 1, &gpu->_quad, &stride, &offset);
    gpu->_context->lpVtbl->Draw(gpu->_context, 3, 0);
}

void gpu_paint_target(GpuRenderer* gpu, GpuPicture* target, const GpuDraw* draw,
                      int origin_x, int origin_y)
{
    app_assert(gpu != NULL);
    app_assert(target != NULL);
    app_assert(target->rtv != NULL);
    app_assert(draw != NULL);
    app_assert(draw->picture != NULL);
    app_assert(draw->src_w > 0 && draw->src_h > 0);

    app_assert(draw->picture != target);   /* a texture is never both target and source */

    int rx0 = draw->rect_x0 - origin_x;
    int ry0 = draw->rect_y0 - origin_y;
    int rx1 = draw->rect_x1 - origin_x;
    int ry1 = draw->rect_y1 - origin_y;
    if (rx0 < 0) rx0 = 0;
    if (ry0 < 0) ry0 = 0;
    if (rx1 > target->w) rx1 = target->w;
    if (ry1 > target->h) ry1 = target->h;
    if (rx1 <= rx0 || ry1 <= ry0) return;

    device_lock(gpu);
    draw_picture(gpu, target->rtv, draw, draw->picture,
                 rx0, ry0, rx1, ry1, draw->src_w, draw->src_h, origin_x, origin_y,
                 false);
    device_unlock(gpu);
}

/* Premultiplied ink lettered over the pane: its texels start at the client position
 * (x0, y0), one per pixel, and the untouched ones leave what is under them exactly
 * as it was. `clip` is the client rect the ink may cover: a picture bigger than it
 * loses the parts that fall outside, the grid mapping keeping the visible texels at
 * their own pixels. */
static void draw_ink(GpuRenderer* gpu, const GpuPicture* ink, int x0, int y0,
                     int clip_x0, int clip_y0, int clip_x1, int clip_y1)
{
    int vx0 = x0 > clip_x0 ? x0 : clip_x0;
    int vy0 = y0 > clip_y0 ? y0 : clip_y0;
    int vx1 = x0 + ink->w < clip_x1 ? x0 + ink->w : clip_x1;
    int vy1 = y0 + ink->h < clip_y1 ? y0 + ink->h : clip_y1;
    if (vx1 <= vx0 || vy1 <= vy0) return;

    GpuUniforms uniforms;
    memset(&uniforms, 0, sizeof uniforms);
    uniforms.rect_x0 = x0 - gpu->_origin_x;
    uniforms.rect_y0 = y0 - gpu->_origin_y;
    uniforms.src_w   = ink->w;
    uniforms.src_h   = ink->h;
    uniforms.grid_w  = ink->w;
    uniforms.grid_h  = ink->h;
    uniforms.nearest = 1;

    D3D11_VIEWPORT vp;
    vp.TopLeftX = (FLOAT)(vx0 - gpu->_origin_x);
    vp.TopLeftY = (FLOAT)(vy0 - gpu->_origin_y);
    vp.Width    = (FLOAT)(vx1 - vx0);
    vp.Height   = (FLOAT)(vy1 - vy0);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;

    gpu->_context->lpVtbl->OMSetRenderTargets(gpu->_context, 1, &gpu->_target_view, NULL);
    gpu->_context->lpVtbl->OMSetBlendState(gpu->_context, gpu->_overlay_blend, NULL, 0xffffffff);
    gpu->_context->lpVtbl->RSSetViewports(gpu->_context, 1, &vp);
    gpu->_context->lpVtbl->UpdateSubresource(gpu->_context, (ID3D11Resource*)gpu->_uniforms, 0,
                                             NULL, &uniforms, 0, 0);
    gpu->_context->lpVtbl->VSSetConstantBuffers(gpu->_context, 0, 1, &gpu->_uniforms);
    gpu->_context->lpVtbl->PSSetConstantBuffers(gpu->_context, 0, 1, &gpu->_uniforms);
    gpu->_context->lpVtbl->VSSetShader(gpu->_context, gpu->_vs, NULL, 0);
    gpu->_context->lpVtbl->PSSetShader(gpu->_context, gpu->_ps, NULL, 0);
    gpu->_context->lpVtbl->PSSetShaderResources(gpu->_context, 0, 1, &ink->view);
    gpu->_context->lpVtbl->PSSetSamplers(gpu->_context, 0, 1, &gpu->_nearest);
    gpu->_context->lpVtbl->IASetInputLayout(gpu->_context, gpu->_quad_layout);

    UINT stride = sizeof(float) * 2;
    UINT offset = 0;
    gpu->_context->lpVtbl->IASetVertexBuffers(gpu->_context, 0, 1, &gpu->_quad, &stride, &offset);
    gpu->_context->lpVtbl->Draw(gpu->_context, 3, 0);
}

/* The text overlay, centred in the pane and composited over the media. */
static void draw_overlay(GpuRenderer* gpu, const GpuPicture* overlay)
{
    draw_ink(gpu, overlay,
             gpu->_origin_x + (gpu->_width  - overlay->w) / 2,
             gpu->_origin_y + (gpu->_height - overlay->h) / 2,
             gpu->_origin_x, gpu->_origin_y,
             gpu->_origin_x + gpu->_width, gpu->_origin_y + gpu->_height);
}

/* The neighbour a pan stands beside the media: its picture sampled nearest into the
 * strip it holds, or its name lettered over the media background where the neighbour
 * has no picture of its own yet. */
static void draw_preview(GpuRenderer* gpu)
{
    const GpuPreview* pv = &gpu->_pending.preview;
    if (!pv->present) return;

    if (pv->picture) {
        int rx0 = pv->x0 - gpu->_origin_x, ry0 = pv->y0 - gpu->_origin_y;
        int rx1 = pv->x1 - gpu->_origin_x, ry1 = pv->y1 - gpu->_origin_y;
        if (rx0 < 0) rx0 = 0;
        if (ry0 < 0) ry0 = 0;
        if (rx1 > gpu->_width)  rx1 = gpu->_width;
        if (ry1 > gpu->_height) ry1 = gpu->_height;
        if (rx1 <= rx0 || ry1 <= ry0) return;

        GpuDraw d;
        memset(&d, 0, sizeof d);
        d.picture = pv->picture;
        d.view_w  = pv->grid_w;
        d.view_h  = pv->grid_h;
        d.dst_x0  = pv->cell_x;
        d.dst_y0  = pv->cell_y;
        draw_picture(gpu, gpu->_target_view, &d, pv->picture,
                     rx0, ry0, rx1, ry1, pv->picture->w, pv->picture->h,
                     gpu->_origin_x, gpu->_origin_y, true);
    } else if (pv->name) {
        int x0 = pv->x0 + (pv->x1 - pv->x0 - pv->name->w) / 2;
        int y0 = pv->y0 + (pv->y1 - pv->y0 - pv->name->h) / 2;
        if (x0 < pv->x0) x0 = pv->x0;
        if (y0 < pv->y0) y0 = pv->y0;
        draw_ink(gpu, pv->name, x0, y0, pv->x0, pv->y0, pv->x1, pv->y1);
    }
}


void gpu_set_overlay(GpuRenderer* gpu, const GpuPicture* overlay)
{
    app_assert(gpu != NULL);
    if (gpu->_overlay) gpu_picture_destroy(gpu, gpu->_overlay);
    gpu->_overlay = overlay ? gpu_picture_copy(gpu, overlay) : NULL;
    gpu->_pending_new = true;
}

/* Every draw queued on this context has reached the GPU when this returns: the
 * 1x1 copy is the last command in the buffer and Map only answers once the GPU
 * has carried it out. */
void gpu_wait(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);

    device_lock(gpu);
    gpu->_context->lpVtbl->Flush(gpu->_context);
    if (gpu->_sync && gpu->_target) {
        D3D11_BOX box;
        box.left  = 0; box.top  = 0; box.front = 0;
        box.right = 1; box.bottom = 1; box.back  = 1;
        gpu->_context->lpVtbl->CopySubresourceRegion(
            gpu->_context, (ID3D11Resource*)gpu->_sync, 0, 0, 0, 0,
            (ID3D11Resource*)gpu->_target, 0, &box);
        D3D11_MAPPED_SUBRESOURCE mapped;
        if (SUCCEEDED(gpu->_context->lpVtbl->Map(gpu->_context, (ID3D11Resource*)gpu->_sync,
                                                0, D3D11_MAP_READ, 0, &mapped)))
            gpu->_context->lpVtbl->Unmap(gpu->_context, (ID3D11Resource*)gpu->_sync, 0);
    }
    device_unlock(gpu);
}

/* The queued frame drawn again into the pane: the picture it names changed in
 * place, so the pane has to sample it once more. */
void gpu_refresh(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    gpu->_pending_new = true;
    gpu_present(gpu);
}

void gpu_present(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);

    /* The pane is put aside: the CPU composite paints the media rect, and a
     * presentation would show the frame the pane last drew over it. */
    if (gpu->_aside) return;

    /* Nothing new to show: the pane already holds this frame. */
    if (!gpu->_pending_new) return;
    gpu->_pending_new = false;

    GpuDraw draw = gpu->_pending;
    const GpuPicture* picture = gpu->_pending_picture;
    int src_w = draw.decoder ? draw.src_w : (picture ? picture->w : 0);
    int src_h = draw.decoder ? draw.src_h : (picture ? picture->h : 0);

    /* The media rect in pane pixels: the draw names it in client coordinates. */
    int rx0 = draw.rect_x0 - gpu->_origin_x;
    int ry0 = draw.rect_y0 - gpu->_origin_y;
    int rx1 = draw.rect_x1 - gpu->_origin_x;
    int ry1 = draw.rect_y1 - gpu->_origin_y;
    if (rx0 < 0) rx0 = 0;
    if (ry0 < 0) ry0 = 0;
    if (rx1 > gpu->_width)  rx1 = gpu->_width;
    if (ry1 > gpu->_height) ry1 = gpu->_height;

    if (gpu->_target) {
        device_lock(gpu);

        D3D11_VIEWPORT vp;
        vp.TopLeftX = 0.0f;
        vp.TopLeftY = 0.0f;
        vp.Width    = (FLOAT)gpu->_width;
        vp.Height   = (FLOAT)gpu->_height;
        vp.MinDepth = 0.0f;
        vp.MaxDepth = 1.0f;

        gpu->_context->lpVtbl->OMSetRenderTargets(gpu->_context, 1, &gpu->_target_view, NULL);
        gpu->_context->lpVtbl->OMSetBlendState(gpu->_context, NULL, NULL, 0xffffffff);
        gpu->_context->lpVtbl->RSSetViewports(gpu->_context, 1, &vp);

        /* The display area around the media rect. */
        float fill[4];
        colour_to_rgba(gpu->_display, fill);
        gpu->_context->lpVtbl->ClearRenderTargetView(gpu->_context, gpu->_target_view, fill);

        if ((draw.decoder || picture) && rx1 > rx0 && ry1 > ry0 &&
            draw.dst_x1 > draw.dst_x0 && draw.dst_y1 > draw.dst_y0) {
            if (draw.decoder) draw_decoder(gpu, &draw, rx0, ry0, rx1, ry1, src_w, src_h);
            else              draw_picture(gpu, gpu->_target_view,
                                           &draw, picture, rx0, ry0, rx1, ry1, src_w, src_h,
                                           gpu->_origin_x, gpu->_origin_y, true);
        }

        if (gpu->_pending.preview.present) draw_preview(gpu);

        if (gpu->_overlay) draw_overlay(gpu, gpu->_overlay);

        gpu->_context->lpVtbl->Flush(gpu->_context);
        if (gpu->_back)
            gpu->_context->lpVtbl->CopyResource(gpu->_context, (ID3D11Resource*)gpu->_back,
                                                (ID3D11Resource*)gpu->_target);
        gle_warnif(gpu->_chain->lpVtbl->Present(gpu->_chain, 0, 0) != S_OK);
        device_unlock(gpu);
#ifndef WITHOUT_TESTS
        ++gpu->_present_count;
#endif // !WITHOUT_TESTS
        if (gpu->_placed) pane_show(gpu);
    }
}

/* The device a hardware decoder shares: the lock FFmpeg's d3d11 device context
 * uses for its context calls is the renderer's own, so decoder work and pane
 * draws never run at the same time. */
void gpu_ffmpeg_lock(void* ctx)   { EnterCriticalSection(&((GpuRenderer*)ctx)->_device_lock); }
void gpu_ffmpeg_unlock(void* ctx) { LeaveCriticalSection(&((GpuRenderer*)ctx)->_device_lock); }

/* Whoever keeps this pane's device holds one reference to it while it does. */
void gpu_hold_device(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    if (InterlockedIncrement((LONG*)&gpu->_holders) == 1)
        gle_warnif(!ResetEvent(gpu->_rest_event));
}

void gpu_release_device(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    if (InterlockedDecrement((LONG*)&gpu->_holders) == 0)
        gle_warnif(!SetEvent(gpu->_rest_event));
}

#ifndef WITHOUT_TESTS
int test_gpu_device_holders(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    return (int)gpu->_holders;
}

bool test_gpu_has_overlay(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    return gpu->_overlay != NULL;
}

bool test_gpu_has_preview(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    return gpu->_pending.preview.present;
}

void test_gpu_preview_rect(const GpuRenderer* gpu, int* x0, int* y0, int* x1, int* y1)
{
    app_assert(gpu != NULL);
    app_assert(x0 != NULL);
    app_assert(y0 != NULL);
    app_assert(x1 != NULL);
    app_assert(y1 != NULL);
    const GpuPreview* pv = &gpu->_pending.preview;
    if (!pv->present) { *x0 = *y0 = *x1 = *y1 = 0; return; }
    *x0 = pv->x0; *y0 = pv->y0; *x1 = pv->x1; *y1 = pv->y1;
}

void test_gpu_tile_anchor(const GpuRenderer* gpu, int* x, int* y)
{
    app_assert(gpu != NULL);
    app_assert(x != NULL);
    app_assert(y != NULL);
    *x = gpu->_origin_x;
    *y = gpu->_origin_y;
}
#endif // !WITHOUT_TESTS

/* -------------------------------------------------------------- creation */

static const wchar_t* g_pane_class = L"MediaViewerMediaPane";
static bool           g_pane_class_registered = false;
static SRWLOCK        g_pane_class_lock = SRWLOCK_INIT;

/* A mouse gesture begun on the pane belongs to the window it sits in: the
 * pointer's position is carried from the pane's client area to the window's
 * before the message is handed on. The wheel message names a screen position, a
 * raw-input report names a device and a pointer message names the physical screen
 * point of the contact: none of those needs mapping. */
static LRESULT hand_mouse_to_owner(HWND pane, UINT message, WPARAM wParam, LPARAM lParam)
{
    HWND owner = app_GetParent(mainthread_try_getapp(), pane);
    if (!owner) return app_DefWindowProcW(mainthread_try_getapp(), pane, message, wParam, lParam);

    if (message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL || message == WM_INPUT ||
        message == WM_POINTERDOWN || message == WM_POINTERUPDATE ||
        message == WM_POINTERUP || message == WM_POINTERLEAVE)
        return app_SendMessageW(mainthread_try_getapp(), owner, message, wParam, lParam);

    POINT p;
    p.x = (int)LOWORD(lParam);
    p.y = (int)HIWORD(lParam);
    gle_warnif(!app_MapWindowPoints(mainthread_try_getapp(), pane, owner, &p, 1));
    return app_SendMessageW(mainthread_try_getapp(), owner, message, wParam, MAKELPARAM((short)p.x, (short)p.y));
}

static LRESULT WINAPI pane_window_proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message) {
        case WM_ERASEBKGND:
            return 1;                        /* the swap chain covers every pixel */
        case WM_PAINT: {
            PAINTSTRUCT ps;
            app_BeginPaint(mainthread_try_getapp(), hwnd, &ps);
            app_EndPaint(mainthread_try_getapp(), hwnd, &ps);
            return 0;
        }
        case WM_SETCURSOR:
            /* The pane has no cursor of its own: the owner picks it from the
             * pointer's position, which is the media rect the pane covers. */
            if (LOWORD(lParam) == HTCLIENT) return hand_mouse_to_owner(hwnd, message, wParam, lParam);
            return app_DefWindowProcW(mainthread_try_getapp(), hwnd, message, wParam, lParam);
        case WM_MOUSEMOVE:
        case WM_MOUSELEAVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MBUTTONDBLCLK:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
        case WM_XBUTTONDBLCLK:
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
        case WM_INPUT:
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
        case WM_POINTERLEAVE:
            return hand_mouse_to_owner(hwnd, message, wParam, lParam);
        default:
            return app_DefWindowProcW(mainthread_try_getapp(), hwnd, message, wParam, lParam);
    }
}

static bool register_pane_class(void)
{
    AcquireSRWLockExclusive(&g_pane_class_lock);
    if (!g_pane_class_registered) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.style         = CS_DBLCLKS;   /* without it the pane gets two presses, never a double-click */
        wc.lpfnWndProc   = pane_window_proc;
        wc.hInstance     = GetModuleHandleW(NULL);
        wc.lpszClassName = g_pane_class;
        g_pane_class_registered = RegisterClassW(&wc) != 0;
        if (!g_pane_class_registered)
            util_set_error("could not register the media pane window class");
    }
    bool registered = g_pane_class_registered;
    ReleaseSRWLockExclusive(&g_pane_class_lock);
    return registered;
}

static ID3D11SamplerState* make_sampler(ID3D11Device* device, D3D11_FILTER filter)
{
    D3D11_SAMPLER_DESC desc;
    memset(&desc, 0, sizeof desc);
    desc.Filter        = filter;
    desc.AddressU      = D3D11_TEXTURE_ADDRESS_CLAMP;
    desc.AddressV      = D3D11_TEXTURE_ADDRESS_CLAMP;
    desc.AddressW      = D3D11_TEXTURE_ADDRESS_CLAMP;
    desc.MaxAnisotropy = 1;
    desc.ComparisonFunc  = D3D11_COMPARISON_ALWAYS;

    ID3D11SamplerState* sampler = NULL;
    if (FAILED(device->lpVtbl->CreateSamplerState(device, &desc, &sampler))) return NULL;
    return sampler;
}

GpuRenderer* gpu_create(Window* owner_window)   // [lock]
{
    app_assert(owner_window != NULL);
#ifndef WITHOUT_TESTS
    /* A self-test takes a device only when its phase owns the media pane. */
    app_assert(!stubs_active() || window_app(owner_window)->gpu_test_enabled);
#endif

    LibD3D11* d3d = d3d11_require();
    if (!d3d) return NULL;
    if (!register_pane_class()) return NULL;

    int w, h;
    window_get_client_size(owner_window, &w, &h);
    if (w <= 0 || h <= 0) return NULL;

    GpuRenderer* gpu = (GpuRenderer*)calloc(1, sizeof(GpuRenderer));
    if (!gpu) { util_set_error("out of memory for the media pane"); return NULL; }
    InitializeCriticalSection(&gpu->_device_lock);
    gpu->_rest_event   = CreateEventW(NULL, TRUE, TRUE, NULL);
    gpu->_owner_window = owner_window;

    gpu->_pane = app_CreateWindowExW(window_app(owner_window), 0, g_pane_class, L"",
                                     /* WS_CLIPSIBLINGS needed when a text pane is shown */
                                     WS_CHILD | WS_CLIPSIBLINGS,
                                     0, 0, w, h, window_handle(owner_window),
                                     NULL, NULL, NULL);
    if (!gpu->_pane) { free(gpu); return NULL; }
    /* gpu->_pane is revealed by gpu_present, never by placement */

    DXGI_SWAP_CHAIN_DESC chain;
    memset(&chain, 0, sizeof chain);
    chain.BufferCount    = 2;
    chain.BufferDesc.Width  = (UINT)w;
    chain.BufferDesc.Height = (UINT)h;
    chain.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    chain.BufferUsage     = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    chain.OutputWindow    = gpu->_pane;
    chain.SampleDesc.Count   = 1;
    chain.SampleDesc.Quality = 0;
    chain.Windowed        = TRUE;
    chain.SwapEffect      = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    HRESULT hr = d3d->CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0,
                                               NULL, 0, D3D11_SDK_VERSION,
                                               &chain, &gpu->_chain, &gpu->_device,
                                               NULL, &gpu->_context);
    if (FAILED(hr) || !gpu->_chain || !gpu->_device || !gpu->_context) {
        char* why = win_error_text((unsigned long)hr);
        util_set_error("no Direct3D 11 device for the media pane (error %s)", why);
        free(why);
        gle_warnif(!app_DestroyWindow(window_app(owner_window), gpu->_pane));
        free(gpu);
        return NULL;
    }

    /* The shader is compiled ahead of time (gpu_shader.hlsl -> gpu_shader_code.h),
     * so no shader compiler module is needed at runtime. */
    /* The video interfaces come from the device and its context. A device that
     * has no video support (WARP, the reference rasterizer) answers E_NOINTERFACE:
     * decoder surfaces are then never drawn by the pane. */
    gle_warnif(gpu->_device->lpVtbl->QueryInterface(gpu->_device, &g_iid_video_device,
                                                    (void**)&gpu->_video_device) != S_OK);
    if (gpu->_video_device)
        gle_warnif(gpu->_context->lpVtbl->QueryInterface(gpu->_context, &g_iid_video_context,
                                                         (void**)&gpu->_video_context) != S_OK);

    bool shaders = SUCCEEDED(gpu->_device->lpVtbl->CreateVertexShader(gpu->_device,
                    g_shader_vs, countof(g_shader_vs), NULL, &gpu->_vs)) &&
                   SUCCEEDED(gpu->_device->lpVtbl->CreatePixelShader(gpu->_device,
                    g_shader_ps, countof(g_shader_ps), NULL, &gpu->_ps));

    D3D11_BUFFER_DESC buffer;
    memset(&buffer, 0, sizeof buffer);
    buffer.ByteWidth    = sizeof(GpuUniforms);
    buffer.Usage      = D3D11_USAGE_DEFAULT;
    buffer.BindFlags  = D3D11_BIND_CONSTANT_BUFFER;
    shaders &= SUCCEEDED(gpu->_device->lpVtbl->CreateBuffer(gpu->_device, &buffer, NULL,
                                                            &gpu->_uniforms));

    /* The pane only ever draws one full-screen triangle, whose corners cover the
     * viewport: (0,0), (2,0), (0,2) in clip space. */
    {
        static const float corners[6] = { 0.0f, 0.0f, 0.0f, 2.0f, 2.0f, 0.0f };
        D3D11_BUFFER_DESC vb;
        memset(&vb, 0, sizeof vb);
        vb.ByteWidth   = sizeof corners;
        vb.Usage       = D3D11_USAGE_DEFAULT;
        vb.BindFlags   = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA data;
        memset(&data, 0, sizeof data);
        data.pSysMem   = corners;
        shaders &= SUCCEEDED(gpu->_device->lpVtbl->CreateBuffer(gpu->_device, &vb, &data,
                                                                &gpu->_quad));

        D3D11_INPUT_ELEMENT_DESC layout[1] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }
        };
        shaders &= SUCCEEDED(gpu->_device->lpVtbl->CreateInputLayout(gpu->_device, layout, 1,
                                                     g_shader_vs, countof(g_shader_vs),
                                                     &gpu->_quad_layout));
    }

    gpu->_context->lpVtbl->IASetPrimitiveTopology(gpu->_context,
                                                  D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    gpu->_nearest = make_sampler(gpu->_device, D3D11_FILTER_MIN_MAG_MIP_POINT);
    gpu->_linear  = make_sampler(gpu->_device, D3D11_FILTER_MIN_MAG_MIP_LINEAR);

    /* The overlay's texels hold premultiplied ink, so adding them to the target
     * composites the text over the media. */
    /* The fence texture gpu_wait copies a texel of the render target into. */
    D3D11_TEXTURE2D_DESC fence;
    memset(&fence, 0, sizeof fence);
    fence.Width          = 1;
    fence.Height         = 1;
    fence.MipLevels      = 1;
    fence.ArraySize      = 1;
    fence.Format         = DXGI_FORMAT_B8G8R8A8_UNORM;
    fence.SampleDesc.Count   = 1;
    fence.SampleDesc.Quality = 0;
    fence.Usage          = D3D11_USAGE_STAGING;
    fence.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    shaders &= SUCCEEDED(gpu->_device->lpVtbl->CreateTexture2D(gpu->_device, &fence, NULL,
                                                               &gpu->_sync));

    D3D11_BLEND_DESC blend;
    memset(&blend, 0, sizeof blend);
    blend.RenderTarget[0].BlendEnable        = TRUE;
    blend.RenderTarget[0].SrcBlend           = D3D11_BLEND_ONE;
    blend.RenderTarget[0].DestBlend          = D3D11_BLEND_INV_SRC_ALPHA;
    blend.RenderTarget[0].BlendOp            = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].SrcBlendAlpha      = D3D11_BLEND_ONE;
    blend.RenderTarget[0].DestBlendAlpha     = D3D11_BLEND_INV_SRC_ALPHA;
    blend.RenderTarget[0].BlendOpAlpha       = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    shaders &= SUCCEEDED(gpu->_device->lpVtbl->CreateBlendState(gpu->_device, &blend,
                                                                 &gpu->_overlay_blend));

    if (!shaders || !gpu->_nearest || !gpu->_linear) {
        gpu_destroy(gpu);
        util_set_error("could not build the media pane's shaders");
        return NULL;
    }

    return gpu;
}

void gpu_destroy(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);

    /* A decode that outlived the window still works with this pane's device: the
     * renderer is put aside only after every reference to it is let go. */
    for (;;) {
        int pending = (int)gpu->_holders;
        if (pending == 0) break;
        app_assert(gpu->_rest_event != NULL);
        gle_warnif(WaitForSingleObject(gpu->_rest_event, GPU_REST_TIMEOUT_MS) == WAIT_FAILED);
    }

    if (gpu->_pending_picture)
        gpu_picture_destroy(gpu, gpu->_pending_picture);
    if (gpu->_preview_picture)
        gpu_picture_destroy(gpu, gpu->_preview_picture);
    if (gpu->_preview_name)
        gpu_picture_destroy(gpu, gpu->_preview_name);
    if (gpu->_overlay)
        gpu_picture_destroy(gpu, gpu->_overlay);

    if (gpu->_processor_out)    gpu->_processor_out->lpVtbl->Release(gpu->_processor_out);
    if (gpu->_processor)        gpu->_processor->lpVtbl->Release(gpu->_processor);
    if (gpu->_processor_enum)   gpu->_processor_enum->lpVtbl->Release(gpu->_processor_enum);
    if (gpu->_target)           gpu->_target->lpVtbl->Release(gpu->_target);
    if (gpu->_target_view)      gpu->_target_view->lpVtbl->Release(gpu->_target_view);
    if (gpu->_sync)             gpu->_sync->lpVtbl->Release(gpu->_sync);
    if (gpu->_back)             gpu->_back->lpVtbl->Release(gpu->_back);
    if (gpu->_video_context)    gpu->_video_context->lpVtbl->Release(gpu->_video_context);
    if (gpu->_video_device)     gpu->_video_device->lpVtbl->Release(gpu->_video_device);
    if (gpu->_uniforms)         gpu->_uniforms->lpVtbl->Release(gpu->_uniforms);
    if (gpu->_quad)             gpu->_quad->lpVtbl->Release(gpu->_quad);
    if (gpu->_quad_layout)      gpu->_quad_layout->lpVtbl->Release(gpu->_quad_layout);
    if (gpu->_overlay_blend)    gpu->_overlay_blend->lpVtbl->Release(gpu->_overlay_blend);
    if (gpu->_linear)           gpu->_linear->lpVtbl->Release(gpu->_linear);
    if (gpu->_nearest)          gpu->_nearest->lpVtbl->Release(gpu->_nearest);
    if (gpu->_ps)               gpu->_ps->lpVtbl->Release(gpu->_ps);
    if (gpu->_vs)               gpu->_vs->lpVtbl->Release(gpu->_vs);
    if (gpu->_context)          gpu->_context->lpVtbl->Release(gpu->_context);
    if (gpu->_chain)            gpu->_chain->lpVtbl->Release(gpu->_chain);
    if (gpu->_device)           gpu->_device->lpVtbl->Release(gpu->_device);
    if (gpu->_pane)             gle_warnif(!app_DestroyWindow(window_app(gpu->_owner_window), gpu->_pane));
    if (gpu->_rest_event)       gle_warnif(!CloseHandle(gpu->_rest_event));
    DeleteCriticalSection(&gpu->_device_lock);

    DBG_memset(gpu, sizeof(GpuRenderer));
    free(gpu);
}

HWND gpu_window(GpuRenderer* gpu)          { app_assert(gpu); return gpu->_pane; }
ID3D11Device* gpu_device(GpuRenderer* gpu) { app_assert(gpu); return gpu->_device; }
