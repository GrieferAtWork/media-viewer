#include "definc.h"

#include "gpu.h"
#include "gpu_priv.h"

#include <stdlib.h>
#include <string.h>

#include "window.h"
#include "util.h"
#include "dynlib/d3d11.h"
#include "gpu_shader_code.h"
#include "image.h"

/* --------------------------------------------------------------------------
   The media pane of one window: a child window whose client area is the media
   rect, presented through a Direct3D 11 swap chain. Every picture the device
   shows is drawn into one off-screen render target of the pane's size, which is
   copied to the swap chain's back buffer before Present. Textures the app
   uploads are reference counted in gpu->_textures; decoder surfaces are handed
   to the draw directly and belong to the caller. doc/gpu.md.
   -------------------------------------------------------------------------- */

/* The second checkerboard tile: the configured media background shifted by 64
   levels, away from whichever edge it is closest to. */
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
    if (!gpu->_visible) return;
    /* ShowWindow returns the visibility it left behind, not an error code. */
    ShowWindow(gpu->_pane, SW_HIDE);
    gpu->_visible = false;
}

/* Make the render target and the swap-chain buffers the pane's size. Caller
   holds _lock; no view of a swap-chain buffer is kept across a resize. */
bool fit_targets(GpuRenderer* gpu, int w, int h)
{
    if (w <= 0 || h <= 0) return false;
    if (gpu->_target && gpu->_width == w && gpu->_height == h) return true;

    /* The swap chain's buffers cannot be resized while one of them is still
       referenced. */
    if (gpu->_back) { gpu->_back->lpVtbl->Release(gpu->_back); gpu->_back = NULL; }

    HRESULT hr = gpu->_chain->lpVtbl->ResizeBuffers(gpu->_chain, 0, (UINT)w, (UINT)h,
                                                  DXGI_FORMAT_B8G8R8A8_UNORM, 0);
    if (FAILED(hr)) {
        char* why = win_error_text((unsigned long)hr);
        util_set_error("could not resize the media pane's swap chain (error %s)", why);
        free(why);
        return false;
    }

    if (gpu->_processor_out) { gpu->_processor_out->lpVtbl->Release(gpu->_processor_out); gpu->_processor_out = NULL; }
    if (gpu->_target)        { gpu->_target->lpVtbl->Release(gpu->_target);               gpu->_target = NULL; }

    ID3D11Texture2D* back = NULL;
    if (FAILED(gpu->_chain->lpVtbl->GetBuffer(gpu->_chain, 0, &g_iid_texture2d,
                                             (void**)&back)) || !back) {
        util_set_error("could not reach the media pane's back buffer");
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
        return false;
    }
    if (FAILED(gpu->_device->lpVtbl->CreateRenderTargetView(gpu->_device, (ID3D11Resource*)gpu->_target,
                                                            NULL, &gpu->_target_view)) ||
        !gpu->_target_view) {
        util_set_error("could not view the media pane's render target");
        gpu->_target->lpVtbl->Release(gpu->_target);
        gpu->_target = NULL;
        return false;
    }

    gpu->_width  = w;
    gpu->_height = h;
    return true;
}

/* ------------------------------------------------------------ presentation */

void gpu_place(GpuRenderer* gpu, const RECT* rect, const MediaBg* bg,
               int area_left, int area_top)   // [lock]
{
    app_assert(gpu != NULL);
    app_assert(rect != NULL);

    EnterCriticalSection(&gpu->_lock);

    int w = rect->right - rect->left;
    int h = rect->bottom - rect->top;
    if (w <= 0 || h <= 0 || !fit_targets(gpu, w, h)) {
        pane_hide(gpu);
        LeaveCriticalSection(&gpu->_lock);
        return;
    }

    if (!gpu->_visible) {
        ShowWindow(gpu->_pane, SW_SHOW);
        gpu->_visible = true;
    }
    gle_warnif(!MoveWindow(gpu->_pane, rect->left, rect->top, w, h, TRUE));

    gpu->_origin_x   = rect->left - area_left;
    gpu->_origin_y   = rect->top  - area_top;
    gpu->_background = *bg;

    LeaveCriticalSection(&gpu->_lock);
}

void gpu_hide(GpuRenderer* gpu)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);
    pane_hide(gpu);
    LeaveCriticalSection(&gpu->_lock);
}

/* The video processor turns a decoder surface into the render target in one
   pass, scaling as it goes. Caller holds _lock. */
