/*
 * gpu.h - the Direct3D 11 media pane: a child window of the main window whose
 * client area is the media rect, presented through a swap chain. doc/gpu.md.
 */
#ifndef APP_GPU_H
#define APP_GPU_H

#include "definc.h"

#include <windows.h>
#include <d3d11.h>
#include <stdbool.h>

#include "pixel.h"    /* pixel_bgra, color_bgr */
#include "scale.h"    /* MediaBg */
#include "image.h"    /* Image */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

typedef struct GpuRenderer GpuRenderer;   /* opaque: the object gpu.c defines */
typedef struct GpuStage    GpuStage;      /* opaque: mapped texels of a texture */

/* One frame request. The source is either a texture in the renderer's table
 * (`texture`) or a decoder surface the caller keeps alive (`decoder`, with its
 * size and array index). No source hides the pane window.
 *
 * The visible part of the view is the dest rect [dst_x0, dst_x1) x [dst_y0,
 * dst_y1) of a display grid of view_w x view_h; the pane window shows exactly
 * that rect. */
typedef struct GpuDraw {
    int              texture;      /* [0..1] table id */
    ID3D11Texture2D* decoder;      /* [0..1] a decoder surface */
    int              subresource;  /* [0..1] array index of an array texture */
    int              src_w, src_h; /* [1..1] texels of the source */
    int              dst_x0, dst_y0;
    int              dst_x1, dst_y1;
    int              view_w, view_h;
    bool             linear;       /* bilinear sampler instead of point */
} GpuDraw;

/* The pane renderer of a window. NULL when Direct3D cannot be taken: every
 * media then goes through the CPU composite. */
GpuRenderer*  gpu_create(Window* owner_window);   // [lock]
void          gpu_destroy(GpuRenderer* gpu);      // [lock]
HWND          gpu_window(GpuRenderer* gpu);       /* the pane window, NULL without one */
ID3D11Device* gpu_device(GpuRenderer* gpu);       /* the device a decoder shares */
/* The lock a shared decoder uses around its device-context calls. */
void          gpu_ffmpeg_lock(void* renderer);
void          gpu_ffmpeg_unlock(void* renderer);

/* A decode that outlived the window still touches this pane's device: it holds a
 * reference to it. The renderer is put aside only after the last one is gone. */
void          gpu_share_device(GpuRenderer* gpu);     // [lock]
void          gpu_release_device(GpuRenderer* gpu);   // [lock]

/* Textures. Every id is a reference-counted table entry; 0 is "no texture".
 * `gpu_upload` copies a pixel array, `gpu_take_image` uploads an Image and
 * releases its buffer. */
int  gpu_upload(GpuRenderer* gpu, const pixel_bgra* bits, int w, int h, bool alpha);   // [lock]
int  gpu_take_image(GpuRenderer* gpu, Image* im);                          // [lock]
int  gpu_retain(GpuRenderer* gpu, int tex);                                // [lock]
void gpu_release(GpuRenderer* gpu, int tex);                               // [lock]
void gpu_size(GpuRenderer* gpu, int tex, int* w, int* h);                 // [lock]

/* Move and size the pane window (client coordinates) and record the media
 * background its transparent pixels fall into. `area_left`/`area_top` are the
 * media area's origin, where the checker tiles are anchored. */
void gpu_place(GpuRenderer* gpu, const RECT* rect, const MediaBg* bg,
               int area_left, int area_top);                               // [lock]

/* Take the pane out of the window: the CPU composite paints the media rect. */
void gpu_hide(GpuRenderer* gpu);                                          // [lock]

/* The picture the next gpu_present draws, and the presentation itself. */
void gpu_queue(GpuRenderer* gpu, const GpuDraw* draw);                    // [lock]
void gpu_present(GpuRenderer* gpu);                                       // [lock]

/* The picture of a table texture copied back into an image: what the CPU
   composite needs when the switch has been turned off. */
bool gpu_texture_image(GpuRenderer* gpu, int tex, Image* out);             // [lock]

/* The texels of a table texture, readable by the CPU while the stage is open. */
GpuStage* gpu_stage_texture(GpuRenderer* gpu, int tex);                   // [lock]
void      gpu_stage_end(GpuStage* stage);                                 // [lock]
const pixel_bgra* gpu_stage_bits(const GpuStage* stage);
int       gpu_stage_width(const GpuStage* stage);
int       gpu_stage_pitch(const GpuStage* stage);   /* pixels between mapped rows */
int       gpu_stage_height(const GpuStage* stage);

#ifndef WITHOUT_TESTS
int  gpu_device_holders(GpuRenderer* gpu);   /* decodes that still use this device */
int  gpu_texture_count(GpuRenderer* gpu);      /* ids alive in the table */
int  gpu_upload_count(GpuRenderer* gpu);       /* pictures ever copied to the device */
int  gpu_video_draw_count(GpuRenderer* gpu);   /* frames drawn from a decoder surface */
int  gpu_present_count(GpuRenderer* gpu);      /* frames the swap chain showed */
bool gpu_is_visible(GpuRenderer* gpu);         /* the pane window is shown */
/* The pixels the device last drew, BGRA, row-major; NULL when it drew none. */
pixel_bgra* gpu_read_pixels(GpuRenderer* gpu, int* w, int* h);            // [lock]
#endif // !WITHOUT_TESTS

#endif /* APP_GPU_H */
