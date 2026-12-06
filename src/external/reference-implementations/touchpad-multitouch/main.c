#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <hidsdi.h>
#include <hidusage.h>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "hid.lib")

struct TouchPointerValue {
    ULONG id;
    ULONG x;
    ULONG y;
    bool pressed;
};

static void ReportTouchpadPointers(size_t count, TouchPointerValue const points[], ULONG max_x, ULONG max_y) {
    for (size_t i = 0; i < count; ++i) {
        TouchPointerValue const* point = &points[i];
        printf("  [%lu/%lu] %s id=%u x=%u/%ld y=%u/%ld\n",
               (unsigned long)i,
               (unsigned long)count,
               point->pressed ? "DOWN" : "UP  ",
               (unsigned int)point->id,
               (unsigned int)point->x, (unsigned int)max_x,
               (unsigned int)point->y, (unsigned int)max_y);
    }
}



// From: https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/supporting-usages-in-multitouch-digitizer-drivers#-required-and-optional-hid-usages
#define HID_USAGE_DIGITIZER_CONFIDENCE           ((USAGE) 0x47)
#define HID_USAGE_DIGITIZER_CONTACT_IDENTIFIER   ((USAGE) 0x51)
#define HID_USAGE_DIGITIZER_DEVICE_MODE          ((USAGE) 0x52)
#define HID_USAGE_DIGITIZER_CONTACT_COUNT        ((USAGE) 0x54)
#define HID_USAGE_DIGITIZER_CONTACT_COUNT_MAXIMUM ((USAGE) 0x55)
#define HID_USAGE_DIGITIZER_SURFACE_SWITCH       ((USAGE) 0x57)
#define HID_USAGE_DIGITIZER_BUTTON_SWITCH        ((USAGE) 0x58)

struct ValueRef {
    HIDP_VALUE_CAPS caps {};
    bool valid = false;
};
struct ButtonRef {
    HIDP_BUTTON_CAPS caps {};
    bool valid = false;
};
struct TouchPointerSlot {
    USHORT LinkCollection;
    HIDP_VALUE_CAPS id;
    HIDP_VALUE_CAPS tip;
    HIDP_VALUE_CAPS x;
    HIDP_VALUE_CAPS y;
    bool has_id;
    bool has_tip;
    bool has_confidence;
    bool has_x; /* Only used during setup */
    bool has_y; /* Only used during setup */
};

struct TouchpadCtx {
    std::unique_ptr<BYTE[]> ppdBuf;     /* Owner of `ppd` */
    PHIDP_PREPARSED_DATA    ppd = nullptr; /* Driver-specific state machine... */
    std::vector<TouchPointerSlot> slots; /* One for every distinct `LinkCollection` */
    HIDP_VALUE_CAPS contactCount;
    bool hasContactCount;
    std::vector<TouchPointerValue> inputs; /* Current set of inputs */
    ULONG inputs_expected;
    ULONG max_x;
    ULONG max_y;
    std::vector<USAGE> usage_button_buffer; /* Buffer for HidP_GetUsages() */
};

static std::unordered_map<HANDLE, TouchpadCtx> g_touchpadCtx;

static TouchPointerSlot* GetSlotForLinkCollection(TouchpadCtx* self, USHORT LinkCollection, bool alloc) {
    for (size_t i = 0; i < self->slots.size(); ++i) {
        auto* slot = &self->slots[i];
        if (slot->LinkCollection == LinkCollection)
            return slot;
    }
    if (!alloc)
        return nullptr;
    self->slots.emplace_back(TouchPointerSlot { LinkCollection });
    return &self->slots.back();
}

static TouchPointerValue* EmplaceReport(TouchpadCtx* self, ULONG id) {
    size_t i = 0;
    for (; i < self->inputs.size(); ++i) {
        auto* item = &self->inputs[i];
        if (item->id == id)
            return item;
        if (item->id > id)
            break;
    }
    return &*self->inputs.insert(self->inputs.begin() + i, TouchPointerValue { id });
}

