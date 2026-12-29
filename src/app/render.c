#include "definc.h"
#include "application_windows.h"

#include "render.h"

#include <string.h>
#include "window.h"
#include "ui_bar.h"
#include "media.h"
#include "media_overlay.h"
#include "media_paint.h"
#include "media_refine.h"
#include "split.h"
#include "vieworder.h"
#include "scale.h"
#include "config.h"
#include "util.h"
#include "gpu.h"

/* --------------------------------------------------------------------------
 * Flicker-free pipeline: one off-screen world DIB (the client area plus
 * PAN_MARGIN of scene on each side) with the client area as a viewport inside
 * it, so a pure pan paints only the newly exposed strips. render_stage()
 * composes the viewport; render_commit() BitBlts it - the only place window
 * pixels change. Buffer pixels are BGRA. Details: doc/rendering.md.
 * -------------------------------------------------------------------------- */

/* The viewport's first pixel inside the world buffer. */
static pixel_bgra* view_bits(const Render* r)
{
    return r->_scene_bits + (size_t)r->_viewport_y * (size_t)r->_world_width
                          + (size_t)r->_viewport_x;
}

/* The title bar names the media the pipeline is on the way `window-title` says:
 * its basename, its whole path, or the app name. The file of the media pane - the
 * item itself, or the media it is paired with. Media objects never write it, so a
 * backdrop retired by a navigation cannot blank it. An empty pipeline carries the
 * message the empty display area shows, unless the mode is fixed. */
static void note_window_title(Render* r)
{
    const char* media = split_side_a_path(&r->_pipeline);
    char* title = config_window_title(window_config(r->_owner_window), media);
    window_set_title(r->_owner_window, title);
    free(title);
}

/* The display area nothing paints yet carries the name of the file the pipeline is
 * on, the same one the title bar shows. An empty pipeline carries the message
 * that goes with no media at all. */
static void note_status_text(Render* r)
{
    const char* media = split_side_a_path(&r->_pipeline);
    render_set_status_text(r, media && media[0] ? path_basename(media) : NO_MEDIA_MESSAGE);
}

Media* render_media(Render* r) { return split_shown_a(&r->_pipeline); }

/* The item the UI thread's frame boundary advances: the unit's own side while its
 * playback runs, the backdrop painting its pane when it does not. A video whose
 * first frame has not arrived plays behind the media it replaced, so its frames
 * still come off the decoder at the boundary. */
Media* render_paced_media(Render* r)
{
    app_assert(r != NULL);
    Media* own = split_side_a(&r->_pipeline);
    if (own && media_playing(own)) return own;
    return render_media(r);
}

MediaSplit* render_split(Render* r) { return &r->_pipeline; }

/* The text pane currently on screen. */
TextView* render_textview(Render* r)
{
    Media* item = split_shown_pane(&r->_pipeline);
    return item ? media_textview(item) : NULL;
}

/* The text the pane's device centres over what it draws: the loading message of
 * a decode that has not reached the screen. Nothing else is lettered here while
 * the pane is on the device. */
static void note_pane_overlay(Render* r)
{
    GpuRenderer* gpu = render_gpu_visible(r);
    if (!gpu) return;

    Media* own = split_side_a(&r->_pipeline);
    GpuPicture* picture = (own && media_overlay_wanted(own))
                        ? media_overlay_picture(r->_owner_window, gpu, OVERLAY_LOADING_TEXT, true)
                        : NULL;

    gpu_set_overlay(gpu, picture);
    if (picture) gpu_picture_destroy(gpu, picture);
}

/* Everything due since the last pass: the stages the loaders published and the
 * frame each playing item produced. The UI thread's frame boundary calls this;
 * nothing else takes a frame. */
bool render_poll(Render* r)
{
    bool stages = split_poll(&r->_pipeline);
    bool frames = split_harvest_frames(&r->_pipeline);
    layer_menu_sync(window_layer_menu(r->_owner_window));
    return stages || frames;
}

/* Only the published stages: a media finished decoding, or the "Loading..."
 * overlay appeared or went away. A repaint for one of those reasons never takes
 * a frame out of the playback queue. */
