#ifndef APP_POSSTORE_H
#define APP_POSSTORE_H

#include "definc.h"

#include <stdbool.h>
#include "config.h"   /* Config: which positions are remembered */
#include "loader.h"   /* LayerState: the visibility of one layer of a picture */

/* --------------------------------------------------------------------------
   posstore.c - where each file was last left: the playback position of a video
   or animation, and the caret plus the top-most visible line of a text file.
   One sqlite database sits beside the exe, named after it; it is created the
   first time a position is written. Its tables come from an ordered list of
   migrations. doc/posstore.md.
   -------------------------------------------------------------------------- */

/* The store for one database. */
typedef struct PosStore PosStore;

/* Where playback stopped inside a file. `position_ms` is the offset from the
   start; `duration_ms` is what the file reported at that moment (0 when the
   container gives no length). */
typedef struct PlayPos {
    int position_ms;
    int duration_ms;
} PlayPos;

/* Where a text document was last read: the caret's 0-based line and character
   column, and the 0-based document line at the top of the pane. */
typedef struct TextPos {
    int caret_line;
    int caret_column;
    int first_visible_line;
} TextPos;

/* Where an animation's run stopped: the 0-based index of the frame on screen
   and the number of frames in the pass. A streamed run holds only the current
   frame, so its stop is a frame, not a millisecond offset. */
typedef struct FramePos {
    int frame_index;
    int frame_count;
} FramePos;

/* The layer visibility a layered file was left with: one byte per layer, in the
   order the file lists its layers. */
typedef struct LayerVis {
    bool* visible;    /* [1..1] [owned] [0..count] */
    int   count;
} LayerVis;

/* A store for one database. `path` NULL takes the sidecar named after the exe
   (`<exe>.db`). NULL when the object cannot be allocated. */
PosStore* posstore_create(const char* path, Config* cfg);
void      posstore_destroy(PosStore* store);

/* The database file this store writes to. */
const char* posstore_path(const PosStore* store);

/* Record a position. false when the database could not be brought up or the
   write failed; a failure never stops the viewer. */
bool posstore_save_play(PosStore* store, const char* path,
                        int position_ms, int duration_ms);   // [lock]
bool posstore_save_text(PosStore* store, const char* path, const TextPos* pos); // [lock]
bool posstore_save_frame(PosStore* store, const char* path, const FramePos* pos); // [lock]

/* true when this file has a stored position. A stored position at or past the
   end of the file is not returned: the file starts from the beginning again. */
bool posstore_load_play(PosStore* store, const char* path, PlayPos* out);  // [lock]
bool posstore_load_text(PosStore* store, const char* path, TextPos* out);  // [lock]
bool posstore_load_frame(PosStore* store, const char* path, FramePos* out); // [lock]

/* Record, read back and forget the layer visibility a layered file was left
   with. `layers` are the layers in file order; only their `visible` member is
   stored. A stored visibility that equals the file's own is no different from
   having none, so it is deleted rather than saved. */
bool posstore_save_layers(PosStore* store, const char* path,
                          const LayerState* layers, int count);   // [lock]
bool posstore_load_layers(PosStore* store, const char* path, LayerVis* out); // [lock]
bool posstore_delete_layers(PosStore* store, const char* path);   // [lock]

/* true when remembering that kind of position is switched on in the config. */
bool posstore_wants_video_positions(Config* cfg);   // [lock]
bool posstore_wants_text_positions(Config* cfg);    // [lock]
bool posstore_wants_layer_states(Config* cfg);      // [lock]


#ifndef WITHOUT_TESTS
/* Rows in each table, after the tables exist. */
int  test_posstore_play_count(PosStore* store);    // [lock]
int  test_posstore_text_count(PosStore* store);    // [lock]
int  test_posstore_frame_count(PosStore* store);   // [lock]
int  test_posstore_layer_count(PosStore* store);   // [lock]

/* Rows of the migration table. */
int  test_posstore_migration_count(PosStore* store); // [lock]

/* Empty every position table. false when the database could not be brought up. */
bool test_posstore_clear(PosStore* store);         // [lock]

/* Point the store at `path`: the open handle is closed, the next use opens the
   new file. false when the path could not be copied. */
bool test_posstore_set_path(PosStore* store, const char* path); // [lock]

/* The number of migrations the app knows about. */
int  test_posstore_migration_total(void);
#endif // !WITHOUT_TESTS
#endif /* APP_POSSTORE_H */
