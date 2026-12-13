#include "definc.h"

#include "touchpad.h"

#include "config.h"
#include "stubs.h"
#include "util.h"

#include <hidsdi.h>
#include <hidusage.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
   Reading a precision touchpad: every WM_INPUT carries one HID packet, not one
   frame - a report spans packets and its Contact Count usage says how many contacts
   it holds. Contacts are collected per id until that count is reached, then the
   frame goes to the sink given at init. max_x/max_y are the pad surface's logical
   maxima. doc/touchpad.md.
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

/* One pad seen by this hook: its HID parsing state and the frame under
   construction. */
typedef struct TouchpadDevice {
    HANDLE device;                          /* [1..1] the raw-input device handle, not owned */
    BYTE* ppd_buf;                          /* [0..1] [owned] the preparse data `ppd` points into */
    PHIDP_PREPARSED_DATA ppd;               /* [0..1] inside ppd_buf */
    TouchPointerSlot* slots;                /* [0..slot_count] [owned] */
    int slot_count, slot_cap;
    HIDP_VALUE_CAPS contact_count;
    bool has_contact_count;
    TouchPointerValue* inputs;              /* [0..input_count] [owned] the frame being
                                            assembled */
    int input_count, input_cap;
    ULONG inputs_expected;
    ULONG max_x, max_y;
    USAGE* usage_button_buffer;             /* [0..1] [owned] */
    int usage_button_cap;
} TouchpadDevice;

/* The state behind a Touchpad: the devices it has parsed and whether the
   filter is registered. */
struct TouchpadCtx {
    TouchpadDevice* devices;                /* [owned] [0..device_count] [owned] the pads
                                            this hook parsed */
    int device_count, device_cap;
    bool hook_open;
};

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

static TouchPointerSlot* slot_for_link_collection(TouchpadDevice* d, USHORT link, bool alloc)
{
    for (int i = 0; i < d->slot_count; ++i)
        if (d->slots[i].link == link) return &d->slots[i];

    if (!alloc) return NULL;

    TouchPointerSlot* slot = (TouchPointerSlot*)
        append_one((void**)&d->slots, &d->slot_count, &d->slot_cap,
                   sizeof(TouchPointerSlot));
    if (!slot) return NULL;
    slot->link = link;
    return slot;
}

/* The entry for this contact id, inserted in id order when it is new. */
static TouchPointerValue* emplace_report(TouchpadDevice* d, ULONG id)
{
    int i = 0;
    for (; i < d->input_count; ++i) {
        if (d->inputs[i].id == id) return &d->inputs[i];
        if (d->inputs[i].id > id) break;
    }

    if (!append_one((void**)&d->inputs, &d->input_count, &d->input_cap,
                    sizeof(TouchPointerValue)))
        return NULL;

    /* The new entry sits at the end; slide it to its sorted position. */
    for (int j = d->input_count - 1; j > i; --j) d->inputs[j] = d->inputs[j - 1];
    d->inputs[i].id = id;
    return &d->inputs[i];
}

