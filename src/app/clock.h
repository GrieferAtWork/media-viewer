#ifndef APP_CLOCK_H
#define APP_CLOCK_H

#include "definc.h"

#include <windows.h>
#include <stdbool.h>

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   clock.c - a media clock owned by the caller's storage. It ticks through the
   OS timer of its window; in self-test mode the caller advances it with
   clock_advance(). doc/harness.md.
   -------------------------------------------------------------------------- */

/* One clock. Its members belong to clock.c and are touched by the UI thread
   only: the OS timer callback and every clock call run there. */
typedef struct Clock {
    long long _elapsed_ms;              /* ms this clock has counted                */
    long long _last_real_ms;            /* [valid_if(_running)] wall time of its tick */
    bool      _running;                 /* its timer is armed                       */
    UINT_PTR  _timer_id;                /* [0..1] [owned] [valid_if(_running)] its OS timer id */
    int       _interval_ms;             /* tick spacing in ms: never 0              */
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