bool render_apply_stages(Render* r)
{
    bool stages = split_poll(&r->_pipeline);
    layer_menu_sync(window_layer_menu(r->_owner_window));
    return stages;
}

/* The pane renderer follows the media painting the pane: the key of that media's
 * type decides whether its rect is drawn by the device, and a type set to `none`
 * keeps the CPU composite. With nothing on the pane there is no media type, and the
 * CPU paints it. A window that cannot get a device keeps the CPU composite; nothing
 * else changes. The renderer stays allocated once built, so the ids its textures
 * hold remain valid for as long as the window lives. */
static void ensure_gpu(Render* r)   /* caller holds _gpu_lock */
{
    Config* c = window_config(r->_owner_window);
    Media* item = render_media(r);

    /* A decode that starts on a loader thread shares the pane's device before its
     * media has a kind of its own, so a window that draws any type on the device
     * takes one for the pane as a whole. */
    if (!r->_gpu && (c->gpu_rendering_image     != GPU_RENDER_NONE ||
                     c->gpu_rendering_animation != GPU_RENDER_NONE ||
                     c->gpu_rendering_video     != GPU_RENDER_NONE))
        r->_gpu = gpu_create(r->_owner_window);

    GpuRenderMode mode = item ? config_gpu_rendering(c, media_kind(item), media_is_animated(item))
                              : GPU_RENDER_NONE;

    r->_gpu_active = (mode != GPU_RENDER_NONE) && r->_gpu != NULL;
    if (!r->_gpu_active && r->_gpu) gpu_hide(r->_gpu);
}

/* The pane comes up before a unit is put on the pipeline: a decode that starts on
 * a loader thread shares the device of the pane that is already there, so the
 * renderer has to exist before that thread opens the file. The pane window belongs
 * to the UI thread, which is the one that calls this. */
static void ensure_pane(Render* r)
{
    EnterCriticalSection(&r->_gpu_lock);
    ensure_gpu(r);
    LeaveCriticalSection(&r->_gpu_lock);
}

/* The pane's device, referenced: the reference is taken while _gpu_lock is held,
 * so the pane cannot be put aside between the hand-out and the first use. */
GpuRenderer* render_gpu_hold(Render* render)   // [lock]
{
    app_assert(render != NULL);
    EnterCriticalSection(&render->_gpu_lock);
    GpuRenderer* gpu = render->_gpu;
    if (gpu) gpu_hold_device(gpu);
    LeaveCriticalSection(&render->_gpu_lock);
    return gpu;
}

/* The window's UI thread is the only one that builds or puts the pane aside, and
 * the only one that draws it: nothing can free the renderer while this pointer is
 * in use, so no reference is taken here. */
GpuRenderer* render_gpu_visible(Render* render)
{
    app_assert(render != NULL);
    return (render->_gpu_active && !render->_gpu_aside) ? render->_gpu : NULL;
}

/* The pane is out of the way while the CPU paints beside the media: the composite
 * takes the memory path and the swap chain stays un-presented until it is resumed. */
void render_gpu_suspend(Render* render)
{
    app_assert(render != NULL);
    render->_gpu_aside = true;
    if (render->_gpu) gpu_hide(render->_gpu);
}

void render_gpu_resume(Render* render)
{
    app_assert(render != NULL);
    render->_gpu_aside = false;
}

/* Put the view-order entry `path` on the pipeline: the media objects of its unit
 * decode on their own loader threads, and the sides of the unit it replaces keep
 * painting their panes until the new ones have something to show. Each media
 * object watches the file it decodes from the moment it is created. */
void render_show(Render* r, const char* path)
{
    if (!path || !path[0]) return;

    ensure_pane(r);

    /* A unit that changed is a scene that changed: the new sides are composited
     * straight away, so a navigation needs no other event to reach the screen. */
    bool changed = split_show(&r->_pipeline, path);
    note_window_title(r);
    note_status_text(r);
    if (changed) ui_invalidate(r);
}

/* The unit already on the pipeline, read from the start: the same files, decoded
 * from their first byte again. */
