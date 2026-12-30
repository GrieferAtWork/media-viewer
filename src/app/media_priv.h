#ifndef APP_MEDIA_PRIV_H
#define APP_MEDIA_PRIV_H

#include "media.h"

#include <windows.h>

#include "dynlib/ffmpeg.h"
#include "image.h"
#include "pixel.h"    /* color_bgr */
#include "loaderthread.h"
#include "media_overlay.h"
#include "media_refine.h"
#include "anim.h"
#include "textview.h"
#include "transform.h"
#include "watch.h"

/* --------------------------------------------------------------------------
 * Shared internals of the media module.

 * media.c            - the object: creation, stage harvest, observables, playback.
 * media_composite.c  - painting the item into the world buffer: the backdrop, the
 *                      vector raster, the video frame, the composite pass.
 * -------------------------------------------------------------------------- */

struct Media {
    Window*             _owner_window;    /* [1..1] [const] the window the item is shown in
                                           * Set to NULL by media_destroy when ownership handed
                                           * to _loader. When that happened, everything but _loader
                                           * has been trashed. */
    LoaderThread        _loader;          /* [owned] the thread that decodes and plays this item */

    GpuPicture*         _picture;         /* [0..1] [owned] the picture the pane shows, while the
                                           * pane is drawn by Direct3D */
    GpuRenderer*        _gpu;             /* [0..1] [valid_if(_picture != NULL)] the renderer _picture
                                           * lives on; the item holds a reference to it */
    long long           _picture_gen;     /* _content_gen of the picture _picture holds */

    Image               _pixels;          /* the pixels currently displayed: empty while a
                                           * video shows a frame, a view of a playback object's
                                           * frame buffer for an animation, otherwise this item's
                                           * own buffer */
    const AVFrame*      _video_frame;     /* [0..1] the frame a video item displays: a view of
                                           * the picture its playback object last queued. It
                                           * replaces _pixels for such an item */
    SwsContext*         _sws;             /* [0..1] [owned] the scale that turned the last video
                                           * frame into the scene buffer */
    int                 _sws_src_w, _sws_src_h;  /* [valid_if(_sws)] the source crop it reads */
    int                 _sws_dst_w, _sws_dst_h;  /* [valid_if(_sws)] the rect it writes */
    enum AVPixelFormat  _sws_fmt;         /* [valid_if(_sws)] the frame's pixel format */
    int                 _sws_flags;       /* [valid_if(_sws)] the kernel the context uses */
    char*               _error;           /* [0..1] [owned] why the item has no pixels */
    char*               _path;            /* [0..1] [owned] the file the pixels came from */
    WatchHandle*        _watch;           /* [0..1] [owned] this item's file registered in the window's
                                           * change-watch manager; NULL when monitoring is off */
    MediaFormat         _format;          /* FMT_UNKNOWN while nothing is decoded */
    MediaKind           _kind;            /* KIND_UNKNOWN likewise */

    const Loader*       _handler;         /* [0..1] the handler that served the item: a
                                           * static table entry, not owned here */
    int                 _frames;          /* frames the file has: 1 for a still,
                                           * 0 while the count is unknown */
    int                 _loops;           /* 0 = forever, 1 = once, N = N passes */
    bool                _preview;         /* on-screen pixels came from a preview */
    int                 _preview_w, _preview_h;  /* the media's own resolution, as the
                                                  * preview stage reports it: the preview is
                                                  * displayed at that size, not at the size of
                                                  * its pixels */

    int                 _rect_x0, _rect_y0;  /* on-screen rect of the media, all zero
                                              * while nothing is displayed */
    int                 _rect_x1, _rect_y1;

    long long           _content_gen;     /* bumped whenever _pixels' pixels change */

    TextView            _textview;        /* [valid_if(_kind == KIND_TEXT)] [owned] the
                                           * pane of a text item */
    TextDoc             _text;            /* [0..1] [owned] the document a text item
                                           * decoded while it was only in the preload
                                           * cache; empty once the pane holds it */
    Transform           _view;            /* the zoom/pan of the pane */
    LayerState*         _layers;          /* [0..1] [owned] [0.._layer_count] the layers of
                                           * this item's picture: `visible` is what the picture
                                           * is composited with, `file_visible` what the file
                                           * gives */
    int                 _layer_count;
    bool                _layers_dirty;    /* the visibility differs from the one this
                                           * item was loaded with: worth keeping for the
                                           * file when it leaves the screen */
    bool                _inherited;       /* _view was taken over from the object this one
                                           * replaces; cleared by the first stage */
    bool                _text_pending;    /* the saved reading place is put back as soon
                                           * as the pane has its on-screen size */
    MediaOverlay        _overlay;         /* [owned] loading text, error view, its button */
    MediaRefine         _refine;          /* [owned] the cell cache and the exact averages
                                           * the last composite left outstanding */

