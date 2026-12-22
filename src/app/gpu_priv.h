/*
 * gpu_priv.h - the media pane's internals, shared by gpu.c (the pane window and
 * its presentation) and gpu_textures.c (the texture table and the readback).
 */
#ifndef APP_GPU_PRIV_H
#define APP_GPU_PRIV_H

#include "definc.h"

#include <windows.h>
#include <d3d11.h>
#include <stdbool.h>

#include "gpu.h"      /* GpuRenderer, GpuDraw, GpuStage */
#include "pixel.h"    /* pixel_bgra, color_bgr */
#include "scale.h"    /* MediaBg */
#include "image.h"    /* Image */

/* The interface id of a 2D texture. d3d11.lib is never linked, so the GUID is
   spelled out here (IID_ID3D11Texture2D lives in the import library). */
static const GUID g_iid_texture2d = {
    0x6f15aaf2, 0xd208, 0x4e89,
    { 0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c }
};
static const GUID g_iid_video_device = {
    0x10ec4d5b, 0x975a, 0x4689,
    { 0xb9, 0xe4, 0xd0, 0xaa, 0xc3, 0x0f, 0xe3, 0x33 }
};
static const GUID g_iid_video_context = {
    0x61f21c45, 0x3c0e, 0x4a74,
    { 0x9c, 0xea, 0x67, 0x10, 0x0d, 0x9a, 0xd5, 0xe4 }
};

/* How long a pane waits for a decode that outlived its window to let go of its
   device. A stopped decode ends at its next unit of work. */
static const int GPU_REST_TIMEOUT_MS = 10000;

/* The constant buffer the pixel shader reads, packed as declared. */
typedef struct GpuUniforms {
    float tex_x0, tex_y0, tex_x1, tex_y1;
    float bg_a[4];
    float bg_b[4];
    int   tile;
    int   origin_x;
    int   origin_y;
    float view_w;        /* the pane's size, in pixels */
    float view_h;
    float pad[3];        /* constant buffers are a multiple of 16 bytes */
} GpuUniforms;

typedef struct GpuTexture {
    ID3D11Texture2D*         _tex;    /* [1..1] the device texture */
    ID3D11ShaderResourceView* _view;  /* [0..1] [owned] its shader view */
    int   _w, _h;                     /* [1..1] [const] texels */
    int   _refs;                      /* [1..1] owners of this entry */
} GpuTexture;

struct GpuRenderer {
    Window*             _owner_window;     /* [1..1] [const] the window the pane belongs to */
    HWND                _pane;             /* [0..1] [owned] the child window holding the swap chain */
    ID3D11Device*       _device;           /* [1..1] [owned] */
    ID3D11DeviceContext* _context;         /* [1..1] [owned] */
    IDXGISwapChain*     _chain;            /* [1..1] [owned] */
    ID3D11Texture2D*    _back;             /* [1..1] [owned] the swap chain's back buffer */
    ID3D11Texture2D*    _target;           /* [0..1] [owned] the pane-sized render target */
    ID3D11RenderTargetView* _target_view;  /* [0..1] [owned] */
    ID3D11VertexShader* _vs;               /* [1..1] [owned] */
    ID3D11PixelShader*  _ps;               /* [1..1] [owned] */
    ID3D11SamplerState* _nearest;          /* [1..1] [owned] point filter */
    ID3D11SamplerState* _linear;           /* [1..1] [owned] bilinear filter */
    ID3D11Buffer*       _uniforms;         /* [1..1] [owned] the shader's constant buffer */
    ID3D11Buffer*       _quad;             /* [1..1] [owned] the full-screen triangle */
    ID3D11InputLayout*  _quad_layout;      /* [1..1] [owned] its POSITION signature */
    ID3D11VideoDevice*  _video_device;     /* [0..1] [owned] for decoder surfaces */
    ID3D11VideoContext* _video_context;    /* [0..1] [owned] */
    ID3D11VideoProcessor* _processor;      /* [0..1] [owned] built for one in/out size */
    ID3D11VideoProcessorOutputView* _processor_out;    /* [0..1] [owned] */
    ID3D11VideoProcessorEnumerator* _processor_enum;   /* [0..1] [owned] */
    int _processor_in_w, _processor_in_h;  /* [valid_if(_processor)] the sizes it was made for */
    int _processor_out_w, _processor_out_h;/* [valid_if(_processor)] likewise */

    GpuTexture* _textures;                 /* [0..1] [owned] [0.._texture_slots] slots, empty ones have no _tex */
    int         _texture_count;      /* textures alive in the table */
    int         _texture_slots;      /* ids ever handed out: _textures[0.._texture_slots-1] */
    int         _upload_count;       /* pictures ever copied to the device */
    int         _video_draws;        /* frames drawn from a decoder surface */
    int         _texture_capacity;

    int         _holders;            /* decodes that still use the device: the pane is
                                     put aside only when this reaches 0 */
    HANDLE      _rest_event;         /* [1..1] [owned] manual reset: _holders reached 0 */

    GpuDraw     _pending;                  /* the frame gpu_present draws */
    int         _origin_x, _origin_y;      /* client coords of the pane: the tile anchor */
    MediaBg     _background;               /* what the pane's transparent pixels fall into */
    int         _width, _height;           /* [1..1] client size of the pane window */
    bool        _visible;                  /* the pane window is shown */
    long long   _present_count;            /* frames the swap chain showed */

    CRITICAL_SECTION _lock;                /* guards everything above; recursive */
};

struct GpuStage {
    GpuRenderer*       _owner;   /* [1..1] [const] the renderer it came from */
    ID3D11Texture2D*   _tex;     /* [1..1] [owned] staging copy of a texture */
    pixel_bgra*        _bits;    /* [1..1] mapped rows of _tex */
    int                _w, _h;   /* [1..1] [const] texels */
    int                _pitch;   /* [1..1] [const] pixels between rows of _bits */
};

/* Helpers used by both files. All of them run with _lock held by the caller. */
GpuTexture* texture_slot(GpuRenderer* gpu, int id);
int         texture_add(GpuRenderer* gpu, ID3D11Texture2D* tex, int w, int h);
bool        fit_targets(GpuRenderer* gpu, int w, int h);
ID3D11Texture2D* staged_copy(GpuRenderer* gpu, ID3D11Texture2D* src, int w, int h,
                             D3D11_MAPPED_SUBRESOURCE* out_map);
void        pane_hide(GpuRenderer* gpu);
color_bgr   partner_colour(color_bgr cl);
void        colour_to_rgba(color_bgr rgb, float* out);

#endif /* APP_GPU_PRIV_H */
