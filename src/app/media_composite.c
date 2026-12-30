#include "definc.h"

#include "media_priv.h"
#include "window.h"
#include "render.h"
#include "ui_bar.h"
#include "config.h"
#include "util.h"
#include "image.h"
#include "dynlib/ffmpeg.h"
#include "loader.h"
#include "loaderthread.h"
#include "mediatype.h"
#include "decoder/dec_svg.h"
#include "transform.h"
#include "pannav.h"
#include "scale.h"
#include "media_paint.h"
#include "media_overlay.h"
#include "media_refine.h"
#include "textview.h"

#include <string.h>

/* --------------------------------------------------------------------------
 * Painting one media item into the world buffer: its backdrop, the raster of a
 * vector, the frame of a video, and the composite pass that puts them together.
 * -------------------------------------------------------------------------- */

/* ---------------------------------------------------------------- composite */

/* The overlay belongs to a decode whose media has not reached the screen: the
 * loader is past the 10 ms mark and the item paints either nothing of its own or
 * only a preview standing in for the media still being decoded. */
bool media_overlay_wanted(Media* m)
{
    app_assert(m != NULL);
    if (!loader_overlay_armed(&m->_loader)) return false;
    return !media_item_present(m) || m->_preview;
}

/* Everything but the media rect's position is unchanged between the composited
 * scene and this view. An alpha-carrying item over a checkerboard is the
 * exception: the tiles are anchored to the client origin, so a slid viewport
 * would move them with the media. */
static bool scene_matches(const Media* m, const MediaRect* view, const Image* im,
                          const MediaBg* bg, ScaleKernel kernel,
                          bool refine, bool loading,
                          int client_w, int client_h, const RECT* band,
                          const PaneRect* pane)
{
    app_assert(m != NULL);
    if (!m->_scene_valid || refine || loading) return false;
    if (m->_scene_px != im->bgra || m->_scene_gen != m->_content_gen) return false;
    if (m->_scene_dw != view->dw || m->_scene_dh != view->dh) return false;
    if (m->_scene_kernel != kernel) return false;
    if (m->_scene_w != client_w || m->_scene_h != client_h) return false;
    if (m->_scene_band.left  != band->left  || m->_scene_band.right  != band->right ||
        m->_scene_band.top   != band->top   || m->_scene_band.bottom != band->bottom)
        return false;
    if (m->_scene_mx != pane->x || m->_scene_my != pane->y ||
        m->_scene_mw != pane->w || m->_scene_mh != pane->h) return false;
    if (m->_scene_bg_mode != bg->mode || m->_scene_tile != bg->tile) return false;
    if (m->_scene_bg != bg->rgb) return false;
    if (image_has_alpha(im) && bg->mode != MEDIA_BG_SOLID) return false;
    return true;
}

/* The media background of the pane: solid, or the checkerboard of the config. */
void pane_background(const Config* c, Window* window, MediaBg* bg)
{
    bg->mode   = c->media_bg_mode;
    bg->rgb    = c->media_bg;
    bg->tile   = dpi_scale(c->checker_tile, window_dpi(window));
}

/* The top-left pixel of a client-space rect inside the viewport buffer. */
static pixel_bgra* rect_bits(pixel_bgra* vb, int stride, const RECT* r)
{
    return vb + (size_t)r->top * (size_t)stride + (size_t)r->left;
}

static int rect_w(const RECT* r) { return r->right - r->left; }
static int rect_h(const RECT* r) { return r->bottom - r->top; }

/* The backdrop of the display area - the control-bar band and the display background
 * around the media rect - as this item last painted it. A composite that paints the
 * area records what it painted; one that paints nothing hands the area to the render
 * fallback, so the record goes. */
static void record_media_background(Media* m, int vx, int vy, const BarAreas* areas,
                                    int rect_x0, int rect_y0, int rect_x1, int rect_y1,
                                    const Config* c)
{
    m->_bg_valid  = true;
    m->_bg_vx = vx; m->_bg_vy = vy;
    m->_bg_w  = rect_w(&areas->display); m->_bg_h = rect_h(&areas->display);
    m->_bg_band = areas->band;
    m->_bg_x0 = rect_x0; m->_bg_y0 = rect_y0; m->_bg_x1 = rect_x1; m->_bg_y1 = rect_y1;
    m->_bg_rgb = c->display_bg;
}

