#ifndef APP_APPLICATION_WINDOWS_H
#define APP_APPLICATION_WINDOWS_H

#include "application.h"
#include <windows.h>

/* --------------------------------------------------------------------------
 * application_windows.c - every window operation the app performs goes through
 * an app_* wrapper whose first argument is the app the operation belongs to.
 * A call made inside a message procedure has no object in reach and passes
 * mainthread_try_getapp(). In a build without the self-test suite the wrappers
 * are macros that call the system function directly, and mainthread_try_getapp()
 * is only valid written inline as the first argument of such a wrapper: a build
 * without the wrappers has no function to call it.
 * -------------------------------------------------------------------------- */

#ifdef WITHOUT_TESTS
#define mainthread_try_getapp()              MUST_NOT_RESOLVE_WITHOUT_TESTS
#define app_CreateWindowExW(app, ...)        CreateWindowExW(__VA_ARGS__)
#define app_DestroyWindow(app, ...)          DestroyWindow(__VA_ARGS__)
#define app_ShowWindow(app, ...)             ShowWindow(__VA_ARGS__)
#define app_GetWindowLongPtrW(app, ...)      GetWindowLongPtrW(__VA_ARGS__)
#define app_GetWindowLongW(app, ...)         GetWindowLongW(__VA_ARGS__)
#define app_SetWindowLongPtrW(app, ...)      SetWindowLongPtrW(__VA_ARGS__)
#define app_SetWindowPos(app, ...)           SetWindowPos(__VA_ARGS__)
#define app_MoveWindow(app, ...)             MoveWindow(__VA_ARGS__)
#define app_GetWindowRect(app, ...)          GetWindowRect(__VA_ARGS__)
#define app_GetClientRect(app, ...)          GetClientRect(__VA_ARGS__)
#define app_SetWindowTextW(app, ...)         SetWindowTextW(__VA_ARGS__)
#define app_GetWindowTextW(app, ...)         GetWindowTextW(__VA_ARGS__)
#define app_GetWindowTextLengthW(app, ...)   GetWindowTextLengthW(__VA_ARGS__)
#define app_InvalidateRect(app, ...)         InvalidateRect(__VA_ARGS__)
#define app_RedrawWindow(app, ...)           RedrawWindow(__VA_ARGS__)
#define app_BeginPaint(app, ...)             BeginPaint(__VA_ARGS__)
#define app_EndPaint(app, ...)               EndPaint(__VA_ARGS__)
#define app_DefWindowProcW(app, ...)         DefWindowProcW(__VA_ARGS__)
#define app_CallWindowProcW(app, ...)        CallWindowProcW(__VA_ARGS__)
#define app_GetMessageW(app, ...)            GetMessageW(__VA_ARGS__)
#define app_PeekMessageW(app, ...)           PeekMessageW(__VA_ARGS__)
#define app_PostMessageW(app, ...)           PostMessageW(__VA_ARGS__)
#define app_SendMessageW(app, ...)           SendMessageW(__VA_ARGS__)
#define app_GetWindow(app, ...)              GetWindow(__VA_ARGS__)
#define app_GetParent(app, ...)              GetParent(__VA_ARGS__)
#define app_IsWindow(app, ...)               IsWindow(__VA_ARGS__)
#define app_IsWindowVisible(app, ...)        IsWindowVisible(__VA_ARGS__)
#define app_IsWindowEnabled(app, ...)        IsWindowEnabled(__VA_ARGS__)
#define app_EnableWindow(app, ...)           EnableWindow(__VA_ARGS__)
#define app_IsChild(app, ...)                IsChild(__VA_ARGS__)
#define app_IsIconic(app, ...)               IsIconic(__VA_ARGS__)
#define app_GetWindowPlacement(app, ...)     GetWindowPlacement(__VA_ARGS__)
#define app_GetFocus(app)                    GetFocus()
#define app_SetFocus(app, ...)               SetFocus(__VA_ARGS__)
#define app_SetCapture(app, ...)             SetCapture(__VA_ARGS__)
#define app_GetCapture(app)                  GetCapture()
#define app_ReleaseCapture(app)              ReleaseCapture()
#define app_GetWindowThreadProcessId(app, ...) GetWindowThreadProcessId(__VA_ARGS__)
#define app_ClientToScreen(app, ...)         ClientToScreen(__VA_ARGS__)
#define app_ScreenToClient(app, ...)         ScreenToClient(__VA_ARGS__)
#define app_WindowFromPoint(app, ...)        WindowFromPoint(__VA_ARGS__)
#define app_MapWindowPoints(app, ...)        MapWindowPoints(__VA_ARGS__)
#define app_SetForegroundWindow(app, ...)    SetForegroundWindow(__VA_ARGS__)
#define app_ScrollWindowEx(app, ...)         ScrollWindowEx(__VA_ARGS__)
#define app_SetScrollInfo(app, ...)          SetScrollInfo(__VA_ARGS__)
#define app_GetScrollInfo(app, ...)          GetScrollInfo(__VA_ARGS__)
#define app_GetScrollBarInfo(app, ...)       GetScrollBarInfo(__VA_ARGS__)
#define app_GetDpiForWindow(app, ...)        GetDpiForWindow(__VA_ARGS__)
#define app_GetDC(app, ...)                  GetDC(__VA_ARGS__)
#define app_ReleaseDC(app, ...)              ReleaseDC(__VA_ARGS__)
#define app_MonitorFromWindow(app, ...)      MonitorFromWindow(__VA_ARGS__)
#define app_MonitorFromPoint(app, ...)       MonitorFromPoint(__VA_ARGS__)
#define app_DeferWindowPos(app, ...)         DeferWindowPos(__VA_ARGS__)
#define app_DispatchMessageW(app, ...)       DispatchMessageW(__VA_ARGS__)
#define app_GetClassNameW(app, ...)          GetClassNameW(__VA_ARGS__)
#define app_MessageBoxW(app, ...)            MessageBoxW(__VA_ARGS__)
#define app_GetTickCount64(app)              GetTickCount64()
#else // WITHOUT_TESTS
/* Returns the same as `test_app()` in selftest mode.
 * Outside of selftest mode, returns a dummy application with `fake_windows=false`.
 * Use in calls to functions below when the caller is the "main" thread (or in self-
 * test mode, the thread that started the test)
 *
 * ONLY use for the calls below, and ONLY do so:
 * - written inline as the first argument of the call (never stored in a variable)
 * - when the application is not available by some other means
 * - and when you are being called by the "main" (UI) thread
 *
 * Example: WNDPROC callbacks
 *
 * WARNING: Outside of test-mode, or outside the "main" thread, the application
 *          returned here is the WRONG ONE -- only use as described above. */
