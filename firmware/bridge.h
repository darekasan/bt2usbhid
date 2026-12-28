#pragma once
#include <stdint.h>
#include <stdbool.h>
void bridge_command(const uint8_t *data, uint16_t len);
void bridge_status(uint8_t *data);
void bridge_usb_diagnostic(const char *stage,uint8_t status,uint8_t reason);
void oled_init(void);
bool oled_present(void);
void oled_status(unsigned connected,unsigned registered,bool pairing,unsigned passkey,uint8_t pin_flags,const char *const *names,const uint8_t *battery_levels,const uint8_t *device_kinds);
void usb_init(void);
void usb_task(void);
bool usb_ready(uint8_t instance);
bool usb_keyboard(const uint8_t *keys);
bool usb_touchpad_mode(void);
uint8_t usb_touchpad_switches(void);
bool usb_touchpad(const uint8_t *report);
void usb_gamepad_reset(void);
void usb_gamepad_input(const uint8_t *desc,uint16_t len,const uint8_t *data,uint16_t size);
bool usb_mouse(uint8_t buttons,int8_t x,int8_t y,int8_t wheel,int8_t pan);