    Anim*               _anim;            /* [0..1] [owned] the playback of an animated item:
                                           * the UI thread reads it plainly, every other thread
                                           * only through media_anim_ref [lock(_anim_lock)] */
    SRWLOCK             _anim_lock;       /* guards _anim for the reads off the UI thread */
#ifndef WITHOUT_TESTS
    int                 _seek_count;      /* how many seeks this item's run has taken */
#endif

    /* A raster-per-paint item (SVG): the handler keeps the parsed geometry and each
     * paint rasterizes the region it shows. `_vec_raster` is the scratch it paints
     * from - one buffer, the size of the pane. */
    LoaderCtx*          _vec_ctx;         /* [0..1] [owned] the parsed drawing */
    int                 _vec_w, _vec_h;   /* [valid_if(_vec_ctx)] natural size of the drawing */
    Image               _vec_raster;      /* [owned] the window-sized scratch one paint fills */

    /* The backdrop this item last painted: the display background around its media
     * rect. It needs repainting only when that rect, the area it sits in, the
     * viewport or the display colour differ from these; the band is painted whole by
     * every composite. */
    bool            _bg_valid;                          /* true when the fields below describe a painted area */
    int             _bg_w, _bg_h;                       /* [valid_if(_bg_valid)] display area size */
    RECT            _bg_band;                           /* [valid_if(_bg_valid)] the control bar's box */
    int             _bg_vx, _bg_vy;                     /* [valid_if(_bg_valid)] viewport origin it was painted at */
    int             _bg_x0, _bg_y0, _bg_x1, _bg_y1;     /* [valid_if(_bg_valid)] media rect left unpainted */
    color_bgr       _bg_rgb;                            /* [valid_if(_bg_valid)] display colour used */

    /* The composited scene, reusable when a view only slides the media rect by whole
     * device pixels: the composite buffer is a world DIB, the client area a viewport,
     * so only the newly exposed strips are painted. Reusable while the pixels,
     * displayed size, kernel, window, media background and bar colour stay the same. */
    bool                _scene_valid;     /* every field below describes a real composite */
    const pixel_bgra*  _scene_px;         /* [valid_if(_scene_valid)] the media's own
                                           * pixel buffer the scene was painted from */
    long long           _scene_gen;       /* [valid_if(_scene_valid)] content generation of those pixels */
    int                 _scene_dw, _scene_dh; /* [valid_if(_scene_valid)] displayed media size */
    ScaleKernel         _scene_kernel;    /* [valid_if(_scene_valid)] kernel the scene was scaled with */
    int                 _scene_w, _scene_h; /* [valid_if(_scene_valid)] window geometry */
    RECT                _scene_band;      /* [valid_if(_scene_valid)] the control bar's box */
    int                 _scene_mx, _scene_my, _scene_mw, _scene_mh; /* [valid_if(_scene_valid)] media rect */
    int                 _scene_bg_mode, _scene_tile; /* [valid_if(_scene_valid)] media background */
    color_bgr           _scene_bg;        /* [valid_if(_scene_valid)] media background colour used */
    long long           _scene_anchor_x, _scene_anchor_y; /* [valid_if(_scene_valid)] world origin of the scene */
};

/* The place a text item last read, put back into its pane. */
void restore_text_position(Media* m);

/* Give a document decoded while the item was only preloaded to the text pane. */
void open_deferred_document(Media* m);

/* The media background of the pane: solid, or the checkerboard of the config. */
void pane_background(const Config* c, Window* window, MediaBg* bg);

/* Paints the media rect through the pane's swap chain: the backdrop around it is
 * still the CPU's. False when the item has nothing the device can draw. */
bool media_composite_device(Media* m, GpuRenderer* gpu, const PaneRect* pane,
                            const Config* c, const GpuPreview* preview);

/* Draws a device picture of the item: `picture` (or `decoder`, for a frame the
 * decoder keeps on the device) covers the media rect at `mw` x `mh` nominal
 * size. The caller keeps ownership of the picture it passes. */
bool media_composite_picture(Media* m, GpuRenderer* gpu, const PaneRect* pane,
                             const Config* c,
                             const GpuPicture* picture, ID3D11Texture2D* decoder, int subresource,
                             int sw, int sh, int mw, int mh, const GpuPreview* preview);

/* The item takes over the picture `picture` points at, destroying the one it
 * held before; the caller must set its own pointer to NULL. Passing NULL leaves
 * the item with no picture. media_drop_picture destroys the item's picture. */
void media_take_picture(Media* m, GpuRenderer* gpu, GpuPicture* picture);
void media_drop_picture(Media* m);
/* The CPU composite needs the picture in memory: bring it back from the device. */
bool media_pixels_from_device(Media* m);
/* The item's hardware-decoded video frame copied into its pixel buffer. */
bool media_hwframe_to_pixels(Media* m);
/* The device picture a pan preview paints: the item's own, or its memory pixels
 * copied to the device. NULL when the item has no picture of its own. */
const GpuPicture* media_preview_picture(Media* m, GpuRenderer* gpu);

#endif /* APP_MEDIA_PRIV_H */
