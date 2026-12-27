#include "hid_input.h"
#include "magic_mouse.h"
#include <string.h>
#define CHECK(c) do { if (!(c)) return __LINE__; } while (0)
// Representative standard keyboard HID with a separate vendor report.
static const uint8_t descriptor[]={
  0x05,1,0x09,6,0xa1,1,0x85,1,
  0x05,7,0x19,0xe0,0x29,0xe7,0x15,0,0x25,1,0x75,1,0x95,8,0x81,2,
  0x75,8,0x95,1,0x81,3,
  0x19,0,0x29,0xe7,0x15,0,0x26,0xe7,0,0x75,8,0x95,6,0x81,0,0xc0,
  0x06,0,0xff,0x09,1,0xa1,1,0x85,2,0x15,0,0x26,0xff,0,0x75,8,0x95,2,0x09,2,0x81,2,0xc0
};
int main(void){
    const uint16_t products[]={0x0267,0x026c,0x029c,0x029a,0x029f,0x0320,0x0321,0x0322};
    for(unsigned i=0;i<sizeof(products)/sizeof(products[0]);i++){
        CHECK(magic_keyboard_from_ids(0x004c,products[i]));
        CHECK(magic_keyboard_from_ids(0x05ac,products[i]));
        CHECK(magic_mouse_model_from_ids(0x05ac,products[i])==MAGIC_MOUSE_NONE);
    }
    CHECK(!magic_keyboard_from_ids(0x05ac,0x0323));
    CHECK(!magic_keyboard_from_ids(0xffff,0x0321));
    uint8_t report[]={1,0x0a,0,4,0x59,0,0,0,0};
    hid_input_event_t e;
    hid_input_decode(descriptor,sizeof(descriptor),report,sizeof(report),&e);
    CHECK(e.key&&!e.rollover&&!e.mouse);
    CHECK((e.keys[0xe1/8]&(1u<<(0xe1%8)))!=0);
    CHECK((e.keys[0xe3/8]&(1u<<(0xe3%8)))!=0);
    CHECK((e.keys[4/8]&(1u<<(4%8)))!=0);
    CHECK((e.keys[0x59/8]&(1u<<(0x59%8)))!=0);
    input_state_init();input_state_keyboard_consume();input_state_update(0,0,1,e.keys,0,0,0,0,0);
    uint8_t usb[8];
    CHECK(input_state_keyboard_peek(usb));
    CHECK(usb[0]==0x0a&&usb[2]==4&&usb[3]==0x59);
    input_state_keyboard_consume();
    report[3]=1;hid_input_decode(descriptor,sizeof(descriptor),report,sizeof(report),&e);
    CHECK(e.key&&e.rollover);
    const uint8_t vendor[]={2,0xff,0xff};
    hid_input_decode(descriptor,sizeof(descriptor),vendor,sizeof(vendor),&e);
    CHECK(!e.key&&!e.mouse&&!e.movement);
    memset(report+1,0,sizeof(report)-1);
    hid_input_decode(descriptor,sizeof(descriptor),report,sizeof(report),&e);
    CHECK(e.key&&!e.rollover);
    input_state_update(0,0,1,e.keys,0,0,0,0,0);
    CHECK(input_state_keyboard_peek(usb));
    for(unsigned i=0;i<8;i++)CHECK(usb[i]==0);
    return 0;
}
