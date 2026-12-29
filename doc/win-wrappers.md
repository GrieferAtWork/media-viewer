# Window-call wrappers

Every `user32` window operation the app performs is written as `app_<Api>(app, ...)`:
the leading argument is the `Application` the call belongs to. `src/app/application_windows.h`
declares them, `src/app/application_windows.c` implements them.

## Which calls are wrapped

Only calls that take an `HWND` (plus `MessageBoxW`, which takes the window it is
shown against, and `GetTickCount64`, whose clock a self-test run replaces with the
tick set on the app). Calls without a window - `RegisterClassW`, `AppendMenuW`,
`TrackMouseEvent`, `GetCursorPos`, `GetSystemMetrics`, COM interface calls such as
`IContextMenu::GetWindow` - are left as-is.

The set: `CreateWindowExW`, `DestroyWindow`, `ShowWindow`, `GetWindowLongPtrW`,
`GetWindowLongW`, `SetWindowLongPtrW`, `SetWindowPos`, `MoveWindow`, `GetWindowRect`,
`GetClientRect`, `SetWindowTextW`, `GetWindowTextW`, `GetWindowTextLengthW`,
`InvalidateRect`, `RedrawWindow`, `BeginPaint`, `EndPaint`, `DefWindowProcW`,
`CallWindowProcW`, `GetMessageW`, `PeekMessageW`, `PostMessageW`, `SendMessageW`,
`GetWindow`, `GetParent`, `IsWindow`, `IsWindowVisible`, `IsWindowEnabled`,
`EnableWindow`, `GetWindowPlacement`, `GetFocus`, `SetFocus`, `SetCapture`,
`GetWindowThreadProcessId`, `ClientToScreen`, `ScreenToClient`, `WindowFromPoint`,
`SetForegroundWindow`, `ScrollWindowEx`, `SetScrollInfo`, `GetScrollInfo`,
`GetScrollBarInfo`, `GetDpiForWindow`, `GetDC`, `ReleaseDC`, `MonitorFromWindow`,
`MonitorFromPoint`, `IsChild`, `MapWindowPoints`, `DeferWindowPos`,
`DispatchMessageW`, `GetClassNameW`, `MessageBoxW`.

## What the app argument holds

- The app that owns the window: `w->_app` in `window.c`, `s->_app` in the settings
  window, `a->_app` in the About window, `window_app(bar->_owner_window)` in the
  control bar, and so on.
