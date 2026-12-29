#include "battery.h"
#include <string.h>
#define CHECK(c) do{if(!(c))return __LINE__;}while(0)

// The percentage occupies the second byte of a numbered input report.
// A separate feature report covers a non-100 logical maximum.
static const uint8_t standard[]={
    0x05,0x06,0x09,0x01,0xa1,1,
    0x85,0x08,0x15,0,0x25,100,0x75,8,0x95,1,
    0x09,0x21,0x81,2,0x09,0x20,0x81,2,
    0x85,0x09,0x15,0,0x26,0xff,0,0x75,8,0x95,1,
    0x09,0x20,0xb1,2,0xc0
};
static const uint8_t apple[]={
    0x06,0,0xff,0x09,1,0xa1,1,
    0x85,0x90,0x15,0,0x25,100,0x75,8,0x95,2,0x09,1,0x81,2,
    0xc0
};
// Apple Wireless Keyboard reports Battery Strength as input 0x47, even
// though the corresponding Bluetooth GET_REPORT must request a feature.
static const uint8_t legacy_keyboard[]={
    0x05,0x06,0x09,1,0xa1,1,0x85,0x47,0x15,0,0x26,0xff,0,
    0x75,8,0x95,1,0x09,0x20,0x81,2,0xc0
};
static const uint8_t unnumbered[]={
    0x05,0x06,0x09,1,0xa1,1,0x15,0,0x25,100,
    0x75,8,0x95,1,0x09,0x20,0xb1,2,0xc0
};
int main(void){
    battery_report_t query;
    uint8_t percent=0xff;
    CHECK(battery_find_report(standard,sizeof(standard),false,&query));
    CHECK(query.id==8&&query.type==HID_REPORT_TYPE_INPUT);
    const uint8_t input[]={8,10,75};
    CHECK(battery_decode_report(standard,sizeof(standard),false,HID_REPORT_TYPE_INPUT,input,sizeof(input),&percent)&&percent==75);
    CHECK(!battery_decode_report(standard,sizeof(standard),false,HID_REPORT_TYPE_INPUT,input,2,&percent));
    const uint8_t invalid[]={8,10,101};
    CHECK(!battery_decode_report(standard,sizeof(standard),false,HID_REPORT_TYPE_INPUT,invalid,sizeof(invalid),&percent));
    const uint8_t feature[]={9,128};
    CHECK(battery_decode_report(standard,sizeof(standard),false,HID_REPORT_TYPE_FEATURE,feature,sizeof(feature),&percent)&&percent==50);
    CHECK(battery_find_report(unnumbered,sizeof(unnumbered),false,&query)&&query.id==HID_REPORT_ID_UNDEFINED&&query.type==HID_REPORT_TYPE_FEATURE);
    const uint8_t zero[]={0};
    CHECK(battery_decode_report(unnumbered,sizeof(unnumbered),false,HID_REPORT_TYPE_FEATURE,zero,sizeof(zero),&percent)&&percent==0);
    CHECK(battery_find_report(apple,sizeof(apple),true,&query)&&query.id==0x90);
    CHECK(!battery_find_report(apple,sizeof(apple),false,&query));
    CHECK(battery_legacy_keyboard_report(legacy_keyboard,sizeof(legacy_keyboard),true,&query));
    CHECK(query.id==0x47&&query.type==HID_REPORT_TYPE_FEATURE);
    CHECK(battery_legacy_keyboard_report(legacy_keyboard,sizeof(legacy_keyboard),false,&query));
    CHECK(!battery_legacy_keyboard_report(standard,sizeof(standard),false,&query));
    CHECK(!battery_legacy_keyboard_report(apple,sizeof(apple),true,&query));
    const uint8_t aa[]={0x47,64},rechargeable[]={0x90,2,81};
    CHECK(battery_decode_report(legacy_keyboard,sizeof(legacy_keyboard),true,HID_REPORT_TYPE_FEATURE,aa,sizeof(aa),&percent)&&percent==64);
    CHECK(battery_decode_report(NULL,0,true,HID_REPORT_TYPE_INPUT,aa,sizeof(aa),&percent)&&percent==64);
    CHECK(battery_decode_report(apple,sizeof(apple),true,HID_REPORT_TYPE_INPUT,rechargeable,sizeof(rechargeable),&percent)&&percent==81);
    CHECK(!battery_decode_report(apple,sizeof(apple),false,HID_REPORT_TYPE_INPUT,rechargeable,sizeof(rechargeable),&percent));
    const uint8_t malformed[]={0x90,2,0xff};
    CHECK(!battery_decode_report(apple,sizeof(apple),true,HID_REPORT_TYPE_INPUT,malformed,sizeof(malformed),&percent));
    return 0;
}
