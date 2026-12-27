#include "tusb.h"
#include "device/usbd_pvt.h"
#include "pico/stdlib.h"
#include "pico/unique_id.h"
#include "bridge.h"
#include "gamepad.h"
#include "xinput_usb.h"
#include <string.h>

static gamepad_state_t state;
static uint8_t report[XINPUT_REPORT_SIZE],tx[XINPUT_REPORT_SIZE],last[XINPUT_REPORT_SIZE],rx[32],control[32];
static bool opened,force_report;

void usb_gamepad_reset(void){memset(&state,0,sizeof(state));gamepad_encode(&state,report);force_report=true;}
void usb_gamepad_input(const uint8_t *desc,uint16_t len,const uint8_t *data,uint16_t size){
    if(gamepad_decode(&state,desc,len,data,size))gamepad_encode(&state,report);
}
static void driver_init(void){usb_gamepad_reset();}
static bool driver_deinit(void){opened=false;return true;}
static void driver_reset(uint8_t rhport){(void)rhport;opened=false;force_report=true;}
static uint16_t driver_open(uint8_t rhport,const tusb_desc_interface_t *itf,uint16_t len){
    if(itf->bInterfaceNumber!=XINPUT_ITF||itf->bInterfaceClass!=0xff||
       itf->bInterfaceSubClass!=0x5d||itf->bInterfaceProtocol!=1||len<XINPUT_DESCRIPTOR_LENGTH)return 0;
    const uint8_t *p=(const uint8_t *)itf;
    const tusb_desc_endpoint_t *in=(const tusb_desc_endpoint_t *)(p+26);
    const tusb_desc_endpoint_t *out=(const tusb_desc_endpoint_t *)(p+33);
    if(in->bEndpointAddress!=XINPUT_EP_IN||out->bEndpointAddress!=XINPUT_EP_OUT)return 0;
    if(!usbd_edpt_open(rhport,in)||!usbd_edpt_open(rhport,out))return 0;
    opened=true;force_report=true;bridge_usb_diagnostic("USB XInput interface open",0,0);
    usbd_edpt_xfer(rhport,XINPUT_EP_OUT,rx,sizeof(rx));
    return XINPUT_DESCRIPTOR_LENGTH;
}
static bool driver_control(uint8_t rhport,uint8_t stage,const tusb_control_request_t *r){
    if(stage!=CONTROL_STAGE_SETUP)return true;
    if(r->wIndex!=XINPUT_ITF)return false;
    if(r->bmRequestType==0xa1&&r->bRequest==1&&r->wValue==0x0100)
        return tud_control_xfer(rhport,r,report,sizeof(report));
    if(r->bmRequestType==0x21&&r->bRequest==9&&r->wLength<=sizeof(control))
        return tud_control_xfer(rhport,r,control,r->wLength);
    if(r->bmRequestType==0x81&&r->bRequest==10){
        control[0]=0;return tud_control_xfer(rhport,r,control,1);
    }
    if(r->bmRequestType==0x01&&r->bRequest==11&&r->wValue==0)return tud_control_status(rhport,r);
    return false;
}
static bool driver_xfer(uint8_t rhport,uint8_t ep,xfer_result_t result,uint32_t count){
    (void)result;(void)count;
    if(ep==XINPUT_EP_OUT&&opened)usbd_edpt_xfer(rhport,ep,rx,sizeof(rx));
    return true;
}
static const usbd_class_driver_t driver={
    .name="XInput",.init=driver_init,.deinit=driver_deinit,.reset=driver_reset,
    .open=driver_open,.control_xfer_cb=driver_control,.xfer_cb=driver_xfer
};
usbd_class_driver_t const *usbd_app_driver_get_cb(uint8_t *count){*count=1;return &driver;}
void usb_gamepad_task(void){
    static uint32_t next;
    if(!opened||!tud_mounted()||usbd_edpt_busy(0,XINPUT_EP_IN))return;
    uint32_t now=to_ms_since_boot(get_absolute_time());
    if(!force_report&&!memcmp(report,last,sizeof(report))&&(int32_t)(now-next)<0)return;
    if(!usbd_edpt_claim(0,XINPUT_EP_IN))return;
    memcpy(tx,report,sizeof(tx));
    if(usbd_edpt_xfer(0,XINPUT_EP_IN,tx,sizeof(tx))){
        memcpy(last,tx,sizeof(last));force_report=false;next=now+16;
    }else usbd_edpt_release(0,XINPUT_EP_IN);
}

// Only interface 4 receives the Windows XUSB compatible ID.
static const uint8_t ms_os_20[]={
  10,0,0,0,0,0,3,6,46,0,
  8,0,1,0,0,0,36,0,
  8,0,2,0,XINPUT_ITF,0,28,0,
  20,0,3,0,'X','U','S','B','1','0',0,0,0,0,0,0,0,0,0,0
};
static const uint8_t bos[]={
 TUD_BOS_DESCRIPTOR(5+TUD_BOS_MICROSOFT_OS_DESC_LEN,1),
 TUD_BOS_MS_OS_20_DESCRIPTOR(sizeof(ms_os_20),0x22)
};
uint8_t const *tud_descriptor_bos_cb(void){bridge_usb_diagnostic("USB BOS requested",0,0);return bos;}

// Microsoft OS 1.0 extended compatibility descriptor, for older Windows.
static const uint8_t ms_os_10[]={
 40,0,0,0,0,1,4,0,1,0,0,0,0,0,0,0,
 XINPUT_ITF,1,'X','U','S','B','1','0',0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};
bool tud_vendor_control_xfer_cb(uint8_t rhport,uint8_t stage,const tusb_control_request_t *r){
    if(stage!=CONTROL_STAGE_SETUP)return true;
    if(r->bmRequestType==0xc0&&r->bRequest==0x22&&r->wIndex==7){
        bridge_usb_diagnostic("USB MS OS 2 requested",0,0);
        return tud_control_xfer(rhport,r,(void *)ms_os_20,sizeof(ms_os_20));
    }
    if(r->bmRequestType==0xc0&&r->bRequest==0x21&&r->wIndex==4){
        bridge_usb_diagnostic("USB MS OS 1 requested",0,0);
        return tud_control_xfer(rhport,r,(void *)ms_os_10,sizeof(ms_os_10));
    }
    if(r->bmRequestType==0xc0&&r->bRequest==1&&r->wValue==0&&r->wIndex==0){
        pico_unique_board_id_t id;pico_get_unique_board_id(&id);
        memcpy(control,id.id+PICO_UNIQUE_BOARD_ID_SIZE_BYTES-4,4);
        return tud_control_xfer(rhport,r,control,4);
    }
    if(r->bmRequestType==0xc1&&r->bRequest==1&&r->wIndex==XINPUT_ITF){
        if(r->wValue==0){
            memset(control,0,8);control[1]=8;
            return tud_control_xfer(rhport,r,control,8);
        }
        if(r->wValue==0x0100){
            const gamepad_state_t caps={.buttons=0xf31f,.left_trigger=255,.right_trigger=255,
                .left_x=32767,.left_y=32767,.right_x=32767,.right_y=32767};
            gamepad_encode(&caps,control);
            return tud_control_xfer(rhport,r,control,XINPUT_REPORT_SIZE);
        }
    }
    if(r->bmRequestType==0x41&&r->bRequest==0&&r->wIndex==XINPUT_ITF&&r->wLength==0)
        return tud_control_status(rhport,r);
    return false;
}
