#include "definc.h"

#include "application_windows.h"
#include "mock_windows.h"
#include "stubs.h"    /* stubs_active() */

#ifndef WITHOUT_TESTS

/* Every wrapper either goes to the system or to the app's mock window table:
 * an app with `fake_windows` only ever has fake windows, so the switch is the
 * flag alone. doc/win-wrappers.md. */

#define MOCK() (_app->fake_windows)

HWND app_CreateWindowExW(Application* _app, DWORD dwExStyle, LPCWSTR lpClassName,
                         LPCWSTR lpWindowName, DWORD dwStyle, int X, int Y,
                         int nWidth, int nHeight, HWND hWndParent, HMENU hMenu,
                         HINSTANCE hInstance, LPVOID lpParam)
{
    app_assert(_app != NULL);
    if (MOCK())
        return mock_CreateWindowExW(_app, dwExStyle, lpClassName, lpWindowName, dwStyle,
                                    X, Y, nWidth, nHeight, hWndParent, hMenu, hInstance, lpParam);
    return CreateWindowExW(dwExStyle, lpClassName, lpWindowName, dwStyle, X, Y,
                           nWidth, nHeight, hWndParent, hMenu, hInstance, lpParam);
}

BOOL app_DestroyWindow(Application* _app, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_DestroyWindow(_app, hWnd);
    return DestroyWindow(hWnd);
}

BOOL app_ShowWindow(Application* _app, HWND hWnd, int nCmdShow)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_ShowWindow(_app, hWnd, nCmdShow);
    return ShowWindow(hWnd, nCmdShow);
}

LONG_PTR app_GetWindowLongPtrW(Application* _app, HWND hWnd, int nIndex)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetWindowLongPtrW(_app, hWnd, nIndex);
    return GetWindowLongPtrW(hWnd, nIndex);
}

LONG app_GetWindowLongW(Application* _app, HWND hWnd, int nIndex)
{
    app_assert(_app != NULL);
    if (MOCK()) return (LONG)mock_GetWindowLongPtrW(_app, hWnd, nIndex);
    return GetWindowLongW(hWnd, nIndex);
}

LONG_PTR app_SetWindowLongPtrW(Application* _app, HWND hWnd, int nIndex, LONG_PTR dwNewLong)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_SetWindowLongPtrW(_app, hWnd, nIndex, dwNewLong);
    return SetWindowLongPtrW(hWnd, nIndex, dwNewLong);
}

BOOL app_SetWindowPos(Application* _app, HWND hWnd, HWND hWndAfter, int X, int Y,
                      int nWidth, int nHeight, UINT uFlags)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_SetWindowPos(_app, hWnd, hWndAfter, X, Y, nWidth, nHeight, uFlags);
    return SetWindowPos(hWnd, hWndAfter, X, Y, nWidth, nHeight, uFlags);
}

BOOL app_MoveWindow(Application* _app, HWND hWnd, int X, int Y, int nWidth,
                    int nHeight, BOOL bRepaint)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_MoveWindow(_app, hWnd, X, Y, nWidth, nHeight, bRepaint);
    return MoveWindow(hWnd, X, Y, nWidth, nHeight, bRepaint);
}

BOOL app_GetWindowRect(Application* _app, HWND hWnd, LPRECT lpRect)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetWindowRect(_app, hWnd, lpRect);
    return GetWindowRect(hWnd, lpRect);
}

BOOL app_GetClientRect(Application* _app, HWND hWnd, LPRECT lpRect)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetClientRect(_app, hWnd, lpRect);
    return GetClientRect(hWnd, lpRect);
}

BOOL app_SetWindowTextW(Application* _app, HWND hWnd, LPCWSTR lpString)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_SetWindowTextW(_app, hWnd, lpString);
    return SetWindowTextW(hWnd, lpString);
}

int app_GetWindowTextW(Application* _app, HWND hWnd, LPWSTR lpString, int nMaxCount)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetWindowTextW(_app, hWnd, lpString, nMaxCount);
    return GetWindowTextW(hWnd, lpString, nMaxCount);
}

int app_GetWindowTextLengthW(Application* _app, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetWindowTextLengthW(_app, hWnd);
    return GetWindowTextLengthW(hWnd);
}

BOOL app_InvalidateRect(Application* _app, HWND hWnd, CONST RECT* lpRect, BOOL bErase)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_InvalidateRect(_app, hWnd, lpRect, bErase);
    return InvalidateRect(hWnd, lpRect, bErase);
}

BOOL app_RedrawWindow(Application* _app, HWND hWnd, CONST RECT* lprcUpdate,
                      HRGN hrgnUpdate, UINT flags)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_RedrawWindow(_app, hWnd, lprcUpdate, hrgnUpdate, flags);
    return RedrawWindow(hWnd, lprcUpdate, hrgnUpdate, flags);
}

