#ifndef APP_CLOCK_H
#define APP_CLOCK_H

#include "definc.h"
//

/* --------------------------------------------------------------------------
   clock.c - the media clock.
   A clock object exists only while an animation or video is playing; it is
   deleted on pause and for still images and text.
   In self-test mode no OS timer is created: tests advance the clock with
   clock_advance().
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
