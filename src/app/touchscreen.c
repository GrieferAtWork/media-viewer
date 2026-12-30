#include "definc.h"
#include "application_windows.h"

#include "touchscreen.h"

#include "input.h"
#include "stubs.h"
#include "util.h"
#include "window.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <windowsx.h>   /* GET_X_LPARAM, GET_Y_LPARAM */

/* --------------------------------------------------------------------------
 * Touch contacts: a WM_POINTER message names one pointer and where it sits, in
 * physical screen pixels. The pointers held down are kept per id and folded into
 * the window's gesture after every message. doc/touchscreen.md.
 * -------------------------------------------------------------------------- */

/* A finger that lifted having moved no further than this from the point it came
 * down on is a tap; further than it is a drag. */
#define TAP_SLACK_PIXELS 4

/* Is the tap at (`x`, `y`) the second of a pair? The system's double-click
 * rectangle around the first tap, taken at this window's dpi, decides the
 * distance; its double-click time decides the moment. */
static bool tap_pairs_with(const TouchScreen* t, int x, int y)
{
    app_assert(t != NULL);
    if (!t->_tap_pending) return false;

    UINT dpi = window_dpi(t->_owner_window);
    long long half_w = GetSystemMetricsForDpi(SM_CXDOUBLECLK, dpi) / 2;
    long long half_h = GetSystemMetricsForDpi(SM_CYDOUBLECLK, dpi) / 2;

    if (llabs((long long)t->_tap_x - x) > half_w) return false;
    if (llabs((long long)t->_tap_y - y) > half_h) return false;

    return GetTickCount64() - t->_tap_tick <= (unsigned long long)GetDoubleClickTime();
}

static int contact_index(const TouchScreen* t, ULONG id)
{
    for (int i = 0; i < t->_contact_count; ++i)
        if (t->_contacts[i].id == id) return i;
    return -1;
}

/* Room for `cap` contacts in both lists. false when the heap refused it. */
static bool contacts_reserve(TouchScreen* t, int cap)
{
    if (t->_contact_count < t->_contact_cap) return true;

    GestureContact* contacts = malloc(sizeof(GestureContact) * (size_t)cap);
    GestureContact* downs = malloc(sizeof(GestureContact) * (size_t)cap);
    if (!contacts || !downs) {
        free(contacts);
        free(downs);
        return false;
    }

    if (t->_contact_count) {
        memcpy(contacts, t->_contacts, sizeof(GestureContact) * (size_t)t->_contact_count);
        memcpy(downs, t->_downs, sizeof(GestureContact) * (size_t)t->_contact_count);
    }

    free(t->_contacts);
    free(t->_downs);
    t->_contacts = contacts;
    t->_downs = downs;
    t->_contact_cap = cap;
    return true;
}

/* The contact `id` at the point `where`, adding it when it is not down yet. NULL
 * when the list could not grow. */
static GestureContact* contact_down(TouchScreen* t, ULONG id, long long x_mp, long long y_mp)
{
    int i = contact_index(t, id);
    if (i >= 0) return &t->_contacts[i];

    if (!contacts_reserve(t, t->_contact_cap ? t->_contact_cap * 2 : 4)) return NULL;

    GestureContact* added = &t->_contacts[t->_contact_count++];
    added->id = id;
    added->x_mp = x_mp;
    added->y_mp = y_mp;
    t->_downs[t->_contact_count - 1] = *added;
    return added;
}

static void contact_up(TouchScreen* t, ULONG id)
{
    int i = contact_index(t, id);
    if (i < 0) return;

    int last = --t->_contact_count;
    if (i != last) {
        t->_contacts[i] = t->_contacts[last];
        t->_downs[i] = t->_downs[last];
    }
}

/* Is this pointer a finger? A mouse or a pen pointer is not. In the self-test
 * suite a posted pointer message has no device behind it and stands for a touch
 * contact. */
static bool pointer_is_touch(WPARAM wp)
{
    if (stubs_active()) return true;

    POINTER_INPUT_TYPE type;
    return GetPointerType(GET_POINTERID_WPARAM(wp), &type) && type == PT_TOUCH;
}

