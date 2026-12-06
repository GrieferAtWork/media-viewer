#include "definc.h"
//

#include "touchpad.h"
#include "touchpad_motion.h"

#include "config.h"
#include "stubs.h"
#include "util.h"

#include <hidsdi.h>
#include <hidusage.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
   touchpad.c - reading a precision touchpad.

    The pad is registered with the raw-input system, so every WM_INPUT carries
    one HID packet. A packet is not a frame: a report is split across packets,
    and the Contact Count usage at the head of a report says how many contacts
    that report holds. Contacts are collected into `inputs` - one entry per
    contact id, sorted by id - until that many have arrived; the complete frame
    then goes to touchpad_motion.c.

    Each contact link collection that carries both X and Y is a touch point.
    max_x/max_y are the logical maxima of the pad surface, in the same units as
    the coordinates.
   -------------------------------------------------------------------------- */

/* Usages the SDK header does not define. */
#define HID_USAGE_DIGITIZER_CONFIDENCE         ((USAGE) 0x47)
#define HID_USAGE_DIGITIZER_CONTACT_IDENTIFIER ((USAGE) 0x51)
#define HID_USAGE_DIGITIZER_CONTACT_COUNT      ((USAGE) 0x54)

/* Contact ids for slots that report none of their own. */
#define SLOT_CONTACT_ID_BASE 0x10000

typedef struct TouchPointerSlot {
    USHORT link;
    HIDP_VALUE_CAPS id;
    HIDP_VALUE_CAPS x;
    HIDP_VALUE_CAPS y;
    bool has_id;
    bool has_confidence;
    bool has_x;   /* only used while the slots are built */
    bool has_y;
} TouchPointerSlot;

typedef struct TouchpadCtx {
    HANDLE device;
    BYTE* ppd_buf;                        /* owner of ppd */
    PHIDP_PREPARSED_DATA ppd;
    TouchPointerSlot* slots;
    int slot_count, slot_cap;
    HIDP_VALUE_CAPS contact_count;
    bool has_contact_count;
    TouchPointerValue* inputs;            /* the frame being assembled */
    int input_count, input_cap;
    ULONG inputs_expected;
    ULONG max_x, max_y;
    USAGE* usage_button_buffer;
    int usage_button_cap;
} TouchpadCtx;

static TouchpadCtx* g_touchpad_ctx;
static int g_touchpad_count, g_touchpad_cap;
static bool g_hook_open = false;         /* the raw-input filter is registered */
static TouchpadMotion g_motion;          /* the gesture session this hook owns */

static bool caps_cover(const HIDP_VALUE_CAPS* c, USAGE page, USAGE usage)
{
    if (c->UsagePage != page) return false;
    if (c->IsRange) return c->Range.UsageMin <= usage && c->Range.UsageMax >= usage;
    return c->NotRange.Usage == usage;
}

static bool button_caps_cover(const HIDP_BUTTON_CAPS* c, USAGE page, USAGE usage)
{
    if (c->UsagePage != page) return false;
    if (c->IsRange) return c->Range.UsageMin <= usage && c->Range.UsageMax >= usage;
    return c->NotRange.Usage == usage;
}

/* Grow the array when it is full, append one zero-initialised element, raise
   the count and return the new element. The caller fills it in. */
static void* append_one(void** base, int* count, int* cap, size_t element_size)
{
    if (*count >= *cap) {
        int new_cap = *cap ? *cap * 2 : 4;
        void* grown = heap_alloc(element_size * (size_t)new_cap);
        if (!grown) return NULL;
        if (*count) memcpy(grown, *base, element_size * (size_t)*count);
        free(*base);
        *base = grown;
        *cap = new_cap;
    }

    void* item = (char*)*base + element_size * (size_t)*count;
    memset(item, 0, element_size);
    ++*count;
    return item;
}

static TouchPointerSlot* slot_for_link_collection(TouchpadCtx* c, USHORT link, bool alloc)
{
    for (int i = 0; i < c->slot_count; ++i)
        if (c->slots[i].link == link) return &c->slots[i];

    if (!alloc) return NULL;

    TouchPointerSlot* slot = (TouchPointerSlot*)
        append_one((void**)&c->slots, &c->slot_count, &c->slot_cap,
                   sizeof(TouchPointerSlot));
    if (!slot) return NULL;
    slot->link = link;
    return slot;
}

