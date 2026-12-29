#include "battery.h"
#include "btstack_hid_parser.h"

static bool battery_usage(const btstack_hid_usage_item_t *item){
    return item->usage_page==0x06&&item->usage==0x20&&
           !(item->descriptor_item.item_value&1)&&item->size>0&&item->size<=32;
}

static bool apple_report(const uint8_t *desc,uint16_t len,hid_report_type_t type,uint16_t id){
    int n=btstack_hid_get_report_size_for_id(id,type,desc,len);
    return (id==0x47&&n==1)||(id==0x90&&n==2);
}

bool battery_find_report(const uint8_t *desc,uint16_t len,bool apple,battery_report_t *report){
    if(!desc||!len||!report)return false;
    // Input reports are preferred, including the Apple 0x47 and 0x90 reports.
    const hid_report_type_t types[]={HID_REPORT_TYPE_INPUT,HID_REPORT_TYPE_FEATURE};
    for(unsigned i=0;i<sizeof(types)/sizeof(types[0]);i++){
        hid_report_type_t type=types[i];
        if(apple){
            if(apple_report(desc,len,type,0x90)){*report=(battery_report_t){0x90,type};return true;}
            if(apple_report(desc,len,type,0x47)){*report=(battery_report_t){0x47,type};return true;}
        }
        btstack_hid_usage_iterator_t it;
        btstack_hid_usage_iterator_init(&it,desc,len,type);
        while(btstack_hid_usage_iterator_has_more(&it)){
            btstack_hid_usage_item_t item;
            btstack_hid_usage_iterator_get_item(&it,&item);
            if(battery_usage(&item)&&it.global_logical_maximum>item.global_logical_minimum){
                *report=(battery_report_t){item.report_id,type};return true;
            }
        }
    }
    return false;
}

// Older Apple Wireless Keyboards declare input report 0x47 but require a
// Feature GET_REPORT. The standard Battery Strength usage also identifies the
// report when the keyboard has a personalized name and SDP is still pending.
bool battery_legacy_keyboard_report(const uint8_t *desc,uint16_t len,bool apple,battery_report_t *report){
    if(!desc||!len||!report)return false;
    if(!apple){
        battery_report_t declared;
        if(!battery_find_report(desc,len,false,&declared)||declared.id!=0x47)return false;
    }
    if(!apple_report(desc,len,HID_REPORT_TYPE_INPUT,0x47)&&
       !apple_report(desc,len,HID_REPORT_TYPE_FEATURE,0x47))return false;
    *report=(battery_report_t){0x47,HID_REPORT_TYPE_FEATURE};
    return true;
}

bool battery_decode_report(const uint8_t *desc,uint16_t len,bool apple,
                           hid_report_type_t type,const uint8_t *data,uint16_t size,uint8_t *percent){
    if(!data||!size||!percent)return false;
    // Apple battery reports use a percentage, with a separate status byte on
    // rechargeable devices. Do not infer the level from arbitrary vendor IDs.
    if(apple&&size==2&&data[0]==0x47&&data[1]<=100){*percent=data[1];return true;}
    if(apple&&size==3&&data[0]==0x90&&data[2]<=100){*percent=data[2];return true;}
    if(!desc||!len)return false;
    bool has_id=btstack_hid_report_id_declared(desc,len);
    uint16_t id=has_id?data[0]:HID_REPORT_ID_UNDEFINED;
    if(has_id){data++;size--;}
    btstack_hid_usage_iterator_t it;
    btstack_hid_usage_iterator_init(&it,desc,len,type);
    while(btstack_hid_usage_iterator_has_more(&it)){
        btstack_hid_usage_item_t item;
        btstack_hid_usage_iterator_get_item(&it,&item);
        if(item.report_id!=id||!battery_usage(&item))continue;
        if((uint32_t)item.bit_pos+item.size>(uint32_t)size*8)return false;
        uint32_t raw=0;
        for(unsigned bit=0;bit<item.size;bit++){
            unsigned pos=item.bit_pos+bit;
            raw|=(uint32_t)((data[pos/8]>>(pos%8))&1)<<bit;
        }
        int64_t min=item.global_logical_minimum,max=it.global_logical_maximum,value=raw;
        if(min<0&&item.size<32&&(raw&(1u<<(item.size-1))))value=(int32_t)(raw|(~0u<<item.size));
        else if(min<0&&item.size==32)value=(int32_t)raw;
        if(max<=min||value<min||value>max)return false;
        *percent=(uint8_t)(((value-min)*100+(max-min)/2)/(max-min));
        return true;
    }
    return false;
}
