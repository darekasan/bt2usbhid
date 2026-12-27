#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IAP2_HID_DESCRIPTOR_MAX 512

typedef struct {
    uint8_t descriptor[IAP2_HID_DESCRIPTOR_MAX];
    uint16_t descriptor_len,component;
    bool has_report_id;
} iap2_hid_t;

bool iap2_hid_advertised(const uint8_t *data,size_t len);
bool iap2_hid_start(iap2_hid_t *hid,const uint8_t *data,size_t len);
bool iap2_hid_report(const iap2_hid_t *hid,const uint8_t *data,size_t len,
                     const uint8_t **report,uint16_t *report_len);
bool iap2_hid_stop(iap2_hid_t *hid,const uint8_t *data,size_t len);
