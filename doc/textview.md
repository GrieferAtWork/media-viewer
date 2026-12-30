# The text pane

`src/app/textview.c`, `src/app/textview.h`

A text media is not painted into the composite buffer: it is a Scintilla child window
(class `"Scintilla"`, its own GDI surface) of the main window. A pane is a `TextView`
holding all of its state, so several panes can live in one process. The owner supplies
the storage — `media.c` embeds it in `Media._textview` — and `textview_init` fills it.

`textview.c` itself has no state beyond a lock and a count of live panes: the first
pane calls `Scintilla_RegisterClasses(GetModuleHandleW(NULL))`, the last calls
`Scintilla_ReleaseResources()`; `test_textview_instance_count()` reports the count.

## Initializing and finishing a pane

| call | effect |
|---|---|
| `textview_init(tv, owner_window)` | asserts both arguments, zeroes `tv`, registers the class if this is the first pane, then makes the `WS_CHILD` pane window under the owning window's `HWND` and takes its `SCI_GETDIRECTFUNCTION` / `SCI_GETDIRECTPOINTER`. false when either step fails, leaving `tv` all zero. |
| `textview_hide(tv)` | destroys the pane window and clears the document. The object stays: the next document reopens the window. |
| `textview_fini(tv)` | hides the pane and ends the instance; releases Scintilla's resources when it was the last live pane. Storage whose pane never opened has no window to destroy. |
| `textview_send_to_back(tv, above)` | `SetWindowPos(..., HWND_BOTTOM, ...)` with `SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE`: the pane stays where it is but sits under every other child of the window. `above` is then moved under the pane, so the pane ends up just above it. Does nothing when the pane has no window. |

The pane window procedure is subclassed: `tv->_base_proc` keeps Scintilla's own
procedure and every message except the extra mouse buttons goes to it. The
pane object is found inside that procedure through `GWLP_USERDATA`. Every
`TextView` member is private to `textview.c` (leading underscore).

## Lifetime in the viewer

Each `Media` embeds its pane in `_textview`, live only while the item's kind is
`KIND_TEXT`; `media_textview(media)` returns NULL otherwise. The item initializes the
pane when a document arrives and retires it with `media_clear(media)`, so a pane exists
only while the item that filled it is on screen. Scintilla's `WM_NCDESTROY` handling
releases the editor object, document and render surface. `window.c` and `input.c` reach
a pane only through `render_textview()` and only when one is there.

## Layout and visibility

`textview_layout(tv, x, y, w, h)` shows the pane over a client-area rectangle and
clamps w/h to at least 1. `media_composite` gives it the whole display area for
a stand-alone text media, or the text pane of a
split-screen unit (`doc/split.md`) - the control-bar band is painted into the
composite beforehand. `textview_hide(tv)` returns focus to the parent window and
unloads the pane.

`textview_has_document(tv)` is true while the pane holds text;
`test_textview_is_showing(tv)` additionally requires it to be visible.
`test_textview_handle(tv)` is the pane window, or NULL while it is hidden.

## The document: `textview_set_text(tv, const TextDoc* doc)`

```c
typedef struct TextDoc { char* data; size_t len; } TextDoc;   /* data: [0..len] [owned] */
```

The bytes are UTF-8 with LF line endings, produced by the text handler
`dec_txt_read` (`src/app/decoder/dec_txt.c`, `doc/decoders/txt.md`). NUL bytes are part of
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

`apply_style(tv)` is the only place a pane's appearance is set, and it runs before
every document insert.

| driven by config | font (`font_name`, fallback "Consolas"), size (`font_size`, points - Scintilla scales it for DPI itself), text and pane colours (`text_fg`, `display_bg`), selection (`text-selection-color`), caret line (`text-line-highlight`), caret (`text-caret-alpha`, `-blink-ms`, `-width`), tab width (`text-tab-width`), the line-number style (`text-number-color`, `text-number-background`, `text-number-pad`) and the whitespace glyph (`text-whitespace-color`, `text-whitespace-size`) |
|---|---|
| literals in `apply_style()` | read-only document, `SC_EOL_LF`, word wrap, `SCWS_VISIBLEALWAYS`, `SCTD_LONGARROW`, the zero edge margins |

Margin and caret sizes are pane pixels: Scintilla uses them as given.

The base font, size and colours go to `STYLE_DEFAULT` and `SCI_STYLECLEARALL`
copies them into every other style; the line-number style is set after that.
Nothing else in the app reads these values - the pane's look is entirely this
function.

The pane's own behaviour: read-only document, `SC_EOL_LF`, word wrap, two margins
(`0`: the number column, sized from the line count plus `text-number-pad`; `1`: the pad column itself).

## Where the caret and the selection are

