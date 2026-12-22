#ifndef APP_ICON_IDS_H
#define APP_ICON_IDS_H

/* --------------------------------------------------------------------------
   Icon resource ids embedded by res.rc; icons.c looks the groups up by the same
   numbers. IDI_APP is 1, so Explorer shows the application icon. Commands
   without a glyph have no id.
   -------------------------------------------------------------------------- */

#define IDI_APP              1

#define CMD_ICON_PREV            2
#define CMD_ICON_NEXT            3
#define CMD_ICON_FULLSCREEN      4
#define CMD_ICON_EXIT_FULLSCREEN 5
#define CMD_ICON_RENAME          6
#define CMD_ICON_SHOW_IN_EXPLORER 7
#define CMD_ICON_ZOOM_CYCLE      8
#define CMD_ICON_ZOOM_IN         9
#define CMD_ICON_ZOOM_OUT        10
#define CMD_ICON_PAN_LEFT        11
#define CMD_ICON_PAN_RIGHT       12
#define CMD_ICON_PAN_UP          13
#define CMD_ICON_PAN_DOWN        14
#define CMD_ICON_PLAY_PAUSE      15
#define CMD_ICON_PREV_FRAME      16
#define CMD_ICON_NEXT_FRAME      17
#define CMD_ICON_VOLUME_UP       18
#define CMD_ICON_VOLUME_DOWN     19
#define CMD_ICON_VOLUME_MUTE     20
#define CMD_ICON_SETTINGS        21
#define CMD_ICON_OPEN_EXTERNALLY 22
#define CMD_ICON_RELOAD          23
#define CMD_ICON_COPY_FILENAME   24
#define CMD_ICON_COPY_REFERENCE  25
#define CMD_ICON_MOVE_TO_TRASH   26
#define CMD_ICON_CLOSE           27
#define CMD_ICON_SEEK_BACK       28
#define CMD_ICON_SEEK_FORWARD    29

/* The zoom-rule glyphs: the four special modes and the mark of a custom
   level. CMD_ICON_ZOOM_CUSTOM belongs to no command - the control bar draws
   it when the zoom is a level of its own. */
#define CMD_ICON_ZOOM_AUTO        30
#define CMD_ICON_ZOOM_FIT         31
#define CMD_ICON_ZOOM_FILL        32
#define CMD_ICON_ZOOM_HUNDRED     33
#define CMD_ICON_ZOOM_CUSTOM      34

/* The glyph of "Enter fullscreen": four arrows diverging towards the monitor's
   corners. It belongs to no control-bar button, only to the menu entry. */
#define CMD_ICON_ENTER_FULLSCREEN 35

/* The glyph of a label-only menu entry that groups the pan commands: the
   four-way arrow. It belongs to no command. */
#define CMD_ICON_PAN              36

/* The glyph of the "Layers" menu entry: three stacked sheets. */
#define CMD_ICON_LAYERS           37

/* The mark of a layer that is painted: a tick. It belongs to no command; the
   layer entries of the menu use it, and a hidden layer has no glyph at all. */
#define CMD_ICON_LAYER_ON         38

/* The mark of a layer selection that differs from the file's own: a solid disc
   in the top-right corner of a glyph. It belongs to no command. */
#define CMD_ICON_LAYER_MARK       39

/* The glyphs of the two playback commands: the run started (CMD_PLAY) and the
    run stopped (CMD_PAUSE). The bar's play/pause button and the play/pause
    sub-menu entries carry one of them, whichever the state calls for. */
#define CMD_ICON_PLAY             40
#define CMD_ICON_PAUSE            41

/* Highest icon resource id; the glyph cache in icons.c is sized by it. */
#define ICON_ID_MAX               41

#endif
