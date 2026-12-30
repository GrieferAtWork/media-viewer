/*
 * gpu.h - the Direct3D 11 media pane: a child window of the main window covering
 * the display area, presented through a swap chain. The media rect is painted
 * inside it; the rest of the area is the display background. doc/gpu.md. */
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
typedef struct GpuPicture  GpuPicture;    /* opaque: a picture on the device */

/* The neighbour a pan stands beside the media rect: `picture` sampled nearest into
 * the strip `x0,y0..x1,y1` (client coordinates), or `name` lettered there where the
 * neighbour has no picture of its own yet. Both pictures are borrowed: the renderer
 * keeps its own copies. */
typedef struct GpuPreview {
    bool              present;     /* there is a neighbour to draw */
    const GpuPicture* picture;     /* [0..1] */
    const GpuPicture* name;        /* [0..1] [valid_if(!picture)] premultiplied ink */
    int x0, y0, x1, y1;            /* [valid_if(present)] the strip the device paints */
    int grid_w, grid_h;            /* [valid_if(picture)] the preview's grid */
    int cell_x, cell_y;            /* [valid_if(picture)] the strip's first pixel's grid cell */
} GpuPreview;

/* One frame request. The source is either a picture the caller holds
 * (`picture`, borrowed: the renderer keeps its own copy) or a decoder surface
 * the caller keeps alive (`decoder`, with its size and array index). No source
 * leaves the pane with its plain background.
 *
 * The pane window is the display area; the media rect it paints is
 * [rect_x0, rect_x1) x [rect_y0, rect_y1) in client coordinates. That rect is
 * sampled from the grid cells [dst_x0, dst_x1) x [dst_y0, dst_y1) of a display
 * grid of view_w x view_h cells. */
typedef struct GpuDraw {
    const GpuPicture* picture;         /* [1..1] the source picture */
    ID3D11Texture2D*  decoder;         /* [0..1] a decoder surface, held by the caller */
    int               subresource;     /* [valid_if(decoder)] array index of the frame */
    int               src_w, src_h;    /* texels of the source, 0 with no source */
    int               rect_x0, rect_y0;/* [valid_if(picture || decoder)] the rect to paint, client coords */
    int               rect_x1, rect_y1;
    int               dst_x0, dst_y0;  /* the rect's first cell in the grid */
    int               dst_x1, dst_y1;  /* exclusive end of that rect */
    int               view_w, view_h;  /* the display grid the rect is cut from (never empty) */
    bool              linear;          /* bilinear sampler instead of point */
    bool              area;            /* each cell is the average of the texels it covers */
    GpuPreview        preview;         /* the neighbour a pan stands beside the media
                                        * rect; absent when there is none */
} GpuDraw;

/* The pane renderer of a window. NULL when Direct3D cannot be taken: every
 * media then goes through the CPU composite. */
GpuRenderer*  gpu_create(Window* owner_window);
void          gpu_destroy(GpuRenderer* gpu);
HWND          gpu_window(GpuRenderer* gpu);       /* the pane window, NULL without one */
ID3D11Device* gpu_device(GpuRenderer* gpu);       /* the device a decoder shares */
/* The lock a shared decoder uses around its device-context calls. */
void          gpu_ffmpeg_lock(void* renderer);
void          gpu_ffmpeg_unlock(void* renderer);

/* Every `GpuRenderer*` kept past the call that handed it out holds one reference
 * to the renderer: the pane is put aside only after the last reference is let go.
 * A pointer used only inside the call that returned it needs none. */
void          gpu_hold_device(GpuRenderer* gpu);
void          gpu_release_device(GpuRenderer* gpu);

/* Pictures. A picture is a device texture and the shader view over it, held as
 * one owned object: whoever holds the `GpuPicture*` owns the references it
 * carries, and gives it back with gpu_picture_destroy. NULL is no picture.
 * Creating and destroying pictures only touches the device and is thread-safe;
 * only the UI thread draws them.
 *   gpu_picture_create: a new picture the caller owns out of opaque pixels
 *   NULL if the device refuses it.
 *   gpu_picture_from_image: the same, taking the image's pixels over; the
 *   image is left empty only when the picture was made.
 *   gpu_picture_copy: a new picture the caller owns, holding its own reference
 *   to the same texture; the copied picture keeps its owner.
 *   gpu_picture_destroy: release the picture; the caller's pointer to it is
 *   dead afterwards and must be set to NULL by the caller. */
