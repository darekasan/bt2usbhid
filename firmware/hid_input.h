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