- `NULL` when no app is in reach: before a message procedure has found its own
  object (`GetWindowLongPtrW(hwnd, GWLP_USERDATA)`), for windows the app does not
  own (Explorer windows in `vieworder_explorer.c`, other processes' windows in
  `settings_notify_window`), and for helpers that take only an `HWND`
  (`ui_bar.h`'s `control_is_shown`).

Object-taking helpers that need the app get it as a parameter rather than passing
`NULL`: `slider_set(UIBar* bar, ...)`, `client_origin(Application* app, ...)`,
`client_rect(Application* app, ...)`, `window_text_utf8(Application* app, ...)`,
`settings_window_text_utf8(Application* app, ...)`, `app_live_window(Application* app, ...)`.

## Builds without the self-test suite

`WITHOUT_TESTS` (the `Dist` configuration) replaces every wrapper with a variadic
macro that drops the app argument and calls the system function directly:

```c
#define app_CreateWindowExW(app, ...) CreateWindowExW(__VA_ARGS__)
```

`application_windows.c` is compiled only when the wrappers are real functions, so
the release binary contains no wrapper layer: the macro expands at the call site.

`mainthread_try_getapp()` is not a callable function in that build either: it is
`MUST_NOT_RESOLVE_WITHOUT_TESTS`. It may therefore appear only as the first
argument of an `app_<Api>` call written inline on the same line; assigning it to a
variable, or passing it to anything that is not a wrapped window call, does not
compile. Where the owning object is in reach (`s->_app`, `a->_app`, ...), use it
instead.

## Fake windows

`Application.fake_windows` (false by default) makes every wrapper call
`mock_<Api>(app, ...)` instead of the system function. The self-test turns it on
for every test (`test_attempt`); `--real-windows` skips that, and a test
registered with `REAL_UNIT_TEST`/`REAL_INTEGRATION_TEST` keeps system windows for
its own attempt, since the flag is set before its window is created.

`src/app/mock_windows.c` implements the stand-in windows; `mock_windows.h`
declares them. A mock window holds what a real one holds for this app: geometry,
style bits, title, class, children, focus/capture, a message queue and a client
area as an in-memory BGRA buffer. There is no compositor: nothing is displayed.

- Handles are table positions: `app->mock` is a `MockWindows*`, handle `n` is the
  (n-1)th entry. `mock_window_of(app, hwnd)` returns the window behind a handle.
- A top-level mock window's non-client thickness (`frame`, `caption`) comes from
  `AdjustWindowRectExForDpi` for its style at `GetDpiForSystem()`, the DPI every mock
  window reports, so outer and client sizes relate the way the system's do. A window
  that is not `WS_CHILD` keeps its own screen position, even when it is owned by
  another window.
- A mouse message (`WM_MOUSEMOVE`, the press/release/double-click of the left, right,
  middle or X button) posted or sent to a window while another window holds the
  capture is delivered to the capturing window instead, its coordinates converted to
  that window's client frame.
- The pointer messages of a digitizer (`WM_POINTERDOWN`, `WM_POINTERUP`,
  `WM_POINTERUPDATE`, `WM_POINTERENTER`, `WM_POINTERLEAVE`) come from the system:
  posting one is refused (`FALSE`, `GetLastError()` = `ERROR_INVALID_MESSAGE`), so
  tests reach a window procedure with `SendMessageW`.
- The table is built on first use by the first mock call of that app
  (`InterlockedCompareExchangePointer`; a thread whose table loses is freed).
  `mock_release(app)` empties it, called by `app_fini`.
- `MockWindows.lock` is a `CRITICAL_SECTION` (reentrant) that guards the table and
  every window's fields. It is held only while the table itself is read or changed:
  a window procedure the mock calls runs with it released, so app code that waits
  on another lock (a loader, a pane) cannot deadlock against a helper thread that
  posts to the mock queue. The static helpers inside `mock_windows.c` do not take
  it: their callers hold it.
- A window procedure handed to `mock_CallWindowProcW` is called only when it
  lives in the exe image; a stock control procedure runs through the mock's
  default procedure instead, since a fake handle means nothing to it.
- `DestroyWindow` sends `WM_DESTROY` then `WM_NCDESTROY` to the window and its
  children, deepest first, before the table entry is removed; `mock_release` does
  the same for every window still standing.
- A procedure that keeps its own state in the window through the system calls
  (`Scintilla`, the text pane) cannot run against a fake handle: it stores its
  instance with `SetWindowLongPtrW` and reads it back with the unwrapped system
  function. Tests that display a text pane are registered `REAL_*`. So are the
  phase-42 tests, whose media pane hosts a Direct3D swap chain.
- Failures are reported the system way: the function returns false/0 and
  `GetLastError()` holds the reason (`ERROR_INVALID_HANDLE` for an unknown
  handle, and so on).
- The default procedure emulates the stock controls the app uses: buttons
  (`WM_COMMAND`/`BN_CLICKED` to the parent, checkbox toggling), track bars
  (range, position, thumb and channel rects, `WM_HSCROLL` on a click), tab strips
  (caption rects, `WM_NOTIFY`/`TCN_SELCHANGE` to the parent on a caption click),
  combo boxes, spin buttons, scroll bars, `WM_SETICON`/`WM_GETICON`, `WM_SETFONT`,
  `WM_GETTEXT`. `WM_PAINT` is generated for a window whose client area is dirty
  rather than posted, and only for a window visible with every parent visible.
  `PeekMessageW`/`GetMessageW` take a message off the queue only when `PM_REMOVE`
  is in the flags.