static bool prepare_processor(GpuRenderer* gpu, int in_w, int in_h)
{
    if (!gpu->_video_device || !gpu->_video_context || !gpu->_target) return false;
    if (gpu->_processor && gpu->_processor_in_w == in_w && gpu->_processor_in_h == in_h &&
        gpu->_processor_out_w == gpu->_width && gpu->_processor_out_h == gpu->_height)
        return true;

    if (gpu->_processor_out) { gpu->_processor_out->lpVtbl->Release(gpu->_processor_out); gpu->_processor_out = NULL; }
    if (gpu->_processor)     { gpu->_processor->lpVtbl->Release(gpu->_processor);         gpu->_processor = NULL; }
    if (gpu->_processor_enum){ gpu->_processor_enum->lpVtbl->Release(gpu->_processor_enum); gpu->_processor_enum = NULL; }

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

    gpu->_processor_in_w  = in_w;
    gpu->_processor_in_h  = in_h;
    gpu->_processor_out_w = gpu->_width;
    gpu->_processor_out_h = gpu->_height;
    return true;
}

/* The frame the next gpu_present draws. A draw with no source hides the pane. */
void gpu_queue(GpuRenderer* gpu, const GpuDraw* draw)   // [lock]
{
    app_assert(gpu != NULL);
    app_assert(draw != NULL);

    EnterCriticalSection(&gpu->_lock);

    if (gpu->_pending.texture) gpu_release(gpu, gpu->_pending.texture);
    gpu->_pending = *draw;
    if (gpu->_pending.texture) gpu->_pending.texture = gpu_retain(gpu, draw->texture);

    if (!gpu->_pending.texture && !gpu->_pending.decoder) pane_hide(gpu);
    LeaveCriticalSection(&gpu->_lock);
}

