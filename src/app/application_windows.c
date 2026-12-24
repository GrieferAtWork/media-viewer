#include "definc.h"

#include "application_windows.h"

#ifndef WITHOUT_TESTS

/* Every wrapper forwards to the system function it names; the app is not used
   yet. doc/rendering.md. */

HWND app_CreateWindowExW(Application* _app, DWORD dwExStyle, LPCWSTR lpClassName,
                         LPCWSTR lpWindowName, DWORD dwStyle, int X, int Y,
                         int nWidth, int nHeight, HWND hWndParent, HMENU hMenu,
                         HINSTANCE hInstance, LPVOID lpParam)
{
    (void)_app;
    return CreateWindowExW(dwExStyle, lpClassName, lpWindowName, dwStyle, X, Y,
                           nWidth, nHeight, hWndParent, hMenu, hInstance, lpParam);
}

BOOL app_DestroyWindow(Application* _app, HWND hWnd)
{
    (void)_app;
    return DestroyWindow(hWnd);
}

BOOL app_ShowWindow(Application* _app, HWND hWnd, int nCmdShow)
{
    (void)_app;
    return ShowWindow(hWnd, nCmdShow);
}

LONG_PTR app_GetWindowLongPtrW(Application* _app, HWND hWnd, int nIndex)
{
    (void)_app;
    return GetWindowLongPtrW(hWnd, nIndex);
}

LONG app_GetWindowLongW(Application* _app, HWND hWnd, int nIndex)
{
    (void)_app;
    return GetWindowLongW(hWnd, nIndex);
}

LONG_PTR app_SetWindowLongPtrW(Application* _app, HWND hWnd, int nIndex, LONG_PTR dwNewLong)
{
    (void)_app;
    return SetWindowLongPtrW(hWnd, nIndex, dwNewLong);
}

BOOL app_SetWindowPos(Application* _app, HWND hWnd, HWND hWndAfter, int X, int Y,
                      int nWidth, int nHeight, UINT uFlags)
{
    (void)_app;
    return SetWindowPos(hWnd, hWndAfter, X, Y, nWidth, nHeight, uFlags);
}

BOOL app_MoveWindow(Application* _app, HWND hWnd, int X, int Y, int nWidth,
                    int nHeight, BOOL bRepaint)
{
    (void)_app;
    return MoveWindow(hWnd, X, Y, nWidth, nHeight, bRepaint);
}

BOOL app_GetWindowRect(Application* _app, HWND hWnd, LPRECT lpRect)
{
    (void)_app;
    return GetWindowRect(hWnd, lpRect);
}

BOOL app_GetClientRect(Application* _app, HWND hWnd, LPRECT lpRect)
{
    (void)_app;
    return GetClientRect(hWnd, lpRect);
}

BOOL app_SetWindowTextW(Application* _app, HWND hWnd, LPCWSTR lpString)
{
    (void)_app;
    return SetWindowTextW(hWnd, lpString);
}

int app_GetWindowTextW(Application* _app, HWND hWnd, LPWSTR lpString, int nMaxCount)
{
    (void)_app;
    return GetWindowTextW(hWnd, lpString, nMaxCount);
}

int app_GetWindowTextLengthW(Application* _app, HWND hWnd)
{
    (void)_app;
    return GetWindowTextLengthW(hWnd);
}

BOOL app_InvalidateRect(Application* _app, HWND hWnd, CONST RECT* lpRect, BOOL bErase)
{
    (void)_app;
    return InvalidateRect(hWnd, lpRect, bErase);
}

BOOL app_RedrawWindow(Application* _app, HWND hWnd, CONST RECT* lprcUpdate,
                      HRGN hrgnUpdate, UINT flags)
{
    (void)_app;
    return RedrawWindow(hWnd, lprcUpdate, hrgnUpdate, flags);
}

HDC app_BeginPaint(Application* _app, HWND hWnd, PAINTSTRUCT* lpPaint)
{
    (void)_app;
    return BeginPaint(hWnd, lpPaint);
}

BOOL app_EndPaint(Application* _app, HWND hWnd, CONST PAINTSTRUCT* lpPaint)
{
    (void)_app;
    return EndPaint(hWnd, lpPaint);
}