Application* mainthread_try_getapp(void);

HWND      app_CreateWindowExW(Application* _app, DWORD dwExStyle, LPCWSTR lpClassName,
                              LPCWSTR lpWindowName, DWORD dwStyle, int X, int Y,
                              int nWidth, int nHeight, HWND hWndParent, HMENU hMenu,
                              HINSTANCE hInstance, LPVOID lpParam);
BOOL      app_DestroyWindow(Application* _app, HWND hWnd);
BOOL      app_ShowWindow(Application* _app, HWND hWnd, int nCmdShow);
LONG_PTR  app_GetWindowLongPtrW(Application* _app, HWND hWnd, int nIndex);
LONG      app_GetWindowLongW(Application* _app, HWND hWnd, int nIndex);
LONG_PTR  app_SetWindowLongPtrW(Application* _app, HWND hWnd, int nIndex, LONG_PTR dwNewLong);
BOOL      app_SetWindowPos(Application* _app, HWND hWnd, HWND hWndAfter, int X, int Y,
                           int nWidth, int nHeight, UINT uFlags);
BOOL      app_MoveWindow(Application* _app, HWND hWnd, int X, int Y, int nWidth,
                         int nHeight, BOOL bRepaint);
BOOL      app_GetWindowRect(Application* _app, HWND hWnd, LPRECT lpRect);
BOOL      app_GetClientRect(Application* _app, HWND hWnd, LPRECT lpRect);
BOOL      app_SetWindowTextW(Application* _app, HWND hWnd, LPCWSTR lpString);
int       app_GetWindowTextW(Application* _app, HWND hWnd, LPWSTR lpString, int nMaxCount);
int       app_GetWindowTextLengthW(Application* _app, HWND hWnd);
BOOL      app_InvalidateRect(Application* _app, HWND hWnd, CONST RECT* lpRect, BOOL bErase);
BOOL      app_RedrawWindow(Application* _app, HWND hWnd, CONST RECT* lprcUpdate,
                           HRGN hrgnUpdate, UINT flags);
