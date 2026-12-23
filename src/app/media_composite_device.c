#include "definc.h"

#include "media_priv.h"
#include "media.h"
#include "window.h"
#include "render.h"
#include "ui_bar.h"
#include "config.h"
#include "image.h"
#include "scale.h"
#include "transform.h"
#include "gpu.h"
#include "media_refine.h"
#include "mediatype.h"
#include "dynlib/ffmpeg.h"

#include <string.h>
#include <stdlib.h>

/* --------------------------------------------------------------------------
   The media rect of an item drawn by the media pane's swap chain: the view math
   stays on the CPU, every sampling of the picture happens on the device.
   doc/gpu.md.
   -------------------------------------------------------------------------- */

/* The item owns `picture` from here on; the caller's pointer is left empty. */
void media_take_picture(Media* m, GpuRenderer* gpu, GpuPicture* picture)
{
    app_assert(m != NULL);
    app_assert(gpu != NULL);
    media_drop_picture(m);
    m->_picture     = picture;
    m->_gpu         = picture ? gpu : NULL;
    m->_picture_gen = picture ? m->_content_gen : 0;
}

/* The item holds no device picture any more. */
void media_drop_picture(Media* m)
{
    app_assert(m != NULL);
    if (m->_picture)
        gpu_picture_destroy(m->_gpu, m->_picture);
    m->_picture = NULL;
    m->_gpu     = NULL;
}

/* The item's picture is on the device and the CPU has to paint it: copy it back.
   The frames of a running animation belong to playback, so they are never
   filled from the device here. */
bool media_pixels_from_device(Media* m)
{
    app_assert(m != NULL);
    if (image_is_valid(&m->_pixels)) return true;
    if (!m->_picture || m->_anim) return false;
    return gpu_picture_image(m->_gpu, m->_picture, &m->_pixels);
}

/* A frame the decoder left on the device, copied back into the item's pixels for
   the CPU composite. */
bool media_hwframe_to_pixels(Media* m)
{
    app_assert(m != NULL);
    const LibFFmpeg* ff = ffmpeg_require();
    const AVFrame* fr = m->_video_frame;
    if (!ff || !fr) return false;

    AVFrame* mem = ff->av_frame_alloc();
    if (!mem) { util_set_error("out of memory for the frame transfer"); return false; }
    if (ff->av_hwframe_transfer_data(mem, fr, 0) < 0) {
        ff->av_frame_free(&mem);
        util_set_error("the hardware decoder could not hand over the frame");
        return false;
    }

    int sw = mem->width, sh = mem->height;
    SwsContext* sc = ff->sws_getContext(sw, sh, (enum AVPixelFormat)mem->format,
                                        sw, sh, AV_PIX_FMT_RGB32, SWS_POINT,
                                        NULL, NULL, NULL);
    if (!sc) {
        ff->av_frame_free(&mem);
        util_set_error("the frame could not be converted");
        return false;
    }

    pixel_bgra* bits = (pixel_bgra*)heap_alloc((size_t)sw * (size_t)sh * sizeof(pixel_bgra));
    if (!bits) {
        ff->sws_freeContext(sc);
        ff->av_frame_free(&mem);
        return false;
    }
    uint8_t* out[1]  = { (uint8_t*)bits };
    int out_stride[1] = { sw * 4 };
    int rows = ff->sws_scale(sc, mem->data, mem->linesize, 0, sh, out, out_stride);
    ff->sws_freeContext(sc);
    ff->av_frame_free(&mem);

    if (rows <= 0 || !image_set(&m->_pixels, sw, sh, bits, ALPHA_NO)) {
        free(bits);
        return false;
    }
    return true;
}

/* The decoder surface of a hardware-decoded frame, NULL for any other picture. */
static ID3D11Texture2D* frame_surface(const AVFrame* fr, int* index)
{
    if (!fr || fr->format != (int)AV_PIX_FMT_D3D11) return NULL;
    *index = (int)(intptr_t)fr->data[1];
    return (ID3D11Texture2D*)fr->data[0];
}

