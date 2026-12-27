#pragma once

#define XINPUT_ITF 4
#define XINPUT_EP_IN 0x85
#define XINPUT_EP_OUT 0x05
#define XINPUT_DESCRIPTOR_LENGTH 40
#define XINPUT_DESCRIPTOR \
  9,4,XINPUT_ITF,0,2,0xff,0x5d,1,3, \
  17,0x21,0,1,1,0x25,XINPUT_EP_IN,20,0,0,0,0,0x13,XINPUT_EP_OUT,8,0,0, \
  7,5,XINPUT_EP_IN,3,32,0,4, \
  7,5,XINPUT_EP_OUT,3,32,0,8

void usb_gamepad_task(void);
