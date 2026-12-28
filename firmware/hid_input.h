#pragma once
#include "input_state.h"

typedef struct {
    uint8_t keys[INPUT_KEY_BYTES];
    uint8_t buttons;
    int32_t dx,dy,wheel,pan;
    bool key,mouse,movement,rollover;
} hid_input_event_t;

void hid_input_decode(const uint8_t *descriptor,uint16_t descriptor_length,
                      const uint8_t *data,uint16_t size,hid_input_event_t *event);

// Bitmask allows a combined keyboard/mouse device to expose both kinds.
enum {
    HID_KIND_KEYBOARD = 1,
    HID_KIND_MOUSE = 2,
    HID_KIND_GAMEPAD = 4,
    HID_KIND_TOUCHPAD = 8,
    HID_KIND_MASK = 15
};
uint8_t hid_input_device_kinds(const uint8_t *descriptor,uint16_t descriptor_length);
