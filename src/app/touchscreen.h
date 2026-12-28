#ifndef APP_TOUCHSCREEN_H
#define APP_TOUCHSCREEN_H

#include "definc.h"

#include <windows.h>
#include <stdbool.h>

#include "gesture.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * touchscreen.h - a touchscreen: every WM_POINTER message that reaches the window
 * names one pointer, the pointers held down are folded into the window's gesture.
 * doc/touchscreen.md.
 * -------------------------------------------------------------------------- */

/* The gesture state, the contacts currently down and the tap pairing. Members
 * belong to touchscreen.c. */
typedef struct TouchScreen {
    Gesture         _gesture;         /* the view the contacts fold into */
    GestureContact* _contacts;        /* [0.._contact_count] [owned] the pointers held down */
    GestureContact* _downs;           /* [0.._contact_count] [owned] where each came down */
    int             _contact_count;
    int             _contact_cap;
    int             _tap_x, _tap_y;   /* [valid_if(_tap_pending)] the last tap, client pixels */
    bool            _tap_pending;     /* that tap can still be the second of a pair */
    unsigned long long _tap_tick;     /* [valid_if(_tap_pending)] the tick it landed at */
    Window*         _owner_window;    /* [1..1] [const] the window whose messages these are */
} TouchScreen;

/* Prepare a touchscreen whose pointer messages land on `owner_window`. */
void touchscreen_init(TouchScreen* t, Window* owner_window);

/* End it, releasing the contact list it built. */
void touchscreen_fini(TouchScreen* t);

/* One WM_POINTERDOWN/WM_POINTERUPDATE/WM_POINTERUP/WM_POINTERLEAVE of this
 * window. Pointers of another kind (a mouse, a pen) are ignored. */
void touchscreen_handle_pointer(TouchScreen* t, UINT message, WPARAM wp, LPARAM lp);

#ifndef WITHOUT_TESTS
/* How many touch contacts this screen currently has down. */
int test_touch_contact_count(const TouchScreen* t);

/* Drop the contact list, the frame history and any pan held back. */
void test_touchscreen_reset(TouchScreen* t);
#endif // !WITHOUT_TESTS

#endif