/* Does the record describe the area this composite is about to paint? */
static bool media_background_matches(const Media* m, int vx, int vy, const BarAreas* areas,
                                     int rect_x0, int rect_y0, int rect_x1, int rect_y1,
                                     const Config* c)
{
    return m->_bg_valid &&
           m->_bg_vx     == vx    && m->_bg_vy     == vy    &&
           m->_bg_w      == rect_w(&areas->display) && m->_bg_h == rect_h(&areas->display) &&
           m->_bg_band.left  == areas->band.left  &&
           m->_bg_band.right == areas->band.right &&
           m->_bg_band.top   == areas->band.top   &&
           m->_bg_band.bottom == areas->band.bottom &&
           m->_bg_x0     == rect_x0 && m->_bg_y0   == rect_y0 &&
           m->_bg_x1     == rect_x1 && m->_bg_y1   == rect_y1 &&
           m->_bg_rgb   == c->display_bg;
}

/* The band every composite, the display background only when the rect, the area, the
 * viewport or the display colour changed since this item last painted it: a new frame
 * of a playing item writes inside the media rect and nothing else. */
static void paint_media_backdrop(Media* m, pixel_bgra* vb, int stride,
                                 int vx, int vy, const BarAreas* areas,
                                 int rect_x0, int rect_y0, int rect_x1, int rect_y1,
                                 const Config* c)
{
    paint_band(rect_bits(vb, stride, &areas->band), stride,
               rect_w(&areas->band), rect_h(&areas->band), c);

    if (media_background_matches(m, vx, vy, areas,
                                 rect_x0, rect_y0, rect_x1, rect_y1, c)) return;

    paint_display_background(rect_bits(vb, stride, &areas->display), stride,
                         rect_w(&areas->display), rect_h(&areas->display),
                         rect_x0 - areas->display.left, rect_y0 - areas->display.top,
                         rect_x1 - areas->display.left, rect_y1 - areas->display.top, c);
    record_media_background(m, vx, vy, areas,
                           rect_x0, rect_y0, rect_x1, rect_y1, c);
}

/* A vector paints from a raster of its whole pane: the buffer is
 * window-sized and allocated once, the zoom decides only what the rasterizer
 * puts into it. Pixels outside the media rect stay the display background. */
