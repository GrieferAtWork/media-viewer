#include "definc.h"
#include "application_windows.h"

#include "pannav.h"

#include "config.h"
#include "media.h"
#include "media_priv.h"
#include "render.h"
#include "split.h"
#include "split_cache.h"
#include "stubs.h"
#include "transform.h"
#include "util.h"
#include "dynlib/dwmapi.h"
#include "window.h"

#include <math.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * A pan that takes the media out of its pane puts the view-order neighbour beside it:
 * the neighbour stands at the distance the pan rails leave between the media and the
 * edge of the display area, and the pan ends on it once the gap between the two is
 * carried past the middle of the display area. doc/pannav.md.
 * -------------------------------------------------------------------------- */

/* Room for one millisecond of the pan's motion per slot. false when the heap
 * refused it. */
static bool speed_ring_reserve(PanNav* nav, int cap)
{
    if (cap <= 0) return false;
    if (nav->_speed_ring && nav->_speed_cap == cap) return true;

    PanStep* ring = malloc(sizeof(PanStep) * (size_t)cap);
    if (!ring) return false;

    free(nav->_speed_ring);
    nav->_speed_ring  = ring;
    nav->_speed_cap   = cap;
    nav->_speed_count = 0;
    nav->_speed_head  = 0;
    return true;
}

static long long rect_area(const RECT* r)
{
    long long w = (long long)r->right - r->left;
    long long h = (long long)r->bottom - r->top;
    return (w > 0 && h > 0) ? w * h : 0;
}

static void rect_intersect(RECT* out, const RECT* a, const RECT* b)
{
    out->left   = a->left   > b->left   ? a->left   : b->left;
    out->top    = a->top    > b->top    ? a->top    : b->top;
    out->right  = a->right  < b->right  ? a->right  : b->right;
    out->bottom = a->bottom < b->bottom ? a->bottom : b->bottom;
    if (out->right  < out->left)  out->right  = out->left;
    if (out->bottom < out->top)   out->bottom = out->top;
}

static void clear_rect(RECT* r) { r->left = r->right = r->top = r->bottom = 0; }

/* The motion of the pan on both axes, in client pixels: every step kept in the
 * speed window weighed by how far back in it it happened. */
static void pan_motion(const PanNav* nav, double* vx, double* vy, double *vt)
{
    *vx = 0.0;
    *vy = 0.0;
    *vt = 0.0;

    const Config* cfg = window_config(nav->_owner_window);
    long long window_ms = cfg->pan_speed_window_ms;
    if (nav->_speed_count <= 0 || window_ms <= 0) return;

    const unsigned long long newest = nav->_speed_ring[nav->_speed_head].tick;

    int at = nav->_speed_head;
    unsigned long long prev_ms = newest;
    for (int i = 0; i < nav->_speed_count; ++i) {
        long long this_ms = nav->_speed_ring[at].tick;
        long long delta_ms = prev_ms - this_ms;
        long long age_ms = (long long)(newest - this_ms);
        if (age_ms >= window_ms) break;
        prev_ms = this_ms;
        double weight = 1.0 - (double)age_ms / (double)window_ms;

        *vt += (double)delta_ms * weight;
        *vx += (double)nav->_speed_ring[at].dx * weight;
        *vy += (double)nav->_speed_ring[at].dy * weight;

        if (--at < 0) at = nav->_speed_cap - 1;
    }
}

/* The weight the pan's horizontal motion carries toward the step onto the
 * neighbour: how far a coast starting at the pan's ending speed would carry the
 * media, normalised to 96 dpi and multiplied by the configured weight. The
 * vertical motion counts toward nothing there. */
