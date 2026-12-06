#include "definc.h"
//

#include "touchpad_motion.h"

#include "config.h"
#include "render.h"
#include "media.h"
#include "transform.h"
#include "window.h"

#include <math.h>

/* --------------------------------------------------------------------------
   touchpad_motion.c - what two fingers on the pad do to the view.

   Positions arrive in pad units. A finger at the far edge of the pad carries the
   view TOUCHPAD_SCALE side-to-side, scaled by the display DPI, so a coordinate
   becomes

        pixel = coord / pad_dimension * scale * dpi / 96

   Positions and deltas are kept in thousandths of a pixel: a finger moving a
   fraction of a pixel per report accumulates until it crosses a whole pixel, and
   the pan is then applied in whole pixels. The pinch is the ratio of the two
   fingers' distance to the distance in the previous frame, applied as an exact
   factor - no zoom step is involved.

   The view is painted only after the last packet of a burst has been folded in,
   never while another WM_INPUT is still queued. A frame is folded in only while the mouse pointer is
    on this window and nothing is stacked above it.
   -------------------------------------------------------------------------- */

/* Positions and deltas live in thousandths of a screen pixel. */
#define MP_PER_PIXEL 1000LL
/* The pinch factor is a measured ratio, carried as whole millionths. */
#define ZOOM_FACTOR_UNIT 1000000LL

/* A gesture is defined by exactly two fingers, so the frame history is two
   points. Positions are in thousandths of a screen pixel. */
typedef struct PadPoint {
    ULONG id;
    long long x_mp, y_mp;
} PadPoint;

static PadPoint g_prev[2];   /* the pressed contacts of the previous frame */
static int g_prev_count;
static int g_pressed;        /* pressed contacts of the newest frame */

/* Pan not yet applied: the sum of both fingers' deltas, in half-thousandths of
   a pixel. */
static long long g_pan_accum_x, g_pan_accum_y;

/* A view change is not drawn until the pad has no packets left in the queue,
   so a burst of reports is folded into the view and painted once. */
static bool g_repaint_pending;

static PadPoint* prev_find(ULONG id)
{
    for (int i = 0; i < g_prev_count; ++i)
        if (g_prev[i].id == id) return &g_prev[i];
    return NULL;
}

static long long distance_mp(long long x0, long long y0, long long x1, long long y1)
{
    return (long long)llround(hypot((double)(x1 - x0), (double)(y1 - y0)));
}

static void remember_history(const PadPoint frame[2], int count)
{
    g_prev_count = count;
    for (int i = 0; i < count; ++i) g_prev[i] = frame[i];
}

static void forget_pan(void)
{
    g_pan_accum_x = 0;
    g_pan_accum_y = 0;
}

/* Is another pad packet already sitting in the message queue? */
static bool more_pad_packets(void)
{
    MSG msg;
    return PeekMessageW(&msg, NULL, WM_INPUT, WM_INPUT, PM_NOREMOVE) != FALSE;
}

static void flush_repaint(void)
{
    if (!g_repaint_pending) return;
    g_repaint_pending = false;
    ui_invalidate();
}

/* The midpoint of the two fingers, in client-area coordinates. The pad spans
   the monitor the window is on: a finger at the pad's right edge is at the
   monitor's right edge. sum_x/sum_y are the two pad coordinates added. */
static bool finger_midpoint_client(long long sum_x, long long sum_y,
                                   ULONG max_x, ULONG max_y,
                                   int* out_x, int* out_y)
{
    HWND hwnd = window_handle();
    if (!hwnd || max_x == 0 || max_y == 0) return false;

    RECT mon;
    window_monitor_rect(&mon);
    long long mon_w = mon.right - mon.left;
    long long mon_h = mon.bottom - mon.top;
    if (mon_w <= 0 || mon_h <= 0) return false;

    POINT p;
    p.x = (LONG)(mon.left + sum_x * mon_w / (2LL * max_x));
    p.y = (LONG)(mon.top  + sum_y * mon_h / (2LL * max_y));
    if (!ScreenToClient(hwnd, &p)) return false;

    *out_x = (int)p.x;
    *out_y = (int)p.y;
    return true;
}

long long touchpad_coord_millipixels(ULONG coord, ULONG dimension,
                                     double scale, UINT dpi)
{
    if (dimension == 0) return 0;
    double pixels = (double)coord / (double)dimension * scale * (double)dpi / 96.0;
    return (long long)llround(pixels * (double)MP_PER_PIXEL);
}

