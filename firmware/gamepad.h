#pragma once
#include <stdbool.h>
#include <stdint.h>

#define XINPUT_REPORT_SIZE 20

typedef struct {
    uint16_t buttons;
    uint8_t left_trigger,right_trigger;
    int16_t left_x,left_y,right_x,right_y;
} gamepad_state_t;

bool gamepad_decode(gamepad_state_t *state,const uint8_t *desc,uint16_t desc_len,
                    const uint8_t *data,uint16_t size);
void gamepad_encode(const gamepad_state_t *state,uint8_t report[XINPUT_REPORT_SIZE]);
