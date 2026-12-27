#include "iap2_link.h"
#include <string.h>
#define CHECK(c) do{if(!(c))return __LINE__;}while(0)
static iap2_link_t link;
static unsigned event_count[IAP2_EVENT_TIMEOUT+1];
static uint16_t last_value;
static void event(iap2_event_t type,uint16_t value,const uint8_t *data,size_t len){
    (void)data;(void)len;event_count[type]++;last_value=value;
}
static uint8_t checksum(const uint8_t *data,size_t length){
    uint8_t sum=0;for(size_t i=0;i<length;i++)sum=(uint8_t)(sum+data[i]);return sum;
}
int main(void){
    // The physical Stratus sent this exact SYN in two RFCOMM packets.
    const uint8_t syn[]={0xff,0x5a,0,0x1a,0x80,0x40,0,0,0xcd,
        1,5,8,0,5,0xdc,0,0x48,0x1e,3,0x0a,0,1,0x0b,2,1,0x8f};
    const uint8_t detect[]={0xff,0x55,2,0,0xee,0x10};
    iap2_link_start(&link,0x20,event);
    const iap2_tx_t *tx=iap2_link_peek(&link);
    CHECK(tx&&tx->length==6&&!memcmp(tx->data,detect,6));iap2_link_consume(&link);
    iap2_link_feed(&link,detect,3);iap2_link_feed(&link,detect+3,3);
    CHECK(event_count[IAP2_EVENT_DETECT]==1);
    iap2_link_feed(&link,syn,9);CHECK(!iap2_link_peek(&link));
    iap2_link_feed(&link,syn+9,sizeof(syn)-9);
    CHECK(event_count[IAP2_EVENT_SYN]==1&&last_value==10);
    tx=iap2_link_peek(&link);
    CHECK(tx&&tx->length==26&&tx->data[4]==0xc0&&tx->data[5]==0x20&&tx->data[6]==0x40);
    CHECK(checksum(tx->data,9)==0&&checksum(tx->data+9,17)==0);
    iap2_link_consume(&link);
    uint8_t ack[]={0xff,0x5a,0,9,0x40,0x40,0x20,0,0};
    ack[8]=(uint8_t)(0u-checksum(ack,8));
    iap2_link_feed(&link,ack,sizeof(ack));
    CHECK(link.ready&&event_count[IAP2_EVENT_READY]==1);
    tx=iap2_link_peek(&link);
    CHECK(tx&&tx->length==16&&tx->data[5]==0x21&&tx->data[7]==10);
    CHECK(tx->data[13]==0xaa&&tx->data[14]==0);
    CHECK(checksum(tx->data,9)==0&&checksum(tx->data+9,7)==0);
    iap2_link_consume(&link);
    CHECK(link.awaiting_ack&&!iap2_link_send_control(&link,0x1d00,NULL,0));
    iap2_link_tick(&link,100);iap2_link_tick(&link,1600);
    tx=iap2_link_peek(&link);
    CHECK(tx&&tx->data[5]==0x21&&tx->data[13]==0xaa);
    iap2_link_consume(&link);
    uint8_t reply[]={0xff,0x5a,0,16,0x40,0x41,0x21,10,0,
        0x40,0x40,0,6,0xaa,1,0};
    reply[8]=(uint8_t)(0u-checksum(reply,8));
    reply[15]=(uint8_t)(0u-checksum(reply+9,6));
    iap2_link_feed(&link,reply,10);iap2_link_feed(&link,reply+10,6);
    CHECK(event_count[IAP2_EVENT_CONTROL]==1&&last_value==0xaa01);
    CHECK(!link.awaiting_ack&&event_count[IAP2_EVENT_ACK]==1);
    tx=iap2_link_peek(&link);
    CHECK(tx&&tx->length==9&&tx->data[6]==0x41&&checksum(tx->data,9)==0);
    iap2_link_consume(&link);
    iap2_link_feed(&link,reply,sizeof(reply)); // Retransmission: ACK but no duplicate control message.
    CHECK(event_count[IAP2_EVENT_CONTROL]==1&&iap2_link_peek(&link));
    return 0;
}
