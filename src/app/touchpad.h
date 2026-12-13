#ifndef APP_TOUCHPAD_H
#define APP_TOUCHPAD_H

#include "definc.h"

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include "config.h"   /* Config: the switch that opens the pad */
#include "dynlib/hid.h" /* LibHid: the HidP entry points the packet parser needs */

/* --------------------------------------------------------------------------
   touchpad.h - a precision touchpad: init/open register it with raw input,
   close/fini undo that. Each WM_INPUT carries one HID packet; packets of a
   report are reassembled into a frame of contacts handed to the sink set at init.
   doc/touchpad.md.
   -------------------------------------------------------------------------- */

/* One contact as the pad reports it: position in pad units, tip down or not. */
typedef struct TouchPointerValue {
    ULONG id;
    ULONG x;
    ULONG y;
    bool pressed;
} TouchPointerValue;

/* Receives one completed frame: the contacts of a report in id order, and the
   logical maxima of the pad surface in the same units as the coordinates. */
typedef void (*TouchpadFrameSink)(const TouchPointerValue points[], size_t count,
                                  ULONG max_x, ULONG max_y, void* ctx);

/* The hook and the per-device parsing state. Defined in touchpad.c. */
typedef struct TouchpadCtx TouchpadCtx;

/* One pad. Its members belong to touchpad.c. */
typedef struct Touchpad {
    TouchpadCtx*      _ctx;        /* [0..1] [owned] the hook and the devices it has parsed */
    TouchpadFrameSink _sink;       /* [1..1] where a completed frame goes */
    void*             _sink_ctx;   /* [0..1] handed to that sink */
    const Config*     _config;     /* [1..1] [const] the app's settings */
    const LibHid*     _hid;        /* [0..1] the bound hid.dll; NULL while it is unavailable */
} Touchpad;

/* Prepare a pad whose completed frames go to `sink`, with `sink_ctx`. */
void touchpad_init(Touchpad* t, TouchpadFrameSink sink, void* sink_ctx);

/* Close this pad's hook, free the parsing state it built and end the instance. */
void touchpad_fini(Touchpad* t);

/* Register this pad with `hwnd`: reports arrive whatever window has the focus.
   Returns false when the filter could not be registered. Opening a pad that is
   already open is a no-op. In self-test mode the open state is tracked but
   nothing is registered, so pad reports never reach a test. */
bool touchpad_open(Touchpad* t, HWND hwnd, const Config* cfg);

/* Remove the registration and drop the frames half collected so far. */
void touchpad_close(Touchpad* t);

/* One WM_INPUT destined for this pad. */
void touchpad_handle_input(Touchpad* t, HRAWINPUT raw_input);

/* Is this pad's filter registered? */
bool touchpad_is_open(const Touchpad* t);

#endif