static double pan_speed(const PanNav* nav)
{
    double vx, vy, vt;
    pan_motion(nav, &vx, &vy, &vt);

    UINT dpi = window_dpi(nav->_owner_window);
    if (dpi == 0) dpi = 96;

    const Config* cfg = window_config(nav->_owner_window);
    double divisor  = cfg->pan_coast_inertia_divisor;
    double interval = (double)cfg->pan_coast_inertia_ms;

    /* The pan's pixels per millisecond, carried over every inertia interval of a
     * coast until the decay runs out: v * interval * divisor / (divisor - 1). Steps
     * inside one millisecond span no time, so their sums stand for one interval's
     * motion. The screen refresh decides only how finely the coast is sampled. */
    double ms    = vt > 0.0 ? vt : interval;
    double reach = divisor > 1.0 ? interval * divisor / (divisor - 1.0) : interval;

    return vx / ms * reach * 96.0 / (double)dpi * cfg->pan_speed_weight;
}

/* The speed the pan ends with, in the direction it leans: steps of a pan that
 * leaned right (side -1) count as they are, steps of one that leaned left as their
 * opposite. */
static double end_speed(const PanNav* nav)
{
    if (nav->_speed_count <= 0) return 0.0;
    return pan_speed(nav) * (double)(-nav->_side);
}

/* ------------------------------------------------------------- the coasting pan */

/* Milliseconds of one screen refresh: the period the coasting timer runs at. 0
 * when nothing says what the rate is, in which case the timer falls back to 16 ms. */
static UINT refresh_period_ms(Window* win)
{
    unsigned long long num, den;

#ifndef WITHOUT_TESTS
    /* A self-test run has no monitor behind its stand-in windows: it names the
     * rate the coast has to follow. */
    if (stubs_active() && window_app(win)->refresh_rate_hz) {
        num = window_app(win)->refresh_rate_hz;
        den = 1;
    } else
#endif
    {
        const LibDwm* dwm = dwm_require();
        if (!dwm) return 0;

        DWM_TIMING_INFO timing;
        timing.cbSize = sizeof timing;
        if (FAILED(dwm->GetCompositionTimingInfo(NULL, &timing))) return 0;

        num = timing.rateRefresh.uiNumerator;
        den = timing.rateRefresh.uiDenominator;
    }

    if (num == 0 || den == 0) return 0;

    unsigned long long ms = 1000ULL * den / num;
    if (ms < USER_TIMER_MINIMUM) ms = USER_TIMER_MINIMUM;
    return (UINT)ms;
}

/* The coasting timer's id is the PanNav pointer itself: the callback has no other
 * way to reach the state it belongs to. */
static void CALLBACK coast_timer_proc(HWND hwnd, UINT msg, UINT_PTR id, DWORD dw_time)
{
    (void)hwnd; (void)msg; (void)dw_time;
    pannav_coast_tick((PanNav*)id, app_GetTickCount64(mainthread_try_getapp()));
}

/* Both axes at a pixel or less per tick: the coast has nothing left to carry. */
static bool coast_spent(double vx, double vy)
{
    return fabs(vx) <= 1.0 && fabs(vy) <= 1.0;
}

/* Arm the timer that carries the media on with the speed the pan ended with. */
static void start_coast(PanNav* nav, PanDevice device)
{
    const Config* cfg = window_config(nav->_owner_window);
    if (!pannav_coast_enabled(cfg, device)) return;
    if (cfg->pan_coast_inertia_divisor <= 1.0) return;   /* nothing decays: it would never end */

    double vx, vy, vt;
    pan_motion(nav, &vx, &vy, &vt);

    UINT period = refresh_period_ms(nav->_owner_window);
    if (period == 0) period = 16;

    /* The x/y sums add up over the `vt` milliseconds those steps spanned: the speed
     * is pixels per millisecond, carried one tick at a time. Steps taken in the same
     * millisecond span no time at all, so their motion covers one inertia interval. */
    double ms = vt > 0.0 ? vt : (double)cfg->pan_coast_inertia_ms;
    vx *= (double)period / ms;
    vy *= (double)period / ms;

    vx /= cfg->pan_coast_inertia_divisor;
    vy /= cfg->pan_coast_inertia_divisor;
    if (coast_spent(vx, vy)) return;

    Render* render = window_render(nav->_owner_window);
    Media* item = render_media(render);
    if (!item) return;

    nav->_coasting        = true;
    nav->_coast_media     = item;
    nav->_coast_vx        = vx;
    nav->_coast_vy        = vy;
    nav->_coast_period_ms = period;
    nav->_coast_last_tick = app_GetTickCount64(window_app(nav->_owner_window));
    transform_pan_get(media_view(item), &nav->_coast_pan_x, &nav->_coast_pan_y);

    /* A self-test run has no system timers behind its windows: there the coast is
     * ticked by the test itself. */
    if (!stubs_active()) {
        if (SetTimer(window_handle(nav->_owner_window), (UINT_PTR)nav, period, coast_timer_proc))
            nav->_coast_timer = (UINT_PTR)nav;
    }
}