HDC app_BeginPaint(Application* _app, HWND hWnd, PAINTSTRUCT* lpPaint)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_BeginPaint(_app, hWnd, lpPaint);
    return BeginPaint(hWnd, lpPaint);
}

BOOL app_EndPaint(Application* _app, HWND hWnd, CONST PAINTSTRUCT* lpPaint)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_EndPaint(_app, hWnd, lpPaint);
    return EndPaint(hWnd, lpPaint);
}

LRESULT app_DefWindowProcW(Application* _app, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_DefWindowProcW(_app, hWnd, Msg, wParam, lParam);
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

LRESULT app_CallWindowProcW(Application* _app, WNDPROC lpPrevWndFunc, HWND hWnd,
                            UINT Msg, WPARAM wParam, LPARAM lParam)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_CallWindowProcW(_app, lpPrevWndFunc, hWnd, Msg, wParam, lParam);
    return CallWindowProcW(lpPrevWndFunc, hWnd, Msg, wParam, lParam);
}

BOOL app_GetMessageW(Application* _app, MSG* lpMsg, HWND hWnd,
                     UINT wMsgFilterMin, UINT wMsgFilterMax)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetMessageW(_app, lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax);
    return GetMessageW(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax);
}

BOOL app_PeekMessageW(Application* _app, MSG* lpMsg, HWND hWnd,
                      UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_PeekMessageW(_app, lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, wRemoveMsg);
    return PeekMessageW(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, wRemoveMsg);
}

BOOL app_PostMessageW(Application* _app, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_PostMessageW(_app, hWnd, Msg, wParam, lParam);
    return PostMessageW(hWnd, Msg, wParam, lParam);
}

LRESULT app_SendMessageW(Application* _app, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_SendMessageW(_app, hWnd, Msg, wParam, lParam);
    return SendMessageW(hWnd, Msg, wParam, lParam);
}

HWND app_GetWindow(Application* _app, HWND hWnd, UINT uCmd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetWindow(_app, hWnd, uCmd);
    return GetWindow(hWnd, uCmd);
}

HWND app_GetParent(Application* _app, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetParent(_app, hWnd);
    return GetParent(hWnd);
}

BOOL app_IsWindow(Application* _app, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_IsWindow(_app, hWnd);
    return IsWindow(hWnd);
}

BOOL app_IsWindowVisible(Application* _app, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_IsWindowVisible(_app, hWnd);
    return IsWindowVisible(hWnd);
}

BOOL app_IsWindowEnabled(Application* _app, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_IsWindowEnabled(_app, hWnd);
    return IsWindowEnabled(hWnd);
}

BOOL app_EnableWindow(Application* _app, HWND hWnd, BOOL bEnable)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_EnableWindow(_app, hWnd, bEnable);
    return EnableWindow(hWnd, bEnable);
}

BOOL app_IsChild(Application* _app, HWND hWndParent, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_IsChild(_app, hWndParent, hWnd);
    return IsChild(hWndParent, hWnd);
}

BOOL app_IsIconic(Application* _app, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_IsIconic(_app, hWnd);
    return IsIconic(hWnd);
}

BOOL app_GetWindowPlacement(Application* _app, HWND hWnd, WINDOWPLACEMENT* lpwndpl)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetWindowPlacement(_app, hWnd, lpwndpl);
    return GetWindowPlacement(hWnd, lpwndpl);
}

HWND app_GetFocus(Application* _app)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetFocus(_app);
    return GetFocus();
}

HWND app_SetFocus(Application* _app, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_SetFocus(_app, hWnd);
    return SetFocus(hWnd);
}

HWND app_SetCapture(Application* _app, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_SetCapture(_app, hWnd);
    return SetCapture(hWnd);
}

HWND app_GetCapture(Application* _app)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetCapture(_app);
    return GetCapture();
}

BOOL app_ReleaseCapture(Application* _app)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_ReleaseCapture(_app);
    return ReleaseCapture();
}

DWORD app_GetWindowThreadProcessId(Application* _app, HWND hWnd, LPDWORD lpdwProcessId)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetWindowThreadProcessId(_app, hWnd, lpdwProcessId);
    return GetWindowThreadProcessId(hWnd, lpdwProcessId);
}

BOOL app_ClientToScreen(Application* _app, HWND hWnd, LPPOINT lpPoint)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_ClientToScreen(_app, hWnd, lpPoint);
    return ClientToScreen(hWnd, lpPoint);
}

BOOL app_ScreenToClient(Application* _app, HWND hWnd, LPPOINT lpPoint)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_ScreenToClient(_app, hWnd, lpPoint);
    return ScreenToClient(hWnd, lpPoint);
}

