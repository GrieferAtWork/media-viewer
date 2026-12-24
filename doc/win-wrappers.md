# Window-call wrappers

Every `user32` window operation the app performs is written as `app_<Api>(app, ...)`:
the leading argument is the `Application` the call belongs to. `src/app/application_windows.h`
declares them, `src/app/application_windows.c` implements them.

## Which calls are wrapped

Only calls that take an `HWND` (plus `MessageBoxW`, which takes the window it is
shown against). Calls without a window - `RegisterClassW`, `AppendMenuW`,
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