void gpu_present(GpuRenderer* gpu)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);

    GpuDraw draw = gpu->_pending;
    GpuTexture* entry = draw.texture ? texture_slot(gpu, draw.texture) : NULL;
    ID3D11Texture2D* source = draw.decoder ? draw.decoder : (entry ? entry->_tex : NULL);
    int src_w = draw.decoder ? draw.src_w : (entry ? entry->_w : 0);
    int src_h = draw.decoder ? draw.src_h : (entry ? entry->_h : 0);

    if (source && gpu->_target && draw.dst_x1 > draw.dst_x0 && draw.dst_y1 > draw.dst_y0) {
        if (draw.decoder) {
            ++gpu->_video_draws;
            if (prepare_processor(gpu, src_w, src_h)) {
                D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC view;
                memset(&view, 0, sizeof view);
                view.FourCC        = 0;   /* the resource's own format */
                view.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
                view.Texture2D.MipSlice   = 0;
                view.Texture2D.ArraySlice = (UINT)draw.subresource;

                ID3D11VideoProcessorInputView* input = NULL;
                if (SUCCEEDED(gpu->_video_device->lpVtbl->CreateVideoProcessorInputView(
                        gpu->_video_device, (ID3D11Resource*)source, gpu->_processor_enum, &view, &input)) && input) {
                    D3D11_RECT src_rect, dst_rect;
                    src_rect.left  = (LONG)((long long)draw.dst_x0 * src_w / draw.view_w);
                    src_rect.top   = (LONG)((long long)draw.dst_y0 * src_h / draw.view_h);
                    src_rect.right = (LONG)((long long)draw.dst_x1 * src_w / draw.view_w);
                    src_rect.bottom = (LONG)((long long)draw.dst_y1 * src_h / draw.view_h);
                    dst_rect.left   = 0;
                    dst_rect.top    = 0;
                    dst_rect.right  = (LONG)gpu->_width;
                    dst_rect.bottom = (LONG)gpu->_height;

                    gpu->_video_context->lpVtbl->VideoProcessorSetStreamSourceRect(
                        gpu->_video_context, gpu->_processor, 0, TRUE, &src_rect);
                    gpu->_video_context->lpVtbl->VideoProcessorSetStreamDestRect(
                        gpu->_video_context, gpu->_processor, 0, TRUE, &dst_rect);

                    D3D11_VIDEO_PROCESSOR_STREAM stream;
                    memset(&stream, 0, sizeof stream);
                    stream.Enable            = TRUE;
                    stream.OutputIndex       = 0;
                    stream.InputFrameOrField = (UINT)draw.subresource;
                    stream.pInputSurface     = input;

                    gle_warnif(gpu->_video_context->lpVtbl->VideoProcessorBlt(
                        gpu->_video_context, gpu->_processor, gpu->_processor_out, 0, 1,
                        &stream) != S_OK);
                    input->lpVtbl->Release(input);
                }
            }
        } else {
            GpuUniforms uniforms;
            memset(&uniforms, 0, sizeof uniforms);
            uniforms.tex_x0 = (float)draw.dst_x0 / (float)draw.view_w;
            uniforms.tex_y0 = (float)draw.dst_y0 / (float)draw.view_h;
            uniforms.tex_x1 = (float)draw.dst_x1 / (float)draw.view_w;
            uniforms.tex_y1 = (float)draw.dst_y1 / (float)draw.view_h;
            uniforms.tile     = gpu->_background.tile;
            uniforms.origin_x = gpu->_origin_x;
            uniforms.origin_y = gpu->_origin_y;
            uniforms.view_w   = (float)(draw.dst_x1 - draw.dst_x0);
            uniforms.view_h   = (float)(draw.dst_y1 - draw.dst_y0);
            colour_to_rgba(gpu->_background.rgb, uniforms.bg_a);
            colour_to_rgba(partner_colour(gpu->_background.rgb), uniforms.bg_b);

            ID3D11SamplerState* sampler = draw.linear ? gpu->_linear : gpu->_nearest;

            D3D11_VIEWPORT vp;
            vp.TopLeftX = 0.0f;
            vp.TopLeftY = 0.0f;
            vp.Width    = (FLOAT)gpu->_width;
            vp.Height   = (FLOAT)gpu->_height;
            vp.MinDepth = 0.0f;
            vp.MaxDepth = 1.0f;

            gpu->_context->lpVtbl->OMSetRenderTargets(gpu->_context, 1,
                                                      &gpu->_target_view, NULL);
            gpu->_context->lpVtbl->RSSetViewports(gpu->_context, 1, &vp);
            gpu->_context->lpVtbl->ClearRenderTargetView(gpu->_context, gpu->_target_view,
                                                         uniforms.bg_a);
            gpu->_context->lpVtbl->UpdateSubresource(gpu->_context, (ID3D11Resource*)gpu->_uniforms, 0, NULL,
                                                     &uniforms, 0, 0);
            gpu->_context->lpVtbl->VSSetConstantBuffers(gpu->_context, 0, 1, &gpu->_uniforms);
            gpu->_context->lpVtbl->PSSetConstantBuffers(gpu->_context, 0, 1, &gpu->_uniforms);
            gpu->_context->lpVtbl->VSSetShader(gpu->_context, gpu->_vs, NULL, 0);
            gpu->_context->lpVtbl->PSSetShader(gpu->_context, gpu->_ps, NULL, 0);
            gpu->_context->lpVtbl->PSSetShaderResources(gpu->_context, 0, 1, &entry->_view);
            gpu->_context->lpVtbl->PSSetSamplers(gpu->_context, 0, 1, &sampler);
            UINT stride = sizeof(float) * 2;
            UINT offset   = 0;

            gpu->_context->lpVtbl->IASetInputLayout(gpu->_context, gpu->_quad_layout);
            gpu->_context->lpVtbl->IASetVertexBuffers(gpu->_context, 0, 1,
                                                     &gpu->_quad, &stride, &offset);

            gpu->_context->lpVtbl->Draw(gpu->_context, 3, 0);
        }

        gpu->_context->lpVtbl->Flush(gpu->_context);
        if (gpu->_back)
            gpu->_context->lpVtbl->CopyResource(gpu->_context, (ID3D11Resource*)gpu->_back, (ID3D11Resource*)gpu->_target);
        gle_warnif(gpu->_chain->lpVtbl->Present(gpu->_chain, 0, 0) != S_OK);
        ++gpu->_present_count;
    }

    LeaveCriticalSection(&gpu->_lock);
}

/* The device a hardware decoder shares: the lock FFmpeg's d3d11 device context
   uses for its context calls is the renderer's own, so decoder work and pane
   draws never run at the same time. */
void gpu_ffmpeg_lock(void* ctx)   { EnterCriticalSection(&((GpuRenderer*)ctx)->_lock); }
void gpu_ffmpeg_unlock(void* ctx) { LeaveCriticalSection(&((GpuRenderer*)ctx)->_lock); }

/* A decode that outlived the window it was shown in still touches this pane's
   device: it holds one reference to it while it does. */
void gpu_share_device(GpuRenderer* gpu)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);
    if (gpu->_holders == 0) gle_warnif(!ResetEvent(gpu->_rest_event));
    ++gpu->_holders;
    LeaveCriticalSection(&gpu->_lock);
}

void gpu_release_device(GpuRenderer* gpu)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);
    --gpu->_holders;
    if (gpu->_holders == 0) gle_warnif(!SetEvent(gpu->_rest_event));
    LeaveCriticalSection(&gpu->_lock);
}

