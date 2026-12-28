#include "hid_input.h"
#include "btstack_hid_parser.h"
#include <string.h>

void hid_input_decode(const uint8_t *descriptor,uint16_t descriptor_length,
                      const uint8_t *data,uint16_t size,hid_input_event_t *event) {
    memset(event,0,sizeof(*event));
    if(!descriptor||!descriptor_length||!data||!size)return;
    btstack_hid_parser_t parser;
    btstack_hid_parser_init(&parser,descriptor,descriptor_length,HID_REPORT_TYPE_INPUT,data,size);
    while(btstack_hid_parser_has_more(&parser)){
        uint16_t page,usage;
        int32_t value;
        btstack_hid_parser_get_field(&parser,&page,&usage,&value);
        if(page==7){
            event->key=true;
            if(value&&usage>=1&&usage<=3)event->rollover=true;
            if(value&&usage>=4&&usage<=0xe7)event->keys[usage/8]|=(uint8_t)(1u<<(usage%8));
        }
        if(page==9&&usage>=1&&usage<=8){
            event->mouse=true;
            if(value)event->buttons|=1u<<(usage-1);
        }
        if(page==1){
            if(usage==0x30){event->dx+=value;event->movement=true;}
            if(usage==0x31){event->dy+=value;event->movement=true;}
            if(usage==0x38){event->wheel+=value;event->movement=true;}
        }
        if(page==0xc&&usage==0x238){event->pan+=value;event->movement=true;}
    }
}

uint8_t hid_input_device_kinds(const uint8_t *desc,uint16_t len){
    if(!desc||!len)return 0;
    btstack_hid_descriptor_iterator_t it;
    btstack_hid_descriptor_iterator_init(&it,desc,len);
    uint16_t page=0,pages[8]={0};
    unsigned depth=0;
    uint32_t usage=0;
    uint8_t kinds=0;
    while(btstack_hid_descriptor_iterator_has_more(&it)){
        const hid_descriptor_item_t *item=btstack_hid_descriptor_iterator_get_item(&it);
        if(item->item_type==Global){
            if(item->item_tag==UsagePage)page=(uint16_t)item->item_value;
            else if(item->item_tag==Push){
                if(depth==sizeof(pages)/sizeof(pages[0]))return 0;
                pages[depth++]=page;
            }else if(item->item_tag==Pop){
                if(!depth)return 0;
                page=pages[--depth];
            }
        }else if(item->item_type==Local&&item->item_tag==Usage){
            usage=item->data_size==4?(uint32_t)item->item_value:((uint32_t)page<<16)|(uint16_t)item->item_value;
        }else if(item->item_type==Main){
            // Application collections describe the device's function, whereas
            // axes and buttons inside a collection do not identify its kind.
            if(item->item_tag==Coll&&item->item_value==1){
                if(usage==0x00010006||usage==0x00010007)kinds|=HID_KIND_KEYBOARD;
                else if(usage==0x00010001||usage==0x00010002)kinds|=HID_KIND_MOUSE;
                else if(usage==0x00010004||usage==0x00010005||usage==0x00010008)kinds|=HID_KIND_GAMEPAD;
                else if(usage==0x000d0005)kinds|=HID_KIND_TOUCHPAD;
            }
            usage=0;
        }
    }
    return btstack_hid_descriptor_iterator_valid(&it)?kinds:0;
}
