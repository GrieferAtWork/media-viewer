# The text pane

`src/app/textview.c`, `src/app/textview.h`

A text media is not painted into the composite buffer. It is a Scintilla child
window (window class `"Scintilla"`, its own GDI surface) of the main window.
Every piece of pane state - handle, direct-call function, whether it holds a
document, whether it is shown - lives in this file, so a split-screen layout can
place the pane beside an image without touching media or image state.

## Creating it

`pane_create()` runs `Scintilla_RegisterClasses(GetModuleHandleW(NULL))` once and
creates the child window with `WS_CHILD` only - the pane is never visible until
a text media fills it, and never given focus. Its document is reached through
`SCI_GETDIRECTFUNCTION` / `SCI_GETDIRECTPOINTER`; every call goes through the
static `sci(msg, w, l)` wrapper. Its window procedure is then subclassed: the
original one is kept in `g_base_proc` and every message except the extra mouse
buttons goes to it. `textview_shutdown()` destroys the window and
calls `Scintilla_ReleaseResources()`.

## Lifetime

The pane exists only while a text media is on screen. `media_clear()` calls
`textview_hide()`, which destroys the pane window - Scintilla's `WM_NCDESTROY`
handling releases the editor object, its document and its render surface. The
next text media creates a new pane; the registered window class stays.

## Layout and visibility

`textview_layout(x, y, w, h)` shows the pane over a client-area rectangle and
clamps w/h to at least 1. `media_composite` gives it the whole media area
(`0, 0, client_w, area_h`) for a stand-alone text media, or the text pane of a
split-screen unit (`doc/split.md`) - the control-bar band is painted into the
composite beforehand. `textview_hide()` returns focus to the main window and
unloads the pane; `media_clear()` calls it whenever the current item changes.

`textview_has_document()` is true while the pane holds text; `textview_is_showing()`
additionally requires it to be visible.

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

`apply_style()` is the only place the pane's appearance is set, and it runs before
every document insert.

| driven by config | font (`font_name`, fallback "Consolas"), size (`font_size`, points - Scintilla scales it for DPI itself), text and pane colours (`text_fg`, `display_bg`) |
|---|---|
| literals in `apply_style()` | selection, caret-line, line-number and whitespace colours, caret blink and width, tab width, visible whitespace, tab drawing, the pad margin |

The base font, size and colours go to `STYLE_DEFAULT` and `SCI_STYLECLEARALL`
copies them into every other style; the line-number style is set after that.
Nothing else in the app reads these values - the pane's look is entirely this
function.

The pane's own behaviour: read-only document, `SC_EOL_LF`, word wrap, two margins
(`0` = line numbers, `1` = pad column). `set_number_margin()` sizes margin 0 with
`SCI_TEXTWIDTH` of the largest line number, so it grows with the line count.

## Keyboard

`src/app/window.c` routes `WM_KEYDOWN`/`WM_KEYUP` to `input_handle_key()` only
when `textview_is_focused()` is false. Scintilla takes focus on its own
`WM_LBUTTONDOWN`/`WM_RBUTTONDOWN`, so a click in the pane makes the caret own
the arrow keys; clicking a control bar button or navigating returns focus with
`SetFocus`.

`window.c` also answers `WM_NOTIFY` with `textview_handle_notify(lp)`. Only
input the pane reports as *not consumed by Scintilla* is dispatched, and the
only notification that means that is `SCN_KEY` (`ch` = the key code): a key with
no entry in Scintilla's key map (`w`, `a`, `s`, `d`, `o`, `+`, `f`, ...) runs
its binding as if the window had the focus. Consumed input - caret movement,
scrolling, typing (`SCN_CHARADDED`, `SCN_MODIFIED`, `SCN_UPDATEUI`, `SCN_ZOOM`)
- never reaches `input_handle_key()`. The other input notifications exist only
when the pane uses the feature behind them (sensitive margins, hotspots,
indicators, call tips, autocompletion or user lists, a dwell time), and the pane
uses none of them, so they are ignored.

Stock Scintilla sends `SCN_KEY` on GTK only; `src/external/scintilla/src/win32/ScintillaWin.cxx`
is patched so `ScintillaWin::KeyMessage` calls `NotifyKey(wParam, modifiers)`
before passing an unconsumed key to `DefWindowProc`.

## Mouse

The pointer over the pane sends its mouse messages to the pane. `pane_window_proc`
intercepts `WM_XBUTTONDOWN`, `WM_XBUTTONDBLCLK` and `WM_XBUTTONUP`: the press and
the double-click run `input_handle_x_button()` with the position converted from
pane client coordinates to main-window client coordinates (the binding rules read
the client area), the release is swallowed, and nothing reaches Scintilla - the
same treatment the main window gives them. Every other message goes to the
original procedure.

## System messages

`window.c` forwards `WM_SETTINGCHANGE`, `WM_SYSCOLORCHANGE` and `WM_DPICHANGED`
to the pane through `textview_forward_message(msg, wp, lp)`: Scintilla reads the
mouse settings, the colour scheme and the monitor resolution from them. With no
pane there is nothing to forward to.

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
| `test_textview_wraps_words()` | `SCI_GETWRAPMODE` is `SC_WRAP_WORD` |
| `test_textview_paint()` | `WM_PAINT` to the pane: wrapping is computed while drawing, so this lays the text out |
| `test_textview_display_lines()` | the sum of `SCI_WRAPCOUNT` over the lines - the rows the document occupies |
| `test_textview_first_visible_line()` / `test_textview_scroll_to_line(line)` | read and set `SCI_GETFIRSTVISIBLELINE` |
| `test_textview_send_key(vk)` | a `WM_KEYDOWN`/`WM_KEYUP` pair sent to the pane window |
| `test_textview_caret_line()` / `test_textview_caret_column()` | where the caret is |
| `test_textview_line_highlight_on()` | `SCI_GETCARETLINEVISIBLE` |
| `test_textview_highlight_colour()` / `test_textview_document_colour()` | the caret line's back colour (`SC_ELEMENT_CARET_LINE_BACK`) and the document's own |