#ifndef WITHOUT_TESTS
int gpu_device_holders(GpuRenderer* gpu)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);
    int count = gpu->_holders;
    LeaveCriticalSection(&gpu->_lock);
    return count;
}
#endif // !WITHOUT_TESTS

/* -------------------------------------------------------------- creation */

static const wchar_t* g_pane_class = L"MediaViewerMediaPane";
static bool           g_pane_class_registered = false;
static SRWLOCK        g_pane_class_lock = SRWLOCK_INIT;

/* A mouse gesture begun on the pane belongs to the window it sits in: the
   pointer's position is carried from the pane's client area to the window's
   before the message is handed on. The wheel message names a screen position,
   which needs no mapping. */
static LRESULT hand_mouse_to_owner(HWND pane, UINT message, WPARAM wParam, LPARAM lParam)
{
    HWND owner = GetParent(pane);
    if (!owner) return DefWindowProcW(pane, message, wParam, lParam);

    if (message == WM_MOUSEWHEEL) return SendMessageW(owner, message, wParam, lParam);

    POINT p;
    p.x = (int)LOWORD(lParam);
    p.y = (int)HIWORD(lParam);
    gle_warnif(!MapWindowPoints(pane, owner, &p, 1));
    return SendMessageW(owner, message, wParam, MAKELPARAM((short)p.x, (short)p.y));
}

static LRESULT WINAPI pane_window_proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message) {
        case WM_ERASEBKGND:
            return 1;                        /* the swap chain covers every pixel */
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
        case WM_MOUSEWHEEL:
            return hand_mouse_to_owner(hwnd, message, wParam, lParam);
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

static bool register_pane_class(void)
{
    AcquireSRWLockExclusive(&g_pane_class_lock);
    if (!g_pane_class_registered) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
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

    LibD3D11* d3d = d3d11_require();
    if (!d3d) return NULL;
    if (!register_pane_class()) return NULL;

    int w, h;
    window_get_client_size(owner_window, &w, &h);
    if (w <= 0 || h <= 0) return NULL;

    GpuRenderer* gpu = (GpuRenderer*)calloc(1, sizeof(GpuRenderer));
    if (!gpu) { util_set_error("out of memory for the media pane"); return NULL; }
    InitializeCriticalSection(&gpu->_lock);
    gpu->_rest_event   = CreateEventW(NULL, TRUE, TRUE, NULL);
    gpu->_owner_window = owner_window;

    gpu->_pane = CreateWindowExW(0, g_pane_class, L"", WS_CHILD,
                                 0, 0, w, h, window_handle(owner_window),
                                 NULL, NULL, NULL);
    if (!gpu->_pane) { free(gpu); return NULL; }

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
        gle_warnif(!DestroyWindow(gpu->_pane));
        free(gpu);
        return NULL;
    }

    /* The shader is compiled ahead of time (gpu_shader.hlsl -> gpu_shader_code.h),
       so no shader compiler module is needed at runtime. */
    /* The video interfaces come from the device and its context. A device that
       has no video support (WARP, the reference rasterizer) answers E_NOINTERFACE:
       decoder surfaces are then never drawn by the pane. */
    gle_warnif(gpu->_device->lpVtbl->QueryInterface(gpu->_device, &g_iid_video_device,
                                                    (void**)&gpu->_video_device) != S_OK);
    if (gpu->_video_device)
        gle_warnif(gpu->_context->lpVtbl->QueryInterface(gpu->_context, &g_iid_video_context,
                                                         (void**)&gpu->_video_context) != S_OK);

    bool shaders = SUCCEEDED(gpu->_device->lpVtbl->CreateVertexShader(gpu->_device,
                    g_shader_vs, g_shader_vs_size, NULL, &gpu->_vs)) &&
                   SUCCEEDED(gpu->_device->lpVtbl->CreatePixelShader(gpu->_device,
                    g_shader_ps, g_shader_ps_size, NULL, &gpu->_ps));

    D3D11_BUFFER_DESC buffer;
    memset(&buffer, 0, sizeof buffer);
    buffer.ByteWidth    = sizeof(GpuUniforms);
    buffer.Usage      = D3D11_USAGE_DEFAULT;
    buffer.BindFlags  = D3D11_BIND_CONSTANT_BUFFER;
    shaders &= SUCCEEDED(gpu->_device->lpVtbl->CreateBuffer(gpu->_device, &buffer, NULL,
                                                            &gpu->_uniforms));

    /* The pane only ever draws one full-screen triangle, whose corners cover the
       viewport: (0,0), (2,0), (0,2) in clip space. */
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
            { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0,
              D3D11_INPUT_PER_VERTEX_DATA, 0 }
        };
        shaders &= SUCCEEDED(gpu->_device->lpVtbl->CreateInputLayout(gpu->_device, layout, 1,
                                                     g_shader_vs, g_shader_vs_size,
                                                     &gpu->_quad_layout));
    }

    gpu->_context->lpVtbl->IASetPrimitiveTopology(gpu->_context,
                                                  D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    gpu->_nearest = make_sampler(gpu->_device, D3D11_FILTER_MIN_MAG_MIP_POINT);
    gpu->_linear  = make_sampler(gpu->_device, D3D11_FILTER_MIN_MAG_MIP_LINEAR);
    if (!shaders || !gpu->_nearest || !gpu->_linear) {
        gpu_destroy(gpu);
        util_set_error("could not build the media pane's shaders");
        return NULL;
    }

    ShowWindow(gpu->_pane, SW_HIDE);   /* shown by gpu_place when the pane paints */
    return gpu;
}