/* The two fingers' midpoint, in client pixels. */
static void contact_midpoint(const TouchScreen* t, int* x, int* y)
{
    *x = (int)llround((double)(t->_contacts[0].x_mp + t->_contacts[1].x_mp)
                      / (double)(2 * MP_PER_PIXEL));
    *y = (int)llround((double)(t->_contacts[0].y_mp + t->_contacts[1].y_mp)
                      / (double)(2 * MP_PER_PIXEL));
}

static void fold_contacts(TouchScreen* t)
{
    int anchor_x = 0, anchor_y = 0;
    bool anchored = false;

    if (t->_contact_count == 2) {
        contact_midpoint(t, &anchor_x, &anchor_y);
        anchored = true;
    }

    gesture_apply(&t->_gesture, t->_contacts, t->_contact_count, anchored, anchor_x, anchor_y);
}

/* The finger at `i` stayed where it came down: its lift is a tap. */
static bool contact_is_tap(const TouchScreen* t, int i)
{
    long long slack = (long long)TAP_SLACK_PIXELS * MP_PER_PIXEL;
    return llabs(t->_contacts[i].x_mp - t->_downs[i].x_mp) <= slack &&
           llabs(t->_contacts[i].y_mp - t->_downs[i].y_mp) <= slack;
}

void touchscreen_init(TouchScreen* t, Window* owner_window)
{
    app_assert(t != NULL);
    app_assert(owner_window != NULL);

    memset(t, 0, sizeof *t);
    t->_owner_window = owner_window;
    gesture_init(&t->_gesture, owner_window, PAN_DEVICE_TOUCHSCREEN);
}

void touchscreen_fini(TouchScreen* t)
{
    app_assert(t != NULL);

    gesture_fini(&t->_gesture);
    free(t->_contacts);
    free(t->_downs);
    DBG_memset(t, sizeof(TouchScreen));
}

void touchscreen_handle_pointer(TouchScreen* t, UINT message, WPARAM wp, LPARAM lp)
{
    app_assert(t != NULL);

    if (!pointer_is_touch(wp)) return;

    ULONG id = GET_POINTERID_WPARAM(wp);

    /* A pointer that broke contact or left range no longer carries the in-contact
     * flag, so these are checked before it. */
    if (message == WM_POINTERUP || message == WM_POINTERLEAVE) {
        int i = contact_index(t, id);
        bool tap = i >= 0 && t->_contact_count == 1 && contact_is_tap(t, i);
        int x = i >= 0 ? (int)llround((double)t->_contacts[i].x_mp / (double)MP_PER_PIXEL) : 0;
        int y = i >= 0 ? (int)llround((double)t->_contacts[i].y_mp / (double)MP_PER_PIXEL) : 0;

        contact_up(t, id);
        fold_contacts(t);

        if (!tap) return;

        bool paired = tap_pairs_with(t, x, y);
        t->_tap_x = x;
        t->_tap_y = y;
        t->_tap_tick = GetTickCount64();
        t->_tap_pending = true;
        input_handle_touch_tap(t->_owner_window, x, y, paired);
        return;
    }

    if (!IS_POINTER_INCONTACT_WPARAM(wp)) return;   /* a hovering pointer is not a finger */

    POINT p;
    p.x = GET_X_LPARAM(lp);        /* the point's physical screen coordinates */
    p.y = GET_Y_LPARAM(lp);
    if (!app_ScreenToClient(window_app(t->_owner_window), window_handle(t->_owner_window), &p))
        return;

    GestureContact* contact = contact_down(t, id, (long long)p.x * MP_PER_PIXEL,
                                          (long long)p.y * MP_PER_PIXEL);
    if (!contact) return;

    contact->x_mp = (long long)p.x * MP_PER_PIXEL;
    contact->y_mp = (long long)p.y * MP_PER_PIXEL;
    fold_contacts(t);
}

#ifndef WITHOUT_TESTS
int test_touch_contact_count(const TouchScreen* t)
{
    app_assert(t != NULL);
    return t->_contact_count;
}

void test_touchscreen_reset(TouchScreen* t)
{
    app_assert(t != NULL);
    gesture_reset(&t->_gesture);
    t->_contact_count = 0;
    t->_tap_pending = false;
    DBG_memset(&t->_tap_x,    sizeof t->_tap_x);
    DBG_memset(&t->_tap_y,    sizeof t->_tap_y);
    DBG_memset(&t->_tap_tick, sizeof t->_tap_tick);
}
#endif // !WITHOUT_TESTS
