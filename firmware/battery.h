#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "btstack_hid.h"

// A Classic GET_REPORT target derived from the HID descriptor.
typedef struct {
    uint16_t id;
    hid_report_type_t type;
} battery_report_t;

bool battery_find_report(const uint8_t *descriptor,uint16_t length,bool apple,battery_report_t *report);
bool battery_legacy_keyboard_report(const uint8_t *descriptor,uint16_t length,bool apple,battery_report_t *report);
bool battery_decode_report(const uint8_t *descriptor,uint16_t length,bool apple,
                           hid_report_type_t type,const uint8_t *data,uint16_t size,uint8_t *percent);
