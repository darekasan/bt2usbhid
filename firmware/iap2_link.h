#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IAP2_FRAME_MAX 2048
#define IAP2_TX_MAX 128
#define IAP2_TX_COUNT 4

typedef enum {
    IAP2_EVENT_DETECT,
    IAP2_EVENT_SYN,
    IAP2_EVENT_READY,
    IAP2_EVENT_CONTROL,
    IAP2_EVENT_SESSION,
    IAP2_EVENT_RESET,
    IAP2_EVENT_ACK,
    IAP2_EVENT_TIMEOUT
} iap2_event_t;
typedef void (*iap2_event_fn)(iap2_event_t event,uint16_t value,const uint8_t *data,size_t len);

typedef struct {
    uint8_t data[IAP2_TX_MAX];
    uint16_t length;
} iap2_tx_t;
typedef struct {
    uint8_t frame[IAP2_FRAME_MAX],control[IAP2_FRAME_MAX];
    uint16_t frame_len,control_len;
    iap2_tx_t tx[IAP2_TX_COUNT],unacked;
    uint32_t retry_at;
    uint16_t pending_message;
    uint8_t retries;
    bool awaiting_ack;
    uint8_t tx_head,tx_count,local_seq,remote_seq,control_session;
    bool waiting_syn_ack,ready;
    iap2_event_fn event;
} iap2_link_t;

void iap2_link_start(iap2_link_t *link,uint8_t sequence,iap2_event_fn event);
bool iap2_link_send_control(iap2_link_t *link,uint16_t message,const uint8_t *parameter,size_t length);
void iap2_link_feed(iap2_link_t *link,const uint8_t *data,size_t length);
const iap2_tx_t *iap2_link_peek(const iap2_link_t *link);
void iap2_link_consume(iap2_link_t *link);
void iap2_link_tick(iap2_link_t *link,uint32_t now);
