# Accessibility

Scintilla supports some platform accessibility features. This support differs between platforms. On GTK and Cocoa the platform accessibility APIs are implemented sufficiently to make screen readers work. On Win32, the system caret is manipulated to help screen readers.

[`SCI_SETACCESSIBILITY(int accessibility)`](#SCI_SETACCESSIBILITY) \
[`SCI_GETACCESSIBILITY → int`](#SCI_GETACCESSIBILITY)

**SCI_SETACCESSIBILITY(int accessibility)** \
**SCI_GETACCESSIBILITY → int** \
These messages may enable or disable accessibility and report its current status.

On most platforms, accessibility is either implemented or not implemented and this can be discovered with `SCI_GETACCESSIBILITY` with `SCI_SETACCESSIBILITY` performing no action. On GTK, there are storage and performance costs to accessibility, so it can be disabled by calling `SCI_SETACCESSIBILITY`.

| Symbol | Value | Accessibility status |
|---|---|---|
| `SC_ACCESSIBILITY_DISABLED` | 0 | Accessibility is disabled. |
| `SC_ACCESSIBILITY_ENABLED` | 1 | Accessibility is enabled. |
