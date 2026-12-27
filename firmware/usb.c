#include "tusb.h"
#include "pico/stdlib.h"
#include "bridge.h"
#include <string.h>
#include "trackpad.h"
#include "touchpad_hid.h"
#include "xinput_usb.h"
static uint8_t touchpad_mode, touchpad_switches=3;
static const uint8_t keyboard[] = { TUD_HID_REPORT_DESC_KEYBOARD() };
static const uint8_t mouse[] = { TUD_HID_REPORT_DESC_MOUSE() };
static const uint8_t config_hid[] = {
  0x06,0x00,0xff,0x09,0x01,0xa1,0x01,0x15,0,0x26,0xff,0,
  0x85,1,0x75,8,0x95,63,0x09,1,0x81,2,0x95,16,0x09,2,0x91,2,0xc0
};
static const tusb_desc_device_t device = {
 .bLength=sizeof(tusb_desc_device_t),.bDescriptorType=TUSB_DESC_DEVICE,.bcdUSB=0x0210,
 .bMaxPacketSize0=64,.idVendor=BT2USB_USB_VID,.idProduct=BT2USB_USB_PID,.bcdDevice=0x0105,
 .iManufacturer=1,.iProduct=2,.bNumConfigurations=1
};
uint8_t const *tud_descriptor_device_cb(void){return (const uint8_t*)&device;}
uint8_t const *tud_hid_descriptor_report_cb(uint8_t i){return i==0?keyboard:i==1?mouse:i==2?config_hid:touchpad_hid;}
#define TOTAL (TUD_CONFIG_DESC_LEN+3*TUD_HID_DESC_LEN+TUD_HID_INOUT_DESC_LEN+XINPUT_DESCRIPTOR_LENGTH)
static const uint8_t configuration[]={
 TUD_CONFIG_DESCRIPTOR(1,5,0,TOTAL,0,100),
 TUD_HID_DESCRIPTOR(0,0,HID_ITF_PROTOCOL_KEYBOARD,sizeof(keyboard),0x81,16,1),
 TUD_HID_DESCRIPTOR(1,0,HID_ITF_PROTOCOL_MOUSE,sizeof(mouse),0x82,16,1),
 TUD_HID_INOUT_DESCRIPTOR(2,0,HID_ITF_PROTOCOL_NONE,sizeof(config_hid),0x03,0x83,64,5),
 TUD_HID_DESCRIPTOR(3,0,HID_ITF_PROTOCOL_NONE,sizeof(touchpad_hid),0x84,64,1),
 XINPUT_DESCRIPTOR
};
uint8_t const *tud_descriptor_configuration_cb(uint8_t i){(void)i;return configuration;}
uint16_t const *tud_descriptor_string_cb(uint8_t index,uint16_t lang){
 (void)lang;static uint16_t out[32]; const char *s=index==1?"BT2USB":index==2?"Bluetooth HID Bridge":index==3?"BT2USB Gamepad":0;
 if(index==0xee){bridge_usb_diagnostic("USB MS OS string requested",0,0);static const uint16_t ms[]={0x0312,'M','S','F','T','1','0','0',0x21};return ms;}
 if(index==0){out[0]=0x0304;out[1]=0x0409;return out;}if(!s)return 0;
 unsigned n=strlen(s);for(unsigned i=0;i<n;i++)out[i+1]=s[i];out[0]=0x0300|(2*n+2);return out;
}
uint16_t tud_hid_get_report_cb(uint8_t instance,uint8_t id,hid_report_type_t type,uint8_t *buf,uint16_t len){
 if(instance==3&&type==HID_REPORT_TYPE_FEATURE){
  if(id==3){uint16_t n=len<256?len:256;memset(buf,0,n);return n;}
  if(len&&id==2){buf[0]=5;return 1;}
  if(len&&id==4){buf[0]=touchpad_mode;return 1;}
  if(len&&id==5){buf[0]=touchpad_switches;return 1;}
  return 0;
 }
 if(instance!=2)return 0;uint8_t status[64];bridge_status(status);uint16_t n=len<63?len:63;memcpy(buf,status,n);return n;
}
void tud_hid_set_report_cb(uint8_t instance,uint8_t id,hid_report_type_t type,uint8_t const *buf,uint16_t len){
 if(instance==3&&type==HID_REPORT_TYPE_FEATURE&&len){
  if(id==4&&(buf[0]==0||buf[0]==3))touchpad_mode=buf[0];
  if(id==5)touchpad_switches=buf[0]&3;
 }
 if(instance==2&&type==HID_REPORT_TYPE_OUTPUT){if(id==1)bridge_command(buf,len);else if(id==0&&len>1&&buf[0]==1)bridge_command(buf+1,len-1);}
}
bool usb_touchpad_mode(void){return touchpad_mode==3;}
uint8_t usb_touchpad_switches(void){return touchpad_switches;}
bool usb_touchpad(const uint8_t *report){return tud_hid_n_report(3,1,report,TRACKPAD_REPORT_BYTES);}
void tud_umount_cb(void){touchpad_mode=0;touchpad_switches=3;}
void usb_init(void){tud_init(0);}
void usb_task(void){tud_task();usb_gamepad_task();static uint32_t next;uint32_t now=to_ms_since_boot(get_absolute_time());if((int32_t)(now-next)>=0&&tud_hid_n_ready(2)){uint8_t status[64];bridge_status(status);if(tud_hid_n_report(2,1,status,63))next=now+50;}}
bool usb_ready(uint8_t instance){return tud_hid_n_ready(instance);}
bool usb_keyboard(const uint8_t *keys){return tud_hid_n_report(0,0,keys,8);}
bool usb_mouse(uint8_t buttons,int8_t x,int8_t y,int8_t wheel,int8_t pan){if(tud_hid_n_get_protocol(1)==HID_PROTOCOL_BOOT){uint8_t b[]={buttons,(uint8_t)x,(uint8_t)y};return tud_hid_n_report(1,0,b,3);}return tud_hid_n_mouse_report(1,0,buttons,x,y,wheel,pan);}




