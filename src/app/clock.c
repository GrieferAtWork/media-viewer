#include "definc.h"
//

#include "clock.h"

#include <windows.h>
#include "stubs.h"

/* One media item is on screen at a time, so one clock exists at a time. */
static struct Clock {
    long long elapsed_ms;
    int       running;
    UINT      timer_id;          /* 0 == manual (self-test) clock */
    int       interval_ms;
    void    (*tick)(void* ctx, int delta_ms);
    void*     ctx;
} g_clock;

static int g_clock_exists;

static void timer_callback(HWND hwnd, UINT id, UINT_PTR t, DWORD ms)
{
    (void)hwnd; (void)t; (void)id;
    if (g_clock_exists) clock_advance((int)ms);
}

void clock_create(void (*tick)(void* ctx, int delta_ms), void* ctx)
{
    g_clock.elapsed_ms   = 0;
    g_clock.running      = 0;
    g_clock.timer_id     = 0;
    g_clock.interval_ms  = 40;      /* 25 fps default; media overrides it */
    g_clock.tick         = tick;
    g_clock.ctx          = ctx;
    g_clock_exists       = 1;
}

void clock_advance(int delta_ms)
{
    if (!g_clock_exists || !g_clock.running || delta_ms <= 0) return;
    g_clock.elapsed_ms += delta_ms;
    if (g_clock.tick) g_clock.tick(g_clock.ctx, delta_ms);
}

void clock_resume(void)
{
    if (g_clock.running) return;
    g_clock.running = 1;
    if (!selftest_mode() && g_clock.timer_id == 0)
        g_clock.timer_id = (UINT)SetTimer(NULL, 0, (UINT_PTR)g_clock.interval_ms,
                                         timer_callback);
}

void clock_pause(void)
{
    if (!g_clock.running) return;
    g_clock.running = 0;
    if (g_clock.timer_id) { KillTimer(NULL, (UINT_PTR)g_clock.timer_id); g_clock.timer_id = 0; }
}

void clock_delete(void)
{
    clock_pause();
    g_clock_exists = 0;
}

int clock_exists(void) { return g_clock_exists; }

long long clock_now_ms(void) { return g_clock_exists ? g_clock.elapsed_ms : 0; }
