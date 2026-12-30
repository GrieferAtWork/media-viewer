#ifndef APP_PANNAV_H
#define APP_PANNAV_H

#include "definc.h"

#include <windows.h>
#include <stdbool.h>

#include "config.h"     /* Config */
#include "gpu.h"        /* GpuRenderer, GpuPreview */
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

/* One step of a held pan: the x and y the view moved in client pixels and the
 * moment it moved, so the steps of a pan can be weighed against how long ago they
 * happened. Steps taken in the same millisecond are one step: their x and y add up. */
typedef struct PanStep {
    long long          dx;    /* the x the pan stepped by */
    long long          dy;    /* the y the pan stepped by */
    unsigned long long tick;  /* app_GetTickCount64() of that step */
} PanStep;

/* The pan-navigate state of one window. Its members belong to pannav.c. */
typedef struct PanNav {
    Window*   _owner_window;   /* [1..1] [const] the window whose view is panned */
    bool      _active;         /* a device whose pan or coast gate is open is holding a pan */
    bool      _navigate;       /* the pan that opened this state may show the neighbour */
    PanDevice _device;         /* [valid_if(_active)] the device holding the pan */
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
                                * newest at _speed_head, one per millisecond */
    int       _speed_cap;      /* slots in _speed_ring: as many as the milliseconds of
                                * `pan-navigate-speed-window-ms` */
    int       _speed_count;    /* [0.._speed_cap] filled slots */
    int       _speed_head;     /* [valid_if(_speed_cap > 0)] slot of the newest step */
    bool      _coasting;       /* the end of a pan left the media coasting on a timer */
    UINT_PTR  _coast_timer;    /* [0..1] the id of the armed coasting timer: the PanNav
                                * pointer itself, 0 while no timer is running */
    Media*    _coast_media;    /* [0..1] the item the coasting pan belongs to */
    double    _coast_vx;       /* device pixels the coast adds to the pan per tick */
    double    _coast_vy;
    UINT      _coast_period_ms;/* the timer's tick period: one screen refresh */
    unsigned long long _coast_last_tick;  /* app_GetTickCount64() of the last tick */
    long long _coast_pan_x;    /* the pan the timer expects the view to hold after its last tick */
    long long _coast_pan_y;
} PanNav;

/* Prepare the state of a window's pan navigation; the storage belongs to the caller. */
void pannav_init(PanNav* nav, Window* owner_window);
void pannav_fini(PanNav* nav);

/* Does a pan of `device` navigate for this config? */
bool pannav_enabled(const Config* cfg, PanDevice device);

/* Does a pan of `device` leave the media coasting when it ends short of the
 * neighbour? Independent of `pannav_enabled`: a device may coast without
 * navigating. */
bool pannav_coast_enabled(const Config* cfg, PanDevice device);

/* A pan of `device` is about to move the view: while it is held the media may leave
 * its pane, and the neighbour beside it is painted. */
void pannav_note_pan(PanNav* nav, PanDevice device);

/* Are the horizontal pan rails lifted: a navigating pan-navigate gesture is held? */
bool pannav_rails_lifted(const PanNav* nav);

/* One step of the held pan: `dx`/`dy` are the pixels the view was panned by, zero
 * when the device held still. Every step of an active pan is kept, so the moment the
 * pan stopped moving is in the history too. A step of a device whose gate is closed
 * is not recorded. */
void pannav_note_pan_delta(PanNav* nav, long long dx, long long dy);

/* The pan of `device` ended: the pan is brought back inside the pane limits, and the
 * neighbour is navigated to when the pan carried the gap between the media and the
 * preview past the middle of the display area. A pan that steps nowhere leaves the
 * media coasting with the speed it ended with. */
void pannav_end_pan(PanNav* nav, PanDevice device);

/* End the coasting a pan left behind: its timer is killed and its velocity cleared. */
void pannav_stop_coast(PanNav* nav);

/* One tick of the coasting timer: the velocity is added to the pan scaled by the time
 * since the last tick, then divided by `pan-coast-inertia-divisor`. An axis the view did not
 * end up on - the rails refused it, or somebody else moved it - is left with no coast
 * speed of its own. `now` is the app_GetTickCount64() reading of the tick. false when
 * the coast ended: both axes then carry a pixel or less per tick. */
bool pannav_coast_tick(PanNav* nav, unsigned long long now);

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

/* Place the preview's own pane - a text document's Scintilla window - where its
 * strip stands. true when it stands on such a pane, in which case nothing paints
 * its picture. Called for every preview, whatever draws it. */
bool pannav_place_preview(const PanNav* nav, const BarAreas* areas);

/* Fill `out` with the preview as the media pane's device should draw it: the
 * neighbour's picture sampled nearest into the strips the media rect does not
 * cover, or its name lettered where it has no picture yet. false when there is no
 * preview to draw; `out` is then empty. The pictures are borrowed: the renderer
 * keeps its own copies. */
bool pannav_gpu_preview(const PanNav* nav, GpuRenderer* gpu, GpuPreview* out);

#ifndef WITHOUT_TESTS
/* Is a pan-navigate gesture held? */
bool test_pannav_active(const PanNav* nav);

/* Is the media coasting after a pan that stepped nowhere? */
bool test_pannav_coasting(const PanNav* nav);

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
