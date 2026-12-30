/*
 * gpu_priv.h - the media pane's internals, shared by gpu.c (the pane window and
 * its presentation) and gpu_textures.c (the texture table and the readback). */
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
 * spelled out here (IID_ID3D11Texture2D lives in the import library). */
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
 * device. A stopped decode ends at its next unit of work. */
static const int GPU_REST_TIMEOUT_MS = 10000;

/* The constant buffer the pixel shader reads, packed as declared. */
typedef struct GpuUniforms {
    float bg_a[4];       /* the media background and its checker partner */
    float bg_b[4];
    int   rect_x0, rect_y0;/* the drawn rect's first pixel, in target pixels */
    int   tile;          /* checker tile in pixels, 0 = plain */
    int   origin_x, origin_y;                  /* client coords of the target's first pixel */
    int   nearest;       /* sample with the CPU's integer indices */
    int   src_w, src_h;  /* texels of the source the shader samples */
    int   dst_x0, dst_y0;/* grid cell the rect's first pixel comes from */
    int   grid_w, grid_h;/* the display grid, in cells */
    int   area;          /* average each cell instead of sampling one texel */
    int   blend;         /* blend transparent texels into the media background */
    int   pad[2];        /* constant buffers are a multiple of 16 bytes */
} GpuUniforms;

/* A picture on the device: the texture plus the shader view over it. It is
 * allocated by gpu_picture_create and released by gpu_picture_destroy, so a
 * picture is never half-made: both COM objects are valid, and the picture owns
 * one reference to each. */
struct GpuPicture {
    ID3D11Texture2D*          tex;    /* [1..1] [owned] [const] the device texture */
    ID3D11ShaderResourceView* view;   /* [1..1] [owned] [const] the view over tex */
    ID3D11RenderTargetView*   rtv;    /* [0..1] [owned] [const] set only for a picture
                                       * made to be drawn into; copies carry none */
    int                       w, h;   /* [1..1] [const] texels of the picture */
};

struct GpuRenderer {
    Window*             _owner_window;     /* [1..1] [const] the window the pane belongs to */
    HWND                _pane;             /* [0..1] [owned] the child window holding the swap chain */
    ID3D11Device*       _device;           /* [1..1] [owned] */
    ID3D11DeviceContext* _context;         /* [1..1] [owned] */
    IDXGISwapChain*     _chain;            /* [1..1] [owned] */
    ID3D11Texture2D*    _back;             /* [1..1] [owned] the swap chain's back buffer */
    ID3D11Texture2D*    _target;           /* [0..1] [owned] the pane-sized render target */
    ID3D11RenderTargetView* _target_view;  /* [0..1] [owned] */
    ID3D11Texture2D*    _sync;             /* [1..1] [owned] 1x1 staging texture: the draw fence */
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
    struct { int in_w, in_h, out_w, out_h; } _processor_size;
        /* [valid_if(_processor)] the in/out sizes that processor and its output view
         * were made for: the view looks at the pane's render target */

#ifndef WITHOUT_TESTS
    /* Pictures this renderer handed out and the ones still on the device: every
     * gpu_picture_create is answered by a gpu_picture_destroy, so a picture left
     * over at the end of a test is a leak. */
    long long       _made;           /* textures this renderer made */
    long long       _alive;          /* textures somebody still holds a reference to */
    int             _video_draws;    /* frames drawn from a decoder surface */
#endif // !WITHOUT_TESTS

    int             _holders;        /* decodes that still use the device: the pane is
                                      * put aside only when this reaches 0 */
    HANDLE          _rest_event;     /* [1..1] [owned] manual reset: _holders reached 0 */

    GpuPicture*     _pending_picture;  /* [0..1] [owned] the picture the pane holds for the next frame */
    GpuPicture*     _preview_picture;  /* [0..1] [owned] the renderer's copy of the pan preview's picture */
    GpuPicture*     _preview_name;     /* [0..1] [owned] the renderer's copy of the ink lettering a
                                        * pictureless preview's name */
    GpuDraw         _pending;                  /* the frame gpu_present draws */
    GpuPicture*     _overlay;                  /* [0..1] [owned] text centred over the media */
    ID3D11BlendState* _overlay_blend;          /* [1..1] [owned] premultiplied ink over what is there */
    bool            _pending_new;              /* _pending has not been drawn yet */
    int             _origin_x, _origin_y;      /* client coords of the pane: the tile anchor */
    MediaBg         _background;               /* what the media's transparent pixels fall into */
    color_bgr       _display;                  /* the display area around the media rect */
    int             _width, _height;           /* [1..1] client size of the pane window */
    bool            _visible;                  /* the pane window is shown */
    bool            _aside;                    /* the CPU paints the media rect: the pane presents nothing */
    bool            _placed;                   /* the pane fits the display area it was placed in */
#ifndef WITHOUT_TESTS
    long long       _present_count;            /* frames the swap chain showed */
#endif // !WITHOUT_TESTS

    /* The device the pane and the decoder share. Every call on the pane's device
     * context, video processor or swap chain is made under this lock, which is the
     * same one FFmpeg's d3d11 device context uses for its own calls: a draw and a
     * decode never run on the device at the same time. */
    CRITICAL_SECTION _device_lock;
};

/* Helpers used by both files. */
bool        fit_targets(GpuRenderer* gpu, int w, int h);
ID3D11Texture2D* staged_copy(GpuRenderer* gpu, ID3D11Texture2D* src, int w, int h,
                             D3D11_MAPPED_SUBRESOURCE* out_map);
void        pane_hide(GpuRenderer* gpu);
color_bgr   partner_colour(color_bgr cl);
void        colour_to_rgba(color_bgr rgb, float* out);

#endif /* APP_GPU_PRIV_H */