void pannav_stop_coast(PanNav* nav)
{
    app_assert(nav != NULL);
    if (!nav->_coasting) return;

    if (nav->_coast_timer) {
        gle_warnif(!KillTimer(window_handle(nav->_owner_window), nav->_coast_timer));
        nav->_coast_timer = 0;
    }

    nav->_coasting        = false;
    nav->_coast_media     = NULL;
    nav->_coast_vx        = 0.0;
    nav->_coast_vy        = 0.0;
    nav->_coast_period_ms = 0;
    nav->_coast_last_tick = 0;
    nav->_coast_pan_x     = 0;
    nav->_coast_pan_y     = 0;
}

bool pannav_coast_tick(PanNav* nav, unsigned long long now)
{
    app_assert(nav != NULL);
    if (!nav->_coasting) return false;

    Render* render = window_render(nav->_owner_window);
    Media* item = render_media(render);
    if (!item || item != nav->_coast_media) { pannav_stop_coast(nav); return false; }

    Transform* view = media_view(item);

    /* Both axes at a pixel or less per tick is no motion at all: the coast is over. */
    if (coast_spent(nav->_coast_vx, nav->_coast_vy)) { pannav_stop_coast(nav); return false; }

    /* The velocity is measured per tick, so a tick that came late carries as much
     * motion as the time that passed in front of it. */
    unsigned long long elapsed = now > nav->_coast_last_tick ? now - nav->_coast_last_tick : 0;
    double scale = (double)elapsed / (double)nav->_coast_period_ms;

    long long dx = (long long)llround(nav->_coast_vx * scale);
    long long dy = (long long)llround(nav->_coast_vy * scale);
    if (dx > INT_MAX) dx = INT_MAX;
    if (dx < INT_MIN) dx = INT_MIN;
    if (dy > INT_MAX) dy = INT_MAX;
    if (dy < INT_MIN) dy = INT_MIN;

    nav->_coast_pan_x += dx;
    nav->_coast_pan_y += dy;
    nav->_coast_last_tick = now;

    if (dx || dy) transform_pan(view, (int)dx, (int)dy, false);

    /* A pan the rails refused, or one somebody else moved, takes that axis out of
     * the coast; the other axis carries on. */
    long long pan_x, pan_y;
    transform_pan_get(view, &pan_x, &pan_y);
    if (pan_x != nav->_coast_pan_x) nav->_coast_vx = 0.0;
    if (pan_y != nav->_coast_pan_y) nav->_coast_vy = 0.0;

    if (coast_spent(nav->_coast_vx, nav->_coast_vy)) { pannav_stop_coast(nav); return false; }

    /* The decay runs on elapsed time, not on ticks: a tick that came late decays as
     * much as the intervals that passed in front of it. */
    const Config* cfg = window_config(nav->_owner_window);
    double decay = pow(cfg->pan_coast_inertia_divisor,
                       (double)elapsed / (double)cfg->pan_coast_inertia_ms);
    nav->_coast_vx /= decay;
    nav->_coast_vy /= decay;

    ui_invalidate(render);
    return true;
}

/* A preview borrowed from a preload slot lives as long as the pipeline keeps that
 * slot: a pass that emptied it, or handed the entry to the unit on screen, leaves
 * the pointer on an object that is no longer shown. An owned one is released only
 * by this object. */