static bool composite_vector(Media* m, HDC dc, pixel_bgra* dst, int world_w, int world_h,
                             int* view_x, int* view_y, int client_w, int client_h,
                             const BarAreas* areas, const Config* c, bool loading,
                             const PaneRect* pane, const GpuPreview* preview)
{
    app_assert(m != NULL);
    bool rails = pannav_rails_lifted(window_pannav(m->_owner_window));
    MediaRect view;
    transform_note_media(&m->_view, m->_vec_w, m->_vec_h, SVG_RASTERIZER_RANGE, rails);
    transform_note_area(&m->_view, pane->w, pane->h, rails);
    transform_rect(&m->_view, &view);

    int vx = (world_w - client_w) / 2;
    int vy = (world_h - client_h) / 2;
    *view_x = vx; *view_y = vy;
    pixel_bgra* vb = dst + (size_t)vy * (size_t)world_w + (size_t)vx;

    /* view is pane-local; the composite works in client coordinates. */
    int ox = view.x0 + pane->x;
    int oy = view.y0 + pane->y;
    int x0 = ox > areas->display.left ? ox : areas->display.left;
    int y0 = oy > areas->display.top ? oy : areas->display.top;
    int rx1 = view.x1 + pane->x, ry1 = view.y1 + pane->y;
    int x1 = rx1 < areas->display.right ? rx1 : areas->display.right;
    int y1 = ry1 < areas->display.bottom ? ry1 : areas->display.bottom;

    paint_media_backdrop(m, vb, world_w, vx, vy, areas, x0, y0, x1, y1, c);

    /* The pane has no area: there is nothing to rasterize. */
    if (pane->w <= 0 || pane->h <= 0) {
        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
        media_overlay_hide_error_buttons(&m->_overlay);
        return true;
    }

    MediaBg bg;
    pane_background(c, m->_owner_window, &bg);

    long long zn, zd;
    transform_zoom_rational(&m->_view, &zn, &zd);
    double zoom = zn > 0 && zd > 0 ? (double)zn / (double)zd : 1.0;

    RasterRequest req;
    req.zoom  = zoom;
    req.dst_w = pane->w;
    req.dst_h = pane->h;
    req.sub_x = -(double)view.x0 / zoom;
    req.sub_y = -(double)view.y0 / zoom;

    if (m->_handler && m->_handler->raster &&
        m->_handler->raster(m->_vec_ctx, &m->_vec_raster, &req, NULL, NULL) == LOAD_OK) {
        /* The raster is at the pane's size: the device presents it, and does the
         * scaling of every view of it. */
        GpuRenderer* gpu = render_gpu_visible(window_render(m->_owner_window));
        GpuPicture* raster_picture = gpu ? gpu_picture_create(gpu, m->_vec_raster.bgra,
                                                              pane->w, pane->h) : NULL;
        if (raster_picture) {
            media_take_picture(m, gpu, raster_picture);   /* the item owns it */
            if (media_composite_picture(m, gpu, pane, c, m->_picture, NULL, 0,
                                        pane->w, pane->h, m->_vec_w, m->_vec_h, preview))
                return true;
        }

        if (gpu) gpu_hide(gpu);   /* the CPU paints this raster */

        if (x1 > x0 && y1 > y0)
            scale_composite(&m->_vec_raster, pane->w, pane->h, KERNEL_NEAREST,
                            vb, world_w, pane->x, pane->y, x0, y0, x1, y1, &bg);
    } else {
        /* The error view and its controls are the CPU's. */
        GpuRenderer* gpu = render_gpu_visible(window_render(m->_owner_window));
        if (gpu) gpu_hide(gpu);

        error_set(&m->_error, "%s", util_last_error());
        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
        media_overlay_draw_error(&m->_overlay, m->_owner_window, dc,
                                 pane->w, pane->h, vx + pane->x, vy + pane->y,
                                 pane->x, pane->y,
                                 media_error_text(m), media_is_displayed(m));
        return true;
    }

    if (x1 > x0 && y1 > y0) {
        m->_rect_x0 = x0; m->_rect_y0 = y0;
        m->_rect_x1 = x1; m->_rect_y1 = y1;
    } else {
        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
    }

    if (loading) media_draw_loading(m, dc, pane, vx, vy);
    media_overlay_hide_error_buttons(&m->_overlay);
    return true;
}

/* The Scintilla pane of a text item: hidden when it holds no document. The saved
 * reading place is put back only once the pane has its on-screen size: a pane that
 * is not laid out yet clamps the top line to its own height. */
void media_place_pane(Media* m, const PaneRect* pane)
{
    app_assert(m != NULL);
    if (m->_kind != KIND_TEXT) return;
    TextView* tv = &m->_textview;
    if (!textview_has_document(tv)) { textview_hide(tv); return; }
    textview_layout(tv, pane->x, pane->y, pane->w, pane->h);
    if (m->_text_pending) { m->_text_pending = false; restore_text_position(m); }
}

/* Put a neighbour's text pane where its preview stands: an item held in a cache
 * keeps its document in place of a pane, and the preview needs one. The pane goes
 * under every pane already on screen, above the media pane's swap-chain window,
 * which covers the whole display area. false when the item has no document. */
