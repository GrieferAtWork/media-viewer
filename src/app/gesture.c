#include "definc.h"
#include "application_windows.h"

#include "gesture.h"

#include "config.h"
#include "media.h"
#include "pannav.h"
#include "render.h"
#include "transform.h"
#include "window.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * Two fingers on one window: their average motion pans the view, the change of
 * their distance zooms it about the point the caller names. A frame whose motion
 * was folded in marks the view dirty; the repaint happens once the message queue
 * holds no further packet of pointer input. doc/touchpad.md, doc/touchscreen.md.
 * -------------------------------------------------------------------------- */

/* The pinch factor is a measured ratio, carried as whole millionths. */
#define ZOOM_FACTOR_UNIT 1000000LL

static const GestureContact* history_find(const Gesture* g, ULONG id)
{
    for (int i = 0; i < g->_history_count; ++i)
        if (g->_history[i].id == id) return &g->_history[i];
    return NULL;
}

static long long distance_mp(long long x0, long long y0, long long x1, long long y1)
{
    return (long long)llround(hypot((double)(x1 - x0), (double)(y1 - y0)));
}

static void remember_history(Gesture* g, const GestureContact contacts[], int count)
{
    g->_history_count = count < 2 ? count : 2;
    for (int i = 0; i < g->_history_count; ++i) g->_history[i] = contacts[i];
}

static void forget_pan(Gesture* g)
{
    g->_pan_accum_x = 0;
    g->_pan_accum_y = 0;
}

/* Room for one millisecond of the pan's motion per slot. false when the heap
 * refused it. */
static bool speed_ring_reserve(Gesture* g, int cap)
{
    if (cap <= 0) return false;
    if (g->_speed_ring && g->_speed_cap == cap) return true;

    PanStep* ring = malloc(sizeof(PanStep) * (size_t)cap);
    if (!ring) return false;

    free(g->_speed_ring);
    g->_speed_ring  = ring;
    g->_speed_cap   = cap;
    g->_speed_count = 0;
    g->_speed_head  = 0;
    return true;
}

/* Is this device's pan one PanNav keeps track of: either of its gates open? */
static bool pan_is_tracked(const Gesture* g)
{
    const Config* cfg = window_config(g->_owner_window);
    return pannav_pan_tracked(cfg, g->_device);
}

/* One step of the held pan, recorded at the moment it happened. */
static void note_pan_delta(Gesture* g, long long dx, long long dy)
{
    if (!pan_is_tracked(g)) return;
    if (!speed_ring_reserve(g, window_config(g->_owner_window)->pan_speed_window_ms)) return;

    unsigned long long now = app_GetTickCount64(window_app(g->_owner_window));

    /* Steps of the same millisecond are one step: a step that moved nothing still
     * marks the moment the pan last held still. */
    if (g->_speed_count > 0 && g->_speed_ring[g->_speed_head].tick == now) {
        g->_speed_ring[g->_speed_head].dx += dx;
        g->_speed_ring[g->_speed_head].dy += dy;
        return;
    }

    g->_speed_head = (g->_speed_head + 1) % g->_speed_cap;
    g->_speed_ring[g->_speed_head].dx   = dx;
    g->_speed_ring[g->_speed_head].dy   = dy;
    g->_speed_ring[g->_speed_head].tick = now;
    if (g->_speed_count < g->_speed_cap) ++g->_speed_count;
}

/* The motion of this device's pan on both axes: every step inside the speed window
 * weighed by how far back in it it happened. */
static void pan_motion(const Gesture* g, PanMotion* out)
{
    out->sum_x   = 0.0;
    out->sum_y   = 0.0;
    out->span_ms = 0.0;

    const Config* cfg = window_config(g->_owner_window);
    long long window_ms = cfg->pan_speed_window_ms;
    if (g->_speed_count <= 0 || window_ms <= 0) return;

    const unsigned long long newest = g->_speed_ring[g->_speed_head].tick;

    int at = g->_speed_head;
    unsigned long long prev_ms = newest;
    for (int i = 0; i < g->_speed_count; ++i) {
        long long this_ms = g->_speed_ring[at].tick;
        long long delta_ms = prev_ms - this_ms;
        long long age_ms = (long long)(newest - this_ms);
        if (age_ms >= window_ms) break;
        prev_ms = this_ms;
        double weight = 1.0 - (double)age_ms / (double)window_ms;

        out->span_ms += (double)delta_ms * weight;
        out->sum_x   += (double)g->_speed_ring[at].dx * weight;
        out->sum_y   += (double)g->_speed_ring[at].dy * weight;

        if (--at < 0) at = g->_speed_cap - 1;
    }
}

