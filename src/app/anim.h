#ifndef APP_ANIM_H
#define APP_ANIM_H

#include "definc.h"
//

#include "image.h"
#include "loader.h"
#include "loaderthread.h"
#include "clock.h"

/* --------------------------------------------------------------------------
    anim.c - playing the animation that is on screen.

    The clock ticks on the UI thread and the loader thread decodes: a tick feeds
    the frame accumulator and wakes the pump, the pump produces one frame and
    nudges the window, and the composite picks that frame up in the same pass
    that paints it.

    | shape    | frames in memory                                   |
    |----------|----------------------------------------------------|
    | streamed | the context's frame 0 + the frame on screen        |
    | cached   | one buffer per frame, filled as the file is read   |

    Playback owns the item's Clock: it runs while the item plays and is deleted
    the moment it is paused or the item stops being an animation, so a paused
    animation uses no CPU. A frame whose delay is FRAME_DELAY_FOREVER never ends:
    the item opens paused, gets no clock, and cannot be played.
    -------------------------------------------------------------------------- */

/* Takes over the stage's open context. Does nothing for a still image, a
   preview stage or media with a single frame; what the stage still owns is
   released by loader_clear_stage. */
void anim_open(MediaStage* stage, Image* display, bool start_playing);
void anim_close(void);

/* The loader thread's playback pump: decodes the frame the accumulator asked
   for, one at a time, until nothing is outstanding. */
void anim_pump(void);

/* Put the frame the pump delivered on screen. Returns true when one was there.
   Called by the UI thread inside its composite pass. */
bool anim_harvest(Image* display);

/* true once the pump has produced every frame the clock asked for and the
   delivered frame is on screen. Blocks on an event; timeout_ms bounds the wait. */
bool test_anim_wait_quiet(int timeout_ms);

/* Releases contexts the pump never got to. Runs when the loader thread is gone. */
void anim_close_pending(void);

bool anim_active(void);
bool anim_playing(void);
void anim_set_playing(bool playing);
void anim_toggle(void);

/* The clock playback owns: NULL while nothing plays. */
Clock* anim_clock(void);

/* true when the animation on screen can be started and stopped. A media whose
   frames never end - an icon's resolutions - has no play state at all: it is
   shown paused and cannot be unpaused. */
bool anim_playable(void);

int  test_anim_frame_count(void);
int  test_anim_frame_index(void);
int  test_anim_frame_delay(void);     /* ms the frame on screen is held    */
bool test_anim_streaming(void);
/* Pixel buffers playback itself holds: the frame on screen plus the pump's
   delivery slot when streamed, one Image per cached frame when a full load.
   The decoder context's canvas and its retained frame 0 are not counted. */
int  test_anim_playback_buffers(void);

/* Frame moves. anim_step wraps around the ends; anim_seek clamps to the range.
   Both work while paused and leave the playing state untouched. */
void anim_step(int direction);
void anim_seek(int index);

/* One clock tick: the frame accumulator advances by delta_ms and the pump is
   woken to produce what that time covers. */
void anim_tick(int delta_ms);

#endif