static bool preview_alive(const PanNav* nav, const MediaSplit* split)
{
    if (!nav->_preview) return false;
    if (nav->_preview_owned) return true;
    return split_cache_find(split, nav->_preview_path) == nav->_preview;
}

/* The pan stops holding the preview object: its pointer and path go with it. */
static void forget_preview(PanNav* nav)
{
    nav->_preview = NULL;
    nav->_preview_owned = false;
    free(nav->_preview_path);
    nav->_preview_path = NULL;
}

/* Let go of the preview object: an object borrowed from a cache stays in its slot,
 * one this state made goes to a cache slot when one is free and is destroyed when
 * none is. */
static void release_preview(PanNav* nav)
{
    if (nav->_preview) {
        if (nav->_preview_owned) {
            if (!nav->_preview_path ||
                !split_cache_put(render_split(window_render(nav->_owner_window)),
                                 nav->_preview_path, nav->_preview))
                media_destroy(nav->_preview);
        }
        forget_preview(nav);
    }

}

/* The preview object and everything measured against it are gone. */
static void drop_preview(PanNav* nav)
{
    release_preview(nav);
    nav->_side = 0;
    clear_rect(&nav->_rect);
    clear_rect(&nav->_shown);
    clear_rect(&nav->_gap);
    nav->_shown_area = 0;
    nav->_crossing = 0.0;
}

bool pannav_enabled(const Config* cfg, PanDevice device)
{
    app_assert(cfg != NULL);

    switch (device) {
        case PAN_DEVICE_TOUCHSCREEN: return cfg->pan_navigate_touchscreen;
        case PAN_DEVICE_MOUSE:       return cfg->pan_navigate_mouse;
        case PAN_DEVICE_TOUCHPAD:    return cfg->pan_navigate_touchpad;
    }
    return false;
}

bool pannav_coast_enabled(const Config* cfg, PanDevice device)
{
    app_assert(cfg != NULL);

    switch (device) {
        case PAN_DEVICE_TOUCHSCREEN: return cfg->pan_coast_touchscreen;
        case PAN_DEVICE_MOUSE:       return cfg->pan_coast_mouse;
        case PAN_DEVICE_TOUCHPAD:    return cfg->pan_coast_touchpad;
    }
    return false;
}

void pannav_init(PanNav* nav, Window* owner_window)
{
    app_assert(nav != NULL);
    app_assert(owner_window != NULL);

    memset(nav, 0, sizeof *nav);
    nav->_owner_window = owner_window;
}

void pannav_fini(PanNav* nav)
{
    app_assert(nav != NULL);
    pannav_stop_coast(nav);
    drop_preview(nav);
    free(nav->_speed_ring);
    DBG_memset(nav, sizeof(PanNav));
}

bool pannav_rails_lifted(const PanNav* nav)
{
    app_assert(nav != NULL);
    return nav->_active && nav->_navigate;
}

void pannav_note_pan(PanNav* nav, PanDevice device)
{
    app_assert(nav != NULL);

    const Config* cfg = window_config(nav->_owner_window);
    bool navigate = pannav_enabled(cfg, device);
    if (!navigate && !pannav_coast_enabled(cfg, device)) return;
    if (nav->_active) return;

    Render* render = window_render(nav->_owner_window);
    Media* item = render_media(render);
    if (!item) return;

    nav->_active   = true;
    nav->_navigate = navigate;
    nav->_device   = device;
    nav->_side     = 0;
    nav->_speed_count = 0;
    nav->_speed_head  = 0;
    speed_ring_reserve(nav, cfg->pan_speed_window_ms);
}

