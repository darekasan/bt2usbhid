#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define TRACKPAD_CONTACTS 5
#define TRACKPAD_REPORT_BYTES (TRACKPAD_CONTACTS * 6 + 4)
#define TRACKPAD_X_MAX 6076
#define TRACKPAD_Y_MAX 5021

typedef struct {
    uint8_t id;
    uint16_t x, y;
    bool down;
} trackpad_contact_t;

typedef struct {
    trackpad_contact_t contacts[16];
    bool button;
} trackpad_frame_t;

bool trackpad_decode(const uint8_t *data, size_t length, trackpad_frame_t *frame);
void trackpad_update(const trackpad_frame_t *frame, uint32_t now_ms);
void trackpad_release(uint32_t now_ms);
const uint8_t *trackpad_peek(void);
void trackpad_consume(void);
