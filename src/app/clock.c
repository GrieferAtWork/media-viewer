#include "definc.h"
//

#include "clock.h"

#include <windows.h>
#include "stubs.h"
#include "util.h"

/* --------------------------------------------------------------------------
   clock.c - a media clock.

   The OS timer of a running clock is registered under the clock's own address as
   its timer id, so the callback finds the instance it belongs to: several clocks
   can run at the same time, each with its own interval and tick function.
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

void clock_init(Clock* clock, void (*tick)(void* ctx, int delta_ms), void* ctx)
{
    if (!clock) return;

    memset(clock, 0, sizeof(Clock));
    clock->_live       = true;
    clock->_interval_ms = 40;           /* 25 fps default; media overrides it */
    clock->_tick       = tick;
    clock->_ctx        = ctx;
}

/* The clock is no longer usable: its timer is gone and its counters reset. */
void clock_fini(Clock* clock)
{
    if (!clock) return;
    clock_pause(clock);
    clock->_live       = false;
    clock->_elapsed_ms = 0;
    clock->_tick       = NULL;
    clock->_ctx        = NULL;
}

void clock_resume(Clock* clock)
{
    if (!clock || !clock->_live || clock->_running) return;
    clock->_running      = true;
    clock->_last_real_ms = real_ms();
    if (!selftest_mode() && clock->_timer_id == 0)
        clock->_timer_id = (UINT_PTR)SetTimer(NULL, (UINT_PTR)clock,
                                            (UINT_PTR)clock->_interval_ms,
                                            timer_callback);
}

void clock_pause(Clock* clock)
{
    if (!clock || !clock->_running) return;
    clock->_running = false;
    if (clock->_timer_id) {
        KillTimer(NULL, clock->_timer_id);
        clock->_timer_id = 0;
    }
}

void clock_advance(Clock* clock, int delta_ms)
{
    if (!clock || !clock->_live || !clock->_running || delta_ms <= 0) return;
    clock->_elapsed_ms += delta_ms;
    clock->_tick(clock->_ctx, delta_ms);
}

/* The tick spacing. A running timer is re-armed with the new value. */
void clock_set_interval(Clock* clock, int ms)
{
    if (!clock || !clock->_live || ms <= 0 || ms == clock->_interval_ms) return;
    clock->_interval_ms = ms;
    if (clock->_timer_id)
        SetTimer(NULL, clock->_timer_id, (UINT_PTR)ms, timer_callback);
}

int test_clock_interval_ms(const Clock* clock)
{ return (clock && clock->_live) ? clock->_interval_ms : 0; }

bool test_clock_exists(const Clock* clock) { return clock && clock->_live; }

long long test_clock_now_ms(const Clock* clock)
{ return (clock && clock->_live) ? clock->_elapsed_ms : 0; }