void gpu_destroy(GpuRenderer* gpu)   // [lock]
{
    app_assert(gpu != NULL);

    /* A decode that outlived the window still works with this pane's device: the
       renderer is put aside only after every reference to it is let go. */
    bool waited = false;
    for (;;) {
        EnterCriticalSection(&gpu->_lock);
        int pending = gpu->_holders;
        LeaveCriticalSection(&gpu->_lock);
        if (pending == 0) break;
        waited = true;
        app_assert(gpu->_rest_event != NULL);
        gle_warnif(WaitForSingleObject(gpu->_rest_event, GPU_REST_TIMEOUT_MS) == WAIT_FAILED);
    }
#ifndef WITHOUT_TESTS
    if (waited) window_app(gpu->_owner_window)->pane_waits++;
#endif // !WITHOUT_TESTS

    for (int i = 0; i < gpu->_texture_slots; ++i) {
        if (!gpu->_textures[i]._tex) continue;
        if (gpu->_textures[i]._view) gpu->_textures[i]._view->lpVtbl->Release(gpu->_textures[i]._view);
        gpu->_textures[i]._tex->lpVtbl->Release(gpu->_textures[i]._tex);
    }
    free(gpu->_textures);

    if (gpu->_processor_out)    gpu->_processor_out->lpVtbl->Release(gpu->_processor_out);
    if (gpu->_processor)        gpu->_processor->lpVtbl->Release(gpu->_processor);
    if (gpu->_processor_enum)   gpu->_processor_enum->lpVtbl->Release(gpu->_processor_enum);
    if (gpu->_target)           gpu->_target->lpVtbl->Release(gpu->_target);
    if (gpu->_target_view)      gpu->_target_view->lpVtbl->Release(gpu->_target_view);
    if (gpu->_back)             gpu->_back->lpVtbl->Release(gpu->_back);
    if (gpu->_video_context)    gpu->_video_context->lpVtbl->Release(gpu->_video_context);
    if (gpu->_video_device)     gpu->_video_device->lpVtbl->Release(gpu->_video_device);
    if (gpu->_uniforms)         gpu->_uniforms->lpVtbl->Release(gpu->_uniforms);
    if (gpu->_quad)             gpu->_quad->lpVtbl->Release(gpu->_quad);
    if (gpu->_quad_layout)      gpu->_quad_layout->lpVtbl->Release(gpu->_quad_layout);
    if (gpu->_linear)           gpu->_linear->lpVtbl->Release(gpu->_linear);
    if (gpu->_nearest)          gpu->_nearest->lpVtbl->Release(gpu->_nearest);
    if (gpu->_ps)               gpu->_ps->lpVtbl->Release(gpu->_ps);
    if (gpu->_vs)               gpu->_vs->lpVtbl->Release(gpu->_vs);
    if (gpu->_context)          gpu->_context->lpVtbl->Release(gpu->_context);
    if (gpu->_chain)            gpu->_chain->lpVtbl->Release(gpu->_chain);
    if (gpu->_device)           gpu->_device->lpVtbl->Release(gpu->_device);
    if (gpu->_pane)             gle_warnif(!DestroyWindow(gpu->_pane));
    if (gpu->_rest_event)       gle_warnif(!CloseHandle(gpu->_rest_event));
    DeleteCriticalSection(&gpu->_lock);

    DBG_memset(gpu, sizeof(GpuRenderer));
    free(gpu);
}

HWND gpu_window(GpuRenderer* gpu)          { return gpu ? gpu->_pane : NULL; }
ID3D11Device* gpu_device(GpuRenderer* gpu) { return gpu ? gpu->_device : NULL; }
