#ifndef APP_CLOCK_H
#define APP_CLOCK_H

#include "definc.h"
//

#include <stdbool.h>
/* --------------------------------------------------------------------------
   clock.c - the media clock.
   Exactly one clock exists, and only while an animation or video is playing:
   it is deleted on pause and for still images and text.
   In self-test mode no OS timer is created: tests advance the clock with
   clock_advance().
   -------------------------------------------------------------------------- */

void      clock_create(void (*tick)(void* ctx, int delta_ms), void* ctx);
void      clock_advance(int delta_ms);
void      clock_pause(void);
void      clock_resume(void);
void      clock_delete(void);

void      clock_set_interval(int ms);  /* tick spacing; re-arms a running timer */
int       test_clock_interval_ms(void);     /* 0 when no clock exists                */

bool      test_clock_exists(void);         /* false when nothing is playing       */
long long test_clock_now_ms(void);         /* elapsed time of the current clock   */

#endif
