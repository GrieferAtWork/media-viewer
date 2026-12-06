#ifndef APP_ICON_IDS_H
#define APP_ICON_IDS_H

/* --------------------------------------------------------------------------
   Resource ids of every icon src/app/res.rc embeds. rc uses these numbers as
   the resource names and icons.c looks the groups up by the same numbers.
   IDI_APP is 1: Explorer takes the first icon group of an executable, so the
   ids must be numeric and ordered for the application icon to be the one it
   shows. Commands without a glyph have no id.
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

#endif