GpuPicture* gpu_picture_create(GpuRenderer* gpu, const pixel_bgra* bits, int w, int h);
GpuPicture* gpu_picture_from_image(GpuRenderer* gpu, Image* im);
GpuPicture* gpu_picture_copy(GpuRenderer* gpu, const GpuPicture* picture);
void        gpu_picture_destroy(GpuRenderer* gpu, GpuPicture* picture);

/* The picture's size in texels, 0 for no picture. */
int  gpu_picture_width(const GpuPicture* picture);
int  gpu_picture_height(const GpuPicture* picture);

/* Place the pane window over the display area (client coordinates) and record
 * the colours behind the media: the media background inside the media rect, the
 * display colour around it. The window only moves when the area does, so
 * panning and zooming never touch it. The checker tiles are anchored to the
 * client origin. */
void gpu_place(GpuRenderer* gpu, const RECT* area, const MediaBg* bg, color_bgr display);

/* Take the pane out of the window: the CPU composite paints the media rect. */
void gpu_hide(GpuRenderer* gpu);

/* Mark the pane aside for the window's teardown, before its media is retired:
 * the decodes still holding the device are counted here, and the renderer waits
 * for them before it is gone. */
void gpu_aside(GpuRenderer* gpu);

/* The picture the next gpu_present draws, and the presentation itself. */
void gpu_queue(GpuRenderer* gpu, const GpuDraw* draw);
void gpu_present(GpuRenderer* gpu);

/* Text centred over whatever the pane draws: `overlay` holds premultiplied ink
 * with its coverage in alpha, and is borrowed - the renderer keeps its own
 * reference. NULL takes the overlay away. The frame is presented again with it. */
void gpu_set_overlay(GpuRenderer* gpu, const GpuPicture* overlay);

/* A picture copied back into an image: what the CPU composite needs when the
 * switch has been turned off. */
bool gpu_picture_image(GpuRenderer* gpu, const GpuPicture* p, Image* out);

/* A picture the app draws into instead of uploading pixels to: a render target
 * and a shader view over the same texture. NULL if the device refuses it. */
GpuPicture* gpu_picture_target(GpuRenderer* gpu, int w, int h);

/* Draw one quad into a target picture: `draw` names the source and the region of
 * the target to paint, in client coordinates; `origin_x, origin_y` is where the
 * target's first pixel sits on screen. Transparent texels keep their alpha - a
 * target holds the media's own pixels, and the backdrop is blended when the pane
 * draws it. */
void gpu_paint_target(GpuRenderer* gpu, GpuPicture* target, const GpuDraw* draw,
                      int origin_x, int origin_y);

/* Draw the queued frame again: the picture it names changed in place. */
void gpu_refresh(GpuRenderer* gpu);

/* Wait until every draw queued on this pane's context has been executed. */
void gpu_wait(GpuRenderer* gpu);

#ifndef WITHOUT_TESTS
int         test_gpu_device_holders(GpuRenderer* gpu);   /* decodes that still use this device */
/* The anchor the checker tiles are drawn from: the client position the pane's
 * last gpu_place recorded. */
void        test_gpu_tile_anchor(const GpuRenderer* gpu, int* x, int* y);
int         test_gpu_texture_count(GpuRenderer* gpu);      /* device textures still referenced */
int         test_gpu_upload_count(GpuRenderer* gpu);       /* pictures ever copied to the device */
int         test_gpu_video_draw_count(GpuRenderer* gpu);   /* frames drawn from a decoder surface */
long long   test_gpu_present_count(GpuRenderer* gpu);      /* frames the swap chain showed */
bool        test_gpu_is_visible(GpuRenderer* gpu);         /* the pane window is shown */
bool        test_gpu_has_overlay(GpuRenderer* gpu);        /* the pane holds a text overlay */
bool        test_gpu_has_preview(GpuRenderer* gpu);        /* the queued frame draws a pan preview */
void        test_gpu_preview_rect(const GpuRenderer* gpu, int* x0, int* y0, int* x1, int* y1);
/* The pixels the device last drew, BGRA, row-major; NULL when it drew none. */
pixel_bgra* test_gpu_read_pixels(GpuRenderer* gpu, int* w, int* h);   // [lock]
#endif // !WITHOUT_TESTS

#endif /* APP_GPU_H */
