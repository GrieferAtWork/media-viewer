/* scintilla_smoketest.c - Scintilla embedded in a GDI window, driven from C.

 * Client area: the editor pane (window class "Scintilla") above a control bar.
 * The bar holds an Exit button and a read-out of the editor state. Everything the
 * pane does - wrap, margins, caret line, styles, text - is set and read through
 * SCI_* messages sent to the editor's direct function. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "../../external/scintilla/include/Scintilla.h"

#define BAR_HEIGHT 40
#define BTN_EXIT   1001

static HWND s_edit;         /* the Scintilla pane */
static HWND s_exit;         /* Exit button */
static HFONT s_bar_font;
static SciFnDirect s_fn;
static sptr_t s_ptr;

static const char k_sample[] =
	"Scintilla smoke test: the pane above is a Scintilla editor.\n"
	"Margin 0 is SC_MARGIN_NUMBER, so it shows the line numbers.\n"
	"The caret line is highlighted and the caret itself is solid.\n"
	"Word wrap is on. This line is long enough to break at the window edge, and "
	"a wrapped continuation is still the same logical line, so GetLineCount does "
	"not change when the pane is resized.\n"
	"Tabs\texpand\tto\tfour\tcolumns.\n"
	"UTF-8 through the byte buffer: caf\u00e9, \u03c9, \u2192 arrow.\n";

static sptr_t sci(unsigned int msg, uptr_t wParam, sptr_t lParam) {
	return s_fn ? s_fn(s_ptr, msg, wParam, lParam) : 0;
}

static const char *wrap_name(int mode) {
	switch (mode) {
		case SC_WRAP_WORD: return "word";
		case SC_WRAP_CHAR: return "char";
		case SC_WRAP_WHITESPACE: return "whitespace";
		default: return "none";
	}
}

static void bar_text(char *out, size_t cap) {
	sptr_t pos = sci(SCI_GETCURRENTPOS, 0, 0);
	snprintf(out, cap,
		"lines=%d  wrap=%s  first visible=%d  caret=%d:%d  modified=%s",
		(int)sci(SCI_GETLINECOUNT, 0, 0),
		wrap_name((int)sci(SCI_GETWRAPMODE, 0, 0)),
		(int)sci(SCI_GETFIRSTVISIBLELINE, 0, 0),
		(int)sci(SCI_LINEFROMPOSITION, (uptr_t)pos, 0),
		(int)sci(SCI_GETCOLUMN, (uptr_t)pos, 0),
		sci(SCI_GETMODIFY, 0, 0) ? "yes" : "no");
}

