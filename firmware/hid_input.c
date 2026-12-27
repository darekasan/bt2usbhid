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