/* The entry for this contact id, inserted in id order when it is new. */
static TouchPointerValue* emplace_report(TouchpadCtx* c, ULONG id)
{
    int i = 0;
    for (; i < c->input_count; ++i) {
        if (c->inputs[i].id == id) return &c->inputs[i];
        if (c->inputs[i].id > id) break;
    }

    if (!append_one((void**)&c->inputs, &c->input_count, &c->input_cap,
                    sizeof(TouchPointerValue)))
        return NULL;

    /* The new entry sits at the end; slide it to its sorted position. */
    for (int j = c->input_count - 1; j > i; --j) c->inputs[j] = c->inputs[j - 1];
    c->inputs[i].id = id;
    return &c->inputs[i];
}

/* Per-device parsing state, built on the first report from that device. */
static TouchpadCtx* ctx_for_device(HANDLE device)
{
    for (int i = 0; i < g_touchpad_count; ++i)
        if (g_touchpad_ctx[i].device == device) return &g_touchpad_ctx[i];

    UINT size = 0;
    if (GetRawInputDeviceInfoW(device, RIDI_PREPARSEDDATA, NULL, &size) == (UINT)-1 || size == 0)
        return NULL;

    BYTE* ppd_buf = (BYTE*)heap_alloc(size);
    if (!ppd_buf) return NULL;
    if (GetRawInputDeviceInfoW(device, RIDI_PREPARSEDDATA, ppd_buf, &size) == (UINT)-1) {
        free(ppd_buf);
        return NULL;
    }

    PHIDP_PREPARSED_DATA ppd = (PHIDP_PREPARSED_DATA)ppd_buf;
    HIDP_CAPS caps;
    if (HidP_GetCaps(ppd, &caps) != HIDP_STATUS_SUCCESS) {
        free(ppd_buf);
        return NULL;
    }

    TouchpadCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.device = device;
    ctx.ppd_buf = ppd_buf;
    ctx.ppd = ppd;

    USHORT value_count = caps.NumberInputValueCaps;
    HIDP_VALUE_CAPS* value_caps = value_count
        ? (HIDP_VALUE_CAPS*)heap_alloc(sizeof(HIDP_VALUE_CAPS) * value_count)
        : NULL;
    if (value_count && HidP_GetValueCaps(HidP_Input, value_caps, &value_count, ppd)
                        != HIDP_STATUS_SUCCESS) {
        free(value_caps);
        free(ppd_buf);
        return NULL;
    }

    for (USHORT i = 0; i < value_count; ++i) {
        const HIDP_VALUE_CAPS* c = &value_caps[i];

        if (caps_cover(c, HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_X) ||
            caps_cover(c, HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_Y) ||
            caps_cover(c, HID_USAGE_PAGE_DIGITIZER, HID_USAGE_DIGITIZER_CONTACT_IDENTIFIER)) {
            TouchPointerSlot* slot = slot_for_link_collection(&ctx, c->LinkCollection, true);
            if (!slot) continue;
            if (caps_cover(c, HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_X)) {
                slot->x = *c;
                slot->has_x = true;
            } else if (caps_cover(c, HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_Y)) {
                slot->y = *c;
                slot->has_y = true;
            } else {
                slot->id = *c;
                slot->has_id = true;
            }
        } else if (caps_cover(c, HID_USAGE_PAGE_DIGITIZER, HID_USAGE_DIGITIZER_CONTACT_COUNT)) {
            ctx.contact_count = *c;
            ctx.has_contact_count = true;
        }
    }
    free(value_caps);

    USHORT button_count = caps.NumberInputButtonCaps;
    HIDP_BUTTON_CAPS* button_caps = button_count
        ? (HIDP_BUTTON_CAPS*)heap_alloc(sizeof(HIDP_BUTTON_CAPS) * button_count)
        : NULL;
    if (button_caps && HidP_GetButtonCaps(HidP_Input, button_caps, &button_count, ppd)
                       == HIDP_STATUS_SUCCESS) {
        for (USHORT i = 0; i < button_count; ++i) {
            if (button_caps_cover(&button_caps[i], HID_USAGE_PAGE_DIGITIZER,
                                  HID_USAGE_DIGITIZER_CONFIDENCE)) {
                TouchPointerSlot* slot =
                    slot_for_link_collection(&ctx, button_caps[i].LinkCollection, false);
                if (slot) slot->has_confidence = true;
            }
        }
    }
    free(button_caps);

    /* A slot without both coordinates carries no position. */
    int kept = 0;
    for (int i = 0; i < ctx.slot_count; ++i)
        if (ctx.slots[i].has_x && ctx.slots[i].has_y)
            ctx.slots[kept++] = ctx.slots[i];
    ctx.slot_count = kept;

    ctx.max_x = 0;
    ctx.max_y = 0;
    for (int i = 0; i < ctx.slot_count; ++i) {
        if (ctx.max_x < (ULONG)ctx.slots[i].x.LogicalMax)
            ctx.max_x = (ULONG)ctx.slots[i].x.LogicalMax;
        if (ctx.max_y < (ULONG)ctx.slots[i].y.LogicalMax)
            ctx.max_y = (ULONG)ctx.slots[i].y.LogicalMax;
    }

    TouchpadCtx* placed = (TouchpadCtx*)append_one((void**)&g_touchpad_ctx,
                                                   &g_touchpad_count, &g_touchpad_cap,
                                                   sizeof(TouchpadCtx));
    if (!placed) {
        free(ctx.slots);
        free(ctx.ppd_buf);
        return NULL;
    }
    *placed = ctx;
    return placed;
}