bool media_preview_place(Media* m, const PaneRect* place)
{
    app_assert(m != NULL);
    app_assert(place != NULL);
    if (m->_kind != KIND_TEXT) return false;

    open_deferred_document(m);
    if (!textview_has_document(&m->_textview)) return false;

    media_place_pane(m, place);
    GpuRenderer* gpu = render_gpu_visible(window_render(m->_owner_window));
    textview_send_to_back(&m->_textview, gpu ? gpu_window(gpu) : NULL);
    return true;
}

/* Take a neighbour's preview pane off the screen: the preview it stood on is gone.
 * The document stays in the item. */
void media_preview_unplace(Media* m)
{
    app_assert(m != NULL);
    if (m->_kind != KIND_TEXT) return;
    textview_unplace(&m->_textview);
}

/* The "Loading..." text of a decode not yet on screen, centred in the pane it will
 * fill. Not drawn while the decode is under the 10 ms mark, nor while the item's own
 * media - as opposed to a preview of it - is on screen. */
void media_draw_loading(Media* m, HDC dc, const PaneRect* pane, int view_x, int view_y)
{
    app_assert(m != NULL);
    app_assert(pane != NULL);
    if (!dc || pane->w <= 0 || pane->h <= 0) return;
    if (!media_overlay_wanted(m)) return;
    media_overlay_draw_loading(m->_owner_window, dc, pane->w, pane->h,
                               view_x + pane->x, view_y + pane->y);
}

/* The FFmpeg scaler flag matching the kernel this item's config picked. */
static int sws_flags_for(ScaleKernel kernel, int sw, int sh, int dw, int dh)
{
    if (kernel == KERNEL_NEAREST) return SWS_POINT;
    return (dw > sw || dh > sh) ? SWS_BILINEAR : SWS_AREA;
}

/* The planes of `fr` moved to source pixel (x0, y0). A subsampled chroma plane is
 * half the width and half the height of the luma plane, so both its column and row
 * offsets are shifted. */
static void frame_planes(const LibFFmpeg* ff, const AVFrame* fr, int x0, int y0,
                         uint8_t* src[4], int stride[4])
{
    const AVPixFmtDescriptor* desc = ff->av_pix_fmt_desc_get((enum AVPixelFormat)fr->format);
    int chroma_w = desc ? desc->log2_chroma_w : 0;
    int chroma_h = desc ? desc->log2_chroma_h : 0;

    for (int p = 0; p < 4; ++p) {
        if (!fr->data[p]) { src[p] = NULL; stride[p] = 0; continue; }
        int step = desc ? desc->comp[p].step : 1;
        int col  = p == 0 ? x0 : (x0 >> chroma_w);
        int row  = p == 0 ? y0 : (y0 >> chroma_h);
        src[p]    = fr->data[p] + (size_t)row * (size_t)fr->linesize[p] + (size_t)col * (size_t)step;
        stride[p] = fr->linesize[p];
    }
}

/* A video frame straight into the scene buffer: the part of the frame behind the
 * clipped media rect is scaled to that rect in one pass and written as BGRA. */
