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
#include "pannav.h"
#include "gpu.h"
#include "media_refine.h"
#include "mediatype.h"
#include "dynlib/ffmpeg.h"

#include <string.h>
#include <stdlib.h>

/* --------------------------------------------------------------------------
 * The media rect of an item drawn by the media pane's swap chain: the view math
 * stays on the CPU, every sampling of the picture happens on the device.
 * doc/gpu.md.
 * -------------------------------------------------------------------------- */

/* The item owns `picture` from here on; the caller's pointer is left empty. The
 * item holds a reference to the renderer the picture lives on. */
void media_take_picture(Media* m, GpuRenderer* gpu, GpuPicture* picture)
{
    app_assert(m != NULL);
    app_assert(gpu != NULL);
    media_drop_picture(m);
    if (picture) gpu_hold_device(gpu);
    m->_picture     = picture;
    m->_gpu         = picture ? gpu : NULL;
    m->_picture_gen = picture ? m->_content_gen : 0;
}

/* The item holds no device picture any more. */
void media_drop_picture(Media* m)
{
    app_assert(m != NULL);
    /* A refinement pass samples that picture, so it goes with it. */
    media_refine_clear(&m->_refine);
    if (m->_picture) {
        gpu_picture_destroy(m->_gpu, m->_picture);
        if (m->_gpu) gpu_release_device(m->_gpu);
        m->_picture = NULL;
    }
    DBG_memset(&m->_gpu, sizeof m->_gpu);
}

/* The item's picture is on the device and the CPU has to paint it: copy it back.
 * The frames of a running animation belong to playback, so they are never
 * filled from the device here. */
bool media_pixels_from_device(Media* m)
{
    app_assert(m != NULL);
    if (image_is_valid(&m->_pixels)) return true;
    if (!m->_picture || m->_anim) return false;
    return gpu_picture_image(m->_gpu, m->_picture, &m->_pixels);
}

/* A frame the decoder left on the device, copied back into the item's pixels for
 * the CPU composite. */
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

    pixel_bgra* bits = (pixel_bgra*)malloc((size_t)sw * (size_t)sh * sizeof(pixel_bgra));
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

/* The device picture a pan preview paints: the item's own if it has one, its
 * memory pixels copied to the device otherwise. NULL when it has no picture. */
const GpuPicture* media_preview_picture(Media* m, GpuRenderer* gpu)
{
    app_assert(m != NULL);
    app_assert(gpu != NULL);
    if (m->_picture) return m->_picture;
    if (m->_anim) return NULL;
    if (!image_is_valid(&m->_pixels)) return NULL;
    media_take_picture(m, gpu, gpu_picture_from_image(gpu, &m->_pixels));
    return m->_picture;
}

/* The decoder surface of a hardware-decoded frame, NULL for any other picture. */
static ID3D11Texture2D* frame_surface(const AVFrame* fr, int* index)
{
    if (!fr || fr->format != (int)AV_PIX_FMT_D3D11) return NULL;
    *index = (int)(intptr_t)fr->data[1];
    return (ID3D11Texture2D*)fr->data[0];
}

/* A frame the decoder put in memory, converted whole and uploaded: the device
 * scales it, so only the native-resolution pixels ever leave the decoder. */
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
        if (!m->_sws) {
            DBG_memset(&m->_sws_src_w, sizeof m->_sws_src_w);
            DBG_memset(&m->_sws_src_h, sizeof m->_sws_src_h);
            DBG_memset(&m->_sws_dst_w, sizeof m->_sws_dst_w);
            DBG_memset(&m->_sws_dst_h, sizeof m->_sws_dst_h);
            DBG_memset(&m->_sws_fmt,   sizeof m->_sws_fmt);
            DBG_memset(&m->_sws_flags, sizeof m->_sws_flags);
            util_set_error("could not set up the frame converter");
            return NULL;
        }
        m->_sws_src_w = sw;  m->_sws_src_h = sh;
        m->_sws_dst_w = sw;  m->_sws_dst_h = sh;
        m->_sws_fmt   = (enum AVPixelFormat)fr->format;
        m->_sws_flags = SWS_POINT;
    }

    pixel_bgra* bits = (pixel_bgra*)malloc((size_t)sw * (size_t)sh * sizeof(pixel_bgra));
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
 * area, and the swap chain shows the part of the source the media rect covers.
 * `preview` is the neighbour a pan stands beside it, drawn in the same frame. */