void render_reload(Render* r)
{
    app_assert(r != NULL);
    ensure_pane(r);
    split_reload(&r->_pipeline);
}

/* The layered pictures of the unit on screen composed with the visibility their
 * items carry, on their loader threads. */
void render_recompose(Render* r)
{
    app_assert(r != NULL);
    split_recompose(&r->_pipeline);
}

/* Step along the view-order. A navigation puts a different unit on the pipeline:
 * the sides it leaves behind have their decodes abandoned at their next unit of
 * work and keep painting their panes until the sides that replace them are ready.

 * A unit is stepped over as a whole: landing on the .txt beside the media means
 * the step continues to the entry beyond it. */
static const char* step_unit(Render* r, int delta)
{
    ViewOrder* order = window_view_order(r->_owner_window);
    int start = vo_index(order);
    const char* path = vo_move(order, delta);

    if (path && split_item_in_unit(&r->_pipeline, path)) {
        const char* beyond = vo_move(order, delta);
        if (beyond && !split_item_in_unit(&r->_pipeline, beyond)) return beyond;

        /* Nothing beyond this unit: the cursor goes back where it started. */
        vo_set_index(order, start);
        return NULL;
    }
    return path;
}

/* Step `delta` entries along the view order and put the entry the cursor lands
 * on on the pipeline. NULL when there is nowhere to step. */
const char* render_step(Render* r, int delta)
{
    const char* path = step_unit(r, delta);
    if (path) render_show(r, path);
    return path;
}

void render_go_prev(Render* r) { render_step(r, -1); }
void render_go_next(Render* r) { render_step(r, +1); }

static HBITMAP make_dib(HDC ref_dc, int w, int h, pixel_bgra** out_bits)
{
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h;           /* top-down */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    return CreateDIBSection(ref_dc, &bmi, DIB_RGB_COLORS, (void**)out_bits, NULL, 0);
}

static void destroy_buffer(Render* r)
{
    if (r->_scene_dc)     { gle_warnif(!DeleteDC(r->_scene_dc));         r->_scene_dc     = NULL; }
    if (r->_scene_bitmap) { gle_warnif(!DeleteObject(r->_scene_bitmap)); r->_scene_bitmap = NULL; }
    r->_scene_bits     = NULL;
    r->_viewport_width = r->_viewport_height = 0;
    r->_world_width    = r->_world_height    = 0;
    r->_viewport_x     = r->_viewport_y      = 0;
    r->_scene_pending  = false;
}

static bool create_buffer(Render* r, int w, int h)
{
    if (w <= 0 || h <= 0) return false;

    HWND hwnd = window_handle(r->_owner_window);
    HDC  ref  = app_GetDC(window_app(r->_owner_window), hwnd);
    gle_warnif(!ref);

    r->_viewport_width  = w;
    r->_viewport_height = h;
    r->_world_width     = w + 2 * PAN_MARGIN;
    r->_world_height    = h + 2 * PAN_MARGIN;
    r->_viewport_x      = r->_viewport_y = PAN_MARGIN;

    /* A new buffer holds no composited scene and no painted background. */
    split_reset_buffers(&r->_pipeline);

    r->_scene_bitmap = make_dib(ref, r->_world_width, r->_world_height, &r->_scene_bits);

    /* The compatible DC must be created before the reference DC is released:
     * a DC built from a released handle is invalid and silently breaks GDI
     * text calls (GetTextExtentPoint32W returns 0). */
    r->_scene_dc = CreateCompatibleDC(ref);
    if (r->_scene_bitmap && r->_scene_dc) gle_warnif(SelectObject(r->_scene_dc, r->_scene_bitmap) == HGDI_ERROR);

    app_ReleaseDC(window_app(r->_owner_window), hwnd, ref);

    if (!r->_scene_bits || !r->_scene_dc) {
        util_set_error("could not allocate the %dx%d render buffer", w, h);
        destroy_buffer(r);
        return false;
    }
    return true;
}

/* Font heights are logical pixels scaled by the window's DPI; the font is
 * rebuilt whenever the configured face, size or the DPI changes. */