static void composite_ffmpeg_frame(Media* m, const AVFrame* fr, pixel_bgra* vb, int world_w,
                                   const MediaRect* view, int x0, int y0, int x1, int y1,
                                   ScaleKernel kernel)
{
    LibFFmpeg* ff = ffmpeg_require();
    if (!ff) return;

    int sw = fr->width, sh = fr->height;
    if (sw <= 0 || sh <= 0 || view->dw <= 0 || view->dh <= 0) return;

    /* Source rows and columns belonging to the visible part of the media rect. */
    int sx0 = (int)((long long)(x0 - view->x0) * sw / view->dw);
    int sx1 = (int)(((long long)(x1 - view->x0) * sw + view->dw - 1) / view->dw);
    int sy0 = (int)((long long)(y0 - view->y0) * sh / view->dh);
    int sy1 = (int)(((long long)(y1 - view->y0) * sh + view->dh - 1) / view->dh);
    if (sx1 > sw) sx1 = sw;
    if (sy1 > sh) sy1 = sh;

    int cw = sx1 - sx0, ch = sy1 - sy0, dw = x1 - x0, dh = y1 - y0;
    if (cw <= 0 || ch <= 0) return;

    int flags = sws_flags_for(kernel, cw, ch, dw, dh);
    if (!m->_sws || m->_sws_src_w != cw || m->_sws_src_h != ch ||
        m->_sws_dst_w != dw || m->_sws_dst_h != dh ||
        m->_sws_fmt != (enum AVPixelFormat)fr->format || m->_sws_flags != flags) {
        if (m->_sws) ff->sws_freeContext(m->_sws);
        m->_sws = ff->sws_getContext(cw, ch, (enum AVPixelFormat)fr->format,
                                     dw, dh, AV_PIX_FMT_RGB32, flags, NULL, NULL, NULL);
        if (!m->_sws) {
            DBG_memset(&m->_sws_src_w, sizeof m->_sws_src_w);
            DBG_memset(&m->_sws_src_h, sizeof m->_sws_src_h);
            DBG_memset(&m->_sws_dst_w, sizeof m->_sws_dst_w);
            DBG_memset(&m->_sws_dst_h, sizeof m->_sws_dst_h);
            DBG_memset(&m->_sws_fmt,   sizeof m->_sws_fmt);
            DBG_memset(&m->_sws_flags, sizeof m->_sws_flags);
            util_set_error("could not set up the frame converter");
            return;
        }
        m->_sws_src_w = cw;  m->_sws_src_h = ch;
        m->_sws_dst_w = dw;  m->_sws_dst_h = dh;
        m->_sws_fmt   = (enum AVPixelFormat)fr->format;
        m->_sws_flags = flags;
    }

    uint8_t* src[4]; int src_stride[4];
    frame_planes(ff, fr, sx0, sy0, src, src_stride);

    uint8_t* out[1] = { (uint8_t*)(vb + (size_t)y0 * (size_t)world_w + (size_t)x0) };
    int out_stride[1] = { world_w * 4 };

    ff->sws_scale(m->_sws, src, src_stride, 0, ch, out, out_stride);
}

