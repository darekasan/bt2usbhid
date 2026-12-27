#include "trackpad.h"
#include "magic_mouse.h"
#include <string.h>
#define CHECK(c) do { if (!(c)) return __LINE__; } while (0)
static void touch(uint8_t *t,unsigned id,int x,int y,bool down,bool newer) {
    unsigned px=(unsigned)x&0x1fff, py=(unsigned)-y&0x1fff;
    memset(t,0,9);
    t[0]=(uint8_t)px;t[1]=(uint8_t)((px>>8)|(py<<5));
    t[2]=(uint8_t)(py>>3);t[3]=(uint8_t)(py>>11);
    if(newer){t[3]|=down?0x80:0;t[8]=(uint8_t)id|0x60;}
    else{t[6]=(uint8_t)((id&3)<<6);t[7]=(uint8_t)(id>>2);t[8]=down?0x40:0;}
}
static unsigned u16(const uint8_t *p){return p[0]|((unsigned)p[1]<<8);}
int main(void){
    trackpad_frame_t f;
    uint8_t r[4+9*6]={0x28,1};
    CHECK(magic_mouse_model_from_ids(0x004c,0x030e)==MAGIC_TRACKPAD_FIRST);
    CHECK(magic_mouse_model_from_ids(0x05ac,0x0265)==MAGIC_TRACKPAD_SECOND);
    CHECK(magic_mouse_model_from_ids(0x004c,0x0324)==MAGIC_TRACKPAD_SECOND);
    CHECK(magic_mouse_model_from_ids(0xffff,0x0324)==MAGIC_MOUSE_NONE);
    touch(r+4,9,-2909,-2456,true,false);touch(r+13,3,3167,2565,true,false);
    CHECK(trackpad_decode(r,22,&f));
    CHECK(f.button&&f.contacts[9].down&&f.contacts[9].x==0&&f.contacts[9].y==0);
    CHECK(f.contacts[3].down&&f.contacts[3].x==TRACKPAD_X_MAX&&f.contacts[3].y==TRACKPAD_Y_MAX);
    CHECK(!trackpad_decode(r,21,&f));
    r[0]=0x31;r[1]=0;
    touch(r+4,7,-3678,-2478,true,true);touch(r+13,12,3934,2587,true,true);
    CHECK(trackpad_decode(r,22,&f));
    CHECK(!f.button&&f.contacts[7].down&&f.contacts[7].x==0&&f.contacts[7].y==0);
    CHECK(f.contacts[12].down&&f.contacts[12].x==TRACKPAD_X_MAX&&f.contacts[12].y==TRACKPAD_Y_MAX);
    trackpad_update(&f,123);const uint8_t *p=trackpad_peek();
    CHECK(p&&p[32]==2&&p[33]==0&&u16(p+30)==1230);
    CHECK(p[0]==3&&p[1]==7&&p[6]==3&&p[7]==12);trackpad_consume();
    touch(r+4,7,-3678,-2478,false,true);
    CHECK(trackpad_decode(r,22,&f)&&!f.contacts[7].down&&f.contacts[12].down);
    trackpad_update(&f,124);p=trackpad_peek();
    CHECK(p&&p[32]==2&&p[0]==2&&p[1]==7&&p[6]==3&&p[7]==12);trackpad_consume();
    trackpad_release(125);p=trackpad_peek();
    CHECK(p&&p[32]==1&&p[0]==2&&p[1]==12);trackpad_consume();
    for(unsigned i=0;i<6;i++)touch(r+4+i*9,i,i*100,-100,true,true);
    CHECK(trackpad_decode(r,sizeof(r),&f));trackpad_update(&f,126);p=trackpad_peek();
    CHECK(p&&p[32]==5);
    for(unsigned i=0;i<5;i++)CHECK(p[i*6]==3&&p[i*6+1]==i);
    trackpad_consume();
    touch(r+4,0,0,-100,false,true);
    CHECK(trackpad_decode(r,sizeof(r),&f));trackpad_update(&f,127);p=trackpad_peek();
    CHECK(p&&p[32]==5&&p[0]==2);trackpad_consume();
    trackpad_update(&f,128);p=trackpad_peek();
    CHECK(p&&p[32]==4);trackpad_consume();
    trackpad_release(129);p=trackpad_peek();
    CHECK(p&&p[32]==4&&p[33]==0);trackpad_consume();
    return 0;
}
