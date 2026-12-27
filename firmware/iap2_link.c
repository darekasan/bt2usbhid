#include "iap2_link.h"
#include <string.h>

enum { CTRL_SYN=0x80,CTRL_ACK=0x40,CTRL_RST=0x10,HEADER_SIZE=9 };
static const uint8_t detect[]={0xff,0x55,2,0,0xee,0x10};
static uint16_t be16(const uint8_t *p){return (uint16_t)((p[0]<<8)|p[1]);}
static void put16(uint8_t *p,uint16_t v){p[0]=(uint8_t)(v>>8);p[1]=(uint8_t)v;}
static uint8_t checksum(const uint8_t *data,size_t len){
    uint8_t sum=0;for(size_t i=0;i<len;i++)sum=(uint8_t)(sum+data[i]);
    return (uint8_t)(0u-sum);
}
static iap2_tx_t *reserve(iap2_link_t *link){
    if(link->tx_count==IAP2_TX_COUNT)return NULL;
    unsigned pos=(link->tx_head+link->tx_count)%IAP2_TX_COUNT;
    link->tx_count++;
    return &link->tx[pos];
}
static bool queue_frame(iap2_link_t *l,uint8_t flags,uint8_t session,const uint8_t *payload,size_t len){
    if(len>IAP2_TX_MAX-HEADER_SIZE-1)return false;
    iap2_tx_t *tx=reserve(l);if(!tx)return false;
    tx->length=(uint16_t)(HEADER_SIZE+len+(len?1:0));
    uint8_t *p=tx->data;
    p[0]=0xff;p[1]=0x5a;put16(p+2,tx->length);
    p[4]=flags;p[5]=l->local_seq;p[6]=l->remote_seq;p[7]=session;
    p[8]=checksum(p,8);
    if(len){memcpy(p+9,payload,len);p[9+len]=checksum(payload,len);}
    return true;
}
bool iap2_link_send_control(iap2_link_t *l,uint16_t message,const uint8_t *parameter,size_t length){
    if(!l->ready||l->awaiting_ack||length>100||(length&&!parameter))return false;
    uint8_t payload[106]={0x40,0x40};
    put16(payload+2,(uint16_t)(6+length));put16(payload+4,message);
    if(length)memcpy(payload+6,parameter,length);
    l->local_seq++;
    if(queue_frame(l,CTRL_ACK,l->control_session,payload,6+length)){
        l->unacked=l->tx[(l->tx_head+l->tx_count-1)%IAP2_TX_COUNT];
        l->pending_message=message;l->awaiting_ack=true;l->retry_at=0;l->retries=0;
        return true;
    }
    l->local_seq--;return false;
}
static void notify(iap2_link_t *l,iap2_event_t event,uint16_t value,const uint8_t *data,size_t len){
    if(l->event)l->event(event,value,data,len);
}
void iap2_link_start(iap2_link_t *l,uint8_t sequence,iap2_event_fn event){
    memset(l,0,sizeof(*l));l->local_seq=sequence;l->event=event;
    iap2_tx_t *tx=reserve(l);tx->length=sizeof(detect);memcpy(tx->data,detect,sizeof(detect));
}
const iap2_tx_t *iap2_link_peek(const iap2_link_t *l){return l->tx_count?&l->tx[l->tx_head]:NULL;}
void iap2_link_consume(iap2_link_t *l){
    if(l->tx_count){l->tx_head=(uint8_t)((l->tx_head+1)%IAP2_TX_COUNT);l->tx_count--;}
}
void iap2_link_tick(iap2_link_t *l,uint32_t now){
    if(!l->ready||!l->awaiting_ack||l->tx_count)return;
    if(!l->retry_at){l->retry_at=now+1500;return;}
    if((int32_t)(now-l->retry_at)<0)return;
    if(l->retries>=3){
        uint16_t message=l->pending_message;
        l->awaiting_ack=false;l->ready=false;
        notify(l,IAP2_EVENT_TIMEOUT,message,NULL,0);
        return;
    }
    iap2_tx_t *tx=reserve(l);
    if(!tx)return;
    *tx=l->unacked;
    tx->data[6]=l->remote_seq;tx->data[8]=checksum(tx->data,8);
    l->retries++;l->retry_at=now+1500;
}
static void control_data(iap2_link_t *l,const uint8_t *data,size_t len){
    if(len>sizeof(l->control)-l->control_len){l->control_len=0;return;}
    memcpy(l->control+l->control_len,data,len);l->control_len+=(uint16_t)len;
    while(l->control_len>=6){
        if(l->control[0]!=0x40||l->control[1]!=0x40){l->control_len=0;return;}
        uint16_t size=be16(l->control+2);
        if(size<6||size>sizeof(l->control)){l->control_len=0;return;}
        if(l->control_len<size)return;
        notify(l,IAP2_EVENT_CONTROL,be16(l->control+4),l->control+6,size-6);
        l->control_len-=size;memmove(l->control,l->control+size,l->control_len);
    }
}
static void packet(iap2_link_t *l,const uint8_t *p,uint16_t len){
    if(checksum(p,HEADER_SIZE))return;
    size_t payload_len=len>HEADER_SIZE?len-HEADER_SIZE-1:0;
    const uint8_t *payload=p+HEADER_SIZE;
    if(len>HEADER_SIZE&&checksum(payload,payload_len+1))return;
    uint8_t flags=p[4];
    if(flags&CTRL_RST){l->ready=false;l->waiting_syn_ack=false;l->awaiting_ack=false;notify(l,IAP2_EVENT_RESET,0,NULL,0);return;}
    if(flags&CTRL_SYN){
        if(payload_len<10||payload_len>64||payload[0]!=1||(payload_len-10)%3)return;
        uint8_t selected=0;
        for(size_t i=10;i+2<payload_len;i+=3)
            if(payload[i+1]==0){selected=payload[i];break;}
        if(!selected)return;
        l->control_session=selected;l->remote_seq=p[5];
        uint8_t parameters[64];memcpy(parameters,payload,payload_len);
        // Bound the receive packet size to the actual buffer capacity.
        put16(parameters+2,IAP2_FRAME_MAX);
        if(queue_frame(l,CTRL_SYN|CTRL_ACK,0,parameters,payload_len)){
            l->waiting_syn_ack=true;l->ready=false;
            notify(l,IAP2_EVENT_SYN,selected,parameters,payload_len);
        }
        return;
    }
    if(l->waiting_syn_ack&&(flags&CTRL_ACK)&&p[6]==l->local_seq){
        l->waiting_syn_ack=false;l->ready=true;
        notify(l,IAP2_EVENT_READY,l->control_session,NULL,0);
        // Request the accessory's real authentication certificate.
        iap2_link_send_control(l,0xaa00,NULL,0);
    }
    if(!l->ready)return;
    if((flags&CTRL_ACK)&&l->awaiting_ack&&p[6]==l->unacked.data[5]){
        uint16_t message=l->pending_message;
        l->awaiting_ack=false;l->retry_at=0;
        notify(l,IAP2_EVENT_ACK,message,NULL,0);
    }
    if(!payload_len)return;
    bool fresh=p[5]==(uint8_t)(l->remote_seq+1);
    if(fresh)l->remote_seq=p[5];
    queue_frame(l,CTRL_ACK,0,NULL,0);
    if(!fresh)return;
    if(p[7]==l->control_session)control_data(l,payload,payload_len);
    else notify(l,IAP2_EVENT_SESSION,p[7],payload,payload_len);
}
void iap2_link_feed(iap2_link_t *l,const uint8_t *data,size_t length){
    for(size_t i=0;i<length;i++){
        uint8_t byte=data[i];
        if(l->frame_len==0&&byte!=0xff)continue;
        if(l->frame_len==1&&byte!=0x55&&byte!=0x5a){
            l->frame_len=byte==0xff?1:0;continue;
        }
        l->frame[l->frame_len++]=byte;
        if(l->frame_len>=2&&l->frame[1]==0x55){
            if(l->frame_len==sizeof(detect)){
                if(!memcmp(l->frame,detect,sizeof(detect)))notify(l,IAP2_EVENT_DETECT,0,NULL,0);
                l->frame_len=0;
            }
        }else if(l->frame_len>=4){
            uint16_t expected=be16(l->frame+2);
            if(expected<HEADER_SIZE||expected>sizeof(l->frame)){l->frame_len=0;continue;}
            if(l->frame_len==expected){packet(l,l->frame,expected);l->frame_len=0;}
        }
    }
}