/* A frame the decoder put in memory, converted whole and uploaded: the device
   scales it, so only the native-resolution pixels ever leave the decoder. */
static GpuPicture* upload_video_frame(Media* m, GpuRenderer* gpu, const AVFrame* fr)
{
    LibFFmpeg* ff = ffmpeg_require();
    if (!ff) return NULL;

    int sw = fr->width, sh = fr->height;
    if (sw <= 0 || sh <= 0) return NULL;

    if (!m->_sws || m->_sws_src_w != sw || m->_sws_src_h != sh ||
        m->_sws_dst_w != sw || m->_sws_dst_h != sh ||
        m->_sws_fmt != (enum AVPixelFormat)fr->format || m->_sws_flags != SWS_POINT) {
        if (m->_sws) ff->sws_freeContext(m->_sws);
        m->_sws = ff->sws_getContext(sw, sh, (enum AVPixelFormat)fr->format,
                                     sw, sh, AV_PIX_FMT_RGB32, SWS_POINT,
                                     NULL, NULL, NULL);
        m->_sws_src_w = sw;  m->_sws_src_h = sh;
        m->_sws_dst_w = sw;  m->_sws_dst_h = sh;
        m->_sws_fmt   = (enum AVPixelFormat)fr->format;
        m->_sws_flags = SWS_POINT;
        if (!m->_sws) { util_set_error("could not set up the frame converter"); return NULL; }
    }

    pixel_bgra* bits = (pixel_bgra*)heap_alloc((size_t)sw * (size_t)sh * sizeof(pixel_bgra));
    if (!bits) return NULL;

    const AVPixFmtDescriptor* desc = ff->av_pix_fmt_desc_get((enum AVPixelFormat)fr->format);
    uint8_t* src[4]; int stride[4];
    for (int p = 0; p < 4; ++p) {
        if (!fr->data[p]) { src[p] = NULL; stride[p] = 0; continue; }
        int step = desc ? desc->comp[p].step : 1;
        src[p]    = fr->data[p];
        stride[p] = fr->linesize[p];
        (void)step;
    }

    uint8_t* dst[1] = { (uint8_t*)bits };
    int dst_stride[1] = { sw * 4 };

    int rows = ff->sws_scale(m->_sws, src, stride, 0, sh, dst, dst_stride);
    GpuPicture* picture = rows > 0 ? gpu_picture_create(gpu, bits, sw, sh) : NULL;
    free(bits);
    return picture;
}

/* Draw `view`'s clipped rect with the device: the pane window is the display
   area, and the swap chain shows the part of the source the media rect covers. */
static void device_draw(GpuRenderer* gpu, const PaneRect* pane, const MediaBg* bg,
                        color_bgr display, const MediaRect* view,
                        int x0, int y0, int x1, int y1, bool linear,
                        const GpuPicture* picture, ID3D11Texture2D* decoder, int subresource,
                        int sw, int sh)
{
    RECT area;
    area.left  = pane->x; area.top    = pane->y;
    area.right = pane->x + pane->w; area.bottom = pane->y + pane->h;
    gpu_place(gpu, &area, bg, display);

    GpuDraw draw;
    memset(&draw, 0, sizeof draw);
    draw.picture     = picture;
    draw.decoder     = decoder;
    draw.subresource = subresource;
    draw.src_w       = sw;
    draw.src_h       = sh;
    draw.rect_x0     = x0;
    draw.rect_y0     = y0;
    draw.rect_x1     = x1;
    draw.rect_y1     = y1;
    draw.dst_x0      = x0 - view->x0;
    draw.dst_y0      = y0 - view->y0;
    draw.dst_x1      = x1 - view->x0;
    draw.dst_y1      = y1 - view->y0;
    draw.view_w      = view->dw;
    draw.view_h      = view->dh;
    draw.linear      = linear;

    gpu_queue(gpu, &draw);
    /* The frame is shown as soon as it is queued: the pane never moves, so a
       frame left in the target would sit on screen at the wrong place. */
    gpu_present(gpu);
}

