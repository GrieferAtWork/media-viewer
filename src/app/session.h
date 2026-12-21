#ifndef APP_SESSION_H
#define APP_SESSION_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: defined by window.c */
#endif /* APP_WINDOW_FWD */

#ifndef APP_APPLICATION_FWD
#define APP_APPLICATION_FWD
typedef struct Application Application;   /* opaque: defined by application.c */
#endif /* APP_APPLICATION_FWD */

/* --------------------------------------------------------------------------
   session.c - what a session end writes down and a reboot-relaunch reads
   back: the window's placement, the media on screen (both sides of a split
   unit), and the whole view-order. The file is binary: a fixed header of
   int32 fields followed by length-prefixed UTF-8 paths. doc/session.md.
   -------------------------------------------------------------------------- */

typedef struct SessionSnapshot {
    bool  maximized;            /* the show state the window was left in */
    int   x, y;                /* outer origin of the restored window */
    int   client_w, client_h;   /* logical (96 dpi) client size: 0 when not measurable */

    char* shown;                /* [0..1] [owned] the file the media pane shows */
    char* description;          /* [0..1] [owned] the description side of a split unit: NULL without one */

    char** order;               /* [1..1] [owned] [0..order_count] [owned] the view-order, in order */
    int   order_count;
} SessionSnapshot;

/* <temp>\media-viewer-session-<pid>.bin: the file this process's session end
   writes. Heap string; the caller frees it. */
char* heap_session_filename_dbg(LEAK_DBG_PARAMS);
#define heap_session_filename() heap_session_filename_dbg(LEAK_DBG_HERE)

/* The file this app's session end writes: the one given to it, otherwise the
   process temp file. Heap string; the caller frees it. */
char* session_file_for(Application* app);

/* Read `path` into `snap`. `delete_after` removes the file once it has been read
   in full. false when the file cannot be read or is not a session file. */
bool session_read(const char* path, SessionSnapshot* snap, bool delete_after);
void session_fini(SessionSnapshot* snap);

/* Write the session of `window` to `path`. false when it cannot be written. */
bool session_write(Window* window, const char* path);

/* Make `snap` the content of `window`: its view-order and the media it shows.
   The window's geometry is applied before it is created. false when the
   snapshot carries no view-order. */
bool session_restore(Window* window, const SessionSnapshot* snap);

#endif /* APP_SESSION_H */