/* The motion the contacts of the frame that ends a pan still make: the average of
 * the x and y each of them travelled since the previous frame, in whole client
 * pixels - the pan the frame would have made had the device still held it. */
static void end_pan_delta(const Gesture* g, const GestureContact contacts[], int count,
                          int* dx, int* dy)
{
    long long sum_x = 0, sum_y = 0;
    int known = 0;
    for (int i = 0; i < count && i < 2; ++i) {
        const GestureContact* old = history_find(g, contacts[i].id);
        if (!old) continue;
        sum_x += contacts[i].x_mp - old->x_mp;
        sum_y += contacts[i].y_mp - old->y_mp;
        ++known;
    }
    if (!known) { *dx = 0; *dy = 0; return; }

    *dx = (int)llround((double)sum_x / (double)(known * MP_PER_PIXEL));
    *dy = (int)llround((double)sum_y / (double)(known * MP_PER_PIXEL));
}

/* Is another packet of pointer input still owed to this gesture? */
static bool more_pointer_packets(const Gesture* g)
{
#ifndef WITHOUT_TESTS
    /* Pointer messages come from the system, so a test run can never leave one in
     * a window's queue: the packets a burst still owes are named on the gesture. */
    if (g->_queued_packets > 0) return true;
#endif // !WITHOUT_TESTS
    (void)g;

    MSG msg;
    if (app_PeekMessageW(window_app(g->_owner_window), &msg, NULL, WM_INPUT, WM_INPUT, PM_NOREMOVE))
        return true;
    return app_PeekMessageW(window_app(g->_owner_window), &msg, NULL, WM_POINTERUPDATE, WM_POINTERUP, PM_NOREMOVE) != FALSE;
}

static void flush_repaint(Gesture* g)
{
    if (!g->_repaint_pending) return;
    g->_repaint_pending = false;
    ui_invalidate(window_render(g->_owner_window));
}

static Transform* gesture_view(const Gesture* g)
{
    Media* item = render_media(window_render(g->_owner_window));
    return item ? media_view(item) : NULL;
}

void gesture_init(Gesture* g, Window* owner_window, PanDevice device)
{
    app_assert(g != NULL);
    app_assert(owner_window != NULL);

    memset(g, 0, sizeof *g);
    g->_owner_window = owner_window;
    g->_device = device;
}

void gesture_fini(Gesture* g)
{
    app_assert(g != NULL);
    free(g->_speed_ring);
    DBG_memset(g, sizeof(Gesture));
}

void gesture_reset(Gesture* g)
{
    app_assert(g != NULL);
    flush_repaint(g);
    g->_history_count = 0;
    g->_pressed = 0;
    g->_speed_count = 0;
    g->_speed_head  = 0;
    forget_pan(g);
#ifndef WITHOUT_TESTS
    g->_queued_packets = 0;
#endif // !WITHOUT_TESTS
}

bool gesture_active(const Gesture* g)
{
    return g->_pressed == 2;
}

/* The finger count a device folds into the view: a pad acts on exactly two
 * fingers, a screen and a mouse drag on one or two. */
static bool folds_fingers(const Gesture* g, int count)
{
    if (count <= 0) return false;
    return g->_device == PAN_DEVICE_TOUCHPAD ? count == 2 : count == 1 || count == 2;
}

/* Is the device holding its pan: a pad with exactly two fingers down, a screen or
 * the mouse button with at least one contact. */
static bool device_holds(const Gesture* g, int count)
{
    if (g->_device == PAN_DEVICE_TOUCHPAD) return count == 2;
    return count > 0;
}

void gesture_note_contacts(Gesture* g, const GestureContact contacts[], int count)
{
    app_assert(g != NULL);
    forget_pan(g);
    g->_pressed = 0;
    remember_history(g, contacts, count);
}