static void editor_setup(void) {
	sci(SCI_SETCODEPAGE, SC_CP_UTF8, 0);
	sci(SCI_SETREADONLY, 0, 0);
	sci(SCI_SETEOLMODE, SC_EOL_LF, 0);
	sci(SCI_SETTABWIDTH, 4, 0);
	sci(SCI_SETWRAPMODE, SC_WRAP_WORD, 0);

	/* Configure regular text (style 0) */
	sci(SCI_STYLESETFONT, 0, (sptr_t)(intptr_t) "Consolas");
	sci(SCI_STYLESETSIZE, 0, 11);
	sci(SCI_STYLESETFORE, 0, RGB(240, 240, 240));
	sci(SCI_STYLESETBACK, 0, RGB(0, 0, 0)); // Text background

	/* Background colour of the parts of the pane that hold no text */
	sci(SCI_STYLESETBACK, STYLE_DEFAULT, RGB(0, 0, 0));

	/* Selection colour */
	sci(SCI_SETSELBACK, 1, RGB(102, 153, 204));

	/* Current line highlight, solid caret */
	sci(SCI_SETCARETLINEVISIBLE, 1, 0);
	sci(SCI_SETCARETSTYLE, CARETSTYLE_LINE, 0);
	sci(SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK, RGB(51, 51, 51));
	sci(SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET, RGB(255, 255, 255) | (200 << 24));
	sci(SCI_SETCARETPERIOD, 500, 0);
	sci(SCI_SETCARETWIDTH, 1, 0);

	/* No padding margins */
	sci(SCI_SETMARGINLEFT, 0, 0);
	sci(SCI_SETMARGINRIGHT, 0, 0);

	/* Line-number margin on the left */
	sci(SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
	sci(SCI_SETMARGINWIDTHN, 0, 46);
	sci(SCI_STYLESETFORE, STYLE_LINENUMBER, RGB(192, 192, 192));
	sci(SCI_STYLESETBACK, STYLE_LINENUMBER, RGB(51, 51, 51));

	/* Make whitespace visible */
	sci(SCI_SETELEMENTCOLOUR, SC_ELEMENT_WHITE_SPACE, RGB(255, 128, 128));
	sci(SCI_SETVIEWWS, SCWS_VISIBLEALWAYS, 0);
	sci(SCI_SETTABDRAWMODE, SCTD_STRIKEOUT, 0);
	sci(SCI_SETWHITESPACESIZE, 1, 0);

	/* Add text */
	sci(SCI_ADDTEXT, (uptr_t)strlen(k_sample), (sptr_t)(intptr_t) k_sample);
	sci(SCI_SETSAVEPOINT, 0, 0);
}

static void layout(HWND hwnd) {
	RECT rc;
	GetClientRect(hwnd, &rc);
	int bar_top = rc.bottom - BAR_HEIGHT;
	if (s_edit) MoveWindow(s_edit, 0, 0, rc.right, bar_top, TRUE);
	if (s_exit) MoveWindow(s_exit, 8, bar_top + 8, 90, BAR_HEIGHT - 16, TRUE);
}

static void draw_bar(HWND hwnd) {
	PAINTSTRUCT ps;
	HDC dc = BeginPaint(hwnd, &ps);
	RECT rc;
	GetClientRect(hwnd, &rc);
	int bar_top = rc.bottom - BAR_HEIGHT;
	RECT bar = { 0, bar_top, rc.right, rc.bottom };
	HBRUSH brush = CreateSolidBrush(RGB(35, 39, 46));
	FillRect(dc, &bar, brush);
	DeleteObject(brush);

	char text[256];
	bar_text(text, sizeof text);
	if (s_bar_font) SelectObject(dc, s_bar_font);
	SetTextColor(dc, RGB(223, 228, 234));
	SetBkColor(dc, RGB(35, 39, 46));
	TextOutA(dc, 110, bar_top + 12, text, (int)strlen(text));
	EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	switch (msg) {
	case WM_CREATE:
		s_edit = CreateWindowExW(0, L"Scintilla", L"", WS_CHILD | WS_VISIBLE,
			0, 0, 1, 1, hwnd, NULL, NULL, NULL);
		if (!s_edit) return -1;
		s_fn = (SciFnDirect)(intptr_t)SendMessageW(s_edit, SCI_GETDIRECTFUNCTION, 0, 0);
		s_ptr = (sptr_t)(intptr_t)SendMessageW(s_edit, SCI_GETDIRECTPOINTER, 0, 0);
		if (!s_fn || !s_ptr) return -1;
		s_bar_font = CreateFontW(-12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, L"Consolas");
		s_exit = CreateWindowExW(0, L"BUTTON", L"Exit",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
			8, 8, 90, BAR_HEIGHT - 16, hwnd, (HMENU)BTN_EXIT, NULL, NULL);
		layout(hwnd);
		editor_setup();
		return 0;

	case WM_SIZE:
		layout(hwnd);
		return 0;

	case WM_COMMAND:
		if (wParam == BTN_EXIT) DestroyWindow(hwnd);
		return 0;

	case WM_NOTIFY: {
		const NMHDR *hdr = (const NMHDR *)lParam;
		if (hdr->code == SCN_UPDATEUI) InvalidateRect(hwnd, NULL, FALSE);
		return 0;
	}

	case WM_PAINT:
		draw_bar(hwnd);
		return 0;

	case WM_DESTROY:
		if (s_bar_font) DeleteObject(s_bar_font);
		Scintilla_ReleaseResources();
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int main(void) {
	SetProcessDPIAware();

	if (!Scintilla_RegisterClasses(GetModuleHandle(NULL))) {
		MessageBoxW(NULL, L"Scintilla_RegisterClasses failed", L"scintilla smoketest", MB_ICONERROR);
		return 1;
	}

	const wchar_t *window_class = L"ScintillaSmokeTest";
	WNDCLASSEXW wc = {0};
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = wndproc;
	wc.hInstance = GetModuleHandle(NULL);
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.lpszClassName = window_class;
	if (!RegisterClassExW(&wc)) {
		MessageBoxW(NULL, L"Window class registration failed", L"scintilla smoketest", MB_ICONERROR);
		return 1;
	}

	HWND hwnd = CreateWindowExW(0, window_class, L"scintilla smoketest",
		WS_OVERLAPPEDWINDOW, 40, 40, 720, 460, NULL, NULL, NULL, NULL);
	if (!hwnd) {
		MessageBoxW(NULL, L"Window creation failed", L"scintilla smoketest", MB_ICONERROR);
		return 1;
	}

	ShowWindow(hwnd, SW_SHOW);

	MSG msg;
	while (GetMessage(&msg, NULL, 0, 0)) {
		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}
	return (int)msg.wParam;
}