void pannav_note_pan_delta(PanNav* nav, long long dx, long long dy)
{
    app_assert(nav != NULL);

    if (!nav->_active) return;

    /* One slot per millisecond of the window the config asks for. */
    if (!speed_ring_reserve(nav, window_config(nav->_owner_window)->pan_speed_window_ms)) return;

    unsigned long long now = app_GetTickCount64(window_app(nav->_owner_window));

    /* Steps of the same millisecond are one step: a step that moved nothing still
     * marks the moment the pan last held still. */
    if (nav->_speed_count > 0 && nav->_speed_ring[nav->_speed_head].tick == now) {
        nav->_speed_ring[nav->_speed_head].dx += dx;
        nav->_speed_ring[nav->_speed_head].dy += dy;
        return;
    }

    nav->_speed_head = (nav->_speed_head + 1) % nav->_speed_cap;
    nav->_speed_ring[nav->_speed_head].dx   = dx;
    nav->_speed_ring[nav->_speed_head].dy   = dy;
    nav->_speed_ring[nav->_speed_head].tick = now;
    if (nav->_speed_count < nav->_speed_cap) ++nav->_speed_count;
}

void pannav_end_pan(PanNav* nav, PanDevice device)
{
    app_assert(nav != NULL);

    if (!nav->_active) return;

    nav->_active = false;

    Render* render = window_render(nav->_owner_window);
    MediaSplit* split = render_split(render);
    Media* item = render_media(render);
    bool snapped = item ? transform_pan_clamp(media_view(item)) : false;
    bool preview_painted = nav->_shown_area > 0;

    if (!preview_alive(nav, split)) forget_preview(nav);

    /* The pan steps onto the neighbour when the position it ended at, counted
     * together with the speed it ended with in the direction it leaned, carries the
     * gap's centre past the middle of the display area. */
    if (nav->_preview && nav->_preview_path &&
        nav->_crossing + end_speed(nav) > 0.0 && nav->_shown_area > 0) {
        int side = nav->_side;

        /* An object the pan created joins the pipeline before the cursor moves, so
         * the navigation takes it over instead of decoding the entry again. One the
         * cache already holds is there already. */
        if (nav->_preview_owned) split_cache_stage(split, nav->_preview_path, nav->_preview);
        forget_preview(nav);

        if (side < 0) render_go_prev(render);
        else          render_go_next(render);
    } else {
        drop_preview(nav);

        /* Nothing else repaints a pan that stepped nowhere: the media's snap back
         * and the preview that goes with it need a fresh composite. */
        if (snapped || preview_painted) ui_invalidate(render);

        /* The pan ended short of the neighbour: the speed it ended with carries the
         * media on for a while. */
        start_coast(nav, device);
    }
}

