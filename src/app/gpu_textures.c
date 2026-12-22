#include "definc.h"

#include "gpu.h"
#include "gpu_priv.h"

#include <stdlib.h>
#include <string.h>

#include "util.h"
#include "dynlib/d3d11.h"
#include "image.h"

/* ---------------------------------------------------------------- textures */

GpuTexture* texture_slot(GpuRenderer* gpu, int id)
{
    if (id <= 0 || id > gpu->_texture_slots) return NULL;
    GpuTexture* entry = &gpu->_textures[id - 1];
    return entry->_tex ? entry : NULL;
}

/* Add a texture the renderer now owns. Caller holds _lock. Ids of released
   textures are reused only after every live one, so a handed-out id stays valid
   for as long as its texture does. */
int texture_add(GpuRenderer* gpu, ID3D11Texture2D* tex, int w, int h)
{
    if (!tex || w <= 0 || h <= 0) return 0;

    int slot = -1;
    for (int i = 0; i < gpu->_texture_slots; ++i)
        if (!gpu->_textures[i]._tex) { slot = i; break; }

    if (slot < 0) {
        if (gpu->_texture_slots == gpu->_texture_capacity) {
            int bigger = gpu->_texture_capacity ? gpu->_texture_capacity * 2 : 8;
            GpuTexture* grown = (GpuTexture*)realloc(gpu->_textures,
                                                     (size_t)bigger * sizeof(GpuTexture));
            if (!grown) {
                util_set_error("out of memory for the media textures");
                tex->lpVtbl->Release(tex);
                return 0;
            }
            memset(grown + gpu->_texture_capacity, 0,
                   (size_t)(bigger - gpu->_texture_capacity) * sizeof(GpuTexture));
            gpu->_textures = grown;
            gpu->_texture_capacity = bigger;
        }
        slot = gpu->_texture_slots++;
    }

    GpuTexture* entry = &gpu->_textures[slot];
    memset(entry, 0, sizeof *entry);
    entry->_tex  = tex;
    entry->_w    = w;
    entry->_h    = h;
    entry->_refs = 1;
    ++gpu->_texture_count;

    D3D11_SHADER_RESOURCE_VIEW_DESC view;
    memset(&view, 0, sizeof view);
    view.ViewDimension       = D3D11_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels = 1;
    if (FAILED(gpu->_device->lpVtbl->CreateShaderResourceView(gpu->_device, (ID3D11Resource*)tex, &view,
                                                               &entry->_view)))
        entry->_view = NULL;

    return slot + 1;    /* ids are 1-based */
}

/* A staging texture of the same size and format as `tex`, its rows mapped. */
ID3D11Texture2D* staged_copy(GpuRenderer* gpu, ID3D11Texture2D* src, int w, int h,
                             D3D11_MAPPED_SUBRESOURCE* out_map)
{
    D3D11_TEXTURE2D_DESC desc;
    memset(&desc, 0, sizeof desc);
    desc.Width       = (UINT)w;
    desc.Height      = (UINT)h;
    desc.MipLevels   = 1;
    desc.ArraySize   = 1;
    desc.Format      = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count   = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage       = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

    ID3D11Texture2D* copy = NULL;
    if (FAILED(gpu->_device->lpVtbl->CreateTexture2D(gpu->_device, &desc, NULL, &copy)) || !copy)
        return NULL;

    gpu->_context->lpVtbl->CopyResource(gpu->_context, (ID3D11Resource*)copy, (ID3D11Resource*)src);
    gpu->_context->lpVtbl->Flush(gpu->_context);

    if (FAILED(gpu->_context->lpVtbl->Map(gpu->_context, (ID3D11Resource*)copy, 0, D3D11_MAP_READ, 0, out_map))) {
        copy->lpVtbl->Release(copy);
        return NULL;
    }
    return copy;
}

/* Copy a picture to the device. `alpha` says whether the pixels carry a real
   alpha channel: media whose alpha byte is unset are uploaded opaque, so the
   pane's shader can blend every texel by its alpha. */
