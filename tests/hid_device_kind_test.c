#include "hid_input.h"
#define CHECK(c) do{if(!(c))return __LINE__;}while(0)

int main(void){
    const uint8_t keyboard[]={0x05,1,0x09,6,0xa1,1,0xc0};
    const uint8_t mouse[]={0x05,1,0x09,2,0xa1,1,0x09,1,0xa1,0,0xc0,0xc0};
    const uint8_t gamepad[]={0x05,1,0x09,5,0xa1,1,0x05,9,0x09,1,0x81,2,0xc0};
    const uint8_t trackpad[]={0x05,0x0d,0x09,5,0xa1,1,0xc0};
    const uint8_t combo[]={0x05,1,0x09,6,0xa1,1,0xc0,0x09,2,0xa1,1,0xc0};
    const uint8_t extended[]={0x0b,0x04,0,0x01,0,0xa1,1,0xc0};
    const uint8_t vendor[]={0x06,0,0xff,0x09,5,0xa1,1,0x05,1,0x09,5,0x81,2,0xc0};
    const uint8_t malformed[]={0x05,1,0x09,6,0xa1,1,0x05};
    CHECK(hid_input_device_kinds(keyboard,sizeof(keyboard))==HID_KIND_KEYBOARD);
    CHECK(hid_input_device_kinds(mouse,sizeof(mouse))==HID_KIND_MOUSE);
    CHECK(hid_input_device_kinds(gamepad,sizeof(gamepad))==HID_KIND_GAMEPAD);
    CHECK(hid_input_device_kinds(trackpad,sizeof(trackpad))==HID_KIND_TOUCHPAD);
    CHECK(hid_input_device_kinds(combo,sizeof(combo))==(HID_KIND_KEYBOARD|HID_KIND_MOUSE));
    CHECK(hid_input_device_kinds(extended,sizeof(extended))==HID_KIND_GAMEPAD);
    CHECK(hid_input_device_kinds(vendor,sizeof(vendor))==0);
    CHECK(hid_input_device_kinds(malformed,sizeof(malformed))==0);
    return 0;
}
