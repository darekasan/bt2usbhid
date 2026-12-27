#include "magic_mouse.h"
#include <string.h>

// The Bluetooth HID report layouts are documented in the Linux hid-magicmouse
// driver and public Magic Mouse protocol notes. The gesture engine below uses
// a per-contact position accumulator and ordinary USB wheel detents.
#define TOUCH_BYTES 8u
#define MAX_TOUCHES 15u
#define TOUCH_START 0x30u
#define TOUCH_DRAG 0x40u
#define SCROLL_DEAD_ZONE 36
#define SCROLL_UNITS_PER_DETENT 80
#define TOUCH_TIMEOUT_MS 300u
enum { SCROLL_AXIS_NONE, SCROLL_AXIS_HORIZONTAL, SCROLL_AXIS_VERTICAL };

bool magic_keyboard_from_ids(uint16_t vendor, uint16_t product) {
    if (vendor != 0x05ac && vendor != 0x004c) return false;
    switch (product) {
        case 0x0267: case 0x026c:
        case 0x029c: case 0x029a: case 0x029f:
        case 0x0320: case 0x0321: case 0x0322:
            return true;
        default: return false;
    }
}

magic_mouse_model_t magic_mouse_model_from_ids(uint16_t vendor, uint16_t product) {
    // Device Identification may use either the USB or Bluetooth vendor ID.
    if (vendor != 0x05ac && vendor != 0x004c) return MAGIC_MOUSE_NONE;
    switch (product) {
        case 0x0265:
        case 0x0324:
            return MAGIC_TRACKPAD_SECOND;
        case 0x030e:
            return MAGIC_TRACKPAD_FIRST;
        case 0x030d:
        case 0x0310:
            return MAGIC_MOUSE_FIRST;
        case 0x0269:
        case 0x0323:
            return MAGIC_MOUSE_SECOND;
        default:
            return MAGIC_MOUSE_NONE;
    }
}

magic_mouse_model_t magic_mouse_model_from_reports(unsigned mouse10,unsigned mouse12,
                                                  unsigned battery47,unsigned feature55,
                                                  unsigned battery90) {
    // The original mouse has normal mouse report 0x10, battery report
    // 0x47, and vendor feature 0x55. The rechargeable versions have
    // report 0x12 (seven payload bytes), feature 0x55, and battery 0x90.
    if (feature55 && mouse10 && battery47) return MAGIC_MOUSE_FIRST;
    if (feature55 && mouse12 == 7 && battery90) return MAGIC_MOUSE_SECOND;
    return MAGIC_MOUSE_NONE;
}

static int16_t signed_bits(uint16_t value, unsigned bits) {
    uint16_t sign = (uint16_t)(1u << (bits - 1));
    uint16_t mask = (uint16_t)((1u << bits) - 1u);
    value &= mask;
    return (int16_t)((int32_t)(value ^ sign) - sign);
}

static int32_t magnitude(int32_t value) {
    return value < 0 ? -value : value;
}

static void reset_contact(magic_mouse_scroll_t *scroll) {
    scroll->tracking = false;
    scroll->scroll_axis = SCROLL_AXIS_NONE;
    scroll->residual_x = 0;
    scroll->residual_y = 0;
}