int gpu_upload(GpuRenderer* gpu, const pixel_bgra* bits, int w, int h, bool alpha)   // [lock]
{
    app_assert(gpu != NULL);
    if (!bits || w <= 0 || h <= 0) return 0;

    pixel_bgra* opaque = NULL;
    if (!alpha) {
        size_t count = (size_t)w * (size_t)h;
        opaque = (pixel_bgra*)heap_alloc(count * sizeof(pixel_bgra));
        if (!opaque) return 0;
        for (size_t i = 0; i < count; ++i) opaque[i] = bits[i] | 0xFF000000u;
        bits = opaque;
    }

    EnterCriticalSection(&gpu->_lock);
    ++gpu->_upload_count;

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
    desc.BindFlags   = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA initial;
    memset(&initial, 0, sizeof initial);
    initial.pSysMem     = bits;
    initial.SysMemPitch = (UINT)(w * 4);

    ID3D11Texture2D* tex = NULL;
    int id = 0;
    if (SUCCEEDED(gpu->_device->lpVtbl->CreateTexture2D(gpu->_device, &desc, &initial, &tex)))
        id = texture_add(gpu, tex, w, h);

    LeaveCriticalSection(&gpu->_lock);
    if (opaque) free(opaque);
    return id;
}

/* Upload an Image's pixels and release its buffer: the picture lives on the
   device from now on. */
int gpu_take_image(GpuRenderer* gpu, Image* im)   // [lock]
{
    app_assert(gpu != NULL);
    app_assert(im != NULL);
    if (!image_is_valid(im)) return 0;

    EnterCriticalSection(&gpu->_lock);
    int id = gpu_upload(gpu, im->bgra, im->w, im->h, image_has_alpha(im));
    LeaveCriticalSection(&gpu->_lock);
    if (id) image_clear(im);
    return id;
}

int gpu_retain(GpuRenderer* gpu, int tex)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);
    GpuTexture* entry = texture_slot(gpu, tex);
    if (entry) ++entry->_refs;
    int result = entry ? tex : 0;
    LeaveCriticalSection(&gpu->_lock);
    return result;
}

void gpu_release(GpuRenderer* gpu, int tex)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);

    GpuTexture* entry = texture_slot(gpu, tex);
    if (entry && --entry->_refs <= 0) {
        if (entry->_view) entry->_view->lpVtbl->Release(entry->_view);
        entry->_tex->lpVtbl->Release(entry->_tex);
        memset(entry, 0, sizeof *entry);
        --gpu->_texture_count;
    }

    LeaveCriticalSection(&gpu->_lock);
}

void gpu_size(GpuRenderer* gpu, int tex, int* w, int* h)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);
    GpuTexture* entry = texture_slot(gpu, tex);
    LeaveCriticalSection(&gpu->_lock);

    if (w) *w = entry ? entry->_w : 0;
    if (h) *h = entry ? entry->_h : 0;
}

/* ---------------------------------------------------------------- readback */

bool gpu_texture_image(GpuRenderer* gpu, int tex, Image* out)   // [lock]
{
    app_assert(gpu != NULL);
    app_assert(out != NULL);

    EnterCriticalSection(&gpu->_lock);
    GpuTexture* entry = texture_slot(gpu, tex);
    bool ok = false;
    if (entry) {
        D3D11_MAPPED_SUBRESOURCE mapped;
        ID3D11Texture2D* copy = staged_copy(gpu, entry->_tex, entry->_w, entry->_h, &mapped);
        if (copy) {
            pixel_bgra* bits = (pixel_bgra*)heap_alloc((size_t)entry->_w * (size_t)entry->_h *
                                                       sizeof(pixel_bgra));
            if (bits) {
                const pixel_bgra* src = (const pixel_bgra*)mapped.pData;
                int pitch = (int)(mapped.RowPitch / sizeof(pixel_bgra));
                for (int y = 0; y < entry->_h; ++y)
                    memcpy(bits + (size_t)y * (size_t)entry->_w,
                           src + (size_t)y * (size_t)pitch,
                           (size_t)entry->_w * sizeof(pixel_bgra));
                ok = image_set(out, entry->_w, entry->_h, bits, ALPHA_UNKNOWN);
                if (!ok) free(bits);
            }
        }
        if (copy) {
            gpu->_context->lpVtbl->Unmap(gpu->_context, (ID3D11Resource*)copy, 0);
            copy->lpVtbl->Release(copy);
        }
    }
    LeaveCriticalSection(&gpu->_lock);
    return ok;
}

