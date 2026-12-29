#ifndef APP_PANNAV_H
#define APP_PANNAV_H

#include "definc.h"

#include <windows.h>
#include <stdbool.h>

#include "config.h"     /* Config */
#include "media.h"      /* Media, PaneRect */
#include "pixel.h"      /* pixel_bgra */
#include "ui_bar.h"     /* BarAreas */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * pannav.c - the pan of a finger, a pad or the left mouse button that takes the
 * media out of its pane shows the view-order neighbour beside it, and a pan that
 * leans far enough across the display area navigates to it. doc/pannav.md.
 * -------------------------------------------------------------------------- */

/* The device a pan comes from. */
typedef enum PanDevice {
    PAN_DEVICE_TOUCHSCREEN = 0,
    PAN_DEVICE_MOUSE       = 1,
    PAN_DEVICE_TOUCHPAD    = 2
} PanDevice;

/* One step of a held pan: the x the view moved in client pixels and the moment it
 * moved, so the steps of a pan can be weighed against how long ago they happened. */
typedef struct PanStep {
    long long          dx;    /* the x the pan stepped by */
    unsigned long long tick;  /* GetTickCount64() of that step */
} PanStep;

/* The pan-navigate state of one window. Its members belong to pannav.c. */
typedef struct PanNav {
    Window*   _owner_window;   /* [1..1] [const] the window whose view is panned */
    bool      _active;         /* a device is holding a pan that may navigate */
    int       _side;           /* -1: the entry behind the cursor shows, +1: the one ahead, 0: nothing */
    Media*    _preview;        /* [0..1] the neighbour painted beside the media; owned while _preview_owned */
    bool      _preview_owned;  /* [valid_if(_preview)] this object created the preview */
    char*     _preview_path;   /* [0..1] [owned] the view-order entry _preview decodes */
    RECT      _rect;           /* [valid_if(_preview)] the preview's rect, client coordinates */
    RECT      _shown;          /* [valid_if(_preview)] the part of _rect on screen beside the media */
    RECT      _gap;            /* [valid_if(_preview)] the display background between the media and _rect */
    long long _shown_area;     /* [valid_if(_preview)] display-area pixels the preview takes */
    double    _crossing;       /* [valid_if(_preview)] pixels: how far _gap's centre is past the middle of
                                * the display area on the neighbour's side, negative while it falls short */
    PanStep*  _speed_ring;     /* [0..1] [owned] [valid_if(_speed_cap > 0)] the steps of the held pan,
                                * newest at _speed_head */
    int       _speed_cap;      /* slots in _speed_ring: the history length the config asks for */
    int       _speed_count;    /* [0.._speed_cap] filled slots */
    int       _speed_head;     /* [valid_if(_speed_cap > 0)] slot of the newest step */
} PanNav;

/* Prepare the state of a window's pan navigation; the storage belongs to the caller. */
void pannav_init(PanNav* nav, Window* owner_window);
void pannav_fini(PanNav* nav);

/* Does a pan of `device` navigate for this config? */
bool pannav_enabled(const Config* cfg, PanDevice device);

/* A pan of `device` is about to move the view: while it is held the media may leave
 * its pane, and the neighbour beside it is painted. */
void pannav_note_pan(PanNav* nav, PanDevice device);

/* One step of the held pan: `dx` is the pixels the view was panned by. The steps
 * of a pan are kept so the speed it ends with can weigh against the position it
 * ended at. A step of a device whose gate is closed is not recorded. */
void pannav_note_pan_delta(PanNav* nav, long long dx);

/* The pan of `device` ended: the pan is brought back inside the pane limits, and the
 * neighbour is navigated to when the pan carried the gap between the media and the
 * preview past the middle of the display area. */
void pannav_end_pan(PanNav* nav, PanDevice device);

/* Work out the neighbour beside the media of `pane`, with `text` - the unit's
 * description pane, NULL when there is none - on top of it: true when one shows. */
bool pannav_preview(PanNav* nav, const BarAreas* areas, const PaneRect* pane,
                    const PaneRect* text);

/* The rect of the part of the preview that is on screen beside the media. */
bool pannav_shown_rect(const PanNav* nav, RECT* out);

/* Paint the preview into the world buffer `dst` (world_w wide): its picture, its
 * text pane, or the flat plane carrying its name. `view_x`/`view_y` are the
 * viewport's origin inside the buffer, `pane` the media pane on screen, `areas` the
 * client areas the preview is measured against. */
void pannav_paint(const PanNav* nav, HDC dc, pixel_bgra* dst, int world_w,
                  int view_x, int view_y, const PaneRect* pane, const BarAreas* areas);

#ifndef WITHOUT_TESTS
/* Is a pan-navigate gesture held? */
bool test_pannav_active(const PanNav* nav);

/* Which side the preview is on: -1 behind the cursor, +1 ahead of it, 0 when none is shown. */
int test_pannav_side(const PanNav* nav);

/* The view-order entry the preview shows, NULL without a preview. */
const char* test_pannav_preview_path(const PanNav* nav);

/* The media object the preview paints, NULL without a preview. */
Media* test_pannav_preview_media(const PanNav* nav);

/* The preview's whole rect, the part of it that shows, the display-background strip
 * between it and the media, and whether the pan has leaned past the middle of the
 * display area - all in client coordinates. */
bool test_pannav_rects(const PanNav* nav, RECT* rect, RECT* shown, RECT* gap,
                       long long* shown_area, bool* crossed);
#endif // !WITHOUT_TESTS
#endif