static HFONT ensure_font(Render* r)
{
    const Config* c = window_config(r->_owner_window);
    int size = dpi_scale(c->font_size, window_dpi(r->_owner_window));
    const char* name = c->font_name ? c->font_name : "Consolas";

    if (r->_text_font && r->_text_font_size == size && r->_text_font_name &&
        strcmp(r->_text_font_name, name) == 0)
        return r->_text_font;

    if (r->_text_font) gle_warnif(!DeleteObject(r->_text_font));

    wchar_t* wide = wide_from_utf8(name);
    r->_text_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                wide ? wide : L"Consolas");
    free(wide);

    if (!r->_text_font)
        r->_text_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, L"Courier New");

    r->_text_font_size = size;
    free(r->_text_font_name);
    r->_text_font_name = heap_strdup(name);
    return r->_text_font;
}

/* The text font every module that draws into the stage uses: config font, DPI
 * scaled. render_set_status_text and the media error view share it. */
HFONT render_text_font(Render* r)
{
    return ensure_font(r);
}

/* Build this pipeline for the window it belongs to: its split reads that window's
 * view order, its buffers come up at the current client size, and the first scene
 * is composited and published before the call returns. false when the buffer cannot
 * be created; the reason is then in util_last_error(). */
bool render_init(Render* r, Window* owner_window)
{
    app_assert(r != NULL);
    app_assert(owner_window != NULL);

    memset(r, 0, sizeof(*r));
    r->_owner_window = owner_window;
    InitializeCriticalSection(&r->_gpu_lock);

    split_init(&r->_pipeline, owner_window);

    int w, h;
    window_get_client_size(owner_window, &w, &h);
    if (!create_buffer(r, w, h)) return false;

    EnterCriticalSection(&r->_gpu_lock);
    ensure_gpu(r);
    LeaveCriticalSection(&r->_gpu_lock);
    ensure_font(r);
    r->_status_text = heap_strdup(NO_MEDIA_MESSAGE);

    render_stage(r);
    render_commit(r);
    render_refine(r);
    return true;
}

void render_fini(Render* r)
{
    app_assert(r != NULL);
    /* The items and the threads that decode them go first: a decode can still
     * hand a picture to the pane, so the renderer outlives them. */
    split_fini(&r->_pipeline);
    EnterCriticalSection(&r->_gpu_lock);
    GpuRenderer* gpu = r->_gpu;
    r->_gpu        = NULL;
    r->_gpu_active = false;
    LeaveCriticalSection(&r->_gpu_lock);
    /* The wait for the held references runs outside the lock: a decode still in
     * flight takes its reference through that lock. */
    if (gpu) gpu_destroy(gpu);
    DeleteCriticalSection(&r->_gpu_lock);
    destroy_buffer(r);

    if (r->_text_font) gle_warnif(!DeleteObject(r->_text_font));
    free(r->_text_font_name);
    free(r->_status_text);

    DBG_memset(r, sizeof(Render));
}

void render_resize(Render* r, int w, int h)
{
    /* A zero-size client area (window minimised) keeps the last usable
     * buffer; there is nothing to composite into. */
    if (w <= 0 || h <= 0) return;
    if (w == r->_viewport_width && h == r->_viewport_height) return;

    destroy_buffer(r);
    /* The new buffers are zero-filled; render_stage() paints them completely
     * on the next redraw. Resizing never composites by itself, so "one resize
     * = exactly one render pass" stays true for the caller. */
    create_buffer(r, w, h);
}

void render_set_status_text(Render* r, const char* utf8)
{
    free(r->_status_text);
    r->_status_text = utf8 ? heap_strdup(utf8) : NULL;
}

