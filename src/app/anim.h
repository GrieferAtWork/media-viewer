#ifndef APP_ANIM_H
#define APP_ANIM_H

#include "definc.h"
//

#include "clock.h"
#include "image.h"
#include "loader.h"
#include "loaderthread.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   anim.c - playing one animation: an object per animated item.

   The object is opaque: its whole struct lives in anim.c and every field of it
   is private.

   References. anim_create returns an object with one reference, the owner's
   (media.c). A caller that uses the object across a call takes a temporary
   reference with anim_retain and hands it back with anim_release; the object and
   every buffer it owns are freed when the last reference goes. media_anim
   hands out the owner's pointer without a reference: UI thread only, and valid
   only while media.c still holds the item.

   Threads.
   - the UI thread creates the object, retires it, ticks the clock, seeks and
     harvests;
   - the loader thread pumps: it is the only decoder, and it holds a reference
     for the length of a pump pass, so a buffer is never freed while a decode is
     running.

   Buffers. While the object lives it owns the pixels of the item: a streamed run
   keeps the buffer the screen shows plus the pump's decode slot, a cached run
   one buffer per frame (the screen views one of them). anim_retire takes the
   screen's buffer into the object, so media.c stops touching it; the memory goes
   with the last reference.

   Playback owns the item's clock: the UI thread arms it on the window the item
    belongs to, and
   anim_tick feeds the accumulator the pump decodes against. Every entry point
   asserts the playback object it is handed; whether an item has one at all is
   what `media_anim` answers.
   -------------------------------------------------------------------------- */

typedef struct Anim Anim;

/* The playback object for `stage` of the media item `media`, whose first frame is
   already in `display`. NULL when the stage carries no animation. The caller owns
   the one reference. */
Anim* anim_create(struct Media* media, MediaStage* stage, Image* display,
                  Window* owner_window, bool start_playing);

/* Reference counting: the release that drops the last reference frees the
   object and every buffer it owns. */
Anim* anim_retain(Anim* anim);    // [lock]
void  anim_release(Anim* anim);   // [lock]

/* The UI thread: the item leaves the screen. The clock stops and the buffer the
   screen showed belongs to the object until it is freed. */
void  anim_retire(Anim* anim);    // [lock]

/* The loader thread: decode frames while the accumulator has one to ask for. */
void  anim_pump(Anim* anim);      // [lock]

/* The UI thread: the frame the pump produced lands on the screen. */
bool  anim_harvest(Anim* anim);   // [lock]

bool  anim_active(Anim* anim);    // [lock]
bool  anim_playing(Anim* anim);   // [lock]
bool  anim_playable(Anim* anim);  // [lock]
Clock* anim_clock(Anim* anim);    // [lock]
void  anim_set_playing(Anim* anim, bool playing); // [lock]
void  anim_toggle(Anim* anim);                    // [lock]
void  anim_tick(Anim* anim, int delta_ms);        // [lock]
void  anim_seek(Anim* anim, int index);           // [lock]
void  anim_step(Anim* anim, int direction);       // [lock]

/* The offset of the frame on screen from the first frame of the pass, in ms:
   the sum of the delays of the frames before it. A streamed run only holds the
   current frame, so a frame it has not decoded counts as long as the one on
   screen. */
int anim_frame_offset_ms(Anim* anim);   // [lock]



#ifndef WITHOUT_TESTS
/* true once the pump has produced every frame the clock asked for and the
   delivered frame is on screen. */
bool test_anim_wait_quiet(Anim* anim, int timeout_ms);   // [lock]
int  test_anim_frame_count(Anim* anim);                  // [lock]
int  test_anim_frame_index(Anim* anim);                  // [lock]
int  test_anim_frame_delay(Anim* anim);                  // [lock]
bool test_anim_streaming(Anim* anim);                    // [lock]
int  test_anim_playback_buffers(Anim* anim);             // [lock]
#endif // !WITHOUT_TESTS
#endif /* APP_ANIM_H */
