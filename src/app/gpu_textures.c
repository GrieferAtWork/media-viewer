#include "definc.h"

#include "gpu.h"
#include "gpu_priv.h"

#include <stdlib.h>
#include <string.h>

#include "util.h"
#include "dynlib/d3d11.h"
#include "image.h"

/* ---------------------------------------------------------------- pictures
   A picture is a device texture plus the shader view over it, held as one
   owned object. COM counts the references: gpu_picture_create and
   gpu_picture_copy hand out an owned picture, gpu_picture_destroy gives it
   back. Creating and destroying a picture touches the device only, which is
   thread-safe; drawing it is the UI thread's job. */

/* One more COM reference to the picture's objects. */
static void picture_add(const GpuPicture* p)
{
    p->view->lpVtbl->AddRef(p->view);
    p->tex->lpVtbl->AddRef(p->tex);
}

/* One fewer. When the texture's own count reaches zero the device is no longer
   holding it. */
static void picture_drop(GpuRenderer* gpu, const GpuPicture* p)
{
    p->view->lpVtbl->Release(p->view);
    /* The texture's own reference count dropping to zero is the device letting
       go of it. */
    if (p->tex->lpVtbl->Release(p->tex) == 0) {
#ifndef WITHOUT_TESTS
        InterlockedDecrement64(&gpu->_alive);
#endif // !WITHOUT_TESTS
    }
}

/* The pixels are opaque: an image whose alpha is ALPHA_NO has 255 in every
   pixel already. */
GpuPicture* gpu_picture_create(GpuRenderer* gpu, const pixel_bgra* bits, int w, int h)
{
    app_assert(gpu != NULL);
    if (w <= 0 || h <= 0) return NULL;
    app_assert(bits != NULL);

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
    if (FAILED(gpu->_device->lpVtbl->CreateTexture2D(gpu->_device, &desc, &initial, &tex)) || !tex) {
        util_set_error("could not put a picture on the device");
        return NULL;
    }

    ID3D11ShaderResourceView* view = NULL;
    D3D11_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof srv);
    srv.ViewDimension       = D3D11_SRV_DIMENSION_TEXTURE2D;
    srv.Texture2D.MipLevels = 1;
    if (FAILED(gpu->_device->lpVtbl->CreateShaderResourceView(gpu->_device,
                                                              (ID3D11Resource*)tex, &srv, &view)) ||
        !view) {
        tex->lpVtbl->Release(tex);
        util_set_error("could not view a picture on the device");
        return NULL;
    }

    GpuPicture* picture = (GpuPicture*)heap_alloc(sizeof *picture);
    picture->tex  = tex;
    picture->view = view;
    picture->rtv  = NULL;
    picture->w    = w;
    picture->h    = h;

#ifndef WITHOUT_TESTS
    InterlockedIncrement64(&gpu->_made);
    InterlockedIncrement64(&gpu->_alive);
#endif // !WITHOUT_TESTS
    return picture;
}

/* Upload an image and take over its pixels: the picture holds them, the image
   is left empty. */
GpuPicture* gpu_picture_from_image(GpuRenderer* gpu, Image* im)
{
    app_assert(gpu != NULL);
    app_assert(im != NULL);
    if (!image_is_valid(im)) return NULL;

    GpuPicture* picture = gpu_picture_create(gpu, im->bgra, im->w, im->h);
    if (picture) image_clear(im);
    return picture;
}

/* A new owned picture holding its own reference to the same texture. */
GpuPicture* gpu_picture_copy(GpuRenderer* gpu, const GpuPicture* picture)
{
    app_assert(gpu != NULL);
    app_assert(picture != NULL);

    GpuPicture* copy = (GpuPicture*)heap_alloc(sizeof *copy);
    if (!copy) return NULL;
    picture_add(picture);
    copy->tex  = picture->tex;
    copy->view = picture->view;
    copy->rtv  = NULL;
    copy->w    = picture->w;
    copy->h    = picture->h;
    return copy;
}

/* Give back the picture the caller owned. The caller's pointer to it is dead. */
void gpu_picture_destroy(GpuRenderer* gpu, GpuPicture* picture)
{
    app_assert(gpu != NULL);
    app_assert(picture != NULL);
    if (picture->rtv) picture->rtv->lpVtbl->Release(picture->rtv);
    picture_drop(gpu, picture);
    DBG_memset(picture, sizeof *picture);
    free(picture);
}

/* A picture the app draws into rather than uploads pixels to: no data on the
   device until a quad is painted over it. */