/* One WM_INPUT packet: collect its contacts, and hand over the frame once the
   report's contact count is reached. */
static void handle_touchpad_packet(RAWINPUT* ri)
{
    TouchpadCtx* c = ctx_for_device(ri->header.hDevice);
    if (!c) return;   /* no touch-pad contacts to read */

    PCHAR report = (PCHAR)ri->data.hid.bRawData;   /* includes the Report ID byte */
    ULONG report_len = ri->data.hid.dwSizeHid;

    if (c->has_contact_count) {
        ULONG count = (ULONG)c->contact_count.LogicalMax;
        HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_DIGITIZER,
                           c->contact_count.LinkCollection,
                           HID_USAGE_DIGITIZER_CONTACT_COUNT,
                           &count, c->ppd, report, report_len);
        if (count > 0) {
            c->input_count = 0;          /* start of a new frame */
            c->inputs_expected = count;
        }
    } else {
        c->input_count = 0;              /* every packet is its own frame */
        c->inputs_expected = 1;
    }

    for (int slot_index = 0; slot_index < c->slot_count; ++slot_index) {
        const TouchPointerSlot* slot = &c->slots[slot_index];
        ULONG x, y;
        ULONG id = SLOT_CONTACT_ID_BASE + (ULONG)slot_index;

        if (HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC,
                               slot->x.LinkCollection, HID_USAGE_GENERIC_X,
                               &x, c->ppd, report, report_len) != HIDP_STATUS_SUCCESS)
            continue; /* Packet probably doesn't contain this contact. */
        if (HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC,
                               slot->y.LinkCollection, HID_USAGE_GENERIC_Y,
                               &y, c->ppd, report, report_len) != HIDP_STATUS_SUCCESS)
            continue;

        if (slot->has_id) {
            ULONG used_id;
            if (HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_DIGITIZER,
                                   slot->id.LinkCollection,
                                   HID_USAGE_DIGITIZER_CONTACT_IDENTIFIER,
                                   &used_id, c->ppd, report, report_len) == HIDP_STATUS_SUCCESS)
                id = used_id;
        }

        /* The digitizer button usages of this contact. */
        bool tip = false;
        bool confident = !slot->has_confidence;
        ULONG usage_len = (ULONG)c->usage_button_cap;
        PUSAGE usages = c->usage_button_buffer;

        NTSTATUS status = HidP_GetUsages(HidP_Input, HID_USAGE_PAGE_DIGITIZER,
                                         slot->link, usages, &usage_len,
                                         c->ppd, report, report_len);
        if (status == HIDP_STATUS_BUFFER_TOO_SMALL) {
            USAGE* grown = (USAGE*)heap_alloc(sizeof(USAGE) * usage_len);
            if (!grown) continue;
            free(c->usage_button_buffer);
            c->usage_button_buffer = grown;
            c->usage_button_cap = (int)usage_len;
            usages = grown;
            status = HidP_GetUsages(HidP_Input, HID_USAGE_PAGE_DIGITIZER,
                                    slot->link, usages, &usage_len,
                                    c->ppd, report, report_len);
        }
        if (status == HIDP_STATUS_SUCCESS) {
            for (ULONG i = 0; i < usage_len; ++i) {
                if (usages[i] == HID_USAGE_DIGITIZER_TIP_SWITCH) tip = true;
                else if (usages[i] == HID_USAGE_DIGITIZER_CONFIDENCE) confident = true;
            }
        }

        TouchPointerValue* point = emplace_report(c, id);
        if (!point) continue;
        point->x = x;
        point->y = y;
        point->pressed = tip && confident;
    }

    if ((ULONG)c->input_count >= c->inputs_expected)
        touchpad_motion_apply(&g_motion, (size_t)c->input_count, c->inputs,
                              c->max_x, c->max_y);
}

