#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef enum {
    MAGIC_MOUSE_NONE,
    MAGIC_MOUSE_FIRST,
    MAGIC_MOUSE_SECOND,
    MAGIC_TRACKPAD_FIRST,
    MAGIC_TRACKPAD_SECOND
} magic_mouse_model_t;

typedef struct {
    bool tracking;
    uint8_t scroll_axis;
    uint8_t contact_id;
    int16_t last_x, last_y;
    int32_t residual_x, residual_y;
    uint32_t last_frame_ms;
} magic_mouse_scroll_t;

typedef struct {
    uint8_t buttons;
    int32_t x, y, wheel, pan;
    bool touch_frame;
} magic_mouse_event_t;

bool magic_keyboard_from_ids(uint16_t vendor, uint16_t product);
magic_mouse_model_t magic_mouse_model_from_ids(uint16_t vendor, uint16_t product);
magic_mouse_model_t magic_mouse_model_from_reports(unsigned mouse10,unsigned mouse12,unsigned battery47,unsigned feature55,unsigned battery90);
bool magic_mouse_decode(magic_mouse_model_t model, magic_mouse_scroll_t *scroll,
                        const uint8_t *report, size_t length, uint32_t now_ms,
                        magic_mouse_event_t *event);