bool pannav_preview(PanNav* nav, const BarAreas* areas, const PaneRect* pane,
                    const PaneRect* text)
{
    app_assert(nav != NULL);
    app_assert(areas != NULL);
    app_assert(pane != NULL);

    clear_rect(&nav->_rect);
    clear_rect(&nav->_shown);
    clear_rect(&nav->_gap);
    nav->_shown_area = 0;
    nav->_crossing = 0.0;

    if (!nav->_active || !nav->_navigate) return false;

    Render* render = window_render(nav->_owner_window);
    MediaSplit* split = render_split(render);
    Media* current = render_media(render);

    if (!current || pane->w <= 0 || pane->h <= 0) { drop_preview(nav); return false; }

    Transform* view = media_view(current);
    transform_note_area(view, pane->w, pane->h, pannav_rails_lifted(nav));

    MediaRect media;
    transform_rect(view, &media);

    int media_x0 = pane->x + media.x0, media_x1 = pane->x + media.x1;
    int media_y0 = pane->y + media.y0, media_y1 = pane->y + media.y1;

    /* A unit of nothing but text fills its pane: that is the area "1" takes. */
    if (media_kind(current) == KIND_TEXT && !media_has_pixels(current)) {
        media_x0 = pane->x; media_y0 = pane->y;
        media_x1 = pane->x + pane->w; media_y1 = pane->y + pane->h;
    }

    RECT display = { areas->display.left, areas->display.top,
                     areas->display.right, areas->display.bottom };
    RECT media_rect = { media_x0, media_y0, media_x1, media_y1 };

    /* The pan leans to the side the media moved away from its centre toward. */
    long long centred_x0 = (long long)pane->w / 2 - (long long)media.dw / 2;
    int side = 0;
    if ((long long)media.x0 > centred_x0) side = -1;
    else if ((long long)media.x0 < centred_x0) side = +1;

    if (side == 0) { drop_preview(nav); return false; }

    /* A media narrower than its pane leaves display background beside it: the
     * neighbour stands where the media's edge would touch the pane's edge were the
     * rails still holding it centred (`never`) or at the far edge (`bounded`). */
    int gap = 0;
    if (media.dw < pane->w) {
        gap = pane->w - media.dw;
        if (window_config(nav->_owner_window)->pan_edges_mode == PAN_EDGES_NEVER) gap /= 2;
    }

    /* The strip of background between the media and the place the neighbour would
     * stand, and the space past it up to the display edge: neither needs the
     * neighbour itself. Where nothing of it is left, the neighbour has nowhere to
     * show and is not loaded at all. */
    long long lo = (side < 0) ? (long long)media_x0 - gap : media_x1;
    long long hi = (side < 0) ? media_x0 : (long long)media_x1 + gap;
    if (lo < display.left)  lo = display.left;
    if (lo > display.right) lo = display.right;
    if (hi < lo)            hi = lo;
    if (hi > display.right) hi = display.right;

    /* The neighbour fills the space on its side of the gap: the rows of its pane, up
     * to the display edge. */
    RECT room = { (side < 0) ? display.left : media_x1 + gap, pane->y,
                  (side < 0) ? media_x0 - gap : display.right, pane->y + pane->h };
    rect_intersect(&room, &room, &display);
    long long room_area = rect_area(&room);
    if (text && text->w > 0 && text->h > 0) {
        RECT text_rect = { text->x, text->y, text->x + text->w, text->y + text->h };
        RECT covered;
        rect_intersect(&covered, &room, &text_rect);
        room_area -= rect_area(&covered);
    }
    if (room_area <= 0) { drop_preview(nav); return false; }

    const char* path = split_cache_neighbour(split, side);
    if (!path) { drop_preview(nav); return false; }

    if (!nav->_preview || !nav->_preview_path || strcmp(nav->_preview_path, path) != 0 ||
        !preview_alive(nav, split)) {
        drop_preview(nav);

        Media* pm = split_cache_find(split, path);
        nav->_preview = pm ? pm : media_create(nav->_owner_window, path, false, NULL);
        if (!nav->_preview) return false;
        nav->_preview_owned = (pm == NULL);
        nav->_preview_path = heap_strdup(path);
    }

    RECT gap_rect = { (int)lo, display.top, (int)hi, display.bottom };
    nav->_gap = gap_rect;

    /* Twice the centres, to keep them whole numbers: half of the difference is how
     * far the gap's centre is past the middle of the display area, on the neighbour's
     * side of it. */
    long long gap_centre  = (long long)nav->_gap.left + nav->_gap.right;
    long long display_mid = (long long)display.left + display.right;
    nav->_crossing = (side < 0) ? (double)(gap_centre - display_mid) / 2.0
                                : (double)(display_mid - gap_centre) / 2.0;

    Media* preview = nav->_preview;
    nav->_side = side;

    /* A preview is neither a side of the unit on screen nor a cache slot, so
     * nobody else takes the stages its decode publishes: the pan applies them
     * before it stands the neighbour. */
    while (media_poll(preview)) { }

    /* The neighbour stands at the zoom its kind starts with. A decode with no size
     * of its own yet stands for the whole area. */
    Transform* pv = media_view(preview);
    int nw = 0, nh = 0;
    media_natural_size(preview, &nw, &nh);
    if (nw <= 0 || nh <= 0) { nw = pane->w; nh = pane->h; }
    transform_note_media(pv, nw, nh, DISPLAY_LIMIT, false);
    transform_note_area(pv, pane->w, pane->h, false);
    transform_reset(pv, config_default_zoom(window_config(nav->_owner_window),
                                            media_kind(preview),
                                            media_is_animated(preview)));

    MediaRect pv_view;
    transform_rect(pv, &pv_view);

    /* The neighbour stands on the media's side of the unit: the description pane of
     * a pair is never panned or replaced. */
    nav->_rect.left   = (side < 0) ? media_x0 - gap - pv_view.dw : media_x1 + gap;
    nav->_rect.right  = nav->_rect.left + pv_view.dw;
    nav->_rect.top    = pane->y + pv_view.y0;
    nav->_rect.bottom = nav->_rect.top + pv_view.dh;

    rect_intersect(&nav->_shown, &nav->_rect, &display);

    /* Whatever the media or the unit's description pane covers is not part of the
     * preview that shows; the two never meet each other. */
    RECT hidden;
    rect_intersect(&hidden, &nav->_shown, &media_rect);
    nav->_shown_area = rect_area(&nav->_shown) - rect_area(&hidden);

    if (text && text->w > 0 && text->h > 0) {
        RECT text_rect = { text->x, text->y, text->x + text->w, text->y + text->h };
        rect_intersect(&hidden, &nav->_shown, &text_rect);
        nav->_shown_area -= rect_area(&hidden);
    }

    return nav->_shown_area > 0;
}

