#ifndef APP_CLOCK_H
#define APP_CLOCK_H

#include "definc.h"
//

/* --------------------------------------------------------------------------
   clock.c - the media clock.

   Rendering is event-driven: a clock object exists only while an animation
   or video is actually playing, and it is deleted when paused or when the
   current media is a still image / text. That is the mechanism that keeps
   idle CPU usage at 0%.

   In self-test mode there is no OS timer at all: tests advance the clock
   explicitly with clock_advance(), which is the "manual clock" the test
   suite needs (no sleeps, no polling).
   -------------------------------------------------------------------------- */

typedef struct Clock Clock;

Clock* clock_create(void (*tick)(void* ctx, int delta_ms), void* ctx);
void   clock_advance(Clock* c, int delta_ms);
void   clock_pause(Clock* c);
void   clock_resume(Clock* c);
void   clock_delete(Clock* c);

Clock* clock_active(void);          /* the clock driving the current media */
long long clock_now_ms(void);
int      clock_live_count(void);    /* how many clocks currently exist */

void     clock_set_active(Clock* c);
void     clock_shutdown(void);      /* stops every timer and empties the registry */

#endif