void touchpad_motion_reset(void)
{
    flush_repaint();
    g_prev_count = 0;
    g_pressed = 0;
    forget_pan();
}

/* Two fingers are on the pad while the newest frame reports exactly two
   pressed contacts. */
bool touchpad_motion_gesture_active(void)
{
    return g_pressed == 2;
}

bool touchpad_motion_apply(size_t count, const TouchPointerValue points[],
                           ULONG max_x, ULONG max_y)
{
    /* Pad reports are registered with RIDEV_INPUTSINK and reach this window
       whatever has the focus, so a frame counts only where a mouse would act:
       while the pointer is on this window and nothing is stacked above it. */
    bool pointer_here = window_pointer_is_over();

    const Config* cfg = config();
    UINT dpi = window_dpi();

    PadPoint frame[2];
    long long sum_x = 0, sum_y = 0;
    int pressed = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!points[i].pressed) continue;
        if (pressed < 2) {
            frame[pressed].id = points[i].id;
            frame[pressed].x_mp = touchpad_coord_millipixels(points[i].x, max_x,
                                                             cfg->touchpad_scale_x, dpi);
            frame[pressed].y_mp = touchpad_coord_millipixels(points[i].y, max_y,
                                                             cfg->touchpad_scale_y, dpi);
            sum_x += points[i].x;
            sum_y += points[i].y;
        }
        ++pressed;
    }

    bool applied = false;
    bool gesture = false;

    if (pressed == 2 && pointer_here) {
        const PadPoint* old0 = prev_find(frame[0].id);
        const PadPoint* old1 = prev_find(frame[1].id);

        if (old0 && old1) {
            gesture = true;
            /* Pan: the average of the two fingers' motion. The sub-pixel
               remainder is kept for the next frame. */
            g_pan_accum_x += (frame[0].x_mp - old0->x_mp) + (frame[1].x_mp - old1->x_mp);
            g_pan_accum_y += (frame[0].y_mp - old0->y_mp) + (frame[1].y_mp - old1->y_mp);

            long long pan_x = g_pan_accum_x / (2 * MP_PER_PIXEL);
            long long pan_y = g_pan_accum_y / (2 * MP_PER_PIXEL);
            g_pan_accum_x -= pan_x * 2 * MP_PER_PIXEL;
            g_pan_accum_y -= pan_y * 2 * MP_PER_PIXEL;

            if (pan_x > INT_MAX) pan_x = INT_MAX;
            if (pan_x < INT_MIN) pan_x = INT_MIN;
            if (pan_y > INT_MAX) pan_y = INT_MAX;
            if (pan_y < INT_MIN) pan_y = INT_MIN;

            if (pan_x || pan_y) {
                transform_pan(media_view(), (int)pan_x, (int)pan_y);
                applied = true;
            }

            /* Zoom: fingers apart zooms in, together zooms out - as a factor. */
            long long old_distance = distance_mp(old0->x_mp, old0->y_mp,
                                                old1->x_mp, old1->y_mp);
            long long new_distance = distance_mp(frame[0].x_mp, frame[0].y_mp,
                                                frame[1].x_mp, frame[1].y_mp);
            if (old_distance > 0 && new_distance > 0) {
                long long factor = (long long)llround((double)new_distance
                                                     / (double)old_distance
                                                     * (double)ZOOM_FACTOR_UNIT);
                if (factor > 0 && factor != ZOOM_FACTOR_UNIT) {
                    int anchor_x, anchor_y;
                    if (finger_midpoint_client(sum_x, sum_y, max_x, max_y,
                                             &anchor_x, &anchor_y))
                        transform_zoom_ratio_about(media_view(), anchor_x, anchor_y,
                                                   factor, ZOOM_FACTOR_UNIT);
                    else
                        transform_zoom_ratio(media_view(), factor, ZOOM_FACTOR_UNIT);
                    applied = true;
                }
            }
        }
    }

    /* The fingers stay tracked while the pointer is away, so the gesture
       resumes with the next frame's delta instead of a jump. */
    g_pressed = pointer_here ? pressed : 0;
    if (!gesture) forget_pan();
    remember_history(frame, pressed < 2 ? pressed : 2);

    /* The view is painted only after the whole burst of packets has been folded
       in; a repaint per packet is far too costly. */
    if (applied) g_repaint_pending = true;
    if (!more_pad_packets()) flush_repaint();

    return applied;
}