`textview_selection_range(tv, &l1, &c1, &l2, &c2)` returns false when nothing is
selected, otherwise the two ends as 1-based line/column pairs, the earlier end
first. `textview_caret_line(tv)` is the caret's 1-based line, or 0 when the pane
is hidden, holds no document or does not have focus - without focus Scintilla
draws no caret. Both read `SCI_GETSELECTIONSTART`/`SCI_GETSELECTIONEND` and
`SCI_GETCOLUMN`.

`textview_top_line(tv)` is the 0-based document line at the top of the pane, 0
when the pane holds no document (`SCI_GETFIRSTVISIBLELINE`).
`textview_set_top_line(tv, line)` scrolls to that line and puts the caret at its
start, clamped to the line count.

## Keyboard

`window.c` routes `WM_KEYDOWN`/`WM_KEYUP` to `input_handle_key()` only when
`textview_is_focused(render_textview())` is false. Scintilla takes focus on its own
`WM_LBUTTONDOWN`/`WM_RBUTTONDOWN`, so a click in the pane makes the caret own
the arrow keys; clicking a control bar button or navigating returns focus with
`SetFocus`.

`window.c` also answers `WM_NOTIFY` with `textview_handle_notify` on the pane
`render_textview()` hands out, when there is one: a notification is only answered by
the pane whose window sent it. Only input the pane reports as *not consumed by
Scintilla* is dispatched, and the only notification that means that is `SCN_KEY`
(`ch` = the key code): a key with no entry in Scintilla's key map (`w`, `s`, `o`,
`f`, ...) runs its binding as if the window had the focus. The lookup uses the
modifier state of the physical keyboard, so an otherwise unconsumed key is
consumed in combination: `Ctrl+A`, `Ctrl+C`, `Ctrl+D`, `Ctrl+L`, `Ctrl+T`,
`Ctrl+U`, `Ctrl+V`, `Ctrl+X`, `Ctrl+Y`, `Ctrl+Z`, `Ctrl+[`, `Ctrl+]`, `Ctrl+/`,
`Ctrl+\`.
Consumed input - caret movement, scrolling, typing (`SCN_CHARADDED`,
`SCN_MODIFIED`, `SCN_UPDATEUI`, `SCN_ZOOM`) - never reaches `input_handle_key()`.
The other input notifications exist only when the pane uses the feature behind
them (sensitive margins, hotspots, indicators, call tips, autocompletion or user
lists, a dwell time), and the pane uses none of them, so they are ignored.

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
to the pane `render_textview()` hands out, when there is one: Scintilla reads the mouse settings,
the colour scheme and the monitor resolution from them. With no pane there is
nothing to forward to.

## Build

`build.bat` links `src/external/scintilla/lib/scintilla-d.lib` (or
`scintilla-r.lib` for the release build), building it with
`src/external/scintilla/build.bat` (with `--release` for the release build) when
it is missing; the sources include `../external/scintilla/include/Scintilla.h` by
relative path. Both variants are compiled with the CRT of the configuration that
links them (`/MTd` for the debug binary, `/MT` for the release one), so no
`/NODEFAULTLIB` is needed.

## Self-test observables

Every one of them takes the pane it is asking about.

| function | proves |
|---|---|
| `test_textview_handle(tv)` | the pane window exists |
| `test_textview_line_count(tv)` | the document Scintilla holds |
| `test_textview_number_margin(tv)` | the number margin is sized |
| `test_textview_text(tv)` | a `TextDoc` copy of the document (caller frees `data`) |
| `test_textview_focus(tv)` / `test_textview_clear_focus(tv)` | put focus in/away from the pane |
| `test_textview_wraps_words(tv)` | `SCI_GETWRAPMODE` is `SC_WRAP_WORD` |
| `test_textview_paint(tv)` | `WM_PAINT` to the pane: wrapping is computed while drawing, so this lays the text out |
| `test_textview_display_lines(tv)` | the sum of `SCI_WRAPCOUNT` over the lines - the rows the document occupies |
| `test_textview_first_visible_line(tv)` / `test_textview_scroll_to_line(tv, line)` | read and set `SCI_GETFIRSTVISIBLELINE` |
| `test_textview_send_command(tv, command)` | a Scintilla command sent straight to the pane (`SCI_HOME`, `SCI_LINEUP`, ...) - steadier than a key, since the key map reads the physical modifier state |
| `test_textview_set_caret(tv, position)` / `test_textview_select(tv, from, to)` | put the caret at a document position, or select the range `[from,to)` |
| `test_textview_caret_line(tv)` / `test_textview_caret_column(tv)` | where the caret is |
| `test_textview_line_highlight_on(tv)` | `SCI_GETCARETLINEVISIBLE` |
| `test_textview_highlight_colour(tv)` / `test_textview_document_colour(tv)` | the caret line's back colour (`SC_ELEMENT_CARET_LINE_BACK`) and the document's own |
| `test_textview_instance_count()` | how many panes are alive |

Tests: T11.31 two panes created at once keep their own window, document,
position and notifications; T11.32 the `"Scintilla"` window class exists exactly
while at least one pane is alive (register with the first, release with the last,
register again with the next).