LRESULT app_DefWindowProcW(Application* _app, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    (void)_app;
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

LRESULT app_CallWindowProcW(Application* _app, WNDPROC lpPrevWndFunc, HWND hWnd,
                            UINT Msg, WPARAM wParam, LPARAM lParam)
{
    (void)_app;
    return CallWindowProcW(lpPrevWndFunc, hWnd, Msg, wParam, lParam);
}

BOOL app_GetMessageW(Application* _app, MSG* lpMsg, HWND hWnd,
                     UINT wMsgFilterMin, UINT wMsgFilterMax)
{
    (void)_app;
    return GetMessageW(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax);
}

BOOL app_PeekMessageW(Application* _app, MSG* lpMsg, HWND hWnd,
                      UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg)
{
    (void)_app;
    return PeekMessageW(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, wRemoveMsg);
}

BOOL app_PostMessageW(Application* _app, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    (void)_app;
    return PostMessageW(hWnd, Msg, wParam, lParam);
}

LRESULT app_SendMessageW(Application* _app, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    (void)_app;
    return SendMessageW(hWnd, Msg, wParam, lParam);
}

HWND app_GetWindow(Application* _app, HWND hWnd, UINT uCmd)
{
    (void)_app;
    return GetWindow(hWnd, uCmd);
}

HWND app_GetParent(Application* _app, HWND hWnd)
{
    (void)_app;
    return GetParent(hWnd);
}

BOOL app_IsWindow(Application* _app, HWND hWnd)
{
    (void)_app;
    return IsWindow(hWnd);
}

BOOL app_IsWindowVisible(Application* _app, HWND hWnd)
{
    (void)_app;
    return IsWindowVisible(hWnd);
}

BOOL app_IsWindowEnabled(Application* _app, HWND hWnd)
{
    (void)_app;
    return IsWindowEnabled(hWnd);
}

BOOL app_EnableWindow(Application* _app, HWND hWnd, BOOL bEnable)
{
    (void)_app;
    return EnableWindow(hWnd, bEnable);
}

BOOL app_IsChild(Application* _app, HWND hWndParent, HWND hWnd)
{
    (void)_app;
    return IsChild(hWndParent, hWnd);
}

BOOL app_IsIconic(Application* _app, HWND hWnd)
{
    (void)_app;
    return IsIconic(hWnd);
}

BOOL app_GetWindowPlacement(Application* _app, HWND hWnd, WINDOWPLACEMENT* lpwndpl)
{
    (void)_app;
    return GetWindowPlacement(hWnd, lpwndpl);
}

HWND app_GetFocus(Application* _app)
{
    (void)_app;
    return GetFocus();
}

HWND app_SetFocus(Application* _app, HWND hWnd)
{
    (void)_app;
    return SetFocus(hWnd);
}

HWND app_SetCapture(Application* _app, HWND hWnd)
{
    (void)_app;
    return SetCapture(hWnd);
}

DWORD app_GetWindowThreadProcessId(Application* _app, HWND hWnd, LPDWORD lpdwProcessId)
{
    (void)_app;
    return GetWindowThreadProcessId(hWnd, lpdwProcessId);
}

BOOL app_ClientToScreen(Application* _app, HWND hWnd, LPPOINT lpPoint)
{
    (void)_app;
    return ClientToScreen(hWnd, lpPoint);
}

BOOL app_ScreenToClient(Application* _app, HWND hWnd, LPPOINT lpPoint)
{
    (void)_app;
    return ScreenToClient(hWnd, lpPoint);
}

HWND app_WindowFromPoint(Application* _app, POINT Point)
{
    (void)_app;
    return WindowFromPoint(Point);
}

int app_MapWindowPoints(Application* _app, HWND hWndFrom, HWND hWndTo,
                        LPPOINT lpPoints, UINT cPoints)
{
    (void)_app;
    return MapWindowPoints(hWndFrom, hWndTo, lpPoints, cPoints);
}

BOOL app_SetForegroundWindow(Application* _app, HWND hWnd)
{
    (void)_app;
    return SetForegroundWindow(hWnd);
}

int app_ScrollWindowEx(Application* _app, HWND hWnd, int dx, int dy,
                       CONST RECT* prcScroll, CONST RECT* prcClip, HRGN hrgnUpdate,
                       LPRECT prcUpdate, UINT flags)
{
    (void)_app;
    return ScrollWindowEx(hWnd, dx, dy, prcScroll, prcClip, hrgnUpdate, prcUpdate, flags);
}

int app_SetScrollInfo(Application* _app, HWND hWnd, int nBar,
                      CONST SCROLLINFO* lpsi, BOOL redraw)
{
    (void)_app;
    return SetScrollInfo(hWnd, nBar, lpsi, redraw);
}

BOOL app_GetScrollInfo(Application* _app, HWND hWnd, int nBar, SCROLLINFO* lpsi)
{
    (void)_app;
    return GetScrollInfo(hWnd, nBar, lpsi);
}

BOOL app_GetScrollBarInfo(Application* _app, HWND hWnd, LONG idObject, SCROLLBARINFO* psbi)
{
    (void)_app;
    return GetScrollBarInfo(hWnd, idObject, psbi);
}

UINT app_GetDpiForWindow(Application* _app, HWND hWnd)
{
    (void)_app;
    return GetDpiForWindow(hWnd);
}

HDC app_GetDC(Application* _app, HWND hWnd)
{
    (void)_app;
    return GetDC(hWnd);
}

int app_ReleaseDC(Application* _app, HWND hWnd, HDC hDC)
{
    (void)_app;
    return ReleaseDC(hWnd, hDC);
}

HMONITOR app_MonitorFromWindow(Application* _app, HWND hWnd, DWORD dwFlags)
{
    (void)_app;
    return MonitorFromWindow(hWnd, dwFlags);
}

HMONITOR app_MonitorFromPoint(Application* _app, POINT pt, DWORD dwFlags)
{
    (void)_app;
    return MonitorFromPoint(pt, dwFlags);
}

HDWP app_DeferWindowPos(Application* _app, HDWP hWinPosInfo, HWND hWnd,
                        HWND hWndInsertAfter, int x, int y, int cx, int cy, UINT uFlags)
{
    (void)_app;
    return DeferWindowPos(hWinPosInfo, hWnd, hWndInsertAfter, x, y, cx, cy, uFlags);
}

LRESULT app_DispatchMessageW(Application* _app, CONST MSG* lpMsg)
{
    (void)_app;
    return DispatchMessageW(lpMsg);
}

int app_GetClassNameW(Application* _app, HWND hWnd, LPWSTR lpClassName, int nMaxCount)
{
    (void)_app;
    return GetClassNameW(hWnd, lpClassName, nMaxCount);
}

int app_MessageBoxW(Application* _app, HWND hWnd, LPCWSTR lpText, LPCWSTR lpCaption,
                    UINT uType)
{
    (void)_app;
    return MessageBoxW(hWnd, lpText, lpCaption, uType);
}

#endif // !WITHOUT_TESTS
