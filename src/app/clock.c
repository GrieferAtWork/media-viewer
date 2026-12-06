#include "definc.h"
//

#include "clock.h"

#include <windows.h>
#include <stdio.h>
#include "stubs.h"

struct Clock {
    long long elapsed_ms;
    int       running;
    int       ticks;
    UINT      timer_id;          /* 0 == manual (self-test) clock */
    int       interval_ms;
    void    (*tick)(void* ctx, int delta_ms);
    void*     ctx;
};

static Clock** g_live     = NULL;   /* growable registry of live clocks */
static int     g_live_count = 0;
static int     g_live_cap   = 0;
static Clock*  g_active     = NULL;

static int ensure_live(int wanted)
{
    if (wanted <= g_live_cap) return 1;
    int new_cap = g_live_cap ? g_live_cap * 2 : 4;
    while (new_cap < wanted) new_cap *= 2;

    Clock** grown = (Clock**)realloc(g_live, (size_t)new_cap * sizeof(Clock*));
    if (!grown) return 0;
    g_live = grown;
    g_live_cap = new_cap;
    return 1;
}

static void register_clock(Clock* c)
{
    if (!ensure_live(g_live_count + 1)) return;
    g_live[g_live_count++] = c;
}

static void unregister_clock(Clock* c)
{
    for (int i = 0; i < g_live_count; ++i) {
        if (g_live[i] == c) {
            g_live[i] = g_live[g_live_count - 1];
            g_live[--g_live_count] = NULL;
            break;
        }
    }
    if (g_active == c) g_active = NULL;
}

Clock* clock_create(void (*tick)(void* ctx, int delta_ms), void* ctx)
{
    Clock* c = (Clock*)calloc(1, sizeof(Clock));
    if (!c) return NULL;
    c->tick = tick;
    c->ctx = ctx;
    c->interval_ms = 40;          /* 25 fps default; media overrides it */
    register_clock(c);
    return c;
}

void clock_advance(Clock* c, int delta_ms)
{
    if (!c || delta_ms <= 0 || !c->running) return;
    c->elapsed_ms += delta_ms;
    c->ticks++;
    if (c->tick) c->tick(c->ctx, delta_ms);
}

static VOID timer_callback(HWND hwnd, UINT id, UINT_PTR t, DWORD ms)
{
    (void)hwnd; (void)t;
    Clock* c = NULL;
    for (int i = 0; i < g_live_count; ++i)
        if (g_live[i] && g_live[i]->timer_id == id) { c = g_live[i]; break; }
    if (!c) return;
    clock_advance(c, (int)ms);
}

void clock_resume(Clock* c)
{
    if (!c || c->running) return;
    c->running = 1;
    if (!selftest_mode() && c->timer_id == 0)
        c->timer_id = (UINT)SetTimer(NULL, 0, (UINT_PTR)c->interval_ms, timer_callback);
}

void clock_pause(Clock* c)
{
    if (!c || !c->running) return;
    c->running = 0;
    if (c->timer_id) { KillTimer(NULL, (UINT_PTR)c->timer_id); c->timer_id = 0; }
}

void clock_delete(Clock* c)
{
    if (!c) return;
    clock_pause(c);
    unregister_clock(c);
    free(c);
}

void clock_set_active(Clock* c) { g_active = c; }

Clock* clock_active(void) { return g_active; }

long long clock_now_ms(void) { return g_active ? g_active->elapsed_ms : 0; }

int clock_live_count(void) { return g_live_count; }

/* Stops every registered timer and releases the registry. Clock objects
   themselves belong to whoever created them. */
void clock_shutdown(void)
{
    for (int i = 0; i < g_live_count; ++i) clock_pause(g_live[i]);
    free(g_live);
    g_live      = NULL;
    g_live_count = 0;
    g_live_cap   = 0;
    g_active     = NULL;
}