HWND app_WindowFromPoint(Application* _app, POINT Point)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_WindowFromPoint(_app, Point);
    return WindowFromPoint(Point);
}

int app_MapWindowPoints(Application* _app, HWND hWndFrom, HWND hWndTo,
                        LPPOINT lpPoints, UINT cPoints)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_MapWindowPoints(_app, hWndFrom, hWndTo, lpPoints, cPoints);
    return MapWindowPoints(hWndFrom, hWndTo, lpPoints, cPoints);
}

BOOL app_SetForegroundWindow(Application* _app, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_SetForegroundWindow(_app, hWnd);
    return SetForegroundWindow(hWnd);
}

int app_ScrollWindowEx(Application* _app, HWND hWnd, int dx, int dy,
                       CONST RECT* prcScroll, CONST RECT* prcClip, HRGN hrgnUpdate,
                       LPRECT prcUpdate, UINT flags)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_ScrollWindowEx(_app, hWnd, dx, dy, prcScroll, prcClip,
                                              hrgnUpdate, prcUpdate, flags);
    return ScrollWindowEx(hWnd, dx, dy, prcScroll, prcClip, hrgnUpdate, prcUpdate, flags);
}

int app_SetScrollInfo(Application* _app, HWND hWnd, int nBar,
                      CONST SCROLLINFO* lpsi, BOOL redraw)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_SetScrollInfo(_app, hWnd, nBar, lpsi, redraw);
    return SetScrollInfo(hWnd, nBar, lpsi, redraw);
}

BOOL app_GetScrollInfo(Application* _app, HWND hWnd, int nBar, SCROLLINFO* lpsi)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetScrollInfo(_app, hWnd, nBar, lpsi);
    return GetScrollInfo(hWnd, nBar, lpsi);
}

BOOL app_GetScrollBarInfo(Application* _app, HWND hWnd, LONG idObject, SCROLLBARINFO* psbi)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetScrollBarInfo(_app, hWnd, idObject, psbi);
    return GetScrollBarInfo(hWnd, idObject, psbi);
}

UINT app_GetDpiForWindow(Application* _app, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetDpiForWindow(_app, hWnd);
    return GetDpiForWindow(hWnd);
}

HDC app_GetDC(Application* _app, HWND hWnd)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetDC(_app, hWnd);
    return GetDC(hWnd);
}

int app_ReleaseDC(Application* _app, HWND hWnd, HDC hDC)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_ReleaseDC(_app, hWnd, hDC);
    return ReleaseDC(hWnd, hDC);
}

HMONITOR app_MonitorFromWindow(Application* _app, HWND hWnd, DWORD dwFlags)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_MonitorFromWindow(_app, hWnd, dwFlags);
    return MonitorFromWindow(hWnd, dwFlags);
}

HMONITOR app_MonitorFromPoint(Application* _app, POINT pt, DWORD dwFlags)
{
    app_assert(_app != NULL);
    return MonitorFromPoint(pt, dwFlags);
}

HDWP app_DeferWindowPos(Application* _app, HDWP hWinPosInfo, HWND hWnd,
                        HWND hWndInsertAfter, int x, int y, int cx, int cy, UINT uFlags)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_DeferWindowPos(_app, hWinPosInfo, hWnd, hWndInsertAfter,
                                              x, y, cx, cy, uFlags);
    return DeferWindowPos(hWinPosInfo, hWnd, hWndInsertAfter, x, y, cx, cy, uFlags);
}

LRESULT app_DispatchMessageW(Application* _app, CONST MSG* lpMsg)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_DispatchMessageW(_app, lpMsg);
    return DispatchMessageW(lpMsg);
}

int app_GetClassNameW(Application* _app, HWND hWnd, LPWSTR lpClassName, int nMaxCount)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_GetClassNameW(_app, hWnd, lpClassName, nMaxCount);
    return GetClassNameW(hWnd, lpClassName, nMaxCount);
}

int app_MessageBoxW(Application* _app, HWND hWnd, LPCWSTR lpText, LPCWSTR lpCaption,
                    UINT uType)
{
    app_assert(_app != NULL);
    if (MOCK()) return mock_MessageBoxW(_app, hWnd, lpText, lpCaption, uType);
    return MessageBoxW(hWnd, lpText, lpCaption, uType);
}

/* The clock the app reads: while the self-test runs it is the tick the test set on
 * the app, so a measurement made in a test is reproducible. */
unsigned long long app_GetTickCount64(Application* _app)
{
    app_assert(_app != NULL);
    if (stubs_active()) return _app->tick_count;
    return GetTickCount64();
}

#endif // !WITHOUT_TESTS
