#ifndef APP_GESTURE_H
#define APP_GESTURE_H

#include "definc.h"

#include <windows.h>
#include <stdbool.h>
#include "pannav.h"       /* PanDevice */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * gesture.c - the fingers of one window folded into its view: the motion of the
 * contacts that are down pans, the change of the distance between two of them
 * zooms. Positions are carried in thousandths of a client-area pixel, so motion
 * below a pixel is not rounded away. doc/touchpad.md, doc/touchscreen.md.
 * -------------------------------------------------------------------------- */

/* A contact of a folded frame, in thousandths of a client-area pixel. */
typedef struct GestureContact {
    ULONG     id;
    long long x_mp, y_mp;
} GestureContact;

/* Positions inside a gesture are thousandths of a pixel. */
#define MP_PER_PIXEL 1000LL

/* The gesture state of one window. Its members belong to gesture.c. */
typedef struct Gesture {
    Window*        _owner_window;    /* [1..1] [const] the window whose view this folds into */
    PanDevice      _device;          /* [const] the device the contacts come from */
    GestureContact _history[2];      /* the contacts of the frame before the newest one */
    int            _history_count;
    int            _pressed;         /* contacts of the newest folded frame */
    long long      _pan_accum_x;     /* pan not yet applied, in thousandths of a pixel */
    long long      _pan_accum_y;
    bool           _repaint_pending; /* a view change waiting for the last packet */
#ifndef WITHOUT_TESTS
    int            _queued_packets;  /* packets still owed, not yet folded in (see test_gesture_hold_packets) */
#endif // !WITHOUT_TESTS
} Gesture;

/* Prepare a gesture for the view of `owner_window`. `device` is the source of the
 * contacts: it decides whether a pan of them may navigate. */
void gesture_init(Gesture* g, Window* owner_window, PanDevice device);

/* End it. */
void gesture_fini(Gesture* g);

/* Drop the frame history and any pan held back. */
void gesture_reset(Gesture* g);

/* Fold one frame of contacts. `count` contacts are down; only the first two are
 * tracked, and a fold happens only for the finger count this device acts on:
 * exactly two on a pad, one or two on a screen. `anchored` names the client-area
 * point a pinch zoom is held about, otherwise the zoom keeps the media centre.
 * Returns true when the view moved. */
bool gesture_apply(Gesture* g, const GestureContact contacts[], int count,
                   bool anchored, int anchor_x, int anchor_y);

/* Record a frame that moves nothing: its contacts stay in the history, so the
 * next frame's motion is measured from them, and the held-back pan is dropped. */
void gesture_note_contacts(Gesture* g, const GestureContact contacts[], int count);

/* True while the newest frame has exactly two contacts. */
bool gesture_active(const Gesture* g);

#ifndef WITHOUT_TESTS
/* Name `count` packets as still owed, so the repaint waits for them: a test run
 * cannot put a pointer message in a window's queue, the system makes those. */
void test_gesture_hold_packets(Gesture* g, int count);
#endif // !WITHOUT_TESTS

#endif