void render_stage(Render* r)
{
    if (!r->_scene_bits) return;

    /* Decodes that finished since the last composite become the items on screen
     * here. Only this thread composites, so the stages are taken on the thread
     * that owns the window. A playing item's frames are not taken here: those
     * arrive at the frame boundary in window_loop. */
    render_apply_stages(r);

    /* The pane renderer follows the media now on the pane before anything is
     * composed. */
    EnterCriticalSection(&r->_gpu_lock);
    ensure_gpu(r);
    LeaveCriticalSection(&r->_gpu_lock);

    const Config* c = window_config(r->_owner_window);
    int w = r->_viewport_width, h = r->_viewport_height;

    /* The text is converted before anything is drawn, so a status string that
     * cannot be converted can never produce a half-composed frame. It is still
     * a complete scene without the text: blanking the stage would freeze the
     * window on whatever was visible before. */
    wchar_t* wide = NULL;
    if (r->_status_text && r->_status_text[0]) {
        wide = wide_from_utf8(r->_status_text);
        if (!wide)
            util_set_error("could not decode the status text \"%s\"", r->_status_text);
    }

    /* The pane's own text goes on before anything is composed, so the device
     * presents it with the frame it queues. */
    note_pane_overlay(r);

    /* Control-bar band and display area: clamped to the client area, so a
     * degenerate window (1x1) still renders instead of drawing outside its
     * buffer. */
    BarAreas areas;
    ui_bar_composite_band(window_bar(r->_owner_window), w, h, &areas);

    /* The area beside the band is the media pane: its pixels over the media
     * background, or the display background with the error/placeholder text on
     * top. The pipeline painting it also paints the band. A unit divides the
     * area into the media pane and the description pane. */
    bool media_painted = split_composite(&r->_pipeline, r->_scene_dc, r->_scene_bits,
                                         r->_world_width, r->_world_height,
                                         &r->_viewport_x, &r->_viewport_y, &areas);

    if (!media_painted) {
        /* No pipeline paints the area: it is the display background, with the
         * control-bar band beside it. */
        pixel_bgra* vb = view_bits(r);
        paint_band(vb + (size_t)areas.band.top * (size_t)r->_world_width +
                   (size_t)areas.band.left, r->_world_width,
                   areas.band.right - areas.band.left,
                   areas.band.bottom - areas.band.top, c);
        paint_display_background(vb + (size_t)areas.display.top * (size_t)r->_world_width +
                                 (size_t)areas.display.left, r->_world_width,
                                 areas.display.right - areas.display.left,
                                 areas.display.bottom - areas.display.top, 0, 0, 0, 0, c);
    }

    int area_w = areas.display.right - areas.display.left;
    int area_h = areas.display.bottom - areas.display.top;
    if (!media_painted && wide && area_w > 0 && area_h > 0 && !render_gpu_visible(r)) {
        HDC dc = r->_scene_dc;
        gle_warnif(SelectObject(dc, ensure_font(r)) == HGDI_ERROR);
        gle_warnif(SetTextColor(dc, RGB(color_bgr_getr(c->text_fg),
                                        color_bgr_getg(c->text_fg),
                                        color_bgr_getb(c->text_fg))) == CLR_INVALID);
        gle_warnif(!SetBkMode(dc, TRANSPARENT));

        /* The display area is a hard boundary: when it is smaller than the font
         * the text is clipped to it instead of painting over the band. The
         * buffer is the world DIB, so the area is offset by the viewport. */
        gle_warnif(!SelectClipRgn(dc, NULL));
        gle_warnif(!IntersectClipRect(dc, r->_viewport_x + areas.display.left,
                                      r->_viewport_y + areas.display.top,
                                      r->_viewport_x + areas.display.right,
                                      r->_viewport_y + areas.display.bottom));

        int len = (int)wcslen(wide);
        SIZE sz;
        gle_warnif(!GetTextExtentPoint32W(dc, wide, len, &sz));
        int cx = r->_viewport_x + areas.display.left + (area_w - sz.cx) / 2;
        int cy = r->_viewport_y + areas.display.top + (area_h - sz.cy) / 2;
        if (cx < r->_viewport_x + areas.display.left) cx = r->_viewport_x + areas.display.left;
        if (cy < r->_viewport_y + areas.display.top) cy = r->_viewport_y + areas.display.top;
        gle_warnif(!TextOutW(dc, cx, cy, wide, len));

        gle_warnif(!SelectClipRgn(dc, NULL));
    }
    free(wide);

#ifndef WITHOUT_TESTS
    r->_composite_count++;
#endif // !WITHOUT_TESTS
    r->_scene_pending = true;
}