bool gesture_apply(Gesture* g, const GestureContact contacts[], int count,
                   bool anchored, int anchor_x, int anchor_y)
{
    app_assert(g != NULL);
    app_assert(count >= 0);

    /* A pan that may navigate is open while the device holds it: any finger on the
     * screen, the mouse button, exactly two on the pad. */
    PanNav* nav = window_pannav(g->_owner_window);
    bool holding = device_holds(g, count);
    if (holding) {
        /* A finger down on the device takes the pan back: a coasting media stops. */
        pannav_stop_coast(nav);
        pannav_pan_open(nav, g->_device);
        if (!device_holds(g, g->_pressed)) { g->_speed_count = 0; g->_speed_head = 0; }
    } else {
        int end_dx = 0, end_dy = 0;
        end_pan_delta(g, contacts, count, &end_dx, &end_dy);
        note_pan_delta(g, end_dx, end_dy);

        PanMotion motion;
        pan_motion(g, &motion);
        pannav_pan_end(nav, g->_device, &motion);
    }

    bool applied = false;
    bool folded  = false;

    /* The view moves only for the finger count this device acts on. */
    if (folds_fingers(g, count)) {
        long long sum_dx = 0, sum_dy = 0;
        const GestureContact* old[2] = { NULL, NULL };
        bool known = true;
        for (int i = 0; i < count; ++i) {
            old[i] = history_find(g, contacts[i].id);
            if (!old[i]) { known = false; break; }
            sum_dx += contacts[i].x_mp - old[i]->x_mp;
            sum_dy += contacts[i].y_mp - old[i]->y_mp;
        }

        if (known) {
            folded = true;
            Transform* view = gesture_view(g);

            /* Pan: the average motion of the fingers that are down. The
             * sub-pixel remainder is kept for the next frame. */
            g->_pan_accum_x += sum_dx;
            g->_pan_accum_y += sum_dy;

            long long unit = (long long)count * MP_PER_PIXEL;
            long long pan_x = g->_pan_accum_x / unit;
            long long pan_y = g->_pan_accum_y / unit;
            g->_pan_accum_x -= pan_x * unit;
            g->_pan_accum_y -= pan_y * unit;

            if (pan_x > INT_MAX) pan_x = INT_MAX;
            if (pan_x < INT_MIN) pan_x = INT_MIN;
            if (pan_y > INT_MAX) pan_y = INT_MAX;
            if (pan_y < INT_MIN) pan_y = INT_MIN;

            if (view && (pan_x || pan_y)) {
                bool rails = pannav_rails_lifted(nav);
                transform_pan(view, (int)pan_x, (int)pan_y, rails);
                note_pan_delta(g, pan_x, pan_y);
                applied = true;
            }

            /* Pinch: fingers apart zooms in, together zooms out - as a factor. */
            if (count == 2 && view) {
                long long old_distance = distance_mp(old[0]->x_mp, old[0]->y_mp,
                                                     old[1]->x_mp, old[1]->y_mp);
                long long new_distance = distance_mp(contacts[0].x_mp, contacts[0].y_mp,
                                                     contacts[1].x_mp, contacts[1].y_mp);
                if (old_distance > 0 && new_distance > 0) {
                    long long factor = (long long)llround((double)new_distance
                                                        / (double)old_distance
                                                        * (double)ZOOM_FACTOR_UNIT);
                    if (factor > 0 && factor != ZOOM_FACTOR_UNIT) {
                        if (anchored)
                            transform_zoom_ratio_about(view, anchor_x, anchor_y,
                                                       factor, ZOOM_FACTOR_UNIT,
                                                       pannav_rails_lifted(nav));
                        else
                            transform_zoom_ratio(view, factor, ZOOM_FACTOR_UNIT,
                                                 pannav_rails_lifted(nav));
                        applied = true;
                    }
                }
            }
        }
    }

    if (!folded) forget_pan(g);
    g->_pressed = count;
    remember_history(g, contacts, count);

    /* The view is painted only after the whole burst of packets has been folded
     * in; a repaint per packet is far too costly. */
    if (applied) g->_repaint_pending = true;
    if (!more_pointer_packets(g)) flush_repaint(g);

    return applied;
}

#ifndef WITHOUT_TESTS
/* Name `count` packets of the burst as still owed: the repaint waits for them. */
void test_gesture_hold_packets(Gesture* g, int count)
{
    app_assert(g != NULL);
    g->_queued_packets = count > 0 ? count : 0;
}

int test_gesture_step_slots(const Gesture* g)
{
    app_assert(g != NULL);
    return g->_speed_cap;
}

int test_gesture_step_count(const Gesture* g)
{
    app_assert(g != NULL);
    return g->_speed_count;
}
#endif // !WITHOUT_TESTS
