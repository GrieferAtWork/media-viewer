# The text pane

`src/app/textview.c`, `src/app/textview.h`

A text media is not painted into the composite buffer. It is a Scintilla child
window (window class `"Scintilla"`, its own GDI surface) of the main window.
Every piece of pane state - handle, direct-call function, whether it holds a
document, whether it is shown - lives in this file, so a split-screen layout can
place the pane beside an image without touching media or image state.

## Creating it

`pane_create()` runs `Scintilla_RegisterClasses(GetModuleHandle(NULL))` once and
creates the child window with `WS_CHILD` only - the pane is never visible until
a text media fills it, and never given focus. Its document is reached through
`SCI_GETDIRECTFUNCTION` / `SCI_GETDIRECTPOINTER`; every call goes through the
static `sci(msg, w, l)` wrapper. `textview_shutdown()` destroys the window and
calls `Scintilla_ReleaseResources()`.

## The document: `textview_set_text(const TextDoc* doc)`

```c
typedef struct TextDoc { char* data; size_t len; } TextDoc;
```

The bytes are UTF-8 with LF line endings, produced by the text handler
`dec_txt_read` (`src/app/dec_txt.c`, `doc/decoders.md`). NUL bytes are part of
the text, so `len` bounds the document; no function here treats it as a C
string.

`SCI_SETTEXT` stops at the first NUL, so the insert is `SCI_CLEARALL` followed by
`SCI_ADDTEXT(length, pointer)`. The document is read-only, which makes Scintilla
refuse the insert: `textview_set_text` unlocks it, clears, adds, and locks it
again. `SCI_GETLENGTH` after the insert is compared with `len` - a mismatch is an
error.

`decode_media` (`src/app/loaderthread.c`) opens the stream and calls the handler's
`text` entry point; the document travels to the UI thread in `MediaStage.text`
and `media_apply_stage`/`loader_clear_stage` own and free it.

## Style

| setting | source |
|---|---|
| font, size | `config()->font_name` (fallback "Consolas"), `font_size` scaled by `window_dpi()` |
| text/pane colour | `text_fg`, `display_bg` (also `STYLE_DEFAULT`) |
| caret line | `display_bg` shifted by 24 per channel in the opposite direction (`highlight_channel`) |
| fixed | read-only, `SC_EOL_LF`, `SC_WRAP_WORD`, tab width 4, caret period 0, margins left/right 0, margin 0 = `SC_MARGIN_NUMBER` |

`set_number_margin()` sizes the number margin as
`digits(line_count) * (font_px * 3 / 5) + 6`.

## Layout and visibility

`textview_layout(x, y, w, h)` shows the pane over a client-area rectangle and
clamps w/h to at least 1. `media_composite` gives it the whole media area
(`0, 0, client_w, area_h`) - the control-bar band is painted into the composite
beforehand. `textview_hide()` returns focus to the main window and hides the
pane; `media_clear()` calls it whenever the current item changes.

`textview_has_document()` is true while the pane holds text; `textview_is_showing()`
additionally requires it to be visible.

## Keyboard

`src/app/window.c` routes `WM_KEYDOWN`/`WM_KEYUP` to `input_handle_key()` only
when `textview_is_focused()` is false. Scintilla takes focus on its own
`WM_LBUTTONDOWN`/`WM_RBUTTONDOWN`, so a click in the pane makes the caret own
the arrow keys; clicking a control bar button or navigating returns focus with
`SetFocus`.

## Build

`build.bat` links `src/external/scintilla/lib/scintilla.lib`, building it with
`src/external/scintilla/build.bat` when it is missing; the sources include
`../external/scintilla/include/Scintilla.h` by relative path. That library carries
`/DEFAULTLIB:MSVCRT`; the debug binary links `/MTd`, so `build.bat` passes
`/NODEFAULTLIB:MSVCRT` to keep a single CRT.

## Self-test observables

| function | proves |
|---|---|
| `test_textview_handle()` | the pane window exists |
| `test_textview_line_count()` | the document Scintilla holds |
| `test_textview_number_margin()` | the number margin is sized |
| `test_textview_text()` | a `TextDoc` copy of the document (caller frees `data`) |
| `test_textview_focus()` / `test_textview_clear_focus()` | put focus in/away from the pane |