/* The hook is live while the pointer is inside the window. The self-test
   harness drives a hidden window, so there the state is tracked but no filter
   is registered: pad reports can never reach a test. */
TouchpadMotion* touchpad_motion(void) { return &g_motion; }

bool touchpad_hook_open(HWND hwnd)
{
    if (g_hook_open) return true;
    g_hook_open = true;
    touchpad_motion_init(&g_motion);   /* a fresh session for this hook */

    if (selftest_mode() || !config()->touchpad_enabled) return true;

    RAWINPUTDEVICE rid;
    rid.usUsagePage = HID_USAGE_PAGE_DIGITIZER;
    rid.usUsage     = HID_USAGE_DIGITIZER_TOUCH_PAD;
    rid.dwFlags     = RIDEV_INPUTSINK;   /* reports arrive even when unfocused */
    rid.hwndTarget  = hwnd;
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid))) {
        g_hook_open = false;
        return false;
    }
    return true;
}

void touchpad_hook_close(void)
{
    if (!g_hook_open) return;
    g_hook_open = false;

    if (!selftest_mode() && config()->touchpad_enabled) {
        RAWINPUTDEVICE rid;
        rid.usUsagePage = HID_USAGE_PAGE_DIGITIZER;
        rid.usUsage     = HID_USAGE_DIGITIZER_TOUCH_PAD;
        rid.dwFlags     = RIDEV_REMOVE;  /* RIDEV_REMOVE needs a null target */
        rid.hwndTarget  = NULL;
        RegisterRawInputDevices(&rid, 1, sizeof(rid));
    }

    /* A frame half-collected when the filter went away is never completed. */
    for (int i = 0; i < g_touchpad_count; ++i) {
        g_touchpad_ctx[i].input_count     = 0;
        g_touchpad_ctx[i].inputs_expected = 0;
    }
    touchpad_motion_reset(&g_motion);
}

bool test_touchpad_hook_is_open(void) { return g_hook_open; }

void touchpad_handle_input(HRAWINPUT raw_input)
{
    UINT size = 0;
    if (GetRawInputData(raw_input, RID_INPUT, NULL, &size, sizeof(RAWINPUTHEADER)) == (UINT)-1)
        return;

    BYTE* buffer = (BYTE*)heap_alloc(size);
    if (!buffer) return;
    if (GetRawInputData(raw_input, RID_INPUT, buffer, &size, sizeof(RAWINPUTHEADER)) == (UINT)-1) {
        free(buffer);
        return;
    }

    RAWINPUT* ri = (RAWINPUT*)buffer;
    if (ri->header.dwType == RIM_TYPEHID)
        handle_touchpad_packet(ri);

    free(buffer);
}

void touchpad_shutdown(void)
{
    for (int i = 0; i < g_touchpad_count; ++i) {
        free(g_touchpad_ctx[i].slots);
        free(g_touchpad_ctx[i].inputs);
        free(g_touchpad_ctx[i].usage_button_buffer);
        free(g_touchpad_ctx[i].ppd_buf);
    }
    free(g_touchpad_ctx);
    g_touchpad_ctx = NULL;
    g_touchpad_count = 0;
}
