#include "iap2_hid.h"
#include "btstack_hid_parser.h"
#include <string.h>

typedef struct {
    const uint8_t *value;
    uint16_t length;
} parameter_t;

static uint16_t be16(const uint8_t *p){return (uint16_t)((p[0]<<8)|p[1]);}

static bool parameters(const uint8_t *data,size_t len,parameter_t *fields,size_t count){
    while(len){
        if(len<4)return false;
        uint16_t size=be16(data),id=be16(data+2);
        if(size<4||size>len)return false;
        if(id<count){
            if(fields[id].value)return false;
            fields[id].value=data+4;fields[id].length=(uint16_t)(size-4);
        }
        data+=size;len-=size;
    }
    return true;
}

bool iap2_hid_advertised(const uint8_t *data,size_t len){
    bool start=false,report=false;
    while(len){
        if(len<4)return false;
        uint16_t size=be16(data),id=be16(data+2);
        if(size<4||size>len)return false;
        if(id==6){
            if(size%2)return false;
            for(size_t i=4;i<size;i+=2){
                uint16_t message=be16(data+i);
                if(message==0x6800)start=true;
                if(message==0x6802)report=true;
            }
        }
        data+=size;len-=size;
    }
    return start&&report;
}

bool iap2_hid_start(iap2_hid_t *hid,const uint8_t *data,size_t len){
    parameter_t fields[5]={0};
    if(!parameters(data,len,fields,5)||fields[0].length!=2||
       !fields[4].length||fields[4].length>sizeof(hid->descriptor))return false;
    const uint8_t *descriptor=fields[4].value;
    uint16_t size=fields[4].length;
    bool has_id=btstack_hid_report_id_declared(descriptor,size);
    if(!has_id&&btstack_hid_get_report_size_for_id(HID_REPORT_ID_UNDEFINED,HID_REPORT_TYPE_INPUT,descriptor,size)<=0)return false;
    memcpy(hid->descriptor,descriptor,size);
    hid->descriptor_len=size;hid->component=be16(fields[0].value);hid->has_report_id=has_id;
    return true;
}

bool iap2_hid_report(const iap2_hid_t *hid,const uint8_t *data,size_t len,
                     const uint8_t **report,uint16_t *report_len){
    parameter_t fields[2]={0};
    if(!hid->descriptor_len||!parameters(data,len,fields,2)||
       fields[0].length!=2||be16(fields[0].value)!=hid->component||!fields[1].length)return false;
    uint16_t id=hid->has_report_id?fields[1].value[0]:HID_REPORT_ID_UNDEFINED;
    int expected=btstack_hid_get_report_size_for_id(id,HID_REPORT_TYPE_INPUT,hid->descriptor,hid->descriptor_len);
    if(expected<=0||fields[1].length!=(unsigned)expected+(hid->has_report_id?1u:0u))return false;
    *report=fields[1].value;*report_len=fields[1].length;
    return true;
}

bool iap2_hid_stop(iap2_hid_t *hid,const uint8_t *data,size_t len){
    parameter_t field={0};
    if(!hid->descriptor_len||!parameters(data,len,&field,1)||field.length!=2||
       be16(field.value)!=hid->component)return false;
    memset(hid,0,sizeof(*hid));
    return true;
}