GpuStage* gpu_stage_begin(GpuRenderer* gpu, ID3D11Texture2D* tex, int w, int h)   // [lock]
{
    app_assert(gpu != NULL);
    if (!tex || w <= 0 || h <= 0) return NULL;

    EnterCriticalSection(&gpu->_lock);

    D3D11_MAPPED_SUBRESOURCE mapped;
    ID3D11Texture2D* copy = staged_copy(gpu, tex, w, h, &mapped);
    if (!copy) { LeaveCriticalSection(&gpu->_lock); return NULL; }

    GpuStage* stage = (GpuStage*)calloc(1, sizeof(GpuStage));
    if (!stage) {
        gpu->_context->lpVtbl->Unmap(gpu->_context, (ID3D11Resource*)copy, 0);
        copy->lpVtbl->Release(copy);
        LeaveCriticalSection(&gpu->_lock);
        return NULL;
    }
    stage->_owner = gpu;
    stage->_tex   = copy;
    stage->_bits  = (pixel_bgra*)mapped.pData;
    stage->_w     = w;
    stage->_h     = h;
    stage->_pitch = (int)(mapped.RowPitch / sizeof(pixel_bgra));

    LeaveCriticalSection(&gpu->_lock);
    return stage;
}

GpuStage* gpu_stage_texture(GpuRenderer* gpu, int tex)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);
    GpuTexture* entry = texture_slot(gpu, tex);
    int w = entry ? entry->_w : 0;
    int h = entry ? entry->_h : 0;
    ID3D11Texture2D* source = entry ? entry->_tex : NULL;
    LeaveCriticalSection(&gpu->_lock);
    return gpu_stage_begin(gpu, source, w, h);
}

void gpu_stage_end(GpuStage* stage)   // [lock]
{
    if (!stage) return;
    EnterCriticalSection(&stage->_owner->_lock);
    stage->_owner->_context->lpVtbl->Unmap(stage->_owner->_context, (ID3D11Resource*)stage->_tex, 0);
    stage->_tex->lpVtbl->Release(stage->_tex);
    LeaveCriticalSection(&stage->_owner->_lock);
    free(stage);
}

const pixel_bgra* gpu_stage_bits(const GpuStage* stage)  { return stage ? stage->_bits : NULL; }
int gpu_stage_width(const GpuStage* stage)  { return stage ? stage->_w : 0; }
int gpu_stage_pitch(const GpuStage* stage)  { return stage ? stage->_pitch : 0; }
int gpu_stage_height(const GpuStage* stage) { return stage ? stage->_h : 0; }

#ifndef WITHOUT_TESTS
int gpu_texture_count(GpuRenderer* gpu)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);
    int count = gpu->_texture_count;
    LeaveCriticalSection(&gpu->_lock);
    return count;
}

int gpu_upload_count(GpuRenderer* gpu)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);
    int count = gpu->_upload_count;
    LeaveCriticalSection(&gpu->_lock);
    return count;
}

int gpu_video_draw_count(GpuRenderer* gpu)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);
    int count = gpu->_video_draws;
    LeaveCriticalSection(&gpu->_lock);
    return count;
}

int gpu_present_count(GpuRenderer* gpu)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);
    int count = (int)gpu->_present_count;
    LeaveCriticalSection(&gpu->_lock);
    return count;
}

bool gpu_is_visible(GpuRenderer* gpu)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);
    bool visible = gpu->_visible;
    LeaveCriticalSection(&gpu->_lock);
    return visible;
}

pixel_bgra* gpu_read_pixels(GpuRenderer* gpu, int* w, int* h)   // [lock]
{
    app_assert(gpu != NULL);
    EnterCriticalSection(&gpu->_lock);

    pixel_bgra* out = NULL;
    if (gpu->_target && gpu->_width > 0 && gpu->_height > 0) {
        D3D11_MAPPED_SUBRESOURCE mapped;
        ID3D11Texture2D* copy = staged_copy(gpu, gpu->_target, gpu->_width, gpu->_height, &mapped);
        if (copy) {
            out = (pixel_bgra*)heap_alloc((size_t)gpu->_width * (size_t)gpu->_height *
                                         sizeof(pixel_bgra));
            if (out) {
                const pixel_bgra* src = (const pixel_bgra*)mapped.pData;
                int pitch = (int)(mapped.RowPitch / sizeof(pixel_bgra));
                for (int y = 0; y < gpu->_height; ++y)
                    memcpy(out + (size_t)y * (size_t)gpu->_width,
                           src + (size_t)y * (size_t)pitch,
                           (size_t)gpu->_width * sizeof(pixel_bgra));
            }
            gpu->_context->lpVtbl->Unmap(gpu->_context, (ID3D11Resource*)copy, 0);
        }
        if (copy) copy->lpVtbl->Release(copy);
    }

    if (w) *w = gpu->_width;
    if (h) *h = gpu->_height;
    LeaveCriticalSection(&gpu->_lock);
    return out;
}
#endif // !WITHOUT_TESTS