/* The composed scene reaches the window with a single BitBlt. */
void render_commit(Render* r)
{
    if (!r->_scene_pending || !r->_scene_bits) return;

    HWND hwnd = window_handle(r->_owner_window);
    if (!hwnd) return;

    HDC dc = app_GetDC(window_app(r->_owner_window), hwnd);
    if (dc) {
        gle_warnif(!BitBlt(dc, 0, 0, r->_viewport_width, r->_viewport_height,
                           r->_scene_dc, r->_viewport_x, r->_viewport_y, SRCCOPY));
        app_ReleaseDC(window_app(r->_owner_window), hwnd, dc);
#ifndef WITHOUT_TESTS
        r->_blit_count++;
#endif // !WITHOUT_TESTS
    }
    r->_scene_pending = false;
#ifndef WITHOUT_TESTS
    r->_commit_count++;
#endif // !WITHOUT_TESTS

    /* The media rect the pane owns reaches the screen with the swap chain's
     * own Present. */
    if (r->_gpu_active && r->_gpu) gpu_present(r->_gpu);
}

void render_paint(Render* r, HDC dc)
{
    if (!r->_scene_bits || !dc) return;
    gle_warnif(!BitBlt(dc, 0, 0, r->_viewport_width, r->_viewport_height,
                       r->_scene_dc, r->_viewport_x, r->_viewport_y, SRCCOPY));
#ifndef WITHOUT_TESTS
    r->_blit_count++;
#endif // !WITHOUT_TESTS
}

/* --------------------------------------------------------------------------
 * Progressive refinement of a linear downsample: media_composite() paints the
 * nearest sample and queues the exact averages from the item's MediaRefine, one
 * screen row at a time. A finished pass is published by one render_commit(); an
 * interrupted one is recomposited on the next repaint, reusing cells already
 * sampled. Each row stops if UI input is waiting.
 * -------------------------------------------------------------------------- */

bool render_input_pending(void)
{
    MSG msg;
    if (app_PeekMessageW(mainthread_try_getapp(), &msg, NULL, 0, (UINT)-1,
                     PM_NOREMOVE | PM_QS_INPUT | PM_QS_PAINT |
                     PM_QS_SENDMESSAGE | PM_QS_POSTMESSAGE))
        return true;
    return false;
}

/* Rows a device pass averages between two input checks. The draws are queued,
 * so a band is fenced with gpu_wait before the next check. */
static const int REFINE_DEVICE_BAND = 8;