bool media_composite(Media* m, HDC dc, pixel_bgra* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h,
                     const BarAreas* areas, const PaneRect* pane, const GpuPreview* preview)
{
    app_assert(m != NULL);

    /* A text item decoded while it sat in the preload cache gets its Scintilla
     * pane the first time it is painted. */
    open_deferred_document(m);

    if (!dc || !dst || client_w <= 0 || client_h <= 0 ||
        world_w < client_w || world_h < client_h) return false;
    app_assert(areas != NULL);
    app_assert(pane != NULL);
    const Config* c = window_config(m->_owner_window);
    bool loading = media_overlay_wanted(m);

    if (m->_vec_ctx) {
        media_scene_reset(m);
        return composite_vector(m, dc, dst, world_w, world_h, view_x, view_y,
                                client_w, client_h, areas, c, loading, pane, preview);
    }

    /* A text media is the pane: the composite fills the area it sits on and the
     * pane's own pixels come from Scintilla. */
    if (media_kind(m) == KIND_TEXT && textview_has_document(&m->_textview)) {
        int vx = (world_w - client_w) / 2;
        int vy = (world_h - client_h) / 2;
        *view_x = vx; *view_y = vy;
        pixel_bgra* vb = dst + (size_t)vy * (size_t)world_w + (size_t)vx;

        paint_media_backdrop(m, vb, world_w, vx, vy, areas, 0, 0, 0, 0, c);
        media_place_pane(m, pane);

        if (loading) media_draw_loading(m, dc, pane, vx, vy);

        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
        media_overlay_hide_error_buttons(&m->_overlay);
        return true;
    }

    /* A media rect the pane's swap chain owns: only the backdrop around it is
     * painted here, every sample of the picture comes from the device - a preview
     * of a media still decoding included. An item whose load failed paints its
     * error view on the CPU, which takes the pane out of the way. */
    GpuRenderer* gpu = render_gpu_visible(window_render(m->_owner_window));
    if (gpu && !media_error_text(m)[0]) {
        int vx = (world_w - client_w) / 2;
        int vy = (world_h - client_h) / 2;
        *view_x = vx; *view_y = vy;
        pixel_bgra* vb = dst + (size_t)vy * (size_t)world_w + (size_t)vx;

        paint_media_backdrop(m, vb, world_w, vx, vy, areas, 0, 0, 0, 0, c);
        media_scene_reset(m);
        if (media_composite_device(m, gpu, pane, c, preview)) {
            media_overlay_hide_error_buttons(&m->_overlay);
            return true;
        }
    }

    /* The CPU paints the media rect: the pane is put out of the way and whatever
     * it holds comes back to memory. The refinement of the device pass belongs to
     * a picture the pane no longer shows. */
    media_refine_clear(&m->_refine);
    if (gpu) gpu_hide(gpu);
    media_pixels_from_device(m);
    if (m->_video_frame && m->_video_frame->format == (int)AV_PIX_FMT_D3D11) {
        /* The frame is in memory now, or there is nothing to draw. */
        media_hwframe_to_pixels(m);
        m->_video_frame = NULL;
    }

    if (!media_has_pixels(m)) {
        int vx = (world_w - client_w) / 2;
        int vy = (world_h - client_h) / 2;
        *view_x = vx; *view_y = vy;
        pixel_bgra* vb = dst + (size_t)vy * (size_t)world_w + (size_t)vx;

        paint_media_backdrop(m, vb, world_w, vx, vy, areas, 0, 0, 0, 0, c);

        if (loading) {
            /* No pixels yet: the overlay covers the pane. */
            media_draw_loading(m, dc, pane, vx, vy);
            m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
            media_overlay_hide_error_buttons(&m->_overlay);
            return true;
        }

        if (media_error_text(m)[0]) {
            media_overlay_draw_error(&m->_overlay, m->_owner_window, dc,
                                     pane->w, pane->h, vx + pane->x, vy + pane->y,
                                     pane->x, pane->y,
                                     media_error_text(m), media_is_displayed(m));
            m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
            return true;
        }

        media_overlay_hide_error_buttons(&m->_overlay);
        /* The render fallback paints this area itself: the background record no
         * longer describes it. */
        m->_bg_valid = false;
        return false;
    }
    const Image* im = &m->_pixels;
    const AVFrame* fr = m->_video_frame;
    MediaRect view;
    int sw = fr ? fr->width : im->w;
    int sh = fr ? fr->height : im->h;

    /* A preview stands for the media it previews: the zoom is computed against
     * the media's resolution and its pixels are sampled up into the rect that
     * size and the zoom describe. Everything else - each entry of a
     * multi-resolution icon included - is zoomed at the size of its own pixels. */
    int mw = (m->_preview && m->_preview_w > 0) ? m->_preview_w : sw;
    int mh = (m->_preview && m->_preview_h > 0) ? m->_preview_h : sh;

    bool rails = pannav_rails_lifted(window_pannav(m->_owner_window));
    transform_note_media(&m->_view, mw, mh, DISPLAY_LIMIT, rails);
    transform_note_area(&m->_view, pane->w, pane->h, rails);
    transform_rect(&m->_view, &view);

    /* view is pane-local: from here on it is in client coordinates. */
    int dw = view.dw, dh = view.dh;
    view.x0 += pane->x; view.y0 += pane->y;
    view.x1  = view.x0 + dw;
    view.y1  = view.y0 + dh;

    int x0 = view.x0 > areas->display.left ? view.x0 : areas->display.left;
    int y0 = view.y0 > areas->display.top ? view.y0 : areas->display.top;
    int x1 = view.x1 < areas->display.right ? view.x1 : areas->display.right;
    int y1 = view.y1 < areas->display.bottom ? view.y1 : areas->display.bottom;

    MediaBg bg;
    pane_background(c, m->_owner_window, &bg);

    ScaleSource source = SCALE_IMAGE;
    if (media_kind(m) == KIND_VIDEO) source = SCALE_VIDEO;
    else if (media_is_animated(m))   source = SCALE_ANIMATION;

    ScaleKernel kernel = scale_method_for(c, source, sw, sh, view.dw, view.dh);

    int vx = *view_x, vy = *view_y;

    if (fr) {
        /* A video frame is scaled by FFmpeg into the scene buffer directly, so no
         * scene of its own is cached: the visible rect is painted whole. */
        vx = (world_w - client_w) / 2;
        vy = (world_h - client_h) / 2;
        *view_x = vx; *view_y = vy;
        media_scene_reset(m);

        pixel_bgra* vb = dst + (size_t)vy * (size_t)world_w + (size_t)vx;
        /* The frame writes inside the media rect and nowhere else: the band and the
         * display background around it keep what this view last painted. */
        paint_media_backdrop(m, vb, world_w, vx, vy, areas, x0, y0, x1, y1, c);
        if (x1 > x0 && y1 > y0)
            composite_ffmpeg_frame(m, fr, vb, world_w, &view, x0, y0, x1, y1, kernel);
    } else {
        /* Averaging source pixels is the only step slow enough to be worth painting
         * the nearest sample now and the exact average afterwards. The cell grid is
         * never bigger than the media it came from. */
        bool refine = kernel == KERNEL_LINEAR && (view.dw < sw || view.dh < sh) &&
                      (long long)view.dw * (long long)view.dh <=
                      (long long)sw * (long long)sh;

        /* The viewport slides inside the world buffer while the media rect keeps its
         * world position, so a pure shift of the view needs no recompositing over the
         * part of the scene already drawn. */
        int shx = 0, shy = 0;
        bool slid = false;
        if (scene_matches(m, &view, im, &bg, kernel, refine, loading, client_w, client_h,
                          &areas->band, pane)) {
            long long nx = m->_scene_anchor_x - (long long)view.x0;
            long long ny = m->_scene_anchor_y - (long long)view.y0;
            if (nx >= 0 && nx + client_w <= world_w &&
                ny >= 0 && ny + client_h <= world_h) {
                shx = vx - (int)nx;
                shy = vy - (int)ny;
                vx  = (int)nx;
                vy  = (int)ny;
                slid = true;
            }
        }
        if (!slid) {
            vx = (world_w - client_w) / 2;
            vy = (world_h - client_h) / 2;
        }
        *view_x = vx;
        *view_y = vy;

        m->_scene_valid     = true;
        m->_scene_px        = im->bgra;
        m->_scene_gen       = m->_content_gen;
        m->_scene_dw        = view.dw;
        m->_scene_dh        = view.dh;
        m->_scene_kernel    = refine ? KERNEL_NEAREST : kernel;
        m->_scene_w         = client_w;
        m->_scene_h         = client_h;
        m->_scene_band      = areas->band;
        m->_scene_mx        = pane->x;
        m->_scene_my        = pane->y;
        m->_scene_mw        = pane->w;
        m->_scene_mh        = pane->h;
        m->_scene_bg_mode   = bg.mode;
        m->_scene_tile      = bg.tile;
        m->_scene_bg        = bg.rgb;
        m->_scene_anchor_x = (long long)view.x0 + vx;
        m->_scene_anchor_y = (long long)view.y0 + vy;

        pixel_bgra* vb = dst + (size_t)vy * (size_t)world_w + (size_t)vx;

        if (slid) {
            /* paint_exposed walks the display area, in area-local coordinates: the
             * media rect keeps its world position, the area slides with the
             * viewport. The band is not part of the area, so it is painted whole. */
            int ax = areas->display.left, ay = areas->display.top;
            view.x0 -= ax; view.y0 -= ay;

            /* paint_exposed only covers the strips the slid viewport newly exposes:
             * everything else keeps the pixels of the last composite. A pan preview
             * painted into the area beside the media rect makes that record wrong, so
             * when it no longer describes the area the background is laid down whole. */
            if (!media_background_matches(m, vx, vy, areas, x0, y0, x1, y1, c))
                paint_display_background(rect_bits(vb, world_w, &areas->display), world_w,
                                         rect_w(&areas->display), rect_h(&areas->display),
                                         x0 - ax, y0 - ay, x1 - ax, y1 - ay, c);

            paint_exposed(rect_bits(vb, world_w, &areas->display), world_w,
                          rect_w(&areas->display), rect_h(&areas->display), shx, shy,
                          c, im, &view, kernel, &bg,
                          x0 - ax, y0 - ay, x1 - ax, y1 - ay);
            paint_band(rect_bits(vb, world_w, &areas->band), world_w,
                       rect_w(&areas->band), rect_h(&areas->band), c);
            record_media_background(m, vx, vy, areas, x0, y0, x1, y1, c);
        } else {
            paint_media_backdrop(m, vb, world_w, vx, vy, areas, x0, y0, x1, y1, c);

            if (x1 > x0 && y1 > y0) {
                long long zn, zd;
                transform_zoom_rational(&m->_view, &zn, &zd);

                int dx0 = x0 - view.x0, dy0 = y0 - view.y0;
                int dx1 = x1 - view.x0, dy1 = y1 - view.y0;
                bool have_grid = refine &&
                    media_refine_cells(&m->_refine, im, zn, zd, dx0, dy0, dx1, dy1, m->_content_gen);
                if (have_grid) {
                    CellGrid* grid = media_refine_grid(&m->_refine);
                    for (int y = y0; y < y1; ++y) {
                        int dy = y - view.y0;
                        scale_grid_nearest(im, view.dw, view.dh, grid, dy, dx0, dx1);
                        scale_blend_cells(media_refine_cell(&m->_refine, dx0, dy), dx1 - dx0,
                                         vb, world_w, x0, y, &bg);
                    }
                } else {
                    scale_composite(im, view.dw, view.dh, refine ? KERNEL_NEAREST : kernel,
                                    vb, world_w, view.x0, view.y0, x0, y0, x1, y1, &bg);
                }
                if (refine) media_refine_start(&m->_refine, im, &view, &bg, x0, y0, x1, y1);
            }
        }
    }

    if (x1 > x0 && y1 > y0) {
        m->_rect_x0 = x0; m->_rect_y0 = y0;
        m->_rect_x1 = x1; m->_rect_y1 = y1;
    } else {
        m->_rect_x0 = m->_rect_y0 = m->_rect_x1 = m->_rect_y1 = 0;
    }

    if (loading) media_draw_loading(m, dc, pane, vx, vy);

    media_overlay_hide_error_buttons(&m->_overlay);
    return true;
}

