#include "gamepad.h"
#include "btstack_hid_parser.h"
#include <string.h>

static void button(gamepad_state_t *s,uint16_t mask,bool pressed){
    if(pressed)s->buttons|=mask;else s->buttons&=(uint16_t)~mask;
}
static int16_t axis(int32_t value,int32_t min,int32_t max){
    if(max<=min)return 0;
    if(value<min)value=min;
    if(value>max)value=max;
    int32_t center=min<0&&max>0?0:(int32_t)(((int64_t)min+max+1)/2);
    if(value>=center)return max==center?0:(int16_t)((int64_t)(value-center)*32767/(max-center));
    return min==center?0:(int16_t)((int64_t)(value-center)*32768/(center-min));
}
static uint8_t trigger(int32_t value,int32_t min,int32_t max){
    if(max<=min||value<=min)return 0;
    if(value>=max)return 255;
    return (uint8_t)(((int64_t)value-min)*255/((int64_t)max-min));
}
bool gamepad_decode(gamepad_state_t *s,const uint8_t *desc,uint16_t desc_len,
                    const uint8_t *data,uint16_t size){
    if(!s||!desc||!desc_len||!data||!size)return false;
    btstack_hid_parser_t parser;
    btstack_hid_parser_init(&parser,desc,desc_len,HID_REPORT_TYPE_INPUT,data,size);
    bool matched=false;
    // Apple extended gamepad uses pressure-sensitive buttons 1 through 8.
    // XInput represents face and shoulder buttons as digital, triggers as analog.
    static const uint16_t masks[]={0x1000,0x2000,0x4000,0x8000,0x0100,0x0200};
    static const uint16_t hats[]={1,9,8,10,2,6,4,5};
    while(btstack_hid_parser_has_more(&parser)){
        int32_t min=parser.descriptor_usage_item.global_logical_minimum;
        int32_t max=parser.usage_iterator.global_logical_maximum;
        uint16_t page,usage;int32_t value;
        btstack_hid_parser_get_field(&parser,&page,&usage,&value);
        if(page==9&&usage>=1&&usage<=8){
            matched=true;
            if(usage<=6)button(s,masks[usage-1],value>min);
            if(usage==7)s->left_trigger=trigger(value,min,max);
            if(usage==8)s->right_trigger=trigger(value,min,max);
        }else if(page==1){
            switch(usage){
            case 0x30:s->left_x=axis(value,min,max);matched=true;break;
            case 0x31:s->left_y=axis(value,min,max);matched=true;break;
            case 0x32:case 0x33:s->right_x=axis(value,min,max);matched=true;break;
            case 0x34:case 0x35:s->right_y=axis(value,min,max);matched=true;break;
            case 0x39:{
                int32_t hat=value-min;
                s->buttons=(uint16_t)((s->buttons&0xfff0)|(hat>=0&&hat<8?hats[hat]:0));
                matched=true;break;
            }
            case 0x90:button(s,1,value>min);matched=true;break;
            case 0x91:button(s,2,value>min);matched=true;break;
            case 0x92:button(s,8,value>min);matched=true;break;
            case 0x93:button(s,4,value>min);matched=true;break;
            case 0x3d:button(s,0x10,value>min);matched=true;break;
            default:break;
            }
        }else if(page==0x0c&&(usage==0x223||usage==0x40)){
            button(s,0x10,value>min);matched=true;
        }
    }
    return matched;
}
static void put16(uint8_t *p,uint16_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);}
void gamepad_encode(const gamepad_state_t *s,uint8_t report[XINPUT_REPORT_SIZE]){
    memset(report,0,XINPUT_REPORT_SIZE);report[1]=XINPUT_REPORT_SIZE;
    put16(report+2,s->buttons);report[4]=s->left_trigger;report[5]=s->right_trigger;
    put16(report+6,(uint16_t)s->left_x);put16(report+8,(uint16_t)s->left_y);
    put16(report+10,(uint16_t)s->right_x);put16(report+12,(uint16_t)s->right_y);
}