bool pannav_shown_rect(const PanNav* nav, RECT* out)
{
    app_assert(nav != NULL);
    app_assert(out != NULL);
    if (!nav->_preview || nav->_shown_area <= 0) return false;
    *out = nav->_shown;
    return true;
}

/* The name of a neighbour whose picture is not there yet, in the middle of the
 * strip it stands on. */
static void paint_name_plane(HDC dc, Render* render, const RECT* strip,
                             const char* path, const Config* cfg)
{
    const char* name = path_basename(path);
    if (!name || !dc) return;

    wchar_t* wide = wide_from_utf8(name);
    if (!wide) return;

    HFONT old = SelectObject(dc, render_text_font(render));
    gle_warnif(old == HGDI_ERROR);
    gle_warnif(SetTextColor(dc, RGB(color_bgr_getr(cfg->text_fg),
                                    color_bgr_getg(cfg->text_fg),
                                    color_bgr_getb(cfg->text_fg))) == CLR_INVALID);
    gle_warnif(!SetBkMode(dc, TRANSPARENT));
    gle_warnif(!SelectClipRgn(dc, NULL));
    gle_warnif(!IntersectClipRect(dc, strip->left, strip->top, strip->right, strip->bottom));

    SIZE sz;
    gle_warnif(!GetTextExtentPoint32W(dc, wide, (int)wcslen(wide), &sz));

    int x = strip->left + ((strip->right - strip->left) - sz.cx) / 2;
    int y = strip->top  + ((strip->bottom - strip->top) - sz.cy) / 2;
    if (x < strip->left) x = strip->left;
    if (y < strip->top)  y = strip->top;
    gle_warnif(!TextOutW(dc, x, y, wide, (int)wcslen(wide)));

    gle_warnif(!SelectClipRgn(dc, NULL));
    if (old && old != HGDI_ERROR) gle_warnif(SelectObject(dc, old) == HGDI_ERROR);
    free(wide);
}

bool pannav_place_preview(const PanNav* nav, const BarAreas* areas)
{
    app_assert(nav != NULL);
    app_assert(areas != NULL);
    if (!nav->_preview || nav->_shown_area <= 0) return false;

    /* A text pane keeps the display area's size: its wrap comes from its width, so a
     * pane fitted to the strip is re-laid out on every pass. It stands with the edge
     * facing the media at the edge of the strip and hangs past the display area on
     * the far side. */
    PaneRect place;
    place.w = areas->display.right - areas->display.left;
    place.h = areas->display.bottom - areas->display.top;
    place.y = areas->display.top;
    place.x = (nav->_side < 0) ? nav->_shown.right - place.w : nav->_shown.left;

    return media_preview_place(nav->_preview, &place);
}

/* The name of a neighbour whose picture is not there yet, as ink the device can
 * letter over the strip it stands on. NULL when the device refuses it. */