GpuPicture* gpu_picture_target(GpuRenderer* gpu, int w, int h)
{
    app_assert(gpu != NULL);
    if (w <= 0 || h <= 0) return NULL;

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

    ID3D11Texture2D* tex = NULL;
    if (FAILED(gpu->_device->lpVtbl->CreateTexture2D(gpu->_device, &desc, NULL, &tex)) || !tex) {
        util_set_error("could not open a drawing surface on the device");
        return NULL;
    }

    ID3D11ShaderResourceView* view = NULL;
    D3D11_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof srv);
    srv.ViewDimension       = D3D11_SRV_DIMENSION_TEXTURE2D;
    srv.Texture2D.MipLevels = 1;

    ID3D11RenderTargetView* rtv = NULL;
    if (FAILED(gpu->_device->lpVtbl->CreateShaderResourceView(gpu->_device,
                                                               (ID3D11Resource*)tex, &srv, &view)) ||
        !view ||
        FAILED(gpu->_device->lpVtbl->CreateRenderTargetView(gpu->_device,
                                                           (ID3D11Resource*)tex, NULL, &rtv)) ||
        !rtv) {
        if (view) view->lpVtbl->Release(view);
        tex->lpVtbl->Release(tex);
        util_set_error("could not view a drawing surface on the device");
        return NULL;
    }

    GpuPicture* picture = (GpuPicture*)heap_alloc(sizeof *picture);
    picture->tex  = tex;
    picture->view = view;
    picture->rtv  = rtv;
    picture->w    = w;
    picture->h    = h;

#ifndef WITHOUT_TESTS
    InterlockedIncrement64(&gpu->_alive);
#endif // !WITHOUT_TESTS
    return picture;
}

int gpu_picture_width(const GpuPicture* picture)  { app_assert(picture != NULL); return picture->w; }
int gpu_picture_height(const GpuPicture* picture) { app_assert(picture != NULL); return picture->h; }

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

    if (FAILED(gpu->_context->lpVtbl->Map(gpu->_context, (ID3D11Resource*)copy, 0,
                                         D3D11_MAP_READ, 0, out_map))) {
        copy->lpVtbl->Release(copy);
        return NULL;
    }
    return copy;
}

/* A picture copied back into an image. */
bool gpu_picture_image(GpuRenderer* gpu, const GpuPicture* picture, Image* out)
{
    app_assert(gpu != NULL);
    app_assert(out != NULL);
    app_assert(picture != NULL);

    D3D11_MAPPED_SUBRESOURCE mapped;
    ID3D11Texture2D* copy = staged_copy(gpu, picture->tex, picture->w, picture->h, &mapped);
    if (!copy) return false;

    pixel_bgra* bits = (pixel_bgra*)heap_alloc((size_t)picture->w * (size_t)picture->h *
                                               sizeof(pixel_bgra));
    bool ok = false;
    if (bits) {
        const pixel_bgra* src = (const pixel_bgra*)mapped.pData;
        int pitch = (int)(mapped.RowPitch / sizeof(pixel_bgra));
        for (int y = 0; y < picture->h; ++y)
            memcpy(bits + (size_t)y * (size_t)picture->w,
                   src + (size_t)y * (size_t)pitch,
                   (size_t)picture->w * sizeof(pixel_bgra));
        ok = image_set(out, picture->w, picture->h, bits, ALPHA_UNKNOWN);
        if (!ok) free(bits);
    }
    gpu->_context->lpVtbl->Unmap(gpu->_context, (ID3D11Resource*)copy, 0);
    copy->lpVtbl->Release(copy);
    return ok;
}

#ifndef WITHOUT_TESTS
/* Pictures the app put on this device and has not released: a picture left over
   after a test is a texture leak. */
int test_gpu_texture_count(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    return (int)gpu->_alive;
}

int test_gpu_upload_count(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    return (int)gpu->_made;
}

int test_gpu_video_draw_count(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    return gpu->_video_draws;
}

long long test_gpu_present_count(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    return gpu->_present_count;
}

bool test_gpu_is_visible(GpuRenderer* gpu)
{
    app_assert(gpu != NULL);
    return gpu->_visible;
}

pixel_bgra* test_gpu_read_pixels(GpuRenderer* gpu, int* w, int* h)
{
    app_assert(gpu != NULL);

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
            copy->lpVtbl->Release(copy);
        }
    }

    if (w) *w = gpu->_width;
    if (h) *h = gpu->_height;
    return out;
}
#endif // !WITHOUT_TESTS