/* Paint a neighbour beside the media on screen: its picture is placed at `view`,
 * whose coordinates are already those of the world buffer, and only the part inside
 * `clip` is written. The first frame of a media whose playback has not started is
 * what a preview ever shows; a media with no picture of its own paints nothing and
 * returns false. */
bool media_paint_preview(Media* m, pixel_bgra* vb, int world_w, const RECT* view,
                         const RECT* clip, const Config* c)
{
    app_assert(m != NULL);
    app_assert(vb != NULL);
    app_assert(view != NULL);
    app_assert(clip != NULL);
    app_assert(c != NULL);

    if (view->right <= view->left || view->bottom <= view->top) return false;

    int x0 = clip->left   > view->left   ? clip->left   : view->left;
    int y0 = clip->top    > view->top    ? clip->top    : view->top;
    int x1 = clip->right  < view->right  ? clip->right  : view->right;
    int y1 = clip->bottom < view->bottom ? clip->bottom : view->bottom;
    if (x1 <= x0 || y1 <= y0) return false;

    if (!media_pixels_from_device(m)) return false;
    const Image* im = &m->_pixels;
    if (!image_is_valid(im)) return false;

    int dw = view->right - view->left, dh = view->bottom - view->top;

    /* A preview is painted nearest: it carries no refinement pass, whatever the
     * configured downscale or upscale method says. */
    MediaBg bg;
    pane_background(c, m->_owner_window, &bg);

    scale_composite(im, dw, dh, KERNEL_NEAREST, vb, world_w, view->left, view->top,
                    x0, y0, x1, y1, &bg);
    return true;
}
