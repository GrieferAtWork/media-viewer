#include "definc.h"
//

#include "clock.h"

#include <windows.h>
#include "stubs.h"

/* One media item is on screen at a time, so one clock exists at a time. */
static struct Clock {
    long long elapsed_ms;
    long long last_real_ms;      /* the wall time of the most recent tick */
    bool      running;
    UINT      timer_id;          /* 0 == manual (self-test) clock */
    int       interval_ms;
    void    (*tick)(void* ctx, int delta_ms);
    void*     ctx;
} g_clock;

static bool g_clock_exists = false;

static long long real_ms(void)
{
    static LARGE_INTEGER freq;
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (now.QuadPart * 1000) / freq.QuadPart;
}

static void timer_callback(HWND hwnd, UINT id, UINT_PTR t, DWORD ms)
{
    (void)hwnd; (void)id; (void)t; (void)ms;
    if (!g_clock_exists) return;
    long long now = real_ms();
    long long delta = now - g_clock.last_real_ms;
    g_clock.last_real_ms = now;
    if (delta > 0) clock_advance((int)delta);
}

void clock_create(void (*tick)(void* ctx, int delta_ms), void* ctx)
{
    g_clock.elapsed_ms   = 0;
    g_clock.running      = false;
    g_clock.timer_id     = 0;
    g_clock.interval_ms  = 40;      /* 25 fps default; media overrides it */
    g_clock.tick         = tick;
    g_clock.ctx          = ctx;
    g_clock_exists       = true;
}

void clock_advance(int delta_ms)
{
    if (!g_clock_exists || !g_clock.running || delta_ms <= 0) return;
    g_clock.elapsed_ms += delta_ms;
    if (g_clock.tick) g_clock.tick(g_clock.ctx, delta_ms);
}

/* The tick spacing. A running timer is re-armed with the new value. */
void clock_set_interval(int ms)
{
    if (!g_clock_exists || ms <= 0 || ms == g_clock.interval_ms) return;
    g_clock.interval_ms = ms;
    if (g_clock.timer_id)
        SetTimer(NULL, (UINT_PTR)g_clock.timer_id, (UINT_PTR)ms, timer_callback);
}

int test_clock_interval_ms(void) { return g_clock_exists ? g_clock.interval_ms : 0; }

void clock_resume(void)
{
    if (g_clock.running) return;
    g_clock.running      = true;
    g_clock.last_real_ms = real_ms();
    if (!selftest_mode() && g_clock.timer_id == 0)
        g_clock.timer_id = (UINT)SetTimer(NULL, 0, (UINT_PTR)g_clock.interval_ms,
                                         timer_callback);
}

void clock_pause(void)
{
    if (!g_clock.running) return;
    g_clock.running = false;
    if (g_clock.timer_id) { KillTimer(NULL, (UINT_PTR)g_clock.timer_id); g_clock.timer_id = 0; }
}

void clock_delete(void)
{
    clock_pause();
    g_clock_exists = false;
}

bool test_clock_exists(void) { return g_clock_exists; }

long long test_clock_now_ms(void) { return g_clock_exists ? g_clock.elapsed_ms : 0; }