/* Draw a picture that already holds the media rect, one texel per destination
   cell: the rect the refinement pass painted. */
static void draw_cells(GpuRenderer* gpu, const PaneRect* pane, const MediaBg* bg,
                       color_bgr display, int x0, int y0, int x1, int y1,
                       const GpuPicture* picture)
{
    int w = gpu_picture_width(picture), h = gpu_picture_height(picture);

    MediaRect grid;
    grid.x0     = x0; grid.y0     = y0;
    grid.x1     = x1; grid.y1     = y1;
    grid.dw     = w;  grid.dh     = h;
    grid.zn     = 1;  grid.zd     = 1;
    grid.clipped = false;

    device_draw(gpu, pane, bg, display, &grid, x0, y0, x1, y1, false,
                picture, NULL, 0, w, h);
}

/* The view of the item as the pane shows it, clipped to the media area. */
static void device_view(Media* m, const PaneRect* pane, const BarAreas* areas,
                        int mw, int mh, MediaRect* view,
                        int* x0, int* y0, int* x1, int* y1)
{
    transform_note_media(&m->_view, mw, mh, DISPLAY_LIMIT);
    transform_note_area(&m->_view, pane->w, pane->h);
    transform_rect(&m->_view, view);

    view->x0 += pane->x;
    view->y0 += pane->y;
    view->x1  = view->x0 + view->dw;
    view->y1  = view->y0 + view->dh;

    *x0 = view->x0 > areas->media.left ? view->x0 : areas->media.left;
    *y0 = view->y0 > areas->media.top  ? view->y0 : areas->media.top;
    *x1 = view->x1 < areas->media.right ? view->x1 : areas->media.right;
    *y1 = view->y1 < areas->media.bottom ? view->y1 : areas->media.bottom;
}

/* The picture on the device, at `mw` x `mh` nominal size, painted into the media
   rect. `picture` is NULL when `decoder` is the source; the caller keeps
   ownership of it. Returns false when the item has nothing the device can draw. */