// Lazily build/lookup per-device context. GetRawInputDeviceInfo works fine
// inside the WM_INPUT handler.
static TouchpadCtx* GetOrCreateCtx(HANDLE hDevice) {
    auto it = g_touchpadCtx.find(hDevice);
    if (it != g_touchpadCtx.end()) return &it->second;

    UINT sz = 0;
    if (GetRawInputDeviceInfo(hDevice, RIDI_PREPARSEDDATA, nullptr, &sz) == UINT(-1) || sz == 0)
        return nullptr;

    TouchpadCtx ctx;
    ctx.ppdBuf = std::make_unique<BYTE[]>(sz);
    if (GetRawInputDeviceInfo(hDevice, RIDI_PREPARSEDDATA, ctx.ppdBuf.get(), &sz) == UINT(-1))
        return nullptr;
    ctx.ppd = reinterpret_cast<PHIDP_PREPARSED_DATA>(ctx.ppdBuf.get());

#define HIDP_VALUE_CAPS_COVERS(c, page, usage) \
    ((c).UsagePage == (page) && (c).IsRange \
        ? ((c).Range.UsageMin <= usage && (c).Range.UsageMax >= usage) \
        : ((c).NotRange.Usage == usage))

    HIDP_CAPS caps;
    if (HidP_GetCaps(ctx.ppd, &caps) != HIDP_STATUS_SUCCESS)
        return nullptr;

    USHORT usNumberInputValueCaps = caps.NumberInputValueCaps;
    std::vector<HIDP_VALUE_CAPS> value_caps(usNumberInputValueCaps);
    if (HidP_GetValueCaps(HidP_Input, value_caps.data(),
                          &usNumberInputValueCaps, ctx.ppd) != HIDP_STATUS_SUCCESS)
        return nullptr;
    for (USHORT i = 0; i < usNumberInputValueCaps; ++i) {
        const HIDP_VALUE_CAPS& c = value_caps[i];
        if (HIDP_VALUE_CAPS_COVERS(c, HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_X) ||
            HIDP_VALUE_CAPS_COVERS(c, HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_Y) ||
            HIDP_VALUE_CAPS_COVERS(c, HID_USAGE_PAGE_DIGITIZER, HID_USAGE_DIGITIZER_CONTACT_IDENTIFIER)) {
            auto slot = GetSlotForLinkCollection(&ctx, c.LinkCollection, true);
            if (HIDP_VALUE_CAPS_COVERS(c, HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_X)) {
                slot->x = c;
                slot->has_x = true;
            } else if (HIDP_VALUE_CAPS_COVERS(c, HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_Y)) {
                slot->y = c;
                slot->has_y = true;
            } else if (HIDP_VALUE_CAPS_COVERS(c, HID_USAGE_PAGE_DIGITIZER, HID_USAGE_DIGITIZER_CONTACT_IDENTIFIER)) {
                slot->id = c;
                slot->has_id = true;
            }
        } else if (HIDP_VALUE_CAPS_COVERS(c, HID_USAGE_PAGE_DIGITIZER, HID_USAGE_DIGITIZER_CONTACT_COUNT)) {
            ctx.contactCount = c;
            ctx.hasContactCount = true;
        }
    }

    USHORT usNumberInputButtonCaps = caps.NumberInputButtonCaps;
    std::vector<HIDP_BUTTON_CAPS> button_caps(usNumberInputButtonCaps);
    if (HidP_GetButtonCaps(HidP_Input, button_caps.data(),
                           &usNumberInputButtonCaps, ctx.ppd) == HIDP_STATUS_SUCCESS) {
        for (USHORT i = 0; i < usNumberInputButtonCaps; i++) {
            auto* bc = &button_caps[i];
            if (HIDP_VALUE_CAPS_COVERS(*bc, HID_USAGE_PAGE_DIGITIZER, HID_USAGE_DIGITIZER_CONFIDENCE)) {
                auto* slot = GetSlotForLinkCollection(&ctx, bc->LinkCollection, false);
                if (slot)
                    slot->has_confidence = true;
            }
        }
    }

    for (size_t i = 0; i < ctx.slots.size();) {
        auto* slot = &ctx.slots[i];
        if (!slot->has_x || !slot->has_y) {
            ctx.slots.erase(ctx.slots.begin() + i);
        } else {
            ++i;
        }
    }

    ctx.max_x = 0;
    ctx.max_y = 0;
    for (auto& slot : ctx.slots) {
        if (ctx.max_x < (ULONG)slot.x.LogicalMax)
            ctx.max_x = (ULONG)slot.x.LogicalMax;
        if (ctx.max_y < (ULONG)slot.y.LogicalMax)
            ctx.max_y = (ULONG)slot.y.LogicalMax;
    }

    return &(g_touchpadCtx.emplace(hDevice, std::move(ctx)).first->second);
}