static GpuPicture* name_picture(Window* window, GpuRenderer* gpu, const char* path)
{
    const char* name = path_basename(path);
    if (!name) return NULL;

    wchar_t* wide = wide_from_utf8(name);
    if (!wide) return NULL;

    GpuPicture* picture = media_overlay_picture(window, gpu, wide, false);
    free(wide);
    return picture;
}

/* The full preview rect and the part of it that shows. Both render paths use this
 * pair: the CPU paints the clipped view, the device samples the same grid cells. */
static bool preview_rects(const PanNav* nav, RECT* view, RECT* clip)
{
    app_assert(nav != NULL);
    app_assert(view != NULL);
    app_assert(clip != NULL);

    if (!nav->_preview || nav->_shown_area <= 0) return false;

    *view = nav->_rect;
    *clip = nav->_shown;
    return true;
}

bool pannav_gpu_preview(const PanNav* nav, GpuRenderer* gpu, GpuPreview* out)
{
    app_assert(nav != NULL);
    app_assert(gpu != NULL);
    app_assert(out != NULL);

    memset(out, 0, sizeof *out);

    RECT view, clip;
    if (!preview_rects(nav, &view, &clip)) return false;

    out->x0     = clip.left;
    out->y0     = clip.top;
    out->x1     = clip.right;
    out->y1     = clip.bottom;
    out->cell_x = clip.left - view.left;
    out->cell_y = clip.top  - view.top;
    out->grid_w = view.right - view.left;
    out->grid_h = view.bottom - view.top;

    out->picture = media_preview_picture(nav->_preview, gpu);
    if (!out->picture) {
        out->name = name_picture(nav->_owner_window, gpu, nav->_preview_path);
        if (!out->name) return false;
    }

    out->present = true;
    return true;
}

void pannav_paint(const PanNav* nav, HDC dc, pixel_bgra* dst, int world_w,
                  int view_x, int view_y, const PaneRect* pane, const BarAreas* areas)
{
    app_assert(nav != NULL);
    app_assert(dst != NULL);
    app_assert(pane != NULL);
    app_assert(areas != NULL);

    RECT view, clip;
    if (!preview_rects(nav, &view, &clip)) return;

    Render* render = window_render(nav->_owner_window);
    const Config* cfg = window_config(nav->_owner_window);
    pixel_bgra* vb = dst + (size_t)view_y * (size_t)world_w + (size_t)view_x;

    if (!media_paint_preview(nav->_preview, vb, world_w, &view, &clip, cfg)) {
        RECT world = { clip.left + view_x, clip.top + view_y,
                       clip.right + view_x, clip.bottom + view_y };
        paint_name_plane(dc, render, &world, nav->_preview_path, cfg);
    }
}

#ifndef WITHOUT_TESTS
bool test_pannav_active(const PanNav* nav)
{
    app_assert(nav != NULL);
    return nav->_active;
}

bool test_pannav_coasting(const PanNav* nav)
{
    app_assert(nav != NULL);
    return nav->_coasting;
}

int test_pannav_side(const PanNav* nav)
{
    app_assert(nav != NULL);
    return nav->_preview ? nav->_side : 0;
}

const char* test_pannav_preview_path(const PanNav* nav)
{
    app_assert(nav != NULL);
    return nav->_preview ? nav->_preview_path : NULL;
}

Media* test_pannav_preview_media(const PanNav* nav)
{
    app_assert(nav != NULL);
    return nav->_preview;
}

bool test_pannav_rects(const PanNav* nav, RECT* rect, RECT* shown, RECT* gap,
                       long long* shown_area, bool* crossed)
{
    app_assert(nav != NULL);
    if (!nav->_preview) return false;
    if (rect)       *rect       = nav->_rect;
    if (shown)      *shown      = nav->_shown;
    if (gap)        *gap        = nav->_gap;
    if (shown_area) *shown_area = nav->_shown_area;
    if (crossed)    *crossed    = nav->_crossing > 0.0;
    return true;
}
#endif // !WITHOUT_TESTS
