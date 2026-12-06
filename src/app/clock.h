#ifndef APP_CLOCK_H
#define APP_CLOCK_H

#include "definc.h"
//

#include <windows.h>
#include <stdbool.h>

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   clock.c - a media clock.

   A clock is an object the caller keeps storage for: clock_init prepares it,
   clock_fini stops its timer, and every other call works on the instance it is
   given, so any number of clocks can live in one process. The animation
   playback (anim.c) owns the clock of the item on screen: it is prepared on
   play and finished on pause, at the end of a finite run and when the media is
   cleared.

   A running clock ticks through the OS timer of the window it belongs to. In self-test mode no OS timer is
   created: the caller advances the clock with clock_advance(). Every entry point
   asserts the clock it is given; deciding whether a clock exists at all is the
   owner's business.
   -------------------------------------------------------------------------- */

/* One clock. Its members belong to clock.c and are touched by the UI thread
   only: the OS timer callback and every clock call run there. */
typedef struct Clock {
    long long _elapsed_ms;              /* ms this clock has counted                */
    long long _last_real_ms;            /* [valid_if(_running)] wall time of its tick */
    bool      _running;                 /* its timer is armed                       */
    UINT_PTR  _timer_id;                /* [0..1] [owned] its OS timer: set while _running */
    int       _interval_ms;             /* [1..1] tick spacing, in ms               */
    Window*   _owner_window;            /* [1..1] [const] the window its OS timer is armed on */
    void    (*_tick)(void* ctx, int delta_ms);   /* [1..1]                         */
    void*     _ctx;                     /* [0..1] handed to _tick                   */
} Clock;

/* Prepare the clock the caller supplies: it ticks `tick` with `ctx` and arms its
   OS timer on `owner_window`. */
void clock_init(Clock* clock, Window* owner_window,
              void (*tick)(void* ctx, int delta_ms), void* ctx);

/* Kill the timer and end the instance. Whether a clock is in use at all is the
   owner's business: anim.c holds a NULL pointer while nothing plays. */
void clock_fini(Clock* clock);

/* Arm the timer (no OS timer in self-test mode) / kill it. */
void clock_resume(Clock* clock);
void clock_pause(Clock* clock);

/* Add delta_ms to the clock and call its tick. A paused clock does nothing. */
void clock_advance(Clock* clock, int delta_ms);

/* Tick spacing; re-arms a running timer. */
void clock_set_interval(Clock* clock, int ms);


#ifndef WITHOUT_TESTS
int       test_clock_interval_ms(const Clock* clock);   /* spacing of a clock that exists */
bool      test_clock_exists(const Clock* clock);        /* false for a NULL one */
long long test_clock_now_ms(const Clock* clock);        /* time it has counted  */
#endif // !WITHOUT_TESTS
#endif
