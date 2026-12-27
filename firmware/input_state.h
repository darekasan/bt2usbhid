#pragma once
#include <stdbool.h>
#include <stdint.h>

#define INPUT_DEVICE_COUNT 8
#define INPUT_KEY_BYTES 32

typedef struct {
    uint8_t buttons;
    int8_t x, y, wheel, pan;
} input_mouse_packet_t;

void input_state_init(void);
void input_state_clear_device(unsigned device);
void input_state_update(unsigned device, uint8_t service, uint8_t report_id,
                        const uint8_t *keyboard, const uint8_t *buttons,
                        int32_t x, int32_t y, int32_t wheel, int32_t pan);
bool input_state_keyboard_peek(uint8_t packet[8]);
void input_state_keyboard_consume(void);
bool input_state_mouse_peek(input_mouse_packet_t *packet);
void input_state_mouse_consume(const input_mouse_packet_t *packet);

