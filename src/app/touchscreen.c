#include "definc.h"
#include "application_windows.h"

#include "touchscreen.h"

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

static GestureContact* contact_of(TouchScreen* t, ULONG id)
{
    for (int i = 0; i < t->_contact_count; ++i)
        if (t->_contacts[i].id == id) return &t->_contacts[i];
    return NULL;
}

/* The contact `id` holds, adding it when it is not down yet. NULL when the list
 * could not grow. */
static GestureContact* contact_down(TouchScreen* t, ULONG id)
{
    GestureContact* found = contact_of(t, id);
    if (found) return found;

    if (t->_contact_count >= t->_contact_cap) {
        int cap = t->_contact_cap ? t->_contact_cap * 2 : 4;
        GestureContact* grown = malloc(sizeof(GestureContact) * (size_t)cap);
        if (!grown) return NULL;
        if (t->_contact_count)
            memcpy(grown, t->_contacts, sizeof(GestureContact) * (size_t)t->_contact_count);
        free(t->_contacts);
        t->_contacts = grown;
        t->_contact_cap = cap;
    }

    GestureContact* added = &t->_contacts[t->_contact_count++];
    added->id = id;
    added->x_mp = 0;
    added->y_mp = 0;
    return added;
}

static void contact_up(TouchScreen* t, ULONG id)
{
    GestureContact* found = contact_of(t, id);
    if (!found) return;

    int last = --t->_contact_count;
    if (found != &t->_contacts[last]) *found = t->_contacts[last];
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

void touchscreen_init(TouchScreen* t, Window* owner_window)
{
    app_assert(t != NULL);
    app_assert(owner_window != NULL);

    memset(t, 0, sizeof *t);
    t->_owner_window = owner_window;
    gesture_init(&t->_gesture, owner_window);
}

void touchscreen_fini(TouchScreen* t)
{
    app_assert(t != NULL);

    gesture_fini(&t->_gesture);
    free(t->_contacts);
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
        contact_up(t, id);
        fold_contacts(t);
        return;
    }

    if (!IS_POINTER_INCONTACT_WPARAM(wp)) return;   /* a hovering pointer is not a finger */

    POINT p;
    p.x = GET_X_LPARAM(lp);        /* the point's physical screen coordinates */
    p.y = GET_Y_LPARAM(lp);
    if (!app_ScreenToClient(window_app(t->_owner_window), window_handle(t->_owner_window), &p))
        return;

    GestureContact* contact = contact_down(t, id);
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
}
#endif // !WITHOUT_TESTS