static void DumpTouchpadPointers(RAWINPUT* ri) {
    TouchpadCtx* c = GetOrCreateCtx(ri->header.hDevice);
    if (!c) return; // not a precision touchpad

    PCHAR report = (PCHAR)ri->data.hid.bRawData;  // includes Report ID byte, as HidP_* expects
    ULONG report_len = ri->data.hid.dwSizeHid;

    if (c->hasContactCount) {
        ULONG count = c->contactCount.LogicalMax;
        HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_DIGITIZER,
                           c->contactCount.LinkCollection,
                           HID_USAGE_DIGITIZER_CONTACT_COUNT,
                           &count, c->ppd, report, report_len);
        if (count > 0) {
            /* Non-zero contact count means */
            c->inputs.clear(); /* Start of new report */
            c->inputs.reserve(count);
            c->inputs_expected = count;
        }
    } else {
        c->inputs.clear(); /* Every RAWINPUT is its own frame */
        c->inputs_expected = 1;
    }

    for (size_t slot_index = 0; slot_index < c->slots.size(); ++slot_index) {
        auto& slot = c->slots[slot_index];
        ULONG x, y, id = 0x10000 + slot_index; /* For slots without IDs */
        if (HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC,
                               slot.x.LinkCollection, HID_USAGE_GENERIC_X,
                               &x, c->ppd, report, report_len) != HIDP_STATUS_SUCCESS)
            continue;
        if (HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC,
                               slot.y.LinkCollection, HID_USAGE_GENERIC_Y,
                               &y, c->ppd, report, report_len) != HIDP_STATUS_SUCCESS)
            continue;
        if (slot.has_id) {
            ULONG used_id;
            if (HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_DIGITIZER,
                                   slot.id.LinkCollection, HID_USAGE_DIGITIZER_CONTACT_IDENTIFIER,
                                   &used_id, c->ppd, report, report_len) == HIDP_STATUS_SUCCESS)
                id = used_id;
        }

        /* Load button usages */
        bool tip = false;
        bool confident = !slot.has_confidence;
        ULONG ulButtonUsageLen = (ULONG)c->usage_button_buffer.size();
        PUSAGE pButtonUsage = c->usage_button_buffer.data();
        NTSTATUS status = HidP_GetUsages(HidP_Input, HID_USAGE_PAGE_DIGITIZER,
                                         slot.LinkCollection, pButtonUsage,
                                         &ulButtonUsageLen, c->ppd,
                                         report, report_len);
        if (status == HIDP_STATUS_BUFFER_TOO_SMALL) {
            c->usage_button_buffer.resize(ulButtonUsageLen);
            ulButtonUsageLen = (ULONG)c->usage_button_buffer.size();
            pButtonUsage = c->usage_button_buffer.data();
            status = HidP_GetUsages(HidP_Input, HID_USAGE_PAGE_DIGITIZER,
                                    slot.LinkCollection, pButtonUsage,
                                    &ulButtonUsageLen, c->ppd,
                                    report, report_len);
        }
        if (status == HIDP_STATUS_SUCCESS) {
            for (ULONG i = 0; i < ulButtonUsageLen; i++) {
                if (pButtonUsage[i] == HID_USAGE_DIGITIZER_TIP_SWITCH) {
                    tip = true;
                } else if (pButtonUsage[i] == HID_USAGE_DIGITIZER_CONFIDENCE) {
                    confident = true;
                }
            }
        }

        auto* report = EmplaceReport(c, id);
        report->x = x;
        report->y = y;
        report->pressed = tip && confident;
    }
    if (c->inputs.size() >= c->inputs_expected) {
        ReportTouchpadPointers(c->inputs.size(),
                               c->inputs.data(),
                               c->max_x,
                               c->max_y);
    }
}

static void DumpRawInput(HRAWINPUT hRawInput) {
    UINT size = 0;
    if (GetRawInputData(hRawInput, RID_INPUT, NULL, &size, sizeof(RAWINPUTHEADER)) == (UINT)-1)
        return;
    BYTE* buf = (BYTE*)malloc(size);
    if (!buf)
        return;
    if (GetRawInputData(hRawInput, RID_INPUT, buf, &size, sizeof(RAWINPUTHEADER)) != (UINT)-1) {
        RAWINPUT* ri = (RAWINPUT*)buf;
        if (ri->header.dwType == RIM_TYPEHID)
            DumpTouchpadPointers(ri);
    }
    free(buf);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_INPUT:
        DumpRawInput((HRAWINPUT)lParam);
        break;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

int main(void) {
    WNDCLASSA wc = { 0 };
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "TPPocWnd";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    if (!RegisterClassA(&wc))
        return 1;

    HWND hwnd = CreateWindowExA(0, "TPPocWnd", "touchpad POC",
                                WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                320, 240, NULL, NULL, wc.hInstance, NULL);
    if (!hwnd)
        return 1;
    ShowWindow(hwnd, SW_SHOW);

    RAWINPUTDEVICE rid = { 0 };
    rid.usUsagePage = HID_USAGE_PAGE_DIGITIZER;
    rid.usUsage = HID_USAGE_DIGITIZER_TOUCH_PAD;
    rid.dwFlags = 0; // "RIDEV_INPUTSINK" to receive even when not focused
    rid.hwndTarget = hwnd;
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid)))
        return 1;
    MSG msg;
    BOOL running = TRUE;
    while (running && GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
        running = (msg.message != WM_QUIT);
    }
    return 0;
}