bool media_composite_picture(Media* m, GpuRenderer* gpu, const PaneRect* pane,
                             const BarAreas* areas, const Config* c,
                             const GpuPicture* picture, ID3D11Texture2D* decoder, int subresource,
                             int sw, int sh, int mw, int mh)
{
    app_assert(m != NULL);
    app_assert(gpu != NULL);
    app_assert(pane != NULL);
    app_assert(areas != NULL);

    if (!decoder && !picture) return false;
    if (!decoder) { sw = gpu_picture_width(picture); sh = gpu_picture_height(picture); }
    if (sw <= 0 || sh <= 0) return false;
    if (mw <= 0 || mh <= 0) { mw = sw; mh = sh; }

    MediaRect view;
    int x0, y0, x1, y1;
    device_view(m, pane, areas, mw, mh, &view, &x0, &y0, &x1, &y1);

    /* A view that lies wholly outside the media area clips to an empty rect. */
    if (x1 > x0 && y1 > y0) {
        m->_rect_x0 = x0; m->_rect_y0 = y0;
        m->_rect_x1 = x1; m->_rect_y1 = y1;
    } else {
        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
    }

    MediaBg bg;
    pane_background(c, m->_owner_window, &bg);

    /* A refinement pass that covers this exact view, rect and background: the
       pane draws its picture rather than sampling the source again. The copy is
       destroyed here; the pass keeps its own reference. */
    GpuPicture* refined = media_refine_result_picture(&m->_refine, &view, x0, y0, x1, y1,
                                                     &bg, gpu);
    if (refined) {
        draw_cells(gpu, pane, &bg, c->display_bg, x0, y0, x1, y1, refined);
        gpu_picture_destroy(gpu, refined);
        return true;
    }

    ScaleSource source = SCALE_IMAGE;
    if (media_kind(m) == KIND_VIDEO) source = SCALE_VIDEO;
    else if (media_is_animated(m))   source = SCALE_ANIMATION;

    ScaleKernel kernel = scale_method_for(c, source, sw, sh, view.dw, view.dh);
    bool refine = kernel == KERNEL_LINEAR && !decoder && picture &&
                  (view.dw < sw || view.dh < sh) &&
                  (long long)view.dw * (long long)view.dh <=
                  (long long)sw * (long long)sh;

    if (x1 <= x0 || y1 <= y0) {
        /* The media is outside the display area: the pane shows its background. */
        RECT area;
        area.left  = pane->x; area.top    = pane->y;
        area.right = pane->x + pane->w; area.bottom = pane->y + pane->h;
        gpu_place(gpu, &area, &bg, c->display_bg);

        GpuDraw none;
        memset(&none, 0, sizeof none);
        gpu_queue(gpu, &none);
        gpu_present(gpu);
        return true;
    }

    if (refine) {
        /* The rect is painted from the cached cells: the cells the pan carried
           over keep their exact average, the cells newly on screen take their
           nearest source sample until the pass averages them. */
        long long zn, zd;
        transform_zoom_rational(&m->_view, &zn, &zd);

        GpuPicture* cells = NULL;
        if (media_refine_cells_picture(&m->_refine, picture, zn, zd,
                                       x0 - view.x0, y0 - view.y0,
                                       x1 - view.x0, y1 - view.y0,
                                       m->_content_gen))
            cells = media_refine_start_picture(&m->_refine, gpu, picture, &view, &bg,
                                              x0, y0, x1, y1);

        if (cells) draw_cells(gpu, pane, &bg, c->display_bg, x0, y0, x1, y1, cells);
        else       device_draw(gpu, pane, &bg, c->display_bg, &view, x0, y0, x1, y1,
                               false, picture, NULL, 0, sw, sh);
        return true;
    }

    device_draw(gpu, pane, &bg, c->display_bg, &view, x0, y0, x1, y1,
                kernel == KERNEL_LINEAR, picture, decoder, subresource, sw, sh);
    return true;
}

/* The media rect of a picture, video frame or animation frame: the device draws
   it, taking over any pixels still in memory. */
bool media_composite_device(Media* m, GpuRenderer* gpu, const PaneRect* pane,
                            const BarAreas* areas, const Config* c)
{
    app_assert(m != NULL);
    app_assert(gpu != NULL);

    /* The device draws the picture, so a CPU copy of it is dropped. The frame
       buffers of a running animation belong to playback: only playback frees
       them, and it keeps them for the frames still in memory. */
    if (m->_picture && !m->_anim) image_clear(&m->_pixels);

    const AVFrame* fr = m->_video_frame;
    int sub = 0;
    ID3D11Texture2D* decoder = frame_surface(fr, &sub);

    int mw = 0, mh = 0;
    if (m->_preview && m->_preview_w > 0) { mw = m->_preview_w; mh = m->_preview_h; }

    if (!decoder && media_kind(m) == KIND_VIDEO && fr && m->_picture_gen != m->_content_gen) {
        /* Every frame of a streamed video is its own picture: the picture the
           item carried - a thumbnail, an earlier frame - is replaced. The item
           takes ownership of the new one. */
        media_take_picture(m, gpu, upload_video_frame(m, gpu, fr));
        if (!m->_picture) return false;
    } else if (!m->_picture && !m->_anim && image_is_valid(&m->_pixels)) {
        /* The picture owns the item's pixels; the item is left with none. */
        media_take_picture(m, gpu, gpu_picture_from_image(gpu, &m->_pixels));
        if (!m->_picture) return false;
    }

    int sw = 0, sh = 0;
    if (decoder && fr) { sw = fr->width; sh = fr->height; }

    return media_composite_picture(m, gpu, pane, areas, c, m->_picture, decoder, sub,
                                   sw, sh, mw, mh);
}
