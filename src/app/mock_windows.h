#ifndef APP_MOCK_WINDOWS_H
#define APP_MOCK_WINDOWS_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>

#include "application.h"

/* --------------------------------------------------------------------------
   mock_windows.c - stand-in windows for the self-test. When an app runs with
   `fake_windows`, every app_* wrapper whose handle belongs to its mock table
   (application_windows.c) calls the functions below instead of the system one.
   A mock window holds what a real one holds for this app: geometry, style,
   title, children, a message queue and a client-area pixel buffer. Nothing is
   displayed: there is no compositor, no window manager and no z-order against
   other processes. doc/win-wrappers.md.
   -------------------------------------------------------------------------- */

#ifndef WITHOUT_TESTS

typedef struct MockWindow  MockWindow;   /* opaque: defined by mock_windows.c */
typedef struct MockWindows MockWindows;  /* opaque: the app's mock window table */

/* The app a mock call runs on: the one handed in, or the app of the test the
   calling thread is running when no app is in reach. NULL outside a self-test. */
Application* mock_app(Application* app);

/* true when the app runs with fake windows at all. */
bool mock_on(Application* app);

/* The mock window behind `hwnd`: NULL when the handle is not one of this app's
   fake windows (a handle of 0, a destroyed one, or a real window). */
MockWindow* mock_window(Application* app, HWND hwnd);

/* true when this call goes to the mock table: the app runs with fake windows and
   `hwnd` is one of them. A NULL handle is a call that does not name a window
   (creating one, reading the queue), so it stays on the mock side. */
bool mock_here(Application* app, HWND hwnd);

/* Release every fake window of this app. Called by app_fini. */
void mock_release(Application* app);

/* The client area of a mock window, in its own coordinates. */
int mock_client_width(const MockWindow* m);
int mock_client_height(const MockWindow* m);

/* One entry per wrapped system call. Each returns what the system call would,
   with the reason for a failure in the thread's last error. */
HWND      mock_CreateWindowExW(Application* app, DWORD exstyle, LPCWSTR cls, LPCWSTR title,
                               DWORD style, int X, int Y, int W, int H, HWND parent,
                               HMENU menu, HINSTANCE instance, LPVOID param);
BOOL      mock_DestroyWindow(Application* app, HWND hwnd);
BOOL      mock_ShowWindow(Application* app, HWND hwnd, int cmd);
LONG_PTR  mock_GetWindowLongPtrW(Application* app, HWND hwnd, int index);
LONG_PTR  mock_SetWindowLongPtrW(Application* app, HWND hwnd, int index, LONG_PTR value);
BOOL      mock_SetWindowPos(Application* app, HWND hwnd, HWND after, int X, int Y,
                            int W, int H, UINT flags);
BOOL      mock_MoveWindow(Application* app, HWND hwnd, int X, int Y, int W, int H, BOOL repaint);
BOOL      mock_GetWindowRect(Application* app, HWND hwnd, LPRECT rect);
BOOL      mock_GetClientRect(Application* app, HWND hwnd, LPRECT rect);
BOOL      mock_SetWindowTextW(Application* app, HWND hwnd, LPCWSTR text);
int       mock_GetWindowTextW(Application* app, HWND hwnd, LPWSTR out, int max);
int       mock_GetWindowTextLengthW(Application* app, HWND hwnd);
BOOL      mock_InvalidateRect(Application* app, HWND hwnd, CONST RECT* rect, BOOL erase);
BOOL      mock_RedrawWindow(Application* app, HWND hwnd, CONST RECT* update, HRGN region, UINT flags);
HDC       mock_BeginPaint(Application* app, HWND hwnd, PAINTSTRUCT* paint);
BOOL      mock_EndPaint(Application* app, HWND hwnd, CONST PAINTSTRUCT* paint);
LRESULT   mock_DefWindowProcW(Application* app, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
LRESULT   mock_CallWindowProcW(Application* app, WNDPROC proc, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
BOOL      mock_GetMessageW(Application* app, MSG* msg, HWND hwnd, UINT lo, UINT hi);
BOOL      mock_PeekMessageW(Application* app, MSG* msg, HWND hwnd, UINT lo, UINT hi, UINT remove);
BOOL      mock_PostMessageW(Application* app, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
LRESULT   mock_SendMessageW(Application* app, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
HWND      mock_GetWindow(Application* app, HWND hwnd, UINT cmd);
HWND      mock_GetParent(Application* app, HWND hwnd);
BOOL      mock_IsWindow(Application* app, HWND hwnd);
BOOL      mock_IsWindowVisible(Application* app, HWND hwnd);
BOOL      mock_IsWindowEnabled(Application* app, HWND hwnd);
BOOL      mock_EnableWindow(Application* app, HWND hwnd, BOOL enable);
BOOL      mock_IsChild(Application* app, HWND parent, HWND child);
BOOL      mock_IsIconic(Application* app, HWND hwnd);
BOOL      mock_GetWindowPlacement(Application* app, HWND hwnd, WINDOWPLACEMENT* place);
HWND      mock_GetFocus(Application* app);
HWND      mock_SetFocus(Application* app, HWND hwnd);
HWND      mock_SetCapture(Application* app, HWND hwnd);
DWORD     mock_GetWindowThreadProcessId(Application* app, HWND hwnd, LPDWORD process);
BOOL      mock_ClientToScreen(Application* app, HWND hwnd, LPPOINT point);
BOOL      mock_ScreenToClient(Application* app, HWND hwnd, LPPOINT point);
HWND      mock_WindowFromPoint(Application* app, POINT point);
int       mock_MapWindowPoints(Application* app, HWND from, HWND to, LPPOINT points, UINT count);
BOOL      mock_SetForegroundWindow(Application* app, HWND hwnd);
int       mock_ScrollWindowEx(Application* app, HWND hwnd, int dx, int dy,
                              CONST RECT* scroll, CONST RECT* clip, HRGN region,
                              LPRECT update, UINT flags);
int       mock_SetScrollInfo(Application* app, HWND hwnd, int bar, CONST SCROLLINFO* info, BOOL redraw);
BOOL      mock_GetScrollInfo(Application* app, HWND hwnd, int bar, SCROLLINFO* info);
BOOL      mock_GetScrollBarInfo(Application* app, HWND hwnd, LONG object, SCROLLBARINFO* info);
UINT      mock_GetDpiForWindow(Application* app, HWND hwnd);
HDC       mock_GetDC(Application* app, HWND hwnd);
int       mock_ReleaseDC(Application* app, HWND hwnd, HDC dc);
HMONITOR  mock_MonitorFromWindow(Application* app, HWND hwnd, DWORD flags);
HMONITOR  mock_MonitorFromPoint(Application* app, POINT pt, DWORD flags);
HDWP      mock_DeferWindowPos(Application* app, HDWP defer, HWND hwnd, HWND after,
                              int x, int y, int cx, int cy, UINT flags);
LRESULT   mock_DispatchMessageW(Application* app, CONST MSG* msg);
int       mock_GetClassNameW(Application* app, HWND hwnd, LPWSTR out, int max);
int       mock_MessageBoxW(Application* app, HWND hwnd, LPCWSTR text, LPCWSTR caption, UINT type);

#endif // !WITHOUT_TESTS

#endif
