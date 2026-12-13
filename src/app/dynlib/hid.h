/*
 * hid.h - the HID parsing helpers reached through LoadLibrary/GetProcAddress.
 * Nothing links against hid.lib: every entry point is a function pointer in the
 * LibHid singleton, which comes up the first time a pad is opened and stays for
 * the life of the process. doc/touchpad.md.
 */
#ifndef APP_DYNLIB_HID_H
#define APP_DYNLIB_HID_H

#include "../definc.h"

#include <windows.h>
#include <stdbool.h>
#include <hidsdi.h>
#include <hidusage.h>

typedef NTSTATUS (__stdcall *hid_HidP_GetCaps)      (PHIDP_PREPARSED_DATA PreparsedData,
                                                     PHIDP_CAPS Capabilities);
typedef NTSTATUS (__stdcall *hid_HidP_GetValueCaps) (HIDP_REPORT_TYPE ReportType,
                                                     PHIDP_VALUE_CAPS ValueCaps,
                                                     PUSHORT ValueCapsLength,
                                                     PHIDP_PREPARSED_DATA PreparsedData);
typedef NTSTATUS (__stdcall *hid_HidP_GetButtonCaps)(HIDP_REPORT_TYPE ReportType,
                                                     PHIDP_BUTTON_CAPS ButtonCaps,
                                                     PUSHORT ButtonCapsLength,
                                                     PHIDP_PREPARSED_DATA PreparsedData);
typedef NTSTATUS (__stdcall *hid_HidP_GetUsageValue)(HIDP_REPORT_TYPE ReportType,
                                                     USAGE UsagePage,
                                                     USHORT LinkCollection,
                                                     USAGE Usage,
                                                     PULONG UsageValue,
                                                     PHIDP_PREPARSED_DATA PreparsedData,
                                                     PCHAR Report,
                                                     ULONG ReportLength);
typedef NTSTATUS (__stdcall *hid_HidP_GetUsages)    (HIDP_REPORT_TYPE ReportType,
                                                     USAGE UsagePage,
                                                     USHORT LinkCollection,
                                                     PUSAGE UsageList,
                                                     PULONG UsageLength,
                                                     PHIDP_PREPARSED_DATA PreparsedData,
                                                     PCHAR Report,
                                                     ULONG ReportLength);

/* Every hid.dll function the app calls. The handle and the pointers are set
 * together by hid_require(). */
typedef struct LibHid {
    HMODULE  hid;                         // [1..1] [owned] [const] the module
    hid_HidP_GetCaps       HidP_GetCaps;       // [1..1] [const]
    hid_HidP_GetValueCaps  HidP_GetValueCaps;  // [1..1] [const]
    hid_HidP_GetButtonCaps HidP_GetButtonCaps; // [1..1] [const]
    hid_HidP_GetUsageValue HidP_GetUsageValue; // [1..1] [const]
    hid_HidP_GetUsages     HidP_GetUsages;     // [1..1] [const]
} LibHid;

/* The singleton, brought up on the first call. NULL when the module cannot be
 * loaded or a symbol is missing; the reason is in the calling thread's
 * last-error slot. Subsequent calls return the same object without loading
 * anything again. */
LibHid* hid_require(void);   // [lock]

#endif /* APP_DYNLIB_HID_H */