static void device_draw(GpuRenderer* gpu, const PaneRect* pane, const MediaBg* bg,
                        color_bgr display, const MediaRect* view,
                        int x0, int y0, int x1, int y1, bool linear,
                        const GpuPicture* picture, ID3D11Texture2D* decoder, int subresource,
                        int sw, int sh, const GpuPreview* preview)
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
    if (preview) draw.preview = *preview;

    gpu_queue(gpu, &draw);
    /* The frame is shown as soon as it is queued: the pane never moves, so a
     * frame left in the target would sit on screen at the wrong place. */
    gpu_present(gpu);
}

/* Draw a picture that already holds the media rect, one texel per destination
 * cell: the rect the refinement pass painted. */
static void draw_cells(GpuRenderer* gpu, const PaneRect* pane, const MediaBg* bg,
                       color_bgr display, int x0, int y0, int x1, int y1,
                       const GpuPicture* picture, const GpuPreview* preview)
{
    int w = gpu_picture_width(picture), h = gpu_picture_height(picture);

    MediaRect grid;
    grid.x0     = x0; grid.y0     = y0;
    grid.x1     = x1; grid.y1     = y1;
    grid.dw     = w;  grid.dh     = h;
    grid.zn     = 1;  grid.zd     = 1;
    grid.clipped = false;

    device_draw(gpu, pane, bg, display, &grid, x0, y0, x1, y1, false,
                picture, NULL, 0, w, h, preview);
}

/* The view of the item as the pane shows it, clipped to the pane: the rect the
 * pane paints is the part of the view inside the pane, so its cells and its
 * pixels agree. */
static void device_view(Media* m, const PaneRect* pane, int mw, int mh, MediaRect* view,
                        int* x0, int* y0, int* x1, int* y1)
{
    bool rails = pannav_rails_lifted(window_pannav(m->_owner_window));
    transform_note_media(&m->_view, mw, mh, DISPLAY_LIMIT, rails);
    transform_note_area(&m->_view, pane->w, pane->h, rails);
    transform_rect(&m->_view, view);

    view->x0 += pane->x;
    view->y0 += pane->y;
    view->x1  = view->x0 + view->dw;
    view->y1  = view->y0 + view->dh;

    *x0 = view->x0 > pane->x ? view->x0 : pane->x;
    *y0 = view->y0 > pane->y ? view->y0 : pane->y;
    *x1 = view->x1 < pane->x + pane->w ? view->x1 : pane->x + pane->w;
    *y1 = view->y1 < pane->y + pane->h ? view->y1 : pane->y + pane->h;
}

/* The pane shows nothing but the display background: no media rect, no refinement. */
static bool pane_holds_background(Media* m, GpuRenderer* gpu, const PaneRect* pane,
                                  const Config* c, const GpuPreview* preview)
{
    MediaBg bg;
    pane_background(c, m->_owner_window, &bg);

    RECT area;
    area.left  = pane->x; area.top    = pane->y;
    area.right = pane->x + pane->w; area.bottom = pane->y + pane->h;
    gpu_place(gpu, &area, &bg, c->display_bg);

    GpuDraw none;
    memset(&none, 0, sizeof none);
    if (preview) none.preview = *preview;
    gpu_queue(gpu, &none);
    gpu_present(gpu);

    m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
    media_refine_clear(&m->_refine);
    return true;
}

/* The picture on the device, at `mw` x `mh` nominal size, painted into the media
 * rect. `picture` is NULL when `decoder` is the source; the caller keeps
 * ownership of it. With no source the pane holds its background alone. */
