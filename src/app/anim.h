#ifndef APP_ANIM_H
#define APP_ANIM_H

#include "definc.h"

#include "image.h"
#include "loader.h"
#include "loaderthread.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   anim.c - playback of one animation. The object is opaque: its struct and all
   fields live in anim.c. The UI thread creates, ticks, seeks and retires it; the
   loader thread pumps and is the only decoder. References, buffers and thread
   rules: doc/anim.md.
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

/* The UI thread: the item leaves the screen. The buffer the screen showed
   belongs to the object until it is freed. */
void  anim_retire(Anim* anim);    // [lock]

/* The loader thread: decode frames while the accumulator has one to ask for.
   Only that thread runs a pump pass. */
void  anim_pump(Anim* anim);

/* The UI thread: the frame the pump produced lands on the screen. */
bool  anim_harvest(Anim* anim);   // [lock]

bool  anim_active(Anim* anim);                    // [lock]
bool  anim_playing(Anim* anim);                   // [lock]
bool  anim_playable(Anim* anim);                  // [lock]
int   anim_frame_delay_ms(Anim* anim);            // [lock] ms the frame on screen is held
void  anim_set_playing(Anim* anim, bool playing); // [lock]
void  anim_toggle(Anim* anim);                    // [lock]
void  anim_tick(Anim* anim, int delta_ms);        // [lock] feed elapsed time to the pump
void  anim_seek(Anim* anim, int index);           // [lock]
void  anim_step(Anim* anim, int direction);       // [lock]
void  anim_seek_ms(Anim* anim, int ms);           // [lock] the frame that plays at
                                                   /* `ms` from the start of the run */

/* The offset of the frame on screen from the first frame of the pass, in ms:
   the sum of the delays of the frames before it. A streamed run only holds the
   current frame, so a frame it has not decoded counts as long as the one on
   screen. */
int anim_frame_offset_ms(Anim* anim);   // [lock]

/* Index of the frame on screen, 0-based. */
int anim_current_frame(Anim* anim);     // [lock]

/* Number of frames in the run. */
int anim_frame_count(Anim* anim);       // [lock]

/* Length of one pass of the run in ms: the sum of every frame's delay. A delay
   of FRAME_DELAY_FOREVER (a frame that never advances) counts as nothing. */
int anim_total_ms(Anim* anim);          // [lock]

/* The UI thread: the visibility the frames of the run composite with. The frame
   on screen is read again with it. */
void anim_set_layers(Anim* anim, const LayerState* want, int count);  // [lock]



#ifndef WITHOUT_TESTS
/* true once the pump has produced every frame the run asks for and the
   delivered frame is on screen. */
bool test_anim_wait_quiet(Anim* anim, int timeout_ms);   // [lock]
bool test_anim_wait_delivered(Anim* anim, int timeout_ms); // [lock]
int  test_anim_frame_count(Anim* anim);                  // [lock]
int  test_anim_frame_index(Anim* anim);                  // [lock]
int  test_anim_frame_delay(Anim* anim);                  // [lock]
bool test_anim_streaming(Anim* anim);                    // [lock]
int  test_anim_playback_buffers(Anim* anim);             // [lock]
#endif // !WITHOUT_TESTS
#endif /* APP_ANIM_H */