HDC       app_BeginPaint(Application* _app, HWND hWnd, PAINTSTRUCT* lpPaint);
BOOL      app_EndPaint(Application* _app, HWND hWnd, CONST PAINTSTRUCT* lpPaint);
LRESULT   app_DefWindowProcW(Application* _app, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
LRESULT   app_CallWindowProcW(Application* _app, WNDPROC lpPrevWndFunc, HWND hWnd,
                              UINT Msg, WPARAM wParam, LPARAM lParam);
BOOL      app_GetMessageW(Application* _app, MSG* lpMsg, HWND hWnd,
                          UINT wMsgFilterMin, UINT wMsgFilterMax);
BOOL      app_PeekMessageW(Application* _app, MSG* lpMsg, HWND hWnd,
                           UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg);
BOOL      app_PostMessageW(Application* _app, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
LRESULT   app_SendMessageW(Application* _app, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
HWND      app_GetWindow(Application* _app, HWND hWnd, UINT uCmd);
HWND      app_GetParent(Application* _app, HWND hWnd);
BOOL      app_IsWindow(Application* _app, HWND hWnd);
BOOL      app_IsWindowVisible(Application* _app, HWND hWnd);
BOOL      app_IsWindowEnabled(Application* _app, HWND hWnd);
BOOL      app_EnableWindow(Application* _app, HWND hWnd, BOOL bEnable);
BOOL      app_IsChild(Application* _app, HWND hWndParent, HWND hWnd);
BOOL      app_IsIconic(Application* _app, HWND hWnd);
BOOL      app_GetWindowPlacement(Application* _app, HWND hWnd, WINDOWPLACEMENT* lpwndpl);
HWND      app_GetFocus(Application* _app);
HWND      app_SetFocus(Application* _app, HWND hWnd);
HWND      app_SetCapture(Application* _app, HWND hWnd);
HWND      app_GetCapture(Application* _app);
BOOL      app_ReleaseCapture(Application* _app);
DWORD     app_GetWindowThreadProcessId(Application* _app, HWND hWnd, LPDWORD lpdwProcessId);
BOOL      app_ClientToScreen(Application* _app, HWND hWnd, LPPOINT lpPoint);
BOOL      app_ScreenToClient(Application* _app, HWND hWnd, LPPOINT lpPoint);
HWND      app_WindowFromPoint(Application* _app, POINT Point);
int       app_MapWindowPoints(Application* _app, HWND hWndFrom, HWND hWndTo,
                              LPPOINT lpPoints, UINT cPoints);
BOOL      app_SetForegroundWindow(Application* _app, HWND hWnd);
int       app_ScrollWindowEx(Application* _app, HWND hWnd, int dx, int dy,
                             CONST RECT* prcScroll, CONST RECT* prcClip, HRGN hrgnUpdate,
                             LPRECT prcUpdate, UINT flags);
int       app_SetScrollInfo(Application* _app, HWND hWnd, int nBar,
                            CONST SCROLLINFO* lpsi, BOOL redraw);
BOOL      app_GetScrollInfo(Application* _app, HWND hWnd, int nBar, SCROLLINFO* lpsi);
BOOL      app_GetScrollBarInfo(Application* _app, HWND hWnd, LONG idObject, SCROLLBARINFO* psbi);
UINT      app_GetDpiForWindow(Application* _app, HWND hWnd);
HDC       app_GetDC(Application* _app, HWND hWnd);
int       app_ReleaseDC(Application* _app, HWND hWnd, HDC hDC);
HMONITOR  app_MonitorFromWindow(Application* _app, HWND hWnd, DWORD dwFlags);
HMONITOR  app_MonitorFromPoint(Application* _app, POINT pt, DWORD dwFlags);
HDWP      app_DeferWindowPos(Application* _app, HDWP hWinPosInfo, HWND hWnd,
                             HWND hWndInsertAfter, int x, int y, int cx, int cy, UINT uFlags);
LRESULT   app_DispatchMessageW(Application* _app, CONST MSG* lpMsg);
int       app_GetClassNameW(Application* _app, HWND hWnd, LPWSTR lpClassName, int nMaxCount);
int       app_MessageBoxW(Application* _app, HWND hWnd, LPCWSTR lpText, LPCWSTR lpCaption,
                          UINT uType);

/* The clock the app reads: the system's `GetTickCount64()`, or the tick a self-test
 * run set on the app (doc/win-wrappers.md). */
unsigned long long app_GetTickCount64(Application* _app);
#endif // !WITHOUT_TESTS

#endif