void render_refine(Render* r)
{
    Media* item = render_media(r);
    if (!item) return;
    MediaRefine* refine = media_refine(item);
    int x0, y0, x1, y1;
    if (!refine || !media_refine_range(refine, &x0, &y0, &x1, &y1)) return;

    if (media_refine_is_device(refine)) {
        /* Each row is averaged on the device, into the pass's own texture: the
         * pane already shows that texture, so a refresh presents it again with
         * the rows that have become exact. A band of rows is issued at a time
         * and fenced with gpu_wait, so the input check below sees the time the
         * band really took instead of the time it took to queue it. */
        GpuRenderer* gpu = render_gpu_visible(r);
        long long sampled = 0;
        int y = y0;
        while (y < y1) {
            if (render_input_pending()) {
#ifndef WITHOUT_TESTS
                r->_refine_abort_count++;
#endif // !WITHOUT_TESTS
                break;
            }
            int stop = y + REFINE_DEVICE_BAND < y1 ? y + REFINE_DEVICE_BAND : y1;
            for (; y < stop; ++y) {
                int cells = media_refine_row_device(refine, y);
                if (cells) {
                    sampled += cells;
#ifndef WITHOUT_TESTS
                    r->_refine_rows_sampled++;
#endif // !WITHOUT_TESTS
                }
                if (render_input_pending())
                    break;
            }
            if (gpu) gpu_wait(gpu);
        }
#ifndef WITHOUT_TESTS
        r->_refine_cells_sampled += sampled;
#endif // !WITHOUT_TESTS

        if (sampled) {
            if (gpu) gpu_refresh(gpu);
#ifndef WITHOUT_TESTS
            r->_commit_count++;
#endif // !WITHOUT_TESTS
        }
        return;
    }

    /* The rows are addresses into the buffer the pass was composited into; a
     * resize can only have made that buffer smaller, so the rows are clipped
     * here and the columns inside media_refine_row. */
    if (y1 > r->_viewport_height) y1 = r->_viewport_height;

    long long sampled = 0;

    for (int y = y0; y < y1; ++y) {
        if (render_input_pending()) {
#ifndef WITHOUT_TESTS
            r->_refine_abort_count++;
#endif // !WITHOUT_TESTS
            return;
        }

        int cells = media_refine_row(refine, y, view_bits(r), r->_world_width, r->_viewport_width);
        if (cells) {
            sampled += cells;
#ifndef WITHOUT_TESTS
            r->_refine_rows_sampled++;
#endif // !WITHOUT_TESTS
        }
    }

#ifndef WITHOUT_TESTS
    r->_refine_cells_sampled += sampled;
#endif // !WITHOUT_TESTS

    /* Every cell of the picture is exact: publish it in one go. */
    if (sampled) {
        r->_scene_pending = true;
        render_commit(r);
    }
}

void ui_invalidate(Render* r)
{
    HWND hwnd = window_handle(r->_owner_window);
    if (!hwnd) return;

    int w, h;
    window_get_client_size(r->_owner_window, &w, &h);
    if (w != r->_viewport_width || h != r->_viewport_height) render_resize(r, w, h);
    render_stage(r);
    render_commit(r);
    render_refine(r);
    layer_menu_sync(window_layer_menu(r->_owner_window));
    ui_bar_repaint(window_bar(r->_owner_window));
}

/* Empty the pipeline: no unit, no backdrop, no pane. The display area shows the
 * placeholder message and so does the window title. */
void render_clear_display(Render* r)
{
    split_clear(&r->_pipeline);
    render_set_status_text(r, NO_MEDIA_MESSAGE);
    note_window_title(r);
}

#ifndef WITHOUT_TESTS
/* Every decode the pipeline holds is at rest. */
bool test_render_wait_idle(Render* r, int timeout_ms)
{
    return test_split_wait_idle(&r->_pipeline, timeout_ms);
}

/* A synchronous display for the self-test suite: the pipeline comes up, its
 * decodes are waited for, and their stages are applied before the call returns. */
bool test_render_load(Render* r, const char* path)
{
    if (!path || !path[0]) return false;

    render_show(r, path);
    test_split_wait_loaded(&r->_pipeline);
    split_harvest_frames(&r->_pipeline);

    Media* pane = render_media(r);
    /* A video has no pixels until its decoder delivers a frame: its playback
     * object is the sign that the item is in place. */
    return pane && (media_has_pixels(pane) || media_is_vector(pane) ||
                    media_kind(pane) == KIND_TEXT || media_video(pane) != NULL);
}

const char* test_render_status_text(Render* r)
{
    app_assert(r != NULL);
    return r->_status_text ? r->_status_text : "";
}

int test_render_composite_count(Render* r) { return (int)r->_composite_count; }
int test_render_commit_count(Render* r)    { return (int)r->_commit_count; }
int test_render_blit_count(Render* r)      { return (int)r->_blit_count; }
bool test_render_pending(Render* r)        { return r->_scene_pending; }
int test_render_refine_rows(Render* r)     { return (int)r->_refine_rows_sampled; }
int test_render_refine_cells(Render* r)    { return (int)r->_refine_cells_sampled; }
int test_render_refine_aborts(Render* r)   { return (int)r->_refine_abort_count; }

void test_render_buffer_size(Render* r, int* w, int* h)
{
    if (w) *w = r->_viewport_width;
    if (h) *h = r->_viewport_height;
}
#endif // !WITHOUT_TESTS