/* Per-device parsing state, built on the first report from that device. */
static TouchpadDevice* device_for(Touchpad* t, HANDLE device)
{
    TouchpadCtx* ctx = t->_ctx;
    if (!ctx) return NULL;

    const LibHid* hid = t->_hid;
    app_assert(hid != NULL);

    for (int i = 0; i < ctx->device_count; ++i)
        if (ctx->devices[i].device == device) return &ctx->devices[i];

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
    if (hid->HidP_GetCaps(ppd, &caps) != HIDP_STATUS_SUCCESS) {
        free(ppd_buf);
        return NULL;
    }

    TouchpadDevice d;
    memset(&d, 0, sizeof(d));
    d.device = device;
    d.ppd_buf = ppd_buf;
    d.ppd = ppd;

    USHORT value_count = caps.NumberInputValueCaps;
    HIDP_VALUE_CAPS* value_caps = value_count
        ? (HIDP_VALUE_CAPS*)heap_alloc(sizeof(HIDP_VALUE_CAPS) * value_count)
        : NULL;
    if (value_count && hid->HidP_GetValueCaps(HidP_Input, value_caps, &value_count, ppd)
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
            TouchPointerSlot* slot = slot_for_link_collection(&d, c->LinkCollection, true);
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
            d.contact_count = *c;
            d.has_contact_count = true;
        }
    }
    free(value_caps);

    USHORT button_count = caps.NumberInputButtonCaps;
    HIDP_BUTTON_CAPS* button_caps = button_count
        ? (HIDP_BUTTON_CAPS*)heap_alloc(sizeof(HIDP_BUTTON_CAPS) * button_count)
        : NULL;
    if (button_caps && hid->HidP_GetButtonCaps(HidP_Input, button_caps, &button_count, ppd)
                       == HIDP_STATUS_SUCCESS) {
        for (USHORT i = 0; i < button_count; ++i) {
            if (button_caps_cover(&button_caps[i], HID_USAGE_PAGE_DIGITIZER,
                                  HID_USAGE_DIGITIZER_CONFIDENCE)) {
                TouchPointerSlot* slot =
                    slot_for_link_collection(&d, button_caps[i].LinkCollection, false);
                if (slot) slot->has_confidence = true;
            }
        }
    }
    free(button_caps);

    /* A slot without both coordinates carries no position. */
    int kept = 0;
    for (int i = 0; i < d.slot_count; ++i)
        if (d.slots[i].has_x && d.slots[i].has_y)
            d.slots[kept++] = d.slots[i];
    d.slot_count = kept;

    d.max_x = 0;
    d.max_y = 0;
    for (int i = 0; i < d.slot_count; ++i) {
        if (d.max_x < (ULONG)d.slots[i].x.LogicalMax)
            d.max_x = (ULONG)d.slots[i].x.LogicalMax;
        if (d.max_y < (ULONG)d.slots[i].y.LogicalMax)
            d.max_y = (ULONG)d.slots[i].y.LogicalMax;
    }

    TouchpadDevice* placed = (TouchpadDevice*)append_one((void**)&ctx->devices,
                                                         &ctx->device_count, &ctx->device_cap,
                                                         sizeof(TouchpadDevice));
    if (!placed) {
        free(d.slots);
        free(d.ppd_buf);
        return NULL;
    }
    *placed = d;
    return placed;
}

/* One WM_INPUT packet: collect its contacts, and hand over the frame once the
   report's contact count is reached. */
static void handle_packet(Touchpad* t, RAWINPUT* ri)
{
    const LibHid* hid = t->_hid;
    if (!hid) return;

    TouchpadDevice* d = device_for(t, ri->header.hDevice);
    if (!d) return;   /* no touch-pad contacts to read */

    PCHAR report = (PCHAR)ri->data.hid.bRawData;   /* includes the Report ID byte */
    ULONG report_len = ri->data.hid.dwSizeHid;

    if (d->has_contact_count) {
        ULONG count = (ULONG)d->contact_count.LogicalMax;
        hid->HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_DIGITIZER,
                           d->contact_count.LinkCollection,
                           HID_USAGE_DIGITIZER_CONTACT_COUNT,
                           &count, d->ppd, report, report_len);
        if (count > 0) {
            d->input_count = 0;          /* start of a new frame */
            d->inputs_expected = count;
        }
    } else {
        d->input_count = 0;              /* every packet is its own frame */
        d->inputs_expected = 1;
    }

    for (int slot_index = 0; slot_index < d->slot_count; ++slot_index) {
        const TouchPointerSlot* slot = &d->slots[slot_index];
        ULONG x, y;
        ULONG id = SLOT_CONTACT_ID_BASE + (ULONG)slot_index;

        if (hid->HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC,
                               slot->x.LinkCollection, HID_USAGE_GENERIC_X,
                               &x, d->ppd, report, report_len) != HIDP_STATUS_SUCCESS)
            continue; /* Packet probably doesn't contain this contact. */
        if (hid->HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC,
                               slot->y.LinkCollection, HID_USAGE_GENERIC_Y,
                               &y, d->ppd, report, report_len) != HIDP_STATUS_SUCCESS)
            continue;

        if (slot->has_id) {
            ULONG used_id;
            if (hid->HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_DIGITIZER,
                                   slot->id.LinkCollection,
                                   HID_USAGE_DIGITIZER_CONTACT_IDENTIFIER,
                                   &used_id, d->ppd, report, report_len) == HIDP_STATUS_SUCCESS)
                id = used_id;
        }

        /* The digitizer button usages of this contact. */
        bool tip = false;
        bool confident = !slot->has_confidence;
        ULONG usage_len = (ULONG)d->usage_button_cap;
        PUSAGE usages = d->usage_button_buffer;

        NTSTATUS status = hid->HidP_GetUsages(HidP_Input, HID_USAGE_PAGE_DIGITIZER,
                                         slot->link, usages, &usage_len,
                                         d->ppd, report, report_len);
        if (status == HIDP_STATUS_BUFFER_TOO_SMALL) {
            USAGE* grown = (USAGE*)heap_alloc(sizeof(USAGE) * usage_len);
            if (!grown) continue;
            free(d->usage_button_buffer);
            d->usage_button_buffer = grown;
            d->usage_button_cap = (int)usage_len;
            usages = grown;
            status = hid->HidP_GetUsages(HidP_Input, HID_USAGE_PAGE_DIGITIZER,
                                    slot->link, usages, &usage_len,
                                    d->ppd, report, report_len);
        }
        if (status == HIDP_STATUS_SUCCESS) {
            for (ULONG i = 0; i < usage_len; ++i) {
                if (usages[i] == HID_USAGE_DIGITIZER_TIP_SWITCH) tip = true;
                else if (usages[i] == HID_USAGE_DIGITIZER_CONFIDENCE) confident = true;
            }
        }

        TouchPointerValue* point = emplace_report(d, id);
        if (!point) continue;
        point->x = x;
        point->y = y;
        point->pressed = tip && confident;
    }

    if ((ULONG)d->input_count >= d->inputs_expected)
        t->_sink(d->inputs, (size_t)d->input_count, d->max_x, d->max_y, t->_sink_ctx);
}