static void update_scroll(magic_mouse_scroll_t *scroll, const uint8_t *touch,
                          uint32_t now_ms, magic_mouse_event_t *event) {
    uint8_t id = (uint8_t)(((touch[6] & 3u) << 2) | (touch[5] >> 6));
    int16_t x = signed_bits((uint16_t)(touch[0] | ((touch[1] & 15u) << 8)), 12);
    int16_t y = (int16_t)-signed_bits((uint16_t)((touch[1] >> 4) | (touch[2] << 4)), 12);
    uint8_t state = touch[7] & 0xf0u;

    if (!scroll->tracking || scroll->contact_id != id || state == TOUCH_START ||
        now_ms - scroll->last_frame_ms > TOUCH_TIMEOUT_MS) {
        reset_contact(scroll);
        scroll->tracking = true;
        scroll->contact_id = id;
        scroll->last_x = x;
        scroll->last_y = y;
        return;
    }

    // Select the dominant direction once, after the initial dead zone.
    // Keep that axis until the finger lifts or the gesture is reset.
    int32_t dx = (int32_t)x - scroll->last_x;
    int32_t dy = (int32_t)scroll->last_y - y;
    scroll->last_x = x;
    scroll->last_y = y;
    if (scroll->scroll_axis == SCROLL_AXIS_NONE) {
        scroll->residual_x += dx;
        scroll->residual_y += dy;
        int32_t horizontal = magnitude(scroll->residual_x);
        int32_t vertical = magnitude(scroll->residual_y);
        if (horizontal < SCROLL_DEAD_ZONE && vertical < SCROLL_DEAD_ZONE) return;
        scroll->scroll_axis = horizontal > vertical ? SCROLL_AXIS_HORIZONTAL : SCROLL_AXIS_VERTICAL;
        scroll->residual_x = 0;
        scroll->residual_y = 0;
        return;
    }

    if (scroll->scroll_axis == SCROLL_AXIS_HORIZONTAL) {
        scroll->residual_x += dx;
        event->pan = scroll->residual_x / SCROLL_UNITS_PER_DETENT;
        scroll->residual_x -= event->pan * SCROLL_UNITS_PER_DETENT;
    } else {
        scroll->residual_y += dy;
        event->wheel = scroll->residual_y / SCROLL_UNITS_PER_DETENT;
        scroll->residual_y -= event->wheel * SCROLL_UNITS_PER_DETENT;
    }
}

bool magic_mouse_decode(magic_mouse_model_t model, magic_mouse_scroll_t *scroll,
                        const uint8_t *report, size_t length, uint32_t now_ms,
                        magic_mouse_event_t *event) {
    if (!scroll || !report || !length || !event) return false;
    size_t header;
    memset(event, 0, sizeof(*event));

    if (model == MAGIC_MOUSE_FIRST && report[0] == 0x29) {
        header = 6;
        if (length < header || (length - header) % TOUCH_BYTES) return false;
        event->buttons = report[3] & 3u;
        event->x = signed_bits((uint16_t)(report[1] | ((report[3] & 0x0cu) << 6)), 10);
        event->y = signed_bits((uint16_t)(report[2] | ((report[3] & 0x30u) << 4)), 10);
    } else if (model == MAGIC_MOUSE_SECOND && report[0] == 0x12) {
        if (length == 8) {
            header = 8;
        } else {
            header = 14;
            if (length < header || (length - header) % TOUCH_BYTES) return false;
        }
        event->buttons = report[1] & 3u;
        event->x = signed_bits((uint16_t)(report[2] | (report[3] << 8)), 16);
        event->y = signed_bits((uint16_t)(report[4] | (report[5] << 8)), 16);
    } else {
        return false;
    }

    size_t count = (length - header) / TOUCH_BYTES;
    if (count > MAX_TOUCHES) return false;
    event->touch_frame = model == MAGIC_MOUSE_FIRST || header == 14;

    // Recognize one finger scrolling. A second contact, mechanical click,
    // release, or missing touch information ends the current scroll gesture.
    const uint8_t *active = NULL;
    unsigned active_count = 0;
    for (size_t i = 0; i < count; i++) {
        const uint8_t *touch = report + header + i * TOUCH_BYTES;
        uint8_t state = touch[7] & 0xf0u;
        if (state == TOUCH_START || state == TOUCH_DRAG) {
            active = touch;
            active_count++;
        }
    }
    if (active_count == 1 && !event->buttons)
        update_scroll(scroll, active, now_ms, event);
    else
        reset_contact(scroll);

    scroll->last_frame_ms = now_ms;
    return true;
}


