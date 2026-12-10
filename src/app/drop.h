#ifndef APP_DROP_H
#define APP_DROP_H

#include "definc.h"
#include "util.h"    /* Buf */

#include <windows.h>
#include <stdbool.h>
#include <oleidl.h>   /* IDropTarget */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   drop.c - the drop target of one window: the shell's WM_DROPFILES file list
   (DragAcceptFiles) and the OLE IDropTarget registered on the window. A dropped
   entry that is a file becomes the window's content, the same way a file given
   on the command line does. doc/drop.md.
   -------------------------------------------------------------------------- */

/* The bytes of one dropped file, pushed through a named pipe by the target's
   feeder thread. */
typedef struct DropFeed {
    HANDLE  _pipe;    /* [0..1] [owned] the write end of the pipe: taken by whoever closes it */
    Buf     _bits;    /* [owned] the contents, taken by the drop thread: released by the feeder */
    size_t  _written; /* bytes pushed into the pipe */
} DropFeed;

typedef struct DropTarget {
    IDropTarget  _iface;         /* [1..1] [const] the interface the shell calls: the first field, so the object itself is an IDropTarget */
    Window*      _owner_window;  /* [1..1] [const] the window drops land in */
    int          _ref_count;     /* references the drag-and-drop registration holds */
    bool         _registered;    /* RegisterDragDrop took this window */
    DWORD        _effect;        /* [0..1] the effect the current drag is allowed to have */
    DropFeed*    _feed;          /* [0..1] [owned] the drop being streamed into the window; NULL while nothing feeds */
    HANDLE       _feeder;        /* [0..1] [owned] the thread writing _feed into the pipe */
} DropTarget;

/* Make `window` accept dropped files: DragAcceptFiles for the shell's message,
   RegisterDragDrop for the OLE target. false when the OLE registration fails;
   the shell path still works then. */
bool drop_target_init(DropTarget* target, Window* window);
void drop_target_fini(DropTarget* target);

/* The file list WM_DROPFILES carries: the first entry that is a file, and not a
   directory, is opened. The handle is released. */
void drop_shell_files(Window* window, HDROP hdrop);

#ifndef WITHOUT_TESTS
/* The OLE target of this window; NULL when it is not registered. */
IDropTarget* test_window_drop_target(Window* window);
#endif // !WITHOUT_TESTS

#endif