bool media_composite_picture(Media* m, GpuRenderer* gpu, const PaneRect* pane,
                             const Config* c,
                             const GpuPicture* picture, ID3D11Texture2D* decoder, int subresource,
                             int sw, int sh, int mw, int mh, const GpuPreview* preview)
{
    app_assert(m != NULL);
    app_assert(gpu != NULL);
    app_assert(pane != NULL);

    if (!decoder && !picture) return pane_holds_background(m, gpu, pane, c, preview);
    if (!decoder) { sw = gpu_picture_width(picture); sh = gpu_picture_height(picture); }
    if (sw <= 0 || sh <= 0) return false;
    if (mw <= 0 || mh <= 0) { mw = sw; mh = sh; }

    MediaRect view;
    int x0, y0, x1, y1;
    device_view(m, pane, mw, mh, &view, &x0, &y0, &x1, &y1);

    /* A view that lies wholly outside the pane clips to an empty rect. */
    if (x1 > x0 && y1 > y0) {
        m->_rect_x0 = x0; m->_rect_y0 = y0;
        m->_rect_x1 = x1; m->_rect_y1 = y1;
    } else {
        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
    }

    MediaBg bg;
    pane_background(c, m->_owner_window, &bg);

    ScaleSource source = SCALE_IMAGE;
    if (media_kind(m) == KIND_VIDEO)      source = SCALE_VIDEO;
    else if (media_is_animated(m))        source = SCALE_ANIMATION;

    ScaleKernel kernel = scale_method_for(c, source, sw, sh, view.dw, view.dh);

    /* Any grid that shrinks an axis gets the exact cell averages: the shader
     * walks each cell's whole span, whatever its width. */
    bool refine = kernel == KERNEL_LINEAR && !decoder && picture &&
                  (view.dw < sw || view.dh < sh);

    if (x1 <= x0 || y1 <= y0) return pane_holds_background(m, gpu, pane, c, preview);

    if (refine) {
        /* The rect becomes a texture on the device: cells a pan carried over keep
         * the averages the pass already drew, the rest take their nearest source
         * texel until the pass averages them. */
        GpuPicture* cells = media_refine_pass_picture(&m->_refine, gpu, picture, &view, &bg,
                                                     x0, y0, x1, y1);
        if (cells) {
            draw_cells(gpu, pane, &bg, c->display_bg, x0, y0, x1, y1, cells, preview);
            gpu_picture_destroy(gpu, cells);
            return true;
        }
    }

    media_refine_clear(&m->_refine);
    device_draw(gpu, pane, &bg, c->display_bg, &view, x0, y0, x1, y1,
                kernel == KERNEL_LINEAR, picture, decoder, subresource, sw, sh, preview);
    return true;
}

/* The media rect of a picture, video frame or animation frame: the device draws
 * it, taking over any pixels still in memory. */
bool media_composite_device(Media* m, GpuRenderer* gpu, const PaneRect* pane,
                            const Config* c, const GpuPreview* preview)
{
    app_assert(m != NULL);
    app_assert(gpu != NULL);

    /* The device draws the picture, so a CPU copy of it is dropped. The frame
     * buffers of a running animation belong to playback: only playback frees
     * them, and it keeps them for the frames still in memory. */
    if (m->_picture && !m->_anim) image_clear(&m->_pixels);

    const AVFrame* fr = m->_video_frame;
    int sub = 0;
    ID3D11Texture2D* decoder = frame_surface(fr, &sub);

    int mw = 0, mh = 0;
    if (m->_preview && m->_preview_w > 0) { mw = m->_preview_w; mh = m->_preview_h; }

    if (!decoder && media_kind(m) == KIND_VIDEO && fr && m->_picture_gen != m->_content_gen) {
        /* Every frame of a streamed video is its own picture: the picture the
         * item carried - a thumbnail, an earlier frame - is replaced. The item
         * takes ownership of the new one. */
        media_take_picture(m, gpu, upload_video_frame(m, gpu, fr));
        if (!m->_picture) return false;
    } else if (!m->_picture && !m->_anim && image_is_valid(&m->_pixels)) {
        /* The picture owns the item's pixels; the item is left with none. */
        media_take_picture(m, gpu, gpu_picture_from_image(gpu, &m->_pixels));
        if (!m->_picture) return false;
    }

    int sw = 0, sh = 0;
    if (decoder && fr) { sw = fr->width; sh = fr->height; }

    return media_composite_picture(m, gpu, pane, c, m->_picture, decoder, sub,
                                   sw, sh, mw, mh, preview);
}
