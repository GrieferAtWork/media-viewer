#include "definc.h"
//

#include "clock.h"

#include <windows.h>
#include "stubs.h"
#include "util.h"
#include "window.h"

/* --------------------------------------------------------------------------
   clock.c - a media clock.

   The OS timer of a running clock lives on the app window and is registered under
   the clock's own address as its timer id, so the callback finds the instance it
   belongs to: several clocks can run at the same time, each with its own interval
   and tick function.
   -------------------------------------------------------------------------- */

static long long real_ms(void)
{
    static LARGE_INTEGER freq;
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (now.QuadPart * 1000) / freq.QuadPart;
}

static void timer_callback(HWND hwnd, UINT msg, UINT_PTR id, DWORD ms)
{
    (void)hwnd; (void)msg; (void)ms;
    Clock* clock = (Clock*)id;          /* the clock is its own timer id */
    long long now = real_ms();
    long long delta = now - clock->_last_real_ms;
    clock->_last_real_ms = now;
    if (delta > 0) clock_advance(clock, (int)delta);
}

void clock_init(Clock* clock, Window* owner_window,
              void (*tick)(void* ctx, int delta_ms), void* ctx)
{
    app_assert(clock != NULL);
    app_assert(owner_window != NULL);
    app_assert(tick != NULL);

    memset(clock, 0, sizeof(Clock));
    clock->_interval_ms   = 40;         /* 25 fps default; media overrides it */
    clock->_owner_window  = owner_window;
    clock->_tick          = tick;
    clock->_ctx           = ctx;
}

/* Kill the timer and end the instance; whether a clock is in use at all is the
   owner's business. */
void clock_fini(Clock* clock)
{
    app_assert(clock != NULL);
    clock_pause(clock);
    DBG_memset(clock, sizeof(Clock));
}

void clock_resume(Clock* clock)
{
    app_assert(clock != NULL);
    if (clock->_running) return;
    clock->_running      = true;
    clock->_last_real_ms = real_ms();
    if (!stubs_active() && clock->_timer_id == 0)
        /* A timer owned by a window keeps the id it is given. */
        clock->_timer_id = (UINT_PTR)SetTimer(window_handle(clock->_owner_window), (UINT_PTR)clock,
                                            (UINT_PTR)clock->_interval_ms,
                                            timer_callback);
}

void clock_pause(Clock* clock)
{
    app_assert(clock != NULL);
    if (!clock->_running) return;
    clock->_running = false;
    if (clock->_timer_id) {
        KillTimer(window_handle(clock->_owner_window), clock->_timer_id);
        clock->_timer_id = 0;
    }
}

void clock_advance(Clock* clock, int delta_ms)
{
    app_assert(clock != NULL);
    if (!clock->_running || delta_ms <= 0) return;
    clock->_elapsed_ms += delta_ms;
    clock->_tick(clock->_ctx, delta_ms);
}

/* The tick spacing. A running timer is re-armed with the new value. */
void clock_set_interval(Clock* clock, int ms)
{
    app_assert(clock != NULL);
    if (ms <= 0 || ms == clock->_interval_ms) return;
    clock->_interval_ms = ms;
    if (clock->_timer_id)
        SetTimer(window_handle(clock->_owner_window), clock->_timer_id,
             (UINT_PTR)ms, timer_callback);
}

#ifndef WITHOUT_TESTS
int test_clock_interval_ms(const Clock* clock)
{
    app_assert(clock != NULL);
    return clock->_interval_ms;
}

/* A clock exists when the owner is holding it: anim.c keeps a NULL pointer while
   nothing plays. */
bool test_clock_exists(const Clock* clock) { return clock != NULL; }

long long test_clock_now_ms(const Clock* clock)
{
    app_assert(clock != NULL);
    return clock->_elapsed_ms;
}
#endif // !WITHOUT_TESTS