void touchpad_init(Touchpad* t, TouchpadFrameSink sink, void* sink_ctx)
{
    app_assert(t != NULL);
    app_assert(sink != NULL);

    memset(t, 0, sizeof(*t));
    t->_sink = sink;
    t->_sink_ctx = sink_ctx;
    t->_ctx = (TouchpadCtx*)heap_alloc(sizeof(TouchpadCtx));
    if (t->_ctx) memset(t->_ctx, 0, sizeof(TouchpadCtx));
}

bool touchpad_open(Touchpad* t, HWND hwnd, const Config* cfg)
{
    app_assert(t != NULL);
    app_assert(cfg != NULL);
    t->_config = cfg;
    if (!t->_ctx) return false;
    if (t->_ctx->hook_open) return true;
    t->_ctx->hook_open = true;

    if (stubs_active() || !cfg->touchpad_enabled) return true;

    /* Without the HidP entry points the packets cannot be parsed, so the pad
     * stays closed - as though the feature were off. */
    t->_hid = hid_require();
    if (!t->_hid) return true;

    RAWINPUTDEVICE rid;
    rid.usUsagePage = HID_USAGE_PAGE_DIGITIZER;
    rid.usUsage     = HID_USAGE_DIGITIZER_TOUCH_PAD;
    rid.dwFlags     = RIDEV_INPUTSINK;   /* reports arrive even when unfocused */
    rid.hwndTarget  = hwnd;
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid))) {
        t->_ctx->hook_open = false;
        return false;
    }
    return true;
}

void touchpad_close(Touchpad* t)
{
    TouchpadCtx* ctx = t->_ctx;
    if (!ctx || !ctx->hook_open) return;
    ctx->hook_open = false;

    if (!stubs_active() && t->_hid && t->_config->touchpad_enabled) {
        RAWINPUTDEVICE rid;
        rid.usUsagePage = HID_USAGE_PAGE_DIGITIZER;
        rid.usUsage     = HID_USAGE_DIGITIZER_TOUCH_PAD;
        rid.dwFlags     = RIDEV_REMOVE;  /* RIDEV_REMOVE needs a null target */
        rid.hwndTarget  = NULL;
        gle_warnif(!RegisterRawInputDevices(&rid, 1, sizeof(rid)));
    }

    /* A frame half-collected when the filter went away is never completed. */
    for (int i = 0; i < ctx->device_count; ++i) {
        ctx->devices[i].input_count     = 0;
        ctx->devices[i].inputs_expected = 0;
    }
}

void touchpad_handle_input(Touchpad* t, HRAWINPUT raw_input)
{
    if (!t->_ctx) return;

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
        handle_packet(t, ri);

    free(buffer);
}

bool touchpad_is_open(const Touchpad* t)
{
    return t->_ctx && t->_ctx->hook_open;
}

void touchpad_fini(Touchpad* t)
{
    app_assert(t != NULL);
    touchpad_close(t);

    TouchpadCtx* ctx = t->_ctx;
    if (ctx) {
        for (int i = 0; i < ctx->device_count; ++i) {
            free(ctx->devices[i].slots);
            free(ctx->devices[i].inputs);
            free(ctx->devices[i].usage_button_buffer);
            free(ctx->devices[i].ppd_buf);
        }
        free(ctx->devices);
        free(ctx);
    }

    DBG_memset(t, sizeof(Touchpad));
}
