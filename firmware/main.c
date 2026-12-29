#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "pico/async_context_poll.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "ble/le_device_db.h"
#include "hardware/structs/ioqspi.h"
#include "hardware/structs/sio.h"
#include "btstack.h"
#include "btstack_tlv.h"
#include "host.h"
#include "ble/gatt-service/hids_host.h"
#include "classic/hid_host.h"

#include "bridge.h"
#include "input_state.h"
#include "magic_mouse.h"
#include "trackpad.h"
#include "hid_input.h"
#include "battery.h"
#include "pico/rand.h"
#include "hci_dump.h"
#include "iap2_link.h"
#include "iap2_hid.h"
#include "stratus_auth.h"
#include "classic/sdp_client.h"
#include "classic/sdp_server.h"
#include "classic/rfcomm.h"
#include "classic/spp_server.h"
#include "bluetooth_sdp.h"
#include <string.h>
#include <stdio.h>

#define SLOTS INPUT_DEVICE_COUNT
#define NAME_BYTES 44
#define CLASSIC_LISTEN_MS 4000u
#define CLASSIC_RETRY_MS 6500u
#define BLE_RETRY_MS 10000u
#define BATTERY_INTERVAL_MS (15u*60u*1000u)
#define BATTERY_ACTIVE_MS 30000u
#define BATTERY_RETRY_MS (60u*60u*1000u)
// Preserve the active BLE interval while allowing idle peripherals to skip events.
#define BLE_PERIPHERAL_LATENCY 4u
typedef struct { bd_addr_t addr; uint8_t type; uint16_t cid,handle; bool used,ready,removing,name_requested,cancelling,new_pairing,probe_hid,found_hid,report_seen,input_seen,classic_keyboard,stratus,iap2_hid; uint32_t connect_deadline; char name[NAME_BYTES+1]; magic_mouse_model_t magic_model;magic_mouse_scroll_t magic_scroll;bool device_id_queried,magic_touch_seen,magic_enable_pending,magic_scroll_seen;uint8_t magic_enable_attempts;uint32_t magic_enable_at,magic_last_input;
 bool apple_device,battery_valid,battery_pending,battery_poll_stopped;
 bool battery_attempted,battery_manual,battery_try_input,battery_legacy_keyboard;
 uint8_t battery_level,device_kinds;
 uint32_t battery_due,battery_query_deadline,battery_last_input;
 battery_report_t battery_query;
 } peer_t;
static peer_t peers[SLOTS];
#if BT2USB_VERBOSE_LOGS
#define LOG_CAPACITY 512
#else
#define LOG_CAPACITY 64
#endif
#define LOG_TEXT_BYTES 49
typedef struct {uint32_t sequence;char text[LOG_TEXT_BYTES+1];} diagnostic_t;
static diagnostic_t diagnostics[LOG_CAPACITY];
static uint32_t diagnostic_sequence;
static void event_log(const peer_t *p,const char *stage,uint8_t status,uint8_t reason){
 diagnostic_t *d=&diagnostics[diagnostic_sequence%LOG_CAPACITY];
 d->sequence=++diagnostic_sequence;
 if(p)snprintf(d->text,sizeof(d->text),"%s %s %02X/%02X",bd_addr_to_str((uint8_t*)p->addr),stage,status,reason);
 else snprintf(d->text,sizeof(d->text),"%s %02X/%02X",stage,status,reason);

}
// Detailed diagnostics are compiled out of normal builds, including arguments.
#define diagnostic(...) do { if(BT2USB_VERBOSE_LOGS) event_log(__VA_ARGS__); } while(0)
void bridge_usb_diagnostic(const char *stage,uint8_t status,uint8_t reason){diagnostic(NULL,stage,status,reason);}
static uint8_t classic_desc[8192],ble_desc[8192];
static btstack_context_callback_registration_t device_id_request;
static uint16_t device_id_cid,device_id_record,device_id_vendor,device_id_product;
static uint8_t device_id_attribute[3];
static magic_mouse_model_t device_id_model;
static btstack_packet_callback_registration_t hci_cb,sm_cb;
static bool pairing, inquiry, inquiry_stopping, scanning, working;
static uint32_t next_inquiry_at, command_due;
static uint32_t deadline,passkey,pairing_started;
#define CANDIDATES 24
typedef struct {bool used,tried,hid_advertised;bd_addr_t addr;uint8_t type;int8_t rssi;uint32_t seen,attempted_at,first_seen;char name[NAME_BYTES+1];} candidate_t;
static candidate_t candidates[CANDIDATES];
static int pending=-1, classic_pending=-1;
#define STRATUS_IAP_LISTEN_CHANNEL 1
#define STRATUS_RFCOMM_TIMEOUT_MS 5000
static struct {
 bool active,running,cancelled,disconnect_requested,timed_out,listener,identified;
 uint8_t phase,remote_rfcomm_channel;
 bool outgoing_attempted,rfcomm_opened,rfcomm_recovering,prefer_native_hid;
 uint8_t rfcomm_attempts;
 uint32_t rfcomm_retry_at,rfcomm_connect_deadline;
 bd_addr_t addr;
 uint32_t deadline;
 uint16_t raw_cid,raw_transaction;
 uint8_t raw_step,raw_attempts,raw_handle_count,raw_handle_index;
 bool raw_open,raw_waiting,raw_send_pending,raw_closing;
 uint32_t raw_handles[4];
 uint16_t rfcomm_cid,rx_bytes;
 uint32_t service_handle,listen_until,security_due;
 uint8_t trace_packets;
 bool security_requested;
 uint16_t acl_handle;
} stratus_probe;
static uint8_t stratus_service_record[256];
static iap2_link_t stratus_iap;
static iap2_hid_t stratus_iap_hid;
static bool stratus_iap_send_pending,stratus_challenge_sent;
static bool stratus_authenticated,stratus_identified;
static uint8_t stratus_challenge[20];
static uint32_t stratus_hid_due,stratus_control_due;
static uint16_t stratus_next_control;
static bool stratus_native_requested,stratus_link_failed,stratus_iap_hid_advertised;
static void connect_peer(bd_addr_t a,uint8_t type);
static void pairing_success(peer_t *p);
static void stratus_stop_listener(void);
static bool stratus_legacy_security,stratus_iap_attempted;
static uint8_t stratus_hid_log_count;
static void stratus_restore_security(void){
 if(stratus_legacy_security){
  gap_set_required_encryption_key_size(16);
  stratus_legacy_security=false;
 }
}
static bd_addr_t last_classic_attempt;static uint32_t last_classic_attempt_at;static bool classic_attempted;
static uint32_t next_attempt[SLOTS]; static bool resolving_advertisement; static uint32_t resolving_deadline;

static uint8_t command, command_slot, command_type, command_addr[6], command_magic_mode;

// Status byte 4: bit 0 reserved, bit 1 six-digit entry,
// bit 2 fixed four-digit legacy PIN.
static uint16_t ble_pin_handle=HCI_CON_HANDLE_INVALID;
static bool classic_pin_display,classic_fixed_pin;
static uint8_t pairing_pin_flags(void){
 return ((classic_pin_display&&!classic_fixed_pin)||ble_pin_handle!=HCI_CON_HANDLE_INVALID?2:0)|
        (classic_pin_display&&classic_fixed_pin?4:0);
}
static void clear_ble_pin(uint16_t handle){
 if(handle==HCI_CON_HANDLE_INVALID)return;
 if(ble_pin_handle==handle){ble_pin_handle=HCI_CON_HANDLE_INVALID;passkey=0;}
}
static bd_addr_t classic_pin_addr;
static uint32_t retry_at; static async_context_poll_t poll_context;

typedef struct { bd_addr_t addr; uint8_t type; uint8_t valid; } bond_t;
static bond_t bonds[SLOTS];
static const btstack_tlv_t *tlv;
static void *tlv_context;
#define BOND_TAG 0x42325548
#define NAME_TAG 0x4232554e
#define MAGIC_MODE_TAG 0x4232554d
#define DEVICE_KIND_TAG 0x4232554b
static uint8_t magic_modes[SLOTS],bond_kinds[SLOTS];
static int trackpad_owner=-1;
static bool trackpad_fallback_down;
static uint8_t trackpad_fallback_id;
static int16_t trackpad_fallback_x,trackpad_fallback_y;
static char bond_names[SLOTS][NAME_BYTES+1];

static int bond_index(const uint8_t *addr, uint8_t type){
 for(int i=0;i<SLOTS;i++)
  if(bonds[i].valid&&bonds[i].type==type&&!memcmp(bonds[i].addr,addr,6))return i;
 return -1;
}
static void save_bonds(void){
 if(tlv){
  tlv->store_tag(tlv_context,BOND_TAG,(uint8_t*)bonds,sizeof(bonds));
  tlv->store_tag(tlv_context,NAME_TAG,(uint8_t*)bond_names,sizeof(bond_names));tlv->store_tag(tlv_context,MAGIC_MODE_TAG,magic_modes,sizeof(magic_modes));
  tlv->store_tag(tlv_context,DEVICE_KIND_TAG,bond_kinds,sizeof(bond_kinds));
 }
}
static void load_bonds(void){
 // TLV records from older firmware contain four slots. A larger destination
 // receives the existing prefix; initialize the remaining entries first.
 memset(bonds,0,sizeof(bonds));
 memset(bond_names,0,sizeof(bond_names));
 memset(magic_modes,0,sizeof(magic_modes));
 memset(bond_kinds,0,sizeof(bond_kinds));
 if(!tlv)return;
 tlv->get_tag(tlv_context,BOND_TAG,(uint8_t*)bonds,sizeof(bonds));
 tlv->get_tag(tlv_context,NAME_TAG,(uint8_t*)bond_names,sizeof(bond_names));
 tlv->get_tag(tlv_context,MAGIC_MODE_TAG,magic_modes,sizeof(magic_modes));
 tlv->get_tag(tlv_context,DEVICE_KIND_TAG,bond_kinds,sizeof(bond_kinds));
 for(int i=0;i<SLOTS;i++){if(magic_modes[i]>5)magic_modes[i]=0;bond_kinds[i]&=HID_KIND_MASK;}
}
static unsigned registered_count(void){
 unsigned registered=0;
 for(int i=0;i<SLOTS;i++)registered+=bonds[i].valid!=0;
 return registered;
}
static void set_name(peer_t *p,const uint8_t *name,unsigned len){
 if(!p||p->removing||!name||!len)return;
 if(len>NAME_BYTES)len=NAME_BYTES;
 while(len && (name[len-1]==0))len--;
 if(!len)return;
 memset(p->name,0,sizeof(p->name));memcpy(p->name,name,len);
 int i=bond_index(p->addr,p->type);
 if(i>=0&&strcmp(bond_names[i],p->name)){
  memcpy(bond_names[i],p->name,sizeof(p->name));save_bonds();
 }
}
static void remember(peer_t *p){
 if(!p||!p->ready||p->removing||!tlv)return;
 int i=bond_index(p->addr,p->type);
 if(i<0){
  for(int j=0;j<SLOTS;j++)if(!bonds[j].valid){i=j;break;}
  if(i<0)return;
  bonds[i].valid=1;magic_modes[i]=0;bonds[i].type=p->type;memcpy(bonds[i].addr,p->addr,6);
  memcpy(bond_names[i],p->name,sizeof(p->name));bond_kinds[i]=p->device_kinds;save_bonds();
 }else{
  bool changed=false;
  if(p->name[0]&&strcmp(bond_names[i],p->name)){memcpy(bond_names[i],p->name,sizeof(p->name));changed=true;}
  else if(!p->name[0])memcpy(p->name,bond_names[i],sizeof(p->name));
  if(p->device_kinds&&p->device_kinds!=bond_kinds[i]){bond_kinds[i]=p->device_kinds;changed=true;}
  if(changed)save_bonds();
 }
}
static int count(void){int n=0;for(int i=0;i<SLOTS;i++)n+=peers[i].ready;return n;}
static int slot(void){for(int i=0;i<SLOTS;i++)if(!peers[i].used)return i;return -1;}
static peer_t *by_cid(uint16_t cid,bool classic){for(int i=0;i<SLOTS;i++)if(peers[i].used && !peers[i].iap2_hid && (peers[i].type==255)==classic && peers[i].cid==cid)return &peers[i];return NULL;}
static peer_t *by_handle(uint16_t h){if(h==HCI_CON_HANDLE_INVALID)return NULL;for(int i=0;i<SLOTS;i++)if(peers[i].used&&peers[i].handle==h)return &peers[i];return NULL;}
static bool known(bd_addr_t a,uint8_t type){for(int i=0;i<SLOTS;i++)if(peers[i].used&&peers[i].type==type&&!memcmp(peers[i].addr,a,6))return true;return false;}
static bool battery_poll_blocked[SLOTS];
static void clear(peer_t *p){if(p){if(p->ready)event_log(p,"Disconnected",0,0);if(p->type==255&&p->battery_pending){int i=bond_index(p->addr,p->type);if(i>=0)battery_poll_blocked[i]=true;}if(p->stratus){stratus_restore_security();usb_gamepad_reset();}if(p->type!=255)clear_ble_pin(p->handle);if(classic_pin_display&&p->type==255&&!memcmp(p->addr,classic_pin_addr,6)){classic_pin_display=false;passkey=0;}if(trackpad_owner==(int)(p-peers)){trackpad_release(to_ms_since_boot(get_absolute_time()));trackpad_owner=-1;trackpad_fallback_down=false;}int saved=bond_index(p->addr,p->type);if(saved>=0){uint32_t now=to_ms_since_boot(get_absolute_time());uint32_t retry=now+(p->type==255?CLASSIC_LISTEN_MS:1500u);if((int32_t)(retry-next_attempt[saved])>0)next_attempt[saved]=retry;}if(p->new_pairing&&p->cancelling&&bond_index(p->addr,p->type)<0){if(p->type==255)gap_drop_link_key_for_bd_addr(p->addr);else gap_delete_bonding(p->type,p->addr);}if(pending>=0&&p==&peers[pending])pending=-1;if(classic_pending>=0&&p==&peers[classic_pending])classic_pending=-1;input_state_clear_device((unsigned)(p-peers));memset(p,0,sizeof(*p));}}
static peer_t *by_address(const uint8_t *a,uint8_t type){
 for(int i=0;i<SLOTS;i++)if(peers[i].used&&peers[i].type==type&&!memcmp(peers[i].addr,a,6))return &peers[i];
 return NULL;
}
static bool name_contains(const char *name,const char *pattern){
 for(;*name;name++){
  unsigned i=0;
  while(pattern[i]&&name[i]){
   char c=name[i];
   if(c>='A'&&c<='Z')c=(char)(c-'A'+'a');
   if(c!=pattern[i])break;
   i++;
  }
  if(!pattern[i])return true;
 }
 return false;
}
static bool magic_name(const char *name){return name_contains(name,"magic mouse");}
static uint8_t magic_mode_for(const peer_t *p){
 int i=bond_index(p->addr,p->type);
 return i>=0?magic_modes[i]:0;
}
static magic_mouse_model_t magic_model_from_descriptor(peer_t *p,bool allow_name_hint){
 const uint8_t *desc=hid_descriptor_storage_get_descriptor_data(p->cid);
 uint16_t len=hid_descriptor_storage_get_descriptor_len(p->cid);
 if(!desc||!len||p->classic_keyboard)return MAGIC_MOUSE_NONE;
 bool trackpad_name=name_contains(p->name,"magic trackpad");
 if(trackpad_name||btstack_hid_get_report_size_for_id(0xf1,HID_REPORT_TYPE_FEATURE,desc,len)){
  if(btstack_hid_get_report_size_for_id(0x31,HID_REPORT_TYPE_INPUT,desc,len))return MAGIC_TRACKPAD_SECOND;
 }
 if(trackpad_name||btstack_hid_get_report_size_for_id(0xd7,HID_REPORT_TYPE_FEATURE,desc,len)){
  if(btstack_hid_get_report_size_for_id(0x28,HID_REPORT_TYPE_INPUT,desc,len))return MAGIC_TRACKPAD_FIRST;
 }
 unsigned mouse10=btstack_hid_get_report_size_for_id(0x10,HID_REPORT_TYPE_INPUT,desc,len);
 unsigned mouse12=btstack_hid_get_report_size_for_id(0x12,HID_REPORT_TYPE_INPUT,desc,len);
 unsigned battery47=btstack_hid_get_report_size_for_id(0x47,HID_REPORT_TYPE_INPUT,desc,len);
 unsigned feature55=btstack_hid_get_report_size_for_id(0x55,HID_REPORT_TYPE_FEATURE,desc,len);
 unsigned battery90=btstack_hid_get_report_size_for_id(0x90,HID_REPORT_TYPE_INPUT,desc,len);
 magic_mouse_model_t model=magic_mouse_model_from_reports(mouse10,mouse12,battery47,feature55,battery90);
 if(model!=MAGIC_MOUSE_NONE)return model;
 if(allow_name_hint&&magic_name(p->name)){
  if(mouse12)return MAGIC_MOUSE_SECOND;
  if(mouse10)return MAGIC_MOUSE_FIRST;
 }
 return MAGIC_MOUSE_NONE;
}
static bool is_trackpad(magic_mouse_model_t model){
 return model==MAGIC_TRACKPAD_FIRST||model==MAGIC_TRACKPAD_SECOND;
}
static magic_mouse_model_t selected_magic_model(const peer_t *p){
 switch(magic_mode_for(p)){
  case 1:return MAGIC_MOUSE_FIRST;
  case 2:return MAGIC_MOUSE_SECOND;
  case 4:return MAGIC_TRACKPAD_FIRST;
  case 5:return MAGIC_TRACKPAD_SECOND;
  default:return MAGIC_MOUSE_NONE;
 }
}
static void identify_magic_mouse(peer_t *p,magic_mouse_model_t model){
 if(!p||p->type!=255||p->magic_model!=MAGIC_MOUSE_NONE||p->cancelling||magic_mode_for(p)==3)return;
 magic_mouse_model_t override=selected_magic_model(p);
 if(override!=MAGIC_MOUSE_NONE)model=override;
 if(model==MAGIC_MOUSE_NONE)return;
 p->magic_model=model;
 if(is_trackpad(model))p->device_kinds=(p->device_kinds&~HID_KIND_MOUSE)|HID_KIND_TOUCHPAD;
 else p->device_kinds=(p->device_kinds&~HID_KIND_TOUCHPAD)|HID_KIND_MOUSE;
 if(p->ready)remember(p);
 p->magic_enable_at=to_ms_since_boot(get_absolute_time())+150;
 input_state_clear_device((unsigned)(p-peers));
 diagnostic(p,model==MAGIC_TRACKPAD_SECOND?"Magic Trackpad 2/USB-C":model==MAGIC_TRACKPAD_FIRST?"Magic Trackpad 1":model==MAGIC_MOUSE_FIRST?"Magic Mouse 1":"Magic Mouse 2/USB-C",0,0);
}
static void device_id_event(uint8_t type,uint16_t channel,uint8_t *e,uint16_t size){
 (void)channel;(void)size;if(type!=HCI_EVENT_PACKET||!device_id_cid)return;
 if(e[0]==SDP_EVENT_QUERY_ATTRIBUTE_VALUE){
  uint16_t record=sdp_event_query_attribute_byte_get_record_id(e);
  if(record!=device_id_record){device_id_record=record;device_id_vendor=0;device_id_product=0;}
  uint16_t attr=sdp_event_query_attribute_byte_get_attribute_id(e);
  uint16_t offset=sdp_event_query_attribute_byte_get_data_offset(e);
  uint16_t length=sdp_event_query_attribute_byte_get_attribute_length(e);
  if((attr!=BLUETOOTH_ATTRIBUTE_VENDOR_ID&&attr!=BLUETOOTH_ATTRIBUTE_PRODUCT_ID)||length!=3||offset>=3)return;
  device_id_attribute[offset]=sdp_event_query_attribute_byte_get_data(e);
  if(offset==2&&device_id_attribute[0]==0x09){
   uint16_t value=(uint16_t)((device_id_attribute[1]<<8)|device_id_attribute[2]);
   if(attr==BLUETOOTH_ATTRIBUTE_VENDOR_ID)device_id_vendor=value;else device_id_product=value;
   magic_mouse_model_t model=magic_mouse_model_from_ids(device_id_vendor,device_id_product);
   if(model!=MAGIC_MOUSE_NONE)device_id_model=model;
  }
 }else if(e[0]==SDP_EVENT_QUERY_COMPLETE){
  peer_t *p=by_cid(device_id_cid,true);
  if(p){if(device_id_vendor==0x05ac||device_id_vendor==0x004c){p->apple_device=true;if(!p->battery_attempted&&!p->battery_valid)p->battery_due=to_ms_since_boot(get_absolute_time())+1000;}
   if(BT2USB_VERBOSE_LOGS){char stage[28];snprintf(stage,sizeof(stage),"Device ID %04X:%04X",device_id_vendor,device_id_product);diagnostic(p,stage,sdp_event_query_complete_get_status(e),0);}
   if(magic_keyboard_from_ids(device_id_vendor,device_id_product)){
    p->classic_keyboard=true;p->device_kinds|=HID_KIND_KEYBOARD;remember(p);diagnostic(p,"Magic Keyboard detected",0,0);
   }
   identify_magic_mouse(p,device_id_model);
   if(p->magic_model==MAGIC_MOUSE_NONE)identify_magic_mouse(p,magic_model_from_descriptor(p,true));
   if(p->magic_model==MAGIC_MOUSE_NONE&&magic_name(p->name))
    diagnostic(p,"Magic Mouse ID unknown",sdp_event_query_complete_get_status(e),0);
  }
  device_id_cid=0;
 }
}
static void start_device_id_query(void *context){
 (void)context;peer_t *p=by_cid(device_id_cid,true);
 if(!p||!p->ready){device_id_cid=0;return;}
 device_id_record=0xffff;device_id_vendor=0;device_id_product=0;device_id_model=MAGIC_MOUSE_NONE;
 uint8_t rc=sdp_client_query_uuid16(device_id_event,p->addr,BLUETOOTH_SERVICE_CLASS_PNP_INFORMATION);
 if(rc){diagnostic(p,"Device ID query failed",rc,0);device_id_cid=0;p->device_id_queried=false;}
}
static void service_magic_mouse(uint32_t now){
 // Request Device Identification on Classic HID links because Apple mice can
 // have personalized names. Use the SDP callback queue shared with HID Host.
 if(!stratus_probe.active&&!device_id_cid&&classic_pending<0&&pending<0&&!pairing&&!inquiry){
  for(int i=0;i<SLOTS;i++){
   peer_t *p=&peers[i];
   if(!p->ready||p->type!=255||p->stratus||p->device_id_queried||p->magic_model!=MAGIC_MOUSE_NONE)continue;
   uint8_t mode=magic_mode_for(p);
   if(mode==3){p->device_id_queried=true;continue;}
   magic_mouse_model_t model=selected_magic_model(p);
   if(model==MAGIC_MOUSE_NONE)model=magic_model_from_descriptor(p,true);
   if(model!=MAGIC_MOUSE_NONE){identify_magic_mouse(p,model);p->device_id_queried=true;continue;}
   const uint8_t *desc=hid_descriptor_storage_get_descriptor_data(p->cid);
   uint16_t len=hid_descriptor_storage_get_descriptor_len(p->cid);
   if(BT2USB_VERBOSE_LOGS&&desc&&len){
    char stage[28];snprintf(stage,sizeof(stage),"HID sizes %d/%d/%d/%d/%d",
       btstack_hid_get_report_size_for_id(0x10,HID_REPORT_TYPE_INPUT,desc,len),
       btstack_hid_get_report_size_for_id(0x12,HID_REPORT_TYPE_INPUT,desc,len),
       btstack_hid_get_report_size_for_id(0x47,HID_REPORT_TYPE_INPUT,desc,len),
       btstack_hid_get_report_size_for_id(0x55,HID_REPORT_TYPE_FEATURE,desc,len),
       btstack_hid_get_report_size_for_id(0x90,HID_REPORT_TYPE_INPUT,desc,len));
    diagnostic(p,stage,0,0);
   }
   p->device_id_queried=true;device_id_cid=p->cid;
   device_id_request.callback=start_device_id_query;
   if(sdp_client_register_query_callback(&device_id_request)){
    p->device_id_queried=false;device_id_cid=0;
   }
   break;
  }
 }
 static const uint8_t mt_first[]={1},mt_second[]={2,1};
 for(int i=0;i<SLOTS;i++){
  peer_t *p=&peers[i];
  if(p->magic_enable_pending&&(int32_t)(now-p->magic_enable_at)>=0){p->magic_enable_pending=false;diagnostic(p,"Magic enable timeout",0,0);if(p->magic_touch_seen)p->magic_enable_attempts=2;}
  if(!p->ready||p->type!=255||p->magic_model==MAGIC_MOUSE_NONE||p->magic_enable_pending||
     p->magic_enable_attempts>=2||(int32_t)(now-p->magic_enable_at)<0)continue;
  bool first=p->magic_model==MAGIC_MOUSE_FIRST||p->magic_model==MAGIC_TRACKPAD_FIRST;
  uint8_t rc=hid_host_send_set_report(p->cid,HID_REPORT_TYPE_FEATURE,first?0xd7:0xf1,
                                     first?mt_first:mt_second,first?sizeof(mt_first):sizeof(mt_second));
  if(rc==ERROR_CODE_SUCCESS){
   p->magic_enable_attempts++;p->magic_enable_pending=true;p->magic_enable_at=now+1000;
   diagnostic(p,"Magic multitouch enable",0,0);
  }else p->magic_enable_at=now+250;
 }
}
static bool trackpad_input(peer_t *p,const uint8_t *report,uint16_t length,uint32_t now){
 trackpad_frame_t frame;
 if(!trackpad_decode(report,length,&frame))return false;
 int index=(int)(p-peers);
 if(trackpad_owner<0)trackpad_owner=index;
 if(trackpad_owner!=index)return true;
 if(!p->magic_touch_seen){p->magic_touch_seen=true;diagnostic(p,"Trackpad touch frames",0,0);}
 uint8_t switches=usb_touchpad_switches();
 if(!(switches&1))for(unsigned i=0;i<16;i++)frame.contacts[i].down=false;
 if(!(switches&2))frame.button=false;
 if(usb_touchpad_mode()){
  if(trackpad_fallback_down){input_state_clear_device((unsigned)index);trackpad_fallback_down=false;}
  trackpad_update(&frame,now);
 }else{
  // A host that does not select PTP mode can still use pointer and click.
  const trackpad_contact_t *finger=NULL;
  unsigned count=0;
  for(unsigned i=0;i<16;i++)if(frame.contacts[i].down){finger=&frame.contacts[i];count++;}
  int dx=0,dy=0;
  if(count==1){
   if(trackpad_fallback_down&&trackpad_fallback_id==finger->id){
    dx=((int)finger->x-trackpad_fallback_x)/4;
    dy=((int)finger->y-trackpad_fallback_y)/4;
   }
   trackpad_fallback_id=finger->id;trackpad_fallback_x=finger->x;trackpad_fallback_y=finger->y;
  }
  trackpad_fallback_down=count==1;
  uint8_t buttons=frame.button?1:0;
  input_state_update((unsigned)index,0,0,NULL,&buttons,dx,dy,0,0);
 }
 return true;
}
static bool magic_input(peer_t *p,const uint8_t *report,uint16_t length){
 if(!p||!p->ready||p->removing||p->magic_model==MAGIC_MOUSE_NONE)return false;
 uint32_t now=to_ms_since_boot(get_absolute_time());
 if(is_trackpad(p->magic_model)){
  bool handled=false;
  if(length>=2&&report[0]==0xf7){
   unsigned first_length=report[1];
   if(first_length>=4&&first_length+6<=length){
    handled=trackpad_input(p,report+2,first_length,now);
    handled=trackpad_input(p,report+2+first_length,length-2-first_length,now)||handled;
   }
  }else handled=trackpad_input(p,report,length,now);
  if(handled){p->magic_last_input=now;p->battery_last_input=now;return true;}
  if(p->magic_touch_seen&&now-p->magic_last_input>5000&&!p->magic_enable_pending){
   p->magic_enable_attempts=0;p->magic_enable_at=now+100;p->magic_touch_seen=false;
  }
  return p->magic_touch_seen&&usb_touchpad_mode();
 }
 magic_mouse_event_t event;
 if(!magic_mouse_decode(p->magic_model,&p->magic_scroll,report,length,now,&event))return false;
 if(p->magic_last_input&&now-p->magic_last_input>5000&&!event.touch_frame&&!p->magic_enable_pending){
  p->magic_enable_attempts=0;p->magic_enable_at=now+100;p->magic_touch_seen=false;
 }
 p->magic_last_input=now;p->battery_last_input=now;
 if(event.touch_frame&&!p->magic_touch_seen){
  p->magic_touch_seen=true;
  diagnostic(p,"Magic touch frames",0,0);
 }
 input_state_update((unsigned)(p-peers),0,0,NULL,&event.buttons,event.x,event.y,event.wheel,event.pan);
 if(event.wheel||event.pan){
  if(!p->magic_scroll_seen){p->magic_scroll_seen=true;diagnostic(p,"Magic scroll decoded",0,0);}
 }
 return true;
}
static void remove_bond(unsigned i,uint8_t type,const uint8_t *addr){
 if(i>=SLOTS||!bonds[i].valid||bonds[i].type!=type||memcmp(bonds[i].addr,addr,6))return;
 peer_t *p=by_address(addr,type);
 if(p){
  p->removing=true;p->ready=false;input_state_clear_device((unsigned)(p-peers));
  if(p->iap2_hid){
   usb_gamepad_reset();
   if(p->handle!=HCI_CON_HANDLE_INVALID)gap_disconnect(p->handle);
   else rfcomm_disconnect(stratus_probe.rfcomm_cid);
  }else if(type==255)hid_host_disconnect(p->cid);
  else if(p->handle!=HCI_CON_HANDLE_INVALID)gap_disconnect(p->handle);
  else {p->cancelling=true;gap_connect_cancel();}
 }
 peer_t info={0};memcpy(info.addr,addr,6);event_log(&info,"Unpaired",0,0);
 if(type==255)gap_drop_link_key_for_bd_addr(bonds[i].addr);
 else gap_delete_bonding(bonds[i].type,bonds[i].addr);
 battery_poll_blocked[i]=false;
 memset(&bonds[i],0,sizeof(bonds[i]));memset(bond_names[i],0,sizeof(bond_names[i]));magic_modes[i]=0;bond_kinds[i]=0;save_bonds();
}
static void change_magic_mode(unsigned i,uint8_t type,const uint8_t *addr,uint8_t mode){
 if(i>=SLOTS||type!=255||mode>5||!bonds[i].valid||bonds[i].type!=type||memcmp(bonds[i].addr,addr,6))return;
 if(magic_modes[i]==mode)return;
 peer_t *existing=by_address(addr,type);
 if(existing&&existing->iap2_hid)return;
 magic_modes[i]=mode;save_bonds();
 peer_t *p=by_address(addr,type);
 if(p){
  diagnostic(p,"Magic Mouse mode set",mode,0);
  if(p->magic_model==MAGIC_MOUSE_NONE&&p->ready&&mode!=3){
   p->device_id_queried=false;
   magic_mouse_model_t chosen=selected_magic_model(p);
   if(chosen==MAGIC_MOUSE_NONE)chosen=magic_model_from_descriptor(p,true);
   identify_magic_mouse(p,chosen);
  }else{
   p->ready=false;p->cancelling=true;input_state_clear_device((unsigned)(p-peers));
   if(p->handle!=HCI_CON_HANDLE_INVALID)gap_disconnect(p->handle);else hid_host_disconnect(p->cid);
  }
 }
}
static void stop_inquiry(void){if(inquiry&&!inquiry_stopping){inquiry_stopping=gap_inquiry_stop()==0;}}
static void stop_search(void){if(scanning){gap_stop_scan();scanning=false;}stop_inquiry();}

// Read the service records before choosing a transport for an MFi controller.
#if BT2USB_VERBOSE_LOGS
static void stratus_log(const char *stage,uint8_t status,uint8_t reason){
 peer_t info={0};
 memcpy(info.addr,stratus_probe.addr,6);
 event_log(&info,stage,status,reason);
}
#else
#define stratus_log(...) ((void)0)
#endif
static bool stratus_name(const char *name){
 return name_contains(name,"steelseries stratus")&&!name_contains(name,"stratus xl")&&
        !name_contains(name,"stratus duo")&&!name_contains(name,"stratus+");
}
static bool stratus_target(const uint8_t *addr){
 return stratus_probe.identified&&!memcmp(stratus_probe.addr,addr,6);
}
// BTstack uses the local SDP MTU as MaximumAttributeByteCount. The original
// Stratus responds to small requests but silently ignores larger requests.
uint8_t __real_l2cap_create_channel(btstack_packet_handler_t handler,bd_addr_t addr,
                                  uint16_t psm,uint16_t mtu,uint16_t *cid);
uint8_t __wrap_l2cap_create_channel(btstack_packet_handler_t handler,bd_addr_t addr,
                                  uint16_t psm,uint16_t mtu,uint16_t *cid){
 if(psm==0x0001&&stratus_target(addr)&&mtu>128)mtu=128;
 return __real_l2cap_create_channel(handler,addr,psm,mtu,cid);
}
#if BT2USB_VERBOSE_LOGS
static void stratus_dump(const char *prefix,const uint8_t *data,uint16_t length,uint16_t limit){
 char stage[26];
 if(length>limit)length=limit;
 unsigned chunk=(25u-(unsigned)strlen(prefix)-5u)/2u;
 for(unsigned offset=0;offset<length;offset+=chunk){
  int pos=snprintf(stage,sizeof(stage),"%s %03X ",prefix,offset);
  for(unsigned i=offset;i<length&&i<offset+chunk&&pos+2<(int)sizeof(stage);i++)
   pos+=snprintf(stage+pos,sizeof(stage)-(unsigned)pos,"%02X",data[i]);
  stratus_log(stage,0,0);
 }
}
static void stratus_trace_packet(uint8_t type,uint8_t incoming,uint8_t *packet,uint16_t size){
 if((!stratus_probe.active&&!stratus_legacy_security)||type!=HCI_ACL_DATA_PACKET||size<8||stratus_probe.trace_packets>=40)return;
 uint16_t flags=little_endian_read_16(packet,0);
 hci_connection_t *connection=hci_connection_for_handle(flags&0x0fff);
 if(!connection||!stratus_target(connection->address))return;
 // Only log ACL data for this controller. HCI commands and link keys are excluded.
 stratus_probe.trace_packets++;
 uint8_t boundary=(uint8_t)((flags>>12)&3);
 char stage[26];
 if(boundary==1){
  snprintf(stage,sizeof(stage),"ACL%c fragment %04X",incoming?'<':'>',size-4);
  stratus_log(stage,0,0);stratus_dump(incoming?"L2<":"L2>",packet+4,size-4,16);
  return;
 }
 uint16_t cid=little_endian_read_16(packet,6);
 uint16_t payload=little_endian_read_16(packet,4);
 snprintf(stage,sizeof(stage),"L2%c CID %04X len %04X",incoming?'<':'>',cid,payload);
 stratus_log(stage,0,0);
 stratus_dump(incoming?"L2<":"L2>",packet+8,size-8,incoming&&size>8&&packet[8]==0x07?128:18);
}
static void stratus_trace_message(int level,const char *format,va_list args){
 (void)level;(void)format;(void)args;
}
static const hci_dump_t stratus_hci_dump={
 .log_packet=stratus_trace_packet,.log_message=stratus_trace_message
};
#else
#define stratus_dump(...) ((void)0)
#endif
static void stratus_iap_hid_clear(void){
 peer_t *p=by_address(stratus_probe.addr,255);
 if(p&&p->iap2_hid)clear(p);
 memset(&stratus_iap_hid,0,sizeof(stratus_iap_hid));
}
static void stratus_iap_event(iap2_event_t event,uint16_t value,const uint8_t *data,size_t len){
 char stage[25];
 switch(event){
 case IAP2_EVENT_DETECT:stratus_log("Stratus iAP2 detected",0,0);break;
 case IAP2_EVENT_SYN:stratus_log("Stratus iAP2 SYN",0,(uint8_t)value);break;
 case IAP2_EVENT_READY:stratus_log("Stratus iAP2 link ready",0,(uint8_t)value);break;
 case IAP2_EVENT_CONTROL:
  if(value==0x6802){
   const uint8_t *report;uint16_t report_len;
   peer_t *p=by_address(stratus_probe.addr,255);
   if(stratus_authenticated&&p&&p->iap2_hid&&p->ready&&!p->removing&&
      iap2_hid_report(&stratus_iap_hid,data,len,&report,&report_len)){
    usb_gamepad_input(stratus_iap_hid.descriptor,stratus_iap_hid.descriptor_len,report,report_len);
    if(!p->input_seen){p->input_seen=true;stratus_log("Stratus XInput report",0,(uint8_t)report_len);}
    if(BT2USB_VERBOSE_LOGS&&stratus_hid_log_count<8){stratus_hid_log_count++;stratus_dump("PAD",report,report_len,64);}
   }
   break;
  }
  if(BT2USB_VERBOSE_LOGS){snprintf(stage,sizeof(stage),"Stratus iAP2 CSM %04X",value);stratus_log(stage,(uint8_t)(len>>8),(uint8_t)len);}
  if(value==0xaa01&&!stratus_challenge_sent&&!stratus_authenticated){
   if(!stratus_auth_certificate(data,len)){
    stratus_log("Stratus cert invalid",0,0);
    iap2_link_send_control(&stratus_iap,0xaa04,NULL,0);
    break;
   }
   stratus_log("Stratus cert parsed",0,0);
   uint8_t challenge[24]={0,24,0,0};
   for(unsigned i=0;i<sizeof(stratus_challenge);i++)stratus_challenge[i]=(uint8_t)get_rand_32();
   memcpy(challenge+4,stratus_challenge,sizeof(stratus_challenge));
   if(iap2_link_send_control(&stratus_iap,0xaa02,challenge,sizeof(challenge))){
    stratus_challenge_sent=true;stratus_log("Stratus auth challenge",0,20);
   }
  }else if(value==0xaa03&&stratus_challenge_sent&&!stratus_authenticated){
   bool verified=stratus_auth_verify(stratus_challenge,data,len);
   stratus_auth_reset();stratus_challenge_sent=false;
   memset(stratus_challenge,0,sizeof(stratus_challenge));
   stratus_log(verified?"Stratus signature valid":"Stratus signature failed",0,0);
   if(verified&&iap2_link_send_control(&stratus_iap,0xaa05,NULL,0)){
    stratus_authenticated=true;
    stratus_probe.trace_packets=0;
    stratus_log("Stratus auth accepted",0,0);
   }else iap2_link_send_control(&stratus_iap,0xaa04,NULL,0);
  }else if(value==0x1d01&&stratus_authenticated){
   stratus_iap_hid_advertised=iap2_hid_advertised(data,len);
   stratus_log("Stratus HID transport",0,stratus_iap_hid_advertised?1:0);
   stratus_dump("IDENT",data,(uint16_t)len,160);
   stratus_next_control=0x1d02;stratus_control_due=to_ms_since_boot(get_absolute_time());
  }else if(value==0x6800&&stratus_authenticated&&stratus_identified){
   if(!iap2_hid_start(&stratus_iap_hid,data,len)){
    stratus_log("Stratus iAP HID invalid",0,0);break;
   }
   peer_t *p=by_address(stratus_probe.addr,255);
   if(!p){
    int i=slot();
    if(i<0||(!pairing&&bond_index(stratus_probe.addr,255)<0)){stratus_link_failed=true;break;}
    p=&peers[i];p->used=true;p->type=255;p->stratus=true;p->iap2_hid=true;
    p->handle=stratus_probe.acl_handle;p->new_pairing=pairing&&bond_index(stratus_probe.addr,255)<0;
    memcpy(p->addr,stratus_probe.addr,6);
   }
   if(!p->iap2_hid||p->removing||p->cancelling){stratus_link_failed=true;break;}
   p->ready=true;
   set_name(p,(const uint8_t *)"SteelSeries Stratus",19);
   stratus_next_control=0;stratus_hid_due=0;stratus_probe.active=false;
   stratus_hid_log_count=0;usb_gamepad_reset();
   stratus_log("Stratus iAP HID ready",stratus_iap_hid.descriptor_len>>8,stratus_iap_hid.descriptor_len);
   pairing_success(p);
  }else if(value==0x6803&&iap2_hid_stop(&stratus_iap_hid,data,len)){
   stratus_log("Stratus iAP HID stopped",0,0);
   stratus_iap_hid_clear();
   stratus_link_failed=true;
  }else stratus_dump("CSM",data,(uint16_t)len,96);
  break;
 case IAP2_EVENT_ACK:
  if(BT2USB_VERBOSE_LOGS){snprintf(stage,sizeof(stage),"Stratus ACK %04X",value);stratus_log(stage,0,0);}
  if(value==0xaa05){
   stratus_next_control=stratus_probe.prefer_native_hid?0x6806:0x1d00;
   stratus_control_due=to_ms_since_boot(get_absolute_time())+150;
  }else if(value==0x1d00){
   // Some early controllers do not return IdentificationInformation.
   // Give the accessory time to identify before requesting native HID.
   if(!stratus_next_control){stratus_next_control=0x6806;stratus_control_due=to_ms_since_boot(get_absolute_time())+5000;}
  }else if(value==0x1d02){
   stratus_identified=true;stratus_log("Stratus ID accepted",0,0);
   if(!stratus_iap_hid_advertised){stratus_next_control=0x6806;stratus_control_due=to_ms_since_boot(get_absolute_time())+1500;}
  }else if(value==0x6806){
   stratus_native_requested=true;stratus_hid_due=to_ms_since_boot(get_absolute_time())+2500;
   stratus_probe.listen_until=stratus_hid_due+15000;
   stratus_log("Stratus native HID ACK",0,0);
  }
  break;
 case IAP2_EVENT_TIMEOUT:
  if(BT2USB_VERBOSE_LOGS){snprintf(stage,sizeof(stage),"Stratus ACK timeout %04X",value);stratus_log(stage,0,0);}
  if(value==0x1d00||value==0x1d02)stratus_probe.prefer_native_hid=true;
  stratus_link_failed=true;break;
 case IAP2_EVENT_SESSION:
  stratus_log("Stratus iAP2 session",(uint8_t)value,(uint8_t)len);
  stratus_dump("DATA",data,(uint16_t)len,64);
  break;
 case IAP2_EVENT_RESET:stratus_authenticated=false;stratus_identified=false;stratus_hid_due=0;stratus_next_control=0;stratus_link_failed=true;stratus_auth_reset();stratus_log("Stratus iAP2 reset",0,0);break;
 }
}
static void stratus_iap_send(void){
 if(stratus_probe.rfcomm_opened&&stratus_probe.rfcomm_cid&&!stratus_iap_send_pending&&iap2_link_peek(&stratus_iap)){
  stratus_iap_send_pending=true;
  if(rfcomm_request_can_send_now_event(stratus_probe.rfcomm_cid))stratus_iap_send_pending=false;
 }
}
static void stratus_rfcomm_event(uint8_t type,uint16_t channel,uint8_t *e,uint16_t size){
 if(type==RFCOMM_DATA_PACKET){
  if(channel!=stratus_probe.rfcomm_cid)return;
  if(BT2USB_VERBOSE_LOGS&&stratus_probe.rx_bytes<192){
   stratus_log("Stratus RFCOMM data",(uint8_t)(size>>8),(uint8_t)size);
   uint16_t limit=192-stratus_probe.rx_bytes;
   stratus_dump("RX",e,size,limit);
   stratus_probe.rx_bytes+=size<limit?size:limit;
  }
  iap2_link_feed(&stratus_iap,e,size);stratus_iap_send();
  return;
 }
 if(type!=HCI_EVENT_PACKET)return;
 switch(e[0]){
 case RFCOMM_EVENT_INCOMING_CONNECTION:{
  bd_addr_t a;rfcomm_event_incoming_connection_get_bd_addr(e,a);
  uint16_t cid=rfcomm_event_incoming_connection_get_rfcomm_cid(e);
  if((pairing||bond_index(a,255)>=0)&&stratus_probe.active&&!stratus_probe.cancelled&&!stratus_probe.rfcomm_recovering&&stratus_target(a)&&!stratus_probe.rfcomm_cid){
   stratus_probe.rfcomm_cid=cid;stratus_probe.rfcomm_connect_deadline=to_ms_since_boot(get_absolute_time())+STRATUS_RFCOMM_TIMEOUT_MS;stratus_log("Stratus RFCOMM inbound",0,0);
   rfcomm_accept_connection(cid);
  }else rfcomm_decline_connection(cid);
  break;}
 case RFCOMM_EVENT_CHANNEL_OPENED:{
  bd_addr_t a;rfcomm_event_channel_opened_get_bd_addr(e,a);
  if(!stratus_target(a))break;
  uint16_t cid=rfcomm_event_channel_opened_get_rfcomm_cid(e);
  if(cid!=stratus_probe.rfcomm_cid){
   if(!rfcomm_event_channel_opened_get_status(e))rfcomm_disconnect(cid);
   break;
  }
  uint8_t status=rfcomm_event_channel_opened_get_status(e);
  stratus_log("Stratus RFCOMM opened",status,rfcomm_event_channel_opened_get_server_channel(e));
  if(status){stratus_probe.rfcomm_cid=0;stratus_probe.rfcomm_opened=false;stratus_probe.rfcomm_retry_at=to_ms_since_boot(get_absolute_time())+700;break;}
  if(stratus_probe.cancelled||stratus_probe.rfcomm_recovering){rfcomm_disconnect(cid);break;}
  stratus_probe.rfcomm_opened=true;
  stratus_probe.acl_handle=rfcomm_event_channel_opened_get_con_handle(e);
  stratus_probe.listen_until=to_ms_since_boot(get_absolute_time())+30000;
  stratus_probe.rfcomm_cid=rfcomm_event_channel_opened_get_rfcomm_cid(e);stratus_probe.outgoing_attempted=true;
  stratus_probe.rx_bytes=0;stratus_iap_send_pending=false;stratus_challenge_sent=false;
  stratus_authenticated=false;stratus_identified=false;stratus_hid_due=0;stratus_next_control=0;stratus_native_requested=false;stratus_link_failed=false;stratus_iap_hid_advertised=false;stratus_auth_reset();
  memset(&stratus_iap_hid,0,sizeof(stratus_iap_hid));
  iap2_link_start(&stratus_iap,(uint8_t)get_rand_32(),stratus_iap_event);
  stratus_iap_send();
  break;}
 case RFCOMM_EVENT_CAN_SEND_NOW:{
  if(rfcomm_event_can_send_now_get_rfcomm_cid(e)!=stratus_probe.rfcomm_cid)break;
  stratus_iap_send_pending=false;
  const iap2_tx_t *tx=iap2_link_peek(&stratus_iap);
  if(tx){
   uint8_t rc=rfcomm_send(stratus_probe.rfcomm_cid,(uint8_t *)tx->data,tx->length);
   if(!stratus_iap_hid.descriptor_len||rc||tx->length!=9)stratus_log(tx->data[1]==0x55?"Stratus iAP2 detect sent":"Stratus iAP2 packet sent",rc,(uint8_t)tx->length);
   if(!rc)iap2_link_consume(&stratus_iap);
   stratus_iap_send();
  }
  break;}
 case RFCOMM_EVENT_CHANNEL_CLOSED:
  if(rfcomm_event_channel_closed_get_rfcomm_cid(e)==stratus_probe.rfcomm_cid){
   stratus_probe.rfcomm_cid=0;stratus_probe.rfcomm_opened=false;stratus_iap_send_pending=false;
   stratus_authenticated=false;stratus_identified=false;stratus_hid_due=0;stratus_next_control=0;stratus_native_requested=false;stratus_auth_reset();
   stratus_probe.outgoing_attempted=false;stratus_probe.rfcomm_retry_at=to_ms_since_boot(get_absolute_time())+1000;
   stratus_log("Stratus RFCOMM closed",0,0);
   stratus_iap_hid_clear();
   if(!stratus_probe.active){
    stratus_stop_listener();
    if(stratus_probe.acl_handle!=HCI_CON_HANDLE_INVALID)gap_disconnect(stratus_probe.acl_handle);
   }
  }
  break;
 }
}
static void stratus_start_listener(void){
 static const uint8_t host_uuid[16]={0,0,0,0,0xde,0xca,0xfa,0xde,0xde,0xca,0xde,0xaf,0xde,0xca,0xca,0xfe};
 uint8_t rc=rfcomm_register_service(stratus_rfcomm_event,STRATUS_IAP_LISTEN_CHANNEL,512);
 if(rc){stratus_log("Stratus listener failed",rc,0);return;}
 stratus_probe.service_handle=sdp_create_service_record_handle();
 spp_create_custom_sdp_record(stratus_service_record,stratus_probe.service_handle,host_uuid,STRATUS_IAP_LISTEN_CHANNEL,"Wireless iAP");
 rc=sdp_register_service(stratus_service_record);
 if(rc){rfcomm_unregister_service(STRATUS_IAP_LISTEN_CHANNEL);stratus_probe.service_handle=0;stratus_log("Stratus SDP host failed",rc,0);return;}
 stratus_probe.listener=true;
 stratus_log("Stratus iAP host ready",0,STRATUS_IAP_LISTEN_CHANNEL);
}
static void stratus_stop_listener(void){
 stratus_iap_hid_clear();
 stratus_auth_reset();stratus_authenticated=false;stratus_identified=false;stratus_hid_due=0;stratus_next_control=0;stratus_native_requested=false;
 if(stratus_probe.rfcomm_cid){
  if(stratus_probe.rfcomm_opened)rfcomm_disconnect(stratus_probe.rfcomm_cid);
  else if(stratus_probe.acl_handle!=HCI_CON_HANDLE_INVALID)gap_disconnect(stratus_probe.acl_handle);
 }
 if(stratus_probe.listener){
  sdp_unregister_service(stratus_probe.service_handle);rfcomm_unregister_service(STRATUS_IAP_LISTEN_CHANNEL);
  stratus_probe.listener=false;
 }
 stratus_restore_security();
}
// Legacy SDP implementations sometimes only answer individual service
// searches. Exercise both SDP request types with a conservative MTU.
static const uint8_t stratus_iap_uuid[16]={0,0,0,0,0xde,0xca,0xfa,0xde,0xde,0xca,0xde,0xaf,0xde,0xca,0xca,0xff};
static void stratus_raw_finished(void){
 stratus_probe.running=false;stratus_probe.raw_cid=0;stratus_probe.raw_open=false;
 stratus_probe.raw_waiting=false;stratus_probe.raw_send_pending=false;stratus_probe.raw_closing=false;
 stratus_probe.phase=3;stratus_probe.listen_until=to_ms_since_boot(get_absolute_time())+10000;
 stratus_log("Stratus awaiting inbound",0,0);
}
static uint16_t stratus_raw_request(uint8_t *out){
 static const uint16_t services[]={0x1002,0x0100,0x1124,0,0,0x0100,0x1124};
 unsigned step=stratus_probe.raw_step;
 unsigned pos=5;
 if(step>=7){
  out[0]=4; // Service Attribute Request
  big_endian_store_32(out,pos,stratus_probe.raw_handles[stratus_probe.raw_handle_index]);pos+=4;
 }else{
  out[0]=step<4?2:6; // Service Search or Service Search Attribute
  uint16_t uuid=services[step];
  out[pos++]=0x35;
  out[pos++]=uuid?3:17;
  out[pos++]=uuid?0x19:0x1c;
  if(uuid){big_endian_store_16(out,pos,uuid);pos+=2;}
  else{memcpy(out+pos,stratus_iap_uuid,16);pos+=16;}
 }
 // Maximum record count for search, or max attribute bytes for attribute requests.
 big_endian_store_16(out,pos,out[0]==2?4:128);pos+=2;
 if(out[0]!=2){
  const uint8_t attributes[]={0x35,5,0x0a,0,0,0xff,0xff};
  memcpy(out+pos,attributes,sizeof(attributes));pos+=sizeof(attributes);
 }
 out[pos++]=0; // No continuation state.
 big_endian_store_16(out,1,++stratus_probe.raw_transaction);
 big_endian_store_16(out,3,(uint16_t)(pos-5));
 return (uint16_t)pos;
}
static void stratus_raw_advance(uint32_t now){
 stratus_probe.raw_waiting=false;
 stratus_probe.raw_send_pending=false;
 if(stratus_probe.raw_step<7)stratus_probe.raw_step++;
 else stratus_probe.raw_handle_index++;
 stratus_probe.deadline=now+150;
}
static void stratus_raw_event(uint8_t type,uint16_t channel,uint8_t *e,uint16_t size){
 if(!stratus_probe.active)return;
 uint32_t now=to_ms_since_boot(get_absolute_time());
 if(type==L2CAP_DATA_PACKET&&channel==stratus_probe.raw_cid){
  stratus_log("Stratus raw SDP reply",size?e[0]:0,(uint8_t)size);
  stratus_dump("SDP RX",e,size,96);
  if(size<5||!stratus_probe.raw_waiting||big_endian_read_16(e,1)!=stratus_probe.raw_transaction)return;
  unsigned payload=big_endian_read_16(e,3);
  if(payload>size-5)return;
  if(e[0]==3&&payload>=5){
   unsigned count=big_endian_read_16(e,7);
   if(count<=(payload-5)/4){
    for(unsigned i=0;i<count&&stratus_probe.raw_handle_count<4;i++){
     uint32_t handle=big_endian_read_32(e,9+i*4);
     bool duplicate=false;
     for(unsigned j=0;j<stratus_probe.raw_handle_count;j++)duplicate|=stratus_probe.raw_handles[j]==handle;
     if(!duplicate)stratus_probe.raw_handles[stratus_probe.raw_handle_count++]=handle;
    }
   }
  }
  if(e[0]==7||e[0]==5){
   bool iap=stratus_probe.raw_step==4;
   for(unsigned i=5;!iap&&i+16<=size;i++)iap=memcmp(e+i,stratus_iap_uuid,16)==0;
   if(iap){
    for(unsigned i=5;i+5<=size;i++){
     if(e[i]==0x19&&e[i+1]==0&&e[i+2]==3&&e[i+3]==8&&e[i+4]>0&&e[i+4]<31){
      stratus_probe.remote_rfcomm_channel=e[i+4];
      stratus_log("Stratus iAP RFCOMM",0,e[i+4]);break;
     }
    }
   }
  }
  stratus_raw_advance(now);return;
 }
 if(type!=HCI_EVENT_PACKET)return;
 switch(e[0]){
 case L2CAP_EVENT_CHANNEL_OPENED:{
  uint8_t status=l2cap_event_channel_opened_get_status(e);
  stratus_log("Stratus raw SDP opened",status,0);
  if(status){
   stratus_probe.running=false;stratus_probe.raw_cid=0;
   stratus_probe.deadline=now+400;
   if(stratus_probe.raw_attempts>=3)stratus_raw_finished();
  }else{
   stratus_probe.raw_cid=l2cap_event_channel_opened_get_local_cid(e);
   stratus_probe.raw_open=true;stratus_probe.deadline=now+350;
  }
  break;}
 case L2CAP_EVENT_CAN_SEND_NOW:{
  if(l2cap_event_can_send_now_get_local_cid(e)!=stratus_probe.raw_cid||stratus_probe.cancelled)break;
  stratus_probe.raw_send_pending=false;
  uint8_t packet[40];
  uint16_t length=stratus_raw_request(packet);
  stratus_probe.raw_waiting=true;stratus_probe.deadline=now+1800;
  uint8_t rc=l2cap_send(stratus_probe.raw_cid,packet,length);
  stratus_log("Stratus raw SDP request",packet[0],stratus_probe.raw_step);
  if(rc){stratus_log("Stratus raw send failed",rc,0);stratus_raw_advance(now);}
  break;}
 case L2CAP_EVENT_CHANNEL_CLOSED:
  if(l2cap_event_channel_closed_get_local_cid(e)==stratus_probe.raw_cid){
   stratus_log("Stratus raw SDP closed",0,0);stratus_raw_finished();
  }
  break;
 }
}
static void service_stratus_probe(uint32_t now){
 if(!stratus_probe.active)return;
 if(stratus_probe.security_due&&!stratus_probe.security_requested&&stratus_probe.acl_handle!=HCI_CON_HANDLE_INVALID&&
    (int32_t)(now-stratus_probe.security_due)>=0&&!stratus_probe.cancelled){
  stratus_probe.security_due=0;stratus_probe.security_requested=true;
  uint8_t level=gap_security_level(stratus_probe.acl_handle);
  stratus_log("Stratus security level",level,0);
  if(level<LEVEL_2){stratus_log("Stratus request encryption",0,0);gap_request_security_level(stratus_probe.acl_handle,LEVEL_2);}
 }
 if(stratus_probe.running){
  if(stratus_probe.cancelled){
   if(stratus_probe.raw_open&&!stratus_probe.raw_closing){
    stratus_probe.raw_closing=true;l2cap_disconnect(stratus_probe.raw_cid);
   }else if(!stratus_probe.raw_open&&!stratus_probe.disconnect_requested&&stratus_probe.acl_handle!=HCI_CON_HANDLE_INVALID){
    stratus_probe.disconnect_requested=true;gap_disconnect(stratus_probe.acl_handle);
   }
   return;
  }
  if(!stratus_probe.raw_open){
   if((int32_t)(now-stratus_probe.deadline)>=0&&!stratus_probe.disconnect_requested&&stratus_probe.acl_handle!=HCI_CON_HANDLE_INVALID){
    stratus_probe.disconnect_requested=true;gap_disconnect(stratus_probe.acl_handle);
   }
   return;
  }
  if(stratus_probe.raw_closing||stratus_probe.raw_send_pending||(int32_t)(now-stratus_probe.deadline)<0)return;
  if(stratus_probe.raw_waiting){
   stratus_log("Stratus raw SDP timeout",0,stratus_probe.raw_step);
   stratus_raw_advance(now);return;
  }
  if(stratus_probe.remote_rfcomm_channel||(stratus_probe.raw_step>=7&&stratus_probe.raw_handle_index>=stratus_probe.raw_handle_count)){
   stratus_probe.raw_closing=true;l2cap_disconnect(stratus_probe.raw_cid);return;
  }
  stratus_probe.raw_send_pending=true;
  uint8_t rc=l2cap_request_can_send_now_event(stratus_probe.raw_cid);
  if(rc){stratus_log("Stratus raw send wait",rc,0);stratus_raw_advance(now);}
  return;
 }
 if(stratus_probe.cancelled){stratus_stop_listener();stratus_probe.active=false;return;}
 if(stratus_probe.phase>=3){
  if(stratus_probe.rfcomm_opened){
   iap2_link_tick(&stratus_iap,now);
   if(stratus_link_failed){
    stratus_link_failed=false;
    stratus_log("Stratus iAP2 reconnect",0,0);
    if(stratus_probe.acl_handle!=HCI_CON_HANDLE_INVALID)gap_disconnect(stratus_probe.acl_handle);
    else rfcomm_disconnect(stratus_probe.rfcomm_cid);
    return;
   }
   if(stratus_next_control&&(int32_t)(now-stratus_control_due)>=0&&
      !stratus_iap.awaiting_ack&&iap2_link_send_control(&stratus_iap,stratus_next_control,NULL,0)){
    if(BT2USB_VERBOSE_LOGS){char stage[25];snprintf(stage,sizeof(stage),"Stratus TX %04X",stratus_next_control);stratus_log(stage,0,0);}
    stratus_next_control=0;
   }
  }
  stratus_iap_send();
  if(!stratus_iap_hid.descriptor_len&&stratus_authenticated&&stratus_native_requested&&stratus_hid_due&&(int32_t)(now-stratus_hid_due)>=0&&
     !iap2_link_peek(&stratus_iap)&&!inquiry&&pending<0&&classic_pending<0){
   stratus_hid_due=0;
   if(!known(stratus_probe.addr,255)){
    stratus_log("Stratus auth HID connect",0,stratus_identified);
    connect_peer(stratus_probe.addr,255);
    peer_t *p=by_address(stratus_probe.addr,255);
    if(p){set_name(p,(const uint8_t *)"SteelSeries Stratus",19);p->connect_deadline=now+12000;}
   }
  }
  if(stratus_probe.rfcomm_cid&&!stratus_probe.rfcomm_opened&&
     (int32_t)(now-stratus_probe.rfcomm_connect_deadline)>=0){
   if(!stratus_probe.rfcomm_recovering){
    stratus_log("Stratus RFCOMM timeout",0,stratus_probe.rfcomm_attempts);
    hci_connection_t *connection=hci_connection_for_bd_addr_and_type(stratus_probe.addr,BD_ADDR_TYPE_ACL);
    if(connection&&connection->con_handle!=HCI_CON_HANDLE_INVALID){
     stratus_probe.acl_handle=connection->con_handle;
     uint8_t rc=gap_disconnect(connection->con_handle);
     stratus_log("Stratus ACL retry",rc,0);
     stratus_probe.rfcomm_recovering=rc==0;
    }
    stratus_probe.rfcomm_connect_deadline=now+STRATUS_RFCOMM_TIMEOUT_MS;
   }else{
    stratus_log("Stratus ACL wait timeout",0,0);
    stratus_stop_listener();stratus_probe.active=false;return;
   }
  }
  if(!stratus_probe.rfcomm_cid&&!stratus_probe.rfcomm_recovering&&stratus_probe.remote_rfcomm_channel&&!stratus_probe.outgoing_attempted&&
     stratus_probe.rfcomm_attempts<3&&(int32_t)(now-stratus_probe.rfcomm_retry_at)>=0&&
     !inquiry&&pending<0&&classic_pending<0){
   stratus_probe.rfcomm_attempts++;
   stratus_legacy_security=true;gap_set_required_encryption_key_size(7);
   uint16_t cid=0;
   uint8_t rc=rfcomm_create_channel(stratus_rfcomm_event,stratus_probe.addr,stratus_probe.remote_rfcomm_channel,&cid);
   if(!rc){stratus_probe.rfcomm_cid=cid;stratus_probe.rfcomm_connect_deadline=now+STRATUS_RFCOMM_TIMEOUT_MS;}
   stratus_log("Stratus RFCOMM connect",rc,stratus_probe.remote_rfcomm_channel);
   stratus_probe.rfcomm_retry_at=now+700;
   stratus_probe.listen_until=now+15000;
  }
  if((!stratus_probe.rfcomm_cid||stratus_probe.rfcomm_opened)&&(int32_t)(now-stratus_probe.listen_until)>=0){
   stratus_stop_listener();stratus_probe.active=false;stratus_log("Stratus probe finished",0,0);
  }
  return;
 }
 if(inquiry||pending>=0||classic_pending>=0||!sdp_client_ready()||(int32_t)(now-stratus_probe.deadline)<0)return;
 stratus_probe.running=true;stratus_probe.deadline=now+10000;stratus_probe.raw_attempts++;
 stratus_probe.disconnect_requested=false;
 stratus_log("Stratus raw SDP connect",0,stratus_probe.raw_attempts);
 uint8_t rc=l2cap_create_channel(stratus_raw_event,stratus_probe.addr,0x0001,256,&stratus_probe.raw_cid);
 if(rc){
  stratus_log("Stratus raw SDP failed",rc,0);stratus_probe.running=false;
  stratus_probe.deadline=now+400;
  if(stratus_probe.raw_attempts>=3)stratus_raw_finished();
 }
}
static void start_stratus_probe(const uint8_t *addr,bool known_stratus){
 if(stratus_probe.active||stratus_probe.listener||classic_pending>=0||pending>=0)return;
 memset(&stratus_probe,0,sizeof(stratus_probe));
 memset(&stratus_iap,0,sizeof(stratus_iap));stratus_iap_send_pending=false;
 stratus_probe.active=true;stratus_probe.identified=true;stratus_probe.acl_handle=HCI_CON_HANDLE_INVALID;memcpy(stratus_probe.addr,addr,6);
 stratus_start_listener();
 if(known_stratus){
  stratus_iap_attempted=true;stratus_legacy_security=true;gap_set_required_encryption_key_size(7);
  // The physical controller's Wireless iAP service was found on channel 1.
  stratus_probe.phase=3;stratus_probe.remote_rfcomm_channel=1;
  uint32_t now=to_ms_since_boot(get_absolute_time());
  hci_connection_t *connection=hci_connection_for_bd_addr_and_type(stratus_probe.addr,BD_ADDR_TYPE_ACL);
  if(connection&&connection->con_handle!=HCI_CON_HANDLE_INVALID){
   stratus_probe.acl_handle=connection->con_handle;
   stratus_probe.security_due=now+500;
   stratus_probe.rfcomm_retry_at=now+3500;
   stratus_log("Stratus existing ACL",0,0);
  }else stratus_probe.rfcomm_retry_at=now+1500;
  stratus_probe.listen_until=now+15000;
  stratus_log("Stratus iAP first",0,1);
 }
 if(pairing)deadline=to_ms_since_boot(get_absolute_time())+60000;
 stop_search();stratus_log("Stratus probe queued",0,0);
}
static bool missing_ble(void){
 for(int i=0;i<SLOTS;i++)if(bonds[i].valid&&bonds[i].type!=255&&!known(bonds[i].addr,bonds[i].type))return true;
 return false;
}
static bool new_ble_in_progress(void);
static void search(void){
 if(!working)return;
 if(stratus_probe.active){stop_search();return;}
 if(pairing&&new_ble_in_progress()){stop_search();return;}
 uint32_t now=to_ms_since_boot(get_absolute_time());
 // Alternate LE scanning with brief Classic inquiries. Avoid issuing both
 // discovery procedures at the same time on the shared controller.
 if(pairing&&classic_pending<0&&pending<0&&slot()>=0&&!inquiry&&
    (int32_t)(now-next_inquiry_at)>=0){
  if(scanning){gap_stop_scan();scanning=false;}
  next_inquiry_at=now+6500;
  if(gap_inquiry_start(4)==0){inquiry=true;inquiry_stopping=false;diagnostic(NULL,"Classic inquiry started",0,0);return;}
 }
 bool want_scan=!inquiry&&classic_pending<0&&pending<0&&slot()>=0&&(pairing||missing_ble());
 if(want_scan&&!scanning){gap_set_scan_parameters(1,32,24);gap_start_scan();scanning=true;}
 if(!want_scan&&scanning){gap_stop_scan();scanning=false;}
}
static void cancel_pairing(const char *reason){
 if(pairing&&reason)event_log(NULL,reason,0,0);
 pairing=false;stop_search();
 if(stratus_probe.active)stratus_probe.cancelled=true;
 ble_pin_handle=HCI_CON_HANDLE_INVALID;passkey=0;classic_pin_display=false;
 for(int i=0;i<SLOTS;i++){
  peer_t *p=&peers[i];
  if(!p->used||p->ready||!p->new_pairing||p->cancelling)continue;
  p->cancelling=true;
  if(p->type==255){
   hci_connection_t *c=hci_connection_for_bd_addr_and_type(p->addr,BD_ADDR_TYPE_ACL);
   if(c&&c->con_handle!=HCI_CON_HANDLE_INVALID){p->handle=c->con_handle;gap_disconnect(c->con_handle);}
   else hid_host_disconnect(p->cid);
  }else if(p->handle!=HCI_CON_HANDLE_INVALID)gap_disconnect(p->handle);
  else if(pending==i)gap_connect_cancel();
 }
}
static void pairing_success(peer_t *p){
 if(!p||!p->ready||p->removing||p->cancelling)return;
 p->battery_due=to_ms_since_boot(get_absolute_time())+3000;
 if(p->stratus){p->device_kinds=HID_KIND_GAMEPAD;stratus_restore_security();}
 else if(p->magic_model!=MAGIC_MOUSE_NONE){
  if(is_trackpad(p->magic_model))p->device_kinds=(p->device_kinds&~HID_KIND_MOUSE)|HID_KIND_TOUCHPAD;
  else p->device_kinds=(p->device_kinds&~HID_KIND_TOUCHPAD)|HID_KIND_MOUSE;
 }else if(!p->device_kinds&&p->classic_keyboard)p->device_kinds=HID_KIND_KEYBOARD;
 remember(p);
 event_log(p,p->new_pairing?"Paired and connected":"Connected",0,0);
 if(p->new_pairing){p->new_pairing=false;cancel_pairing(NULL);}
}
static void start_pairing(void){
 bool free=false;for(int i=0;i<SLOTS;i++)free|=!bonds[i].valid;
 if(!free){event_log(NULL,"Pairing registration full",0,SLOTS);return;}
 if(!pairing){memset(candidates,0,sizeof(candidates));classic_attempted=false;stratus_iap_attempted=false;pairing_started=to_ms_since_boot(get_absolute_time());next_inquiry_at=pairing_started+1500;event_log(NULL,"Pairing started",0,0);}pairing=true;deadline=to_ms_since_boot(get_absolute_time())+60000;if(pending>=0&&!peers[pending].new_pairing&&!peers[pending].cancelling){peers[pending].cancelling=true;gap_connect_cancel();}
}
static void connect_peer(bd_addr_t a,uint8_t type){
 int *active=type==255?&classic_pending:&pending;
 if(*active>=0||known(a,type)||slot()<0)return;if(type==255&&pending>=0)return;if(type!=255&&(classic_pending>=0||inquiry))return;
 if(type==255){stop_inquiry();if(scanning){gap_stop_scan();scanning=false;}classic_attempted=true;memcpy(last_classic_attempt,a,6);last_classic_attempt_at=to_ms_since_boot(get_absolute_time());}
 else if(scanning){gap_stop_scan();scanning=false;}
 int i=slot();peer_t *p=&peers[i];p->used=true;p->type=type;p->handle=HCI_CON_HANDLE_INVALID;
 memcpy(p->addr,a,6);int saved=bond_index(a,type);p->new_pairing=pairing&&saved<0;
 p->stratus=type==255&&(stratus_target(a)||(saved>=0&&stratus_name(bond_names[saved])));
 if(p->stratus){
  stratus_probe.identified=true;memcpy(stratus_probe.addr,a,6);
  if(!stratus_authenticated)stratus_probe.acl_handle=HCI_CON_HANDLE_INVALID;
  stratus_probe.trace_packets=0;stratus_hid_log_count=0;
  stratus_legacy_security=true;gap_set_required_encryption_key_size(7);
  diagnostic(p,"Stratus legacy HID",0,7);
 }
 p->connect_deadline=to_ms_since_boot(get_absolute_time())+(type==255?8000:3000);if(p->new_pairing){if(type==255){if(!p->stratus||!stratus_iap_attempted)gap_drop_link_key_for_bd_addr(p->addr);}else gap_delete_bonding(type,p->addr);}diagnostic(p,type==255?"Classic connect":"BLE connect",0,0);
 *active=i;
 if(type!=255)gap_set_connection_parameters(32,24,12,24,BLE_PERIPHERAL_LATENCY,600,0,0);
 uint8_t rc=type==255?hid_host_connect(a,HID_PROTOCOL_MODE_REPORT,&p->cid):gap_connect(a,type);
 if(rc){diagnostic(p,"Connect request failed",rc,0);clear(p);}
}
static bool new_ble_in_progress(void){
 for(int i=0;i<SLOTS;i++)if(peers[i].used&&peers[i].type!=255&&peers[i].new_pairing&&!peers[i].ready)return true;
 return false;
}
static candidate_t *candidate_for(const uint8_t *addr,uint8_t type){
 for(int i=0;i<CANDIDATES;i++)if(candidates[i].used&&candidates[i].type==type&&!memcmp(candidates[i].addr,addr,6))return &candidates[i];
 return NULL;
}
static void remember_candidate(bd_addr_t addr,uint8_t type,int8_t rssi,const uint8_t *adv,uint8_t len,bool connectable){
 candidate_t *c=candidate_for(addr,type);
 if(!c){
  if(!connectable)return;
  for(int i=0;i<CANDIDATES;i++)if(!candidates[i].used){c=&candidates[i];break;}
  if(!c){uint32_t now=to_ms_since_boot(get_absolute_time());for(int i=0;i<CANDIDATES;i++)if(now-candidates[i].seen>5000){c=&candidates[i];memset(c,0,sizeof(*c));break;}}
  if(!c)return;
  c->used=true;c->type=type;c->first_seen=to_ms_since_boot(get_absolute_time());memcpy(c->addr,addr,6);
 }
 c->rssi=rssi;c->seen=to_ms_since_boot(get_absolute_time());
 ad_context_t it;
 for(ad_iterator_init(&it,len,adv);ad_iterator_has_more(&it);ad_iterator_next(&it)){
  uint8_t t=ad_iterator_get_data_type(&it);
  if(t!=BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME&&t!=BLUETOOTH_DATA_TYPE_SHORTENED_LOCAL_NAME)continue;
  unsigned n=ad_iterator_get_data_len(&it);if(n>NAME_BYTES)n=NAME_BYTES;
  memset(c->name,0,sizeof(c->name));memcpy(c->name,ad_iterator_get_data(&it),n);
 }
}
static void probe_candidate(uint32_t now){
 if(!pairing||inquiry||classic_pending>=0||pending>=0||new_ble_in_progress())return;
 candidate_t *best=NULL;
 for(int i=0;i<CANDIDATES;i++){
  candidate_t *c=&candidates[i];
  if(!c->used||c->type==255||c->tried||now-c->seen>5000||known(c->addr,c->type)||bond_index(c->addr,c->type)>=0)continue;
  if(now-pairing_started<8000)continue;
  if(!best||c->rssi>best->rssi)best=c;
 }
 if(!best||slot()<0)return;
 connect_peer(best->addr,best->type);
 peer_t *p=by_address(best->addr,best->type);
 if(p){
  best->tried=true;best->attempted_at=now;p->probe_hid=true;
  if(best->name[0])set_name(p,(uint8_t*)best->name,strlen(best->name));
  diagnostic(p,"Probe candidate",0,0);
 }
}
static void reconnect(uint32_t now){
 if(!working)return;
 if(stratus_probe.active){service_stratus_probe(now);return;}
 if(stratus_probe.rfcomm_opened&&stratus_probe.listener){
  iap2_link_tick(&stratus_iap,now);stratus_iap_send();
  if(stratus_link_failed){
   stratus_link_failed=false;
   stratus_iap_hid_clear();
   if(stratus_probe.acl_handle!=HCI_CON_HANDLE_INVALID)gap_disconnect(stratus_probe.acl_handle);
   else rfcomm_disconnect(stratus_probe.rfcomm_cid);
  }
 }
 if(resolving_advertisement&&(int32_t)(now-resolving_deadline)>=0)resolving_advertisement=false;
 search();
 if(pairing){probe_candidate(now);return;}
 static unsigned cursor;
 for(unsigned j=0;j<SLOTS;j++){
  unsigned i=(cursor+j)%SLOTS;
  if(!bonds[i].valid||known(bonds[i].addr,bonds[i].type)||(int32_t)(now-next_attempt[i])<0)continue;
  bool classic=bonds[i].type==255;
  if(classic_pending>=0||pending>=0||slot()<0||(!classic&&(inquiry||resolving_advertisement||(pairing&&new_ble_in_progress()))))continue;
  next_attempt[i]=now+(classic?CLASSIC_RETRY_MS:BLE_RETRY_MS);
  if(classic&&stratus_name(bond_names[i])){
   if(!stratus_probe.listener)start_stratus_probe(bonds[i].addr,true);
  }else connect_peer(bonds[i].addr,bonds[i].type);
  cursor=(i+1)%SLOTS;
  return;
 }
}
static void check_attempts(uint32_t now){
 for(int i=0;i<SLOTS;i++){
  peer_t *p=&peers[i];
  if(!p->used||p->ready||p->cancelling||(int32_t)(now-p->connect_deadline)<0)continue;
  if(p->type==255){
   // Classic paging is bounded by the controller's page timeout. If the ACL
   // is already up, cancel a stalled HID/SDP negotiation via ACL disconnect.
   hci_connection_t *c=hci_connection_for_bd_addr_and_type(p->addr,BD_ADDR_TYPE_ACL);
   if(c&&c->con_handle!=HCI_CON_HANDLE_INVALID){p->cancelling=true;p->handle=c->con_handle;gap_disconnect(c->con_handle);}else if(classic_pending==i){classic_pending=-1;diagnostic(p,"Classic attempt delayed",0,0);}
   continue;
  }
  p->cancelling=true;diagnostic(p,"BLE attempt timeout",0,0);
  if(p->handle==HCI_CON_HANDLE_INVALID){if(pending==i)gap_connect_cancel();else clear(p);}
  else gap_disconnect(p->handle);
 }
}
static void input(peer_t *p,uint8_t service,uint8_t report_id,const uint8_t *desc,uint16_t len,const uint8_t *data,uint16_t size){
 if(!p||!p->ready||p->removing||!desc||!len||!size)return;
 hid_input_event_t event;
 hid_input_decode(desc,len,data,size,&event);
 if(event.key||event.mouse||event.movement)p->battery_last_input=to_ms_since_boot(get_absolute_time());
 if(p->magic_model!=MAGIC_MOUSE_NONE&&!event.key&&(event.mouse||event.movement)){service=0;report_id=0;}
 input_state_update((unsigned)(p-peers),service,report_id,event.key&&!event.rollover?event.keys:NULL,
                    event.mouse?&event.buttons:NULL,event.dx,event.dy,event.wheel,event.pan);
 if(!p->input_seen&&(event.key||event.mouse||event.movement)){p->input_seen=true;diagnostic(p,event.key?"Keyboard input decoded":"Mouse input decoded",0,0);}
}
static bool has_key(bd_addr_t a){link_key_t key;link_key_type_t type=0;return gap_get_link_key_for_bd_addr(a,key,&type);}
static bool battery_is_apple(const peer_t *p){
 return p->apple_device||p->magic_model!=MAGIC_MOUSE_NONE||
        name_contains(p->name,"magic keyboard")||name_contains(p->name,"apple wireless keyboard")||
        name_contains(p->name,"magic mouse")||name_contains(p->name,"magic trackpad");
}
static void battery_update(peer_t *p,uint8_t percent){
 if(percent>100)return;
 if(!p->battery_valid||p->battery_level!=percent)diagnostic(p,"Battery level",percent,0);
 p->battery_level=percent;p->battery_valid=true;
 p->battery_due=to_ms_since_boot(get_absolute_time())+BATTERY_INTERVAL_MS;
}
static void battery_hid_input(peer_t *p,const uint8_t *desc,uint16_t len,hid_report_type_t type,const uint8_t *data,uint16_t size){
 if(!p||!p->ready||p->removing)return;
 uint8_t percent;
 bool apple=battery_is_apple(p);
 if(!apple&&p->type==255&&size==2&&data[0]==0x47&&(p->device_kinds&HID_KIND_KEYBOARD)){
  battery_report_t report;
  apple=battery_legacy_keyboard_report(desc,len,false,&report);
 }
 if(battery_decode_report(desc,len,apple,type,data,size,&percent))battery_update(p,percent);
}
static void battery_gatt_event(uint8_t type,uint16_t channel,uint8_t *e,uint16_t size){
 (void)channel;(void)size;
 if(type!=HCI_EVENT_PACKET)return;
 if(e[0]==GATT_EVENT_CHARACTERISTIC_VALUE_QUERY_RESULT){
  peer_t *p=by_handle(gatt_event_characteristic_value_query_result_get_handle(e));
  if(p&&p->battery_pending&&p->type!=255&&gatt_event_characteristic_value_query_result_get_value_length(e)==1)
   battery_update(p,gatt_event_characteristic_value_query_result_get_value(e)[0]);
 }else if(e[0]==GATT_EVENT_QUERY_COMPLETE){
  peer_t *p=by_handle(gatt_event_query_complete_get_handle(e));
  if(p&&p->type!=255&&p->battery_pending){
   p->battery_pending=false;
   uint8_t status=gatt_event_query_complete_get_att_status(e);
   if(status){diagnostic(p,"Battery BAS unavailable",status,0);p->battery_due=to_ms_since_boot(get_absolute_time())+BATTERY_RETRY_MS;}
  }
 }
}
static void refresh_batteries(void){
 uint32_t now=to_ms_since_boot(get_absolute_time());
 for(int i=0;i<SLOTS;i++)if(peers[i].ready&&!peers[i].battery_pending){
  peers[i].battery_due=now;peers[i].battery_manual=true;
 }
}
static void service_batteries(uint32_t now){
 for(int i=0;i<SLOTS;i++){
  peer_t *p=&peers[i];
  if(!p->ready||p->removing||p->cancelling||p->iap2_hid)continue;
  if(p->battery_pending){
   if((int32_t)(now-p->battery_query_deadline)>=0){
    p->battery_pending=false;
    if(p->type==255){
     p->battery_poll_stopped=true;
     int saved=bond_index(p->addr,p->type);
     if(saved>=0)battery_poll_blocked[saved]=true;
    }else p->battery_due=now+BATTERY_RETRY_MS;
    event_log(p,"Battery query timeout",0,0);
   }
   continue;
  }
  if((int32_t)(now-p->battery_due)<0||p->battery_poll_stopped)continue;
  if(pairing||inquiry)continue;
  // After the initial read, avoid waking an idle peripheral just for battery data.
  if((p->battery_attempted||p->battery_valid)&&!p->battery_manual&&
     (!p->battery_last_input||now-p->battery_last_input>BATTERY_ACTIVE_MS))continue;
  if(p->type!=255){
   if(!gatt_client_is_ready(p->handle))continue;
   if(gatt_client_read_value_of_characteristics_by_uuid16(battery_gatt_event,p->handle,1,0xffff,0x2a19))continue;
   diagnostic(p,"Battery BAS query",0,0);
  }else{
   if(device_id_cid==p->cid)continue;
   const uint8_t *desc=hid_descriptor_storage_get_descriptor_data(p->cid);
   uint16_t len=hid_descriptor_storage_get_descriptor_len(p->cid);
   battery_report_t report;
   bool apple=battery_is_apple(p);
   p->battery_legacy_keyboard=(p->device_kinds&HID_KIND_KEYBOARD)&&
       battery_legacy_keyboard_report(desc,len,apple,&report);
   if(p->battery_legacy_keyboard){
    if(p->battery_try_input)report.type=HID_REPORT_TYPE_INPUT;
   }else if(!battery_find_report(desc,len,apple,&report)){
    p->battery_due=now+BATTERY_INTERVAL_MS;continue;
   }
   int saved=bond_index(p->addr,p->type);
   // Avoid repeating a control request if it caused a timeout or disconnect.
   if(saved>=0&&battery_poll_blocked[saved])continue;
   if(p->magic_enable_pending)continue;
   if(hid_host_send_get_report(p->cid,report.type,report.id))continue;
   p->battery_query=report;
   diagnostic(p,"Battery HID query",report.type,report.id);
  }
  p->battery_pending=true;p->battery_attempted=true;p->battery_manual=false;
  p->battery_query_deadline=now+5000;p->battery_due=now+BATTERY_INTERVAL_MS;
  return;
 }
}
static void classic_event(uint8_t type,uint16_t channel,uint8_t *e,uint16_t size){
 (void)channel;(void)size;if(type!=HCI_EVENT_PACKET||e[0]!=HCI_EVENT_HID_META)return;
 uint8_t sub=hci_event_hid_meta_get_subevent_code(e);
 if(sub==HID_SUBEVENT_INCOMING_CONNECTION){bd_addr_t a;hid_subevent_incoming_connection_get_address(e,a);uint16_t cid=hid_subevent_incoming_connection_get_hid_cid(e);int i=slot();
  if(stratus_legacy_security&&!stratus_target(a)&&gap_encryption_key_size(hid_subevent_incoming_connection_get_handle(e))<16){
   hid_host_decline_connection(cid);return;
  }
  if(stratus_target(a)&&stratus_probe.active&&!stratus_authenticated){hid_host_decline_connection(cid);return;}
  if(i>=0&&!known(a,255)&&(pairing||bond_index(a,255)>=0||has_key(a))){peers[i].used=true;peers[i].type=255;peers[i].cid=cid;peers[i].handle=hid_subevent_incoming_connection_get_handle(e);peers[i].new_pairing=pairing&&bond_index(a,255)<0;peers[i].stratus=stratus_target(a);peers[i].connect_deadline=to_ms_since_boot(get_absolute_time())+8000;memcpy(peers[i].addr,a,6);diagnostic(&peers[i],"Classic inbound HID",0,0);uint8_t rc=hid_host_accept_connection(cid,HID_PROTOCOL_MODE_REPORT);if(rc){diagnostic(&peers[i],"Classic accept failed",rc,0);clear(&peers[i]);}}else hid_host_decline_connection(cid);return;}
 if(sub==HID_SUBEVENT_CONNECTION_OPENED){peer_t *p=by_cid(hid_subevent_connection_opened_get_hid_cid(e),true);uint8_t status=hid_subevent_connection_opened_get_status(e);if(status){if(p&&p->new_pairing)event_log(p,"Classic link failed",status,0);else diagnostic(p,"Classic link failed",status,0);int saved=p?bond_index(p->addr,p->type):-1;clear(p);if(saved>=0&&status==ERROR_CODE_ACL_CONNECTION_ALREADY_EXISTS)next_attempt[saved]=to_ms_since_boot(get_absolute_time())+2000;}else if(p){p->handle=hid_subevent_connection_opened_get_con_handle(e);diagnostic(p,"Classic HID opened",0,0);if(p->cancelling)gap_disconnect(p->handle);}return;}
 if(sub==HID_SUBEVENT_DESCRIPTOR_AVAILABLE){peer_t *p=by_cid(hid_subevent_descriptor_available_get_hid_cid(e),true);if(p){if(p->cancelling||p->removing||hid_subevent_descriptor_available_get_status(e)){hid_host_disconnect(p->cid);}else{p->ready=true;diagnostic(p,"Classic HID ready",0,0);
 p->device_kinds=hid_input_device_kinds(hid_descriptor_storage_get_descriptor_data(p->cid),hid_descriptor_storage_get_descriptor_len(p->cid));
 if(p->stratus){
  if(!p->name[0])set_name(p,(const uint8_t *)"SteelSeries Stratus",19);
  if(stratus_authenticated){stratus_probe.active=false;stratus_hid_due=0;}
  const uint8_t *desc=hid_descriptor_storage_get_descriptor_data(p->cid);
  uint16_t len=hid_descriptor_storage_get_descriptor_len(p->cid);
  diagnostic(p,"Stratus HID descriptor",len>>8,len);
  if(desc&&len)stratus_dump("HID",desc,len,512);
 }
 pairing_success(p);if(classic_pending>=0&&p==&peers[classic_pending])classic_pending=-1;}}return;}
 if(sub==HID_SUBEVENT_CONNECTION_CLOSED){clear(by_cid(hid_subevent_connection_closed_get_hid_cid(e),true));return;}
 if(sub==HID_SUBEVENT_GET_REPORT_RESPONSE){
  peer_t *p=by_cid(hid_subevent_get_report_response_get_hid_cid(e),true);
  if(p&&p->battery_pending){
   p->battery_pending=false;
   uint8_t status=hid_subevent_get_report_response_get_handshake_status(e);
   uint16_t len=hid_subevent_get_report_response_get_report_len(e);
   const uint8_t *report=hid_subevent_get_report_response_get_report(e);
   uint8_t percent;
   bool decoded=false;
   if(!status&&size>=8&&len<=size-8){
    diagnostic(p,"Battery HID response",len?report[0]:0,len);
    decoded=battery_decode_report(hid_descriptor_storage_get_descriptor_data(p->cid),
        hid_descriptor_storage_get_descriptor_len(p->cid),battery_is_apple(p)||p->battery_legacy_keyboard,
        p->battery_query.type,report,len,&percent);
   }
   if(decoded)battery_update(p,percent);
   else{
    diagnostic(p,"Battery query failed",status,len);
    if(p->battery_legacy_keyboard&&!p->battery_try_input){
     // Try the descriptor's input report once if Feature GET_REPORT is rejected.
     p->battery_try_input=true;p->battery_manual=true;
     p->battery_due=to_ms_since_boot(get_absolute_time())+1000;
    }else p->battery_due=to_ms_since_boot(get_absolute_time())+BATTERY_RETRY_MS;
   }
  }
  return;
 }
 if(sub==HID_SUBEVENT_SET_REPORT_RESPONSE){peer_t *p=by_cid(hid_subevent_set_report_response_get_hid_cid(e),true);if(p&&p->magic_enable_pending){uint8_t status=hid_subevent_set_report_response_get_handshake_status(e);p->magic_enable_pending=false;diagnostic(p,"Magic enable response",status,0);if(!status||p->magic_touch_seen)p->magic_enable_attempts=2;else p->magic_enable_at=to_ms_since_boot(get_absolute_time())+500;}return;}
 if(sub==HID_SUBEVENT_REPORT){uint16_t cid=hid_subevent_report_get_hid_cid(e);const uint8_t *r=hid_subevent_report_get_report(e);uint16_t n=hid_subevent_report_get_report_len(e);if(n>1&&r[0]==0xa1){peer_t *p=by_cid(cid,true);if(p&&!p->report_seen){p->report_seen=true;diagnostic(p,"Classic input report",r[1],n-1);}const uint8_t *desc=hid_descriptor_storage_get_descriptor_data(cid);uint16_t len=hid_descriptor_storage_get_descriptor_len(cid);battery_hid_input(p,desc,len,HID_REPORT_TYPE_INPUT,r+1,n-1);if(magic_input(p,r+1,n-1))return;if(p&&p->stratus){
 if(BT2USB_VERBOSE_LOGS&&stratus_hid_log_count<12){
  stratus_hid_log_count++;diagnostic(p,"Stratus HID report",r[1],n-1);stratus_dump("PAD",r+1,n-1,64);
 }
 if(p->ready&&desc&&len)usb_gamepad_input(desc,len,r+1,n-1);
 return;
}if(desc&&len)input(p,0,btstack_hid_report_id_declared(desc,len)?r[1]:0,desc,len,r+1,n-1);}}
}
static void ble_event(uint8_t type,uint16_t channel,uint8_t *e,uint16_t size){
 (void)channel;(void)size;if((type!=HCI_EVENT_PACKET&&type!=HCI_EVENT_GATTSERVICE_META)||size<3||e[0]!=HCI_EVENT_GATTSERVICE_META)return;
 switch(hci_event_gattservice_meta_get_subevent_code(e)){
 case GATTSERVICE_SUBEVENT_HID_SERVICE_CONNECTED:{peer_t *p=by_cid(gattservice_subevent_hid_service_connected_get_hids_cid(e),false);if(p){uint8_t status=gattservice_subevent_hid_service_connected_get_status(e);diagnostic(p,status?"HOGP setup failed":"HOGP ready",status,0);p->ready=!p->cancelling&&!p->removing&&status==0;if(!p->ready){p->cancelling=true;gap_disconnect(p->handle);}else{
   uint8_t instances=gattservice_subevent_hid_service_connected_get_num_instances(e);
   for(uint8_t idx=0;idx<instances;idx++)
    p->device_kinds|=hid_input_device_kinds(hids_host_descriptor_storage_get_descriptor_data(p->cid,idx),hids_host_descriptor_storage_get_descriptor_len(p->cid,idx));
   pairing_success(p);
  }}break;}
 case GATTSERVICE_SUBEVENT_HID_REPORT:{
  if(size<9)break;
  uint16_t cid=gattservice_subevent_hid_report_get_hids_cid(e);
  peer_t *p=by_cid(cid,false);
  if(!p||!p->ready)break;
  uint8_t idx=gattservice_subevent_hid_report_get_service_index(e);
  const uint8_t *desc=hids_host_descriptor_storage_get_descriptor_data(cid,idx);
  uint16_t desc_len=hids_host_descriptor_storage_get_descriptor_len(cid,idx);
  const uint8_t *report=gattservice_subevent_hid_report_get_report(e);
  uint16_t len=gattservice_subevent_hid_report_get_report_len(e);
  if(len>size-9||!len||!desc||!desc_len)break;
  if(!p->report_seen){p->report_seen=true;diagnostic(p,"BLE input report",gattservice_subevent_hid_report_get_report_id(e),len);}
  // HIDS host always inserts a report ID byte, even for maps without Report ID.
  // The generic parser expects that byte only when the report map declares IDs.
  uint8_t report_id=gattservice_subevent_hid_report_get_report_id(e);if(!btstack_hid_report_id_declared(desc,desc_len)){report++;len--;report_id=0;}
  battery_hid_input(p,desc,desc_len,HID_REPORT_TYPE_INPUT,report,len);
  input(p,idx,report_id,desc,desc_len,report,len);
  break;}
 }
}
static void start_hogp(peer_t *p){
 if(!p||p->cid||p->cancelling||p->removing)return;
 uint8_t rc=hids_host_connect(p->handle,ble_event,HID_PROTOCOL_MODE_REPORT,&p->cid);
 diagnostic(p,"HOGP discovery",rc,0);
 if(rc){p->cancelling=true;gap_disconnect(p->handle);}
}
static void security(uint8_t type,uint16_t channel,uint8_t *e,uint16_t size){
 (void)channel;(void)size;if(type!=HCI_EVENT_PACKET)return;uint16_t handle=little_endian_read_16(e,2);
 switch(e[0]){
 case SM_EVENT_IDENTITY_CREATED:
 case SM_EVENT_IDENTITY_RESOLVING_SUCCEEDED:{
  peer_t *p=by_handle(handle);
  if(!p&&e[0]==SM_EVENT_IDENTITY_RESOLVING_SUCCEEDED){
   resolving_advertisement=false;
   bd_addr_t identity,advertised;
   sm_event_identity_resolving_succeeded_get_identity_address(e,identity);
   uint8_t it=sm_event_identity_resolving_succeeded_get_identity_addr_type(e);
   sm_event_identity_resolving_succeeded_get_address(e,advertised);
   uint8_t at=sm_event_identity_resolving_succeeded_get_addr_type(e);
   if(!pairing&&bond_index(identity,it)>=0&&!known(identity,it))connect_peer(advertised,at);
   break;
  }
  if(!p||p->removing)break;
  bd_addr_t identity;uint8_t address_type;
  if(e[0]==SM_EVENT_IDENTITY_CREATED){
   sm_event_identity_created_get_identity_address(e,identity);
   address_type=sm_event_identity_created_get_identity_addr_type(e);
  }else{
   sm_event_identity_resolving_succeeded_get_identity_address(e,identity);
   address_type=sm_event_identity_resolving_succeeded_get_identity_addr_type(e);
  }
  int old=bond_index(p->addr,p->type),existing=bond_index(identity,address_type);
  if(old>=0&&existing<0){
   memcpy(bonds[old].addr,identity,6);bonds[old].type=address_type;save_bonds();
  }
  memcpy(p->addr,identity,6);p->type=address_type;if(existing>=0)p->new_pairing=false;
  break;
 }
 case SM_EVENT_IDENTITY_RESOLVING_FAILED:if(!by_handle(handle))resolving_advertisement=false;break;
 case SM_EVENT_SECURITY_REQUEST:{peer_t *p=by_handle(handle);diagnostic(p,"SM security request",sm_event_security_request_get_auth_req(e),0);break;}
 case SM_EVENT_JUST_WORKS_REQUEST:{peer_t *p=by_handle(handle);diagnostic(p,"SM Just Works",0,0);if(p&&(p->cancelling||p->probe_hid))sm_bonding_decline(handle);else sm_just_works_confirm(handle);break;}
 case SM_EVENT_PASSKEY_DISPLAY_NUMBER:{
  peer_t *p=by_handle(handle);diagnostic(p,"SM passkey display",0,0);
  if(p&&!p->cancelling&&!p->probe_hid){
   passkey=sm_event_passkey_display_number_get_passkey(e);
   ble_pin_handle=handle;
   p->connect_deadline=to_ms_since_boot(get_absolute_time())+60000;
   if(pairing)deadline=p->connect_deadline;
  }
  break;}
 case SM_EVENT_PASSKEY_DISPLAY_CANCEL:clear_ble_pin(handle);break;
 case SM_EVENT_NUMERIC_COMPARISON_REQUEST:{peer_t *p=by_handle(handle);diagnostic(p,"SM numeric compare",0,0);if(p&&(p->cancelling||p->probe_hid))sm_bonding_decline(handle);else sm_numeric_comparison_confirm(handle);break;}
 case SM_EVENT_PAIRING_COMPLETE:case SM_EVENT_REENCRYPTION_COMPLETE:{
 clear_ble_pin(handle);
 peer_t *p=by_handle(handle);if(!p||p->cancelling||p->removing||p->probe_hid)break;
 uint8_t status=e[0]==SM_EVENT_PAIRING_COMPLETE?sm_event_pairing_complete_get_status(e):sm_event_reencryption_complete_get_status(e);
 uint8_t reason=e[0]==SM_EVENT_PAIRING_COMPLETE?sm_event_pairing_complete_get_reason(e):0;
 if(status&&p->new_pairing)event_log(p,"BLE pairing failed",status,reason);else diagnostic(p,e[0]==SM_EVENT_PAIRING_COMPLETE?"SM pairing complete":"SM reencryption",status,reason);if(p->cid)break;
 if(status){p->cancelling=true;gap_disconnect(handle);break;}
 start_hogp(p);break;}
 }
}
static void name_event(uint8_t type,uint16_t channel,uint8_t *e,uint16_t size){
 (void)channel;(void)size;
 if(type!=HCI_EVENT_PACKET)return;
 if(e[0]==GATT_EVENT_CHARACTERISTIC_VALUE_QUERY_RESULT){
  peer_t *p=by_handle(gatt_event_characteristic_value_query_result_get_handle(e));
  set_name(p,gatt_event_characteristic_value_query_result_get_value(e),gatt_event_characteristic_value_query_result_get_value_length(e));
 }
}
static void request_names(void){
 for(int i=0;i<SLOTS;i++){
  peer_t *p=&peers[i];
  if(!p->ready||p->removing||p->name[0]||p->name_requested)continue;
  uint8_t rc=p->type==255?gap_remote_name_request(p->addr,1,0):gatt_client_read_value_of_characteristics_by_uuid16(name_event,p->handle,1,0xffff,0x2a00);
  if(!rc)p->name_requested=true;
 }
}
static void advertising_name(peer_t *p,const uint8_t *data,uint8_t len){
 ad_context_t it;
 for(ad_iterator_init(&it,len,data);ad_iterator_has_more(&it);ad_iterator_next(&it)){
  uint8_t type=ad_iterator_get_data_type(&it);
  if(type==BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME||type==BLUETOOTH_DATA_TYPE_SHORTENED_LOCAL_NAME)
   set_name(p,ad_iterator_get_data(&it),ad_iterator_get_data_len(&it));
 }
}
static bool hid_advertisement(const uint8_t *adv,uint8_t len){
 if(ad_data_contains_uuid16(len,adv,0x1812))return true;
 ad_context_t it;
 for(ad_iterator_init(&it,len,adv);ad_iterator_has_more(&it);ad_iterator_next(&it)){
  if(ad_iterator_get_data_type(&it)==BLUETOOTH_DATA_TYPE_APPEARANCE&&ad_iterator_get_data_len(&it)>=2){
   uint16_t appearance=little_endian_read_16(ad_iterator_get_data(&it),0);
   if((appearance&0xffc0)==0x03c0)return true;
  }
 }
 return false;
}
static void hid_probe_event(uint8_t type,uint16_t channel,uint8_t *e,uint16_t size){
 (void)channel;(void)size;if(type!=HCI_EVENT_PACKET)return;
 if(e[0]==GATT_EVENT_SERVICE_QUERY_RESULT){
  peer_t *p=by_handle(gatt_event_service_query_result_get_handle(e));
  if(p&&p->probe_hid)p->found_hid=true;
 }else if(e[0]==GATT_EVENT_QUERY_COMPLETE){
  peer_t *p=by_handle(gatt_event_query_complete_get_handle(e));
  if(!p||!p->probe_hid||p->cancelling)return;
  p->probe_hid=false;diagnostic(p,p->found_hid?"GATT HID found":"GATT HID absent",gatt_event_query_complete_get_att_status(e),0);
  if(p->found_hid&&gatt_event_query_complete_get_att_status(e)==0){
   p->connect_deadline=to_ms_since_boot(get_absolute_time())+60000;
   sm_request_pairing(p->handle);
  }else{p->cancelling=true;gap_disconnect(p->handle);}
 }
}
static void hci_event(uint8_t type,uint16_t channel,uint8_t *e,uint16_t size){
 (void)channel;(void)size;if(type!=HCI_EVENT_PACKET)return;bd_addr_t a;
 switch(e[0]){
 case BTSTACK_EVENT_STATE:working=btstack_event_state_get_state(e)==HCI_STATE_WORKING;if(working){uint32_t now=to_ms_since_boot(get_absolute_time());btstack_tlv_get_instance(&tlv,&tlv_context);load_bonds();for(int i=0;i<SLOTS;i++)next_attempt[i]=now+(bonds[i].type==255?1200:2000);gap_connectable_control(1);gap_set_page_scan_activity(0x0100,0x0024);gap_set_page_scan_type(PAGE_SCAN_MODE_INTERLACED);}break;
 case GAP_EVENT_ADVERTISING_REPORT:{
  gap_event_advertising_report_get_address(e,a);
  uint8_t at=gap_event_advertising_report_get_address_type(e);if(at==BD_ADDR_TYPE_LE_PUBLIC_IDENTITY||at==BD_ADDR_TYPE_LE_RANDOM_IDENTITY)at-=2;
  const uint8_t *adv=gap_event_advertising_report_get_data(e);
  uint8_t len=gap_event_advertising_report_get_data_length(e);
  uint8_t adv_type=gap_event_advertising_report_get_advertising_event_type(e);if(pairing)remember_candidate(a,at,gap_event_advertising_report_get_rssi(e),adv,len,adv_type==0||adv_type==1);
  candidate_t *candidate=candidate_for(a,at);
  uint32_t now=to_ms_since_boot(get_absolute_time());
  bool hid=hid_advertisement(adv,len);
  if(candidate&&hid)candidate->hid_advertised=true;
  if(candidate&&candidate->hid_advertised)hid=true;
  bool retry_now=!candidate||!candidate->tried||now-candidate->attempted_at>=5000;
  int saved=bond_index(a,at);
  if((!pairing&&saved>=0)||(pairing&&saved<0&&retry_now&&!new_ble_in_progress()&&hid)){
   connect_peer(a,at);peer_t *p=by_address(a,at);
   advertising_name(p,adv,len);
   if(candidate&&p){
    if(candidate->name[0])set_name(p,(const uint8_t*)candidate->name,strlen(candidate->name));
    candidate->tried=true;candidate->attempted_at=now;
   }
  }else if(!pairing&&pending<0&&missing_ble()&&at==BD_ADDR_TYPE_LE_RANDOM&&(a[0]&0xc0)==0x40&&!resolving_advertisement){
   resolving_advertisement=sm_address_resolution_lookup(at,a)==0;resolving_deadline=to_ms_since_boot(get_absolute_time())+500;
  }
  break;}
 case GAP_EVENT_INQUIRY_RESULT:{
  if(!pairing)break;
  gap_event_inquiry_result_get_bd_addr(e,a);
  uint32_t cod=gap_event_inquiry_result_get_class_of_device(e);
  char name[NAME_BYTES+1]={0};
  if(gap_event_inquiry_result_get_name_available(e)){
   unsigned n=gap_event_inquiry_result_get_name_len(e);if(n>NAME_BYTES)n=NAME_BYTES;
   memcpy(name,gap_event_inquiry_result_get_name(e),n);
  }
  // Reuse the candidate cache only to deduplicate Classic discovery logs.
  candidate_t *seen=candidate_for(a,255);
  if(!seen){
   for(int i=0;i<CANDIDATES;i++)if(!candidates[i].used){seen=&candidates[i];break;}
   if(seen){seen->used=true;seen->type=255;memcpy(seen->addr,a,6);}
   if(BT2USB_VERBOSE_LOGS){peer_t info={0};memcpy(info.addr,a,6);char stage[28];snprintf(stage,sizeof(stage),"Found %.20s",name[0]?name:"Classic device");diagnostic(&info,stage,(uint8_t)(cod>>8),(uint8_t)cod);}
  }
  if(seen){seen->seen=to_ms_since_boot(get_absolute_time());if(name[0])memcpy(seen->name,name,sizeof(name));}
  if(bond_index(a,255)>=0)break;
  // Stratus may omit its name in EIR. The joystick/gamepad class is enough
  // to trigger a read-only SDP probe when no name is available.
  bool named_stratus=stratus_name(name)||stratus_target(a);
  bool unnamed_pad=!name[0]&&(cod&0x1f00)==0x0500&&((cod&0x3c)==0x08||(cod&0x3c)==0x04);
  if(named_stratus&&!stratus_probe.active){
   stratus_probe.identified=true;memcpy(stratus_probe.addr,a,6);
   if(!stratus_iap_attempted&&!stratus_probe.listener&&pending<0&&classic_pending<0){
    if(seen)seen->tried=true;
    start_stratus_probe(a,true);break;
   }
  }else if(unnamed_pad){
   if(seen&&!seen->tried&&!stratus_probe.active&&!stratus_probe.listener&&pending<0&&classic_pending<0){
    seen->tried=true;start_stratus_probe(a,false);
   }
   break;
  }
  if(stratus_probe.active)break;
  bool has_id=gap_event_inquiry_result_get_device_id_available(e);
  uint16_t vendor=has_id?gap_event_inquiry_result_get_device_id_vendor_id(e):0;
  uint16_t product=has_id?gap_event_inquiry_result_get_device_id_product_id(e):0;
  bool apple_keyboard=magic_keyboard_from_ids(vendor,product);
  magic_mouse_model_t apple_pointer=magic_mouse_model_from_ids(vendor,product);
  if((cod&0x1f00)!=0x0500&&!named_stratus&&!apple_keyboard&&apple_pointer==MAGIC_MOUSE_NONE)break;
  if(classic_attempted&&!memcmp(a,last_classic_attempt,6)&&to_ms_since_boot(get_absolute_time())-last_classic_attempt_at<5000)break;
  connect_peer(a,255);
  peer_t *p=by_address(a,255);
  if(p){p->classic_keyboard=(cod&0x40)!=0||apple_keyboard||name_contains(name,"magic keyboard");
   p->apple_device=has_id&&(vendor==0x05ac||vendor==0x004c);}
  if(name[0])set_name(p,(const uint8_t*)name,strlen(name));
  if(apple_keyboard&&p)diagnostic(p,"Magic Keyboard detected",0,0);
  identify_magic_mouse(p,apple_pointer);
  break;}
 case GAP_EVENT_INQUIRY_COMPLETE:
  inquiry=false;inquiry_stopping=false;
  if(pairing)diagnostic(NULL,"Classic inquiry complete",0,0);
  break;
 case HCI_EVENT_REMOTE_NAME_REQUEST_COMPLETE:
  if(!hci_event_remote_name_request_complete_get_status(e)){
   hci_event_remote_name_request_complete_get_bd_addr(e,a);
   const char *name=hci_event_remote_name_request_complete_get_remote_name(e);
   set_name(by_address(a,255),(const uint8_t*)name,strnlen(name,NAME_BYTES));
  }break;
 case HCI_EVENT_CONNECTION_REQUEST:{
  hci_event_connection_request_get_bd_addr(e,a);
  int saved=bond_index(a,255);
  if(saved>=0&&stratus_name(bond_names[saved])&&!stratus_legacy_security){
   stratus_probe.identified=true;memcpy(stratus_probe.addr,a,6);
   stratus_probe.acl_handle=HCI_CON_HANDLE_INVALID;stratus_probe.trace_packets=0;stratus_hid_log_count=0;
   stratus_legacy_security=true;gap_set_required_encryption_key_size(7);
  }
  if(saved>=0){
   next_attempt[saved]=to_ms_since_boot(get_absolute_time())+CLASSIC_LISTEN_MS;
   peer_t info={0};memcpy(info.addr,a,6);diagnostic(&info,"Classic inbound ACL",0,0);
  }
  break;}
 case HCI_EVENT_CONNECTION_COMPLETE:{
  hci_event_connection_complete_get_bd_addr(e,a);
  int saved=bond_index(a,255);
  peer_t *p=by_address(a,255);
  uint8_t status=hci_event_connection_complete_get_status(e);
  if(stratus_target(a)){
   stratus_log("Stratus ACL",status,0);
   if(status)stratus_restore_security();
   if(!status){stratus_probe.acl_handle=hci_event_connection_complete_get_connection_handle(e);stratus_probe.security_requested=false;stratus_probe.security_due=to_ms_since_boot(get_absolute_time())+800;
    if(stratus_probe.active&&stratus_probe.phase>=3&&!stratus_probe.rfcomm_cid)stratus_probe.rfcomm_retry_at=to_ms_since_boot(get_absolute_time())+2500;
   }
  }
  if(p){
   diagnostic(p,"Classic ACL",status,0);
   if(!status)p->handle=hci_event_connection_complete_get_connection_handle(e);
  }else if(saved>=0&&!status)next_attempt[saved]=to_ms_since_boot(get_absolute_time())+2000;
  break;}
 case HCI_EVENT_META_GAP:
  if(hci_event_gap_meta_get_subevent_code(e)==GAP_SUBEVENT_LE_CONNECTION_COMPLETE&&pending>=0&&peers[pending].type!=255){peer_t *p=&peers[pending];uint8_t status=gap_subevent_le_connection_complete_get_status(e);diagnostic(p,status?"BLE link failed":"BLE link established",status,0);if(status)clear(p);else{p->handle=gap_subevent_le_connection_complete_get_connection_handle(e);pending=-1;p->connect_deadline=to_ms_since_boot(get_absolute_time())+(p->new_pairing?60000:15000);if(p->cancelling||p->removing)gap_disconnect(p->handle);else if(p->probe_hid){p->connect_deadline=to_ms_since_boot(get_absolute_time())+4000;if(gatt_client_discover_primary_services_by_uuid16(hid_probe_event,p->handle,0x1812))gap_disconnect(p->handle);}else sm_request_pairing(p->handle);}}break;
 case HCI_EVENT_DISCONNECTION_COMPLETE:{uint16_t handle=hci_event_disconnection_complete_get_connection_handle(e);if(stratus_probe.identified&&handle==stratus_probe.acl_handle){stratus_log("Stratus disconnected",0,hci_event_disconnection_complete_get_reason(e));stratus_probe.acl_handle=HCI_CON_HANDLE_INVALID;stratus_probe.security_due=0;
  if(stratus_probe.active&&stratus_probe.phase>=3){
   stratus_probe.rfcomm_cid=0;stratus_probe.rfcomm_opened=false;stratus_probe.rfcomm_recovering=false;
   stratus_probe.outgoing_attempted=false;stratus_iap_send_pending=false;
   stratus_probe.rfcomm_retry_at=to_ms_since_boot(get_absolute_time())+1000;
  }
  if(!stratus_probe.active&&stratus_probe.listener){stratus_probe.rfcomm_cid=0;stratus_stop_listener();}
  stratus_restore_security();usb_gamepad_reset();}peer_t *p=by_handle(handle);if(p){diagnostic(p,"HCI disconnected",hci_event_disconnection_complete_get_status(e),hci_event_disconnection_complete_get_reason(e));clear(p);}break;}
 case GAP_EVENT_PAIRING_STARTED:{
  gap_event_pairing_started_get_bd_addr(e,a);
  peer_t *p=by_address(a,255);
  if(stratus_target(a)){stratus_log("Stratus pairing started",gap_event_pairing_started_get_ssp(e),0);stratus_probe.security_due=0;
   if(stratus_probe.active&&!stratus_probe.rfcomm_opened)stratus_probe.rfcomm_connect_deadline=to_ms_since_boot(get_absolute_time())+15000;
  }
  if(p){diagnostic(p,"Classic pairing started",gap_event_pairing_started_get_ssp(e),0);if(p->new_pairing)p->connect_deadline=to_ms_since_boot(get_absolute_time())+60000;}
  break;}
 case GAP_EVENT_PAIRING_COMPLETE:{
  gap_event_pairing_complete_get_bd_addr(e,a);
  peer_t *p=by_address(a,255);
  if(stratus_target(a)){
   uint8_t status=gap_event_pairing_complete_get_status(e);
   stratus_log("Stratus pairing result",status,0);
   if(!status&&!stratus_probe.security_requested)stratus_probe.security_due=to_ms_since_boot(get_absolute_time())+200;
  }
  if(p){uint8_t status=gap_event_pairing_complete_get_status(e);if(status&&p->new_pairing)event_log(p,"Classic pairing failed",status,0);else diagnostic(p,"Classic pairing complete",status,0);}
  if(classic_pin_display&&!memcmp(a,classic_pin_addr,6)){classic_pin_display=false;passkey=0;}
  break;}
 case HCI_EVENT_IO_CAPABILITY_RESPONSE:{
  hci_event_io_capability_response_get_bd_addr(e,a);
  peer_t *p=by_address(a,255);
  if(stratus_target(a))stratus_log("Stratus remote IO",hci_event_io_capability_response_get_io_capability(e),hci_event_io_capability_response_get_authentication_requirements(e));
  if(p)diagnostic(p,"Classic remote IO",hci_event_io_capability_response_get_io_capability(e),hci_event_io_capability_response_get_authentication_requirements(e));
  break;}
 case GAP_EVENT_SECURITY_LEVEL:
  if(stratus_probe.identified&&gap_event_security_level_get_handle(e)==stratus_probe.acl_handle)
   {stratus_log("Stratus GAP security",gap_event_security_level_get_status(e),gap_event_security_level_get_security_level(e));stratus_log("Stratus encryption bytes",0,gap_encryption_key_size(stratus_probe.acl_handle));}
  break;
 case HCI_EVENT_ENCRYPTION_CHANGE:
  if(stratus_probe.identified&&hci_event_encryption_change_get_connection_handle(e)==stratus_probe.acl_handle)
   stratus_log("Stratus encryption",hci_event_encryption_change_get_status(e),hci_event_encryption_change_get_encryption_enabled(e));
  break;
 case HCI_EVENT_AUTHENTICATION_COMPLETE:{
  peer_t *p=by_handle(hci_event_authentication_complete_get_connection_handle(e));
  if(stratus_probe.identified&&hci_event_authentication_complete_get_connection_handle(e)==stratus_probe.acl_handle){
   uint8_t status=hci_event_authentication_complete_get_status(e);
   stratus_log("Stratus authentication",status,0);
   if(status==0x06&&pairing&&stratus_probe.active&&bond_index(stratus_probe.addr,255)<0){
    gap_drop_link_key_for_bd_addr(stratus_probe.addr);
    stratus_log("Stratus stale key removed",0,0);
    gap_disconnect(stratus_probe.acl_handle);
   }
  }
  if(p&&p->type==255)diagnostic(p,"Classic authentication",hci_event_authentication_complete_get_status(e),0);
  break;}
 case HCI_EVENT_PIN_CODE_REQUEST:{
  hci_event_pin_code_request_get_bd_addr(e,a);
  peer_t *p=by_address(a,255);
  if(!p||p->cancelling||(!pairing&&bond_index(a,255)<0)){gap_pin_code_negative(a);break;}
  if(p->classic_keyboard||name_contains(p->name,"keyboard")){
   char pin[7];
   passkey=100000+get_rand_32()%900000;
   snprintf(pin,sizeof(pin),"%06lu",(unsigned long)passkey);
   memcpy(classic_pin_addr,a,6);classic_pin_display=true;classic_fixed_pin=false;
   p->connect_deadline=deadline=to_ms_since_boot(get_absolute_time())+60000;
   diagnostic(p,"Classic keyboard PIN",0,0);
   gap_pin_code_response(a,pin);
  }else{
   if(pairing){passkey=0;memcpy(classic_pin_addr,a,6);classic_pin_display=true;classic_fixed_pin=true;}
   diagnostic(p,"Classic fixed PIN",0,0);gap_pin_code_response(a,"0000");
  }
  break;}
 case HCI_EVENT_USER_PASSKEY_NOTIFICATION:{
  hci_event_user_passkey_notification_get_bd_addr(e,a);
  peer_t *p=by_address(a,255);
  if(p&&!p->cancelling&&pairing){
   passkey=hci_event_user_passkey_notification_get_numeric_value(e);
   memcpy(classic_pin_addr,a,6);classic_pin_display=true;classic_fixed_pin=false;
   p->connect_deadline=deadline=to_ms_since_boot(get_absolute_time())+60000;
   diagnostic(p,"Classic SSP passkey",0,0);
  }
  break;}
 case HCI_EVENT_USER_CONFIRMATION_REQUEST:hci_event_user_confirmation_request_get_bd_addr(e,a);{peer_t *p=by_address(a,255);if(p&&p->cancelling)gap_ssp_confirmation_negative(a);else{diagnostic(p,"Classic SSP confirm",0,0);gap_ssp_confirmation_response(a);}}break;
 }
}
static void erase_all_pairings(void){
 pairing=false;stop_search();ble_pin_handle=HCI_CON_HANDLE_INVALID;passkey=0;classic_pin_display=false;
 memset(bonds,0,sizeof(bonds));memset(bond_names,0,sizeof(bond_names));memset(magic_modes,0,sizeof(magic_modes));memset(bond_kinds,0,sizeof(bond_kinds));save_bonds();
 gap_delete_all_link_keys();
 for(int i=0;i<le_device_db_max_count();i++){
  int type=BD_ADDR_TYPE_UNKNOWN;bd_addr_t address;
  le_device_db_info(i,&type,address,NULL);
  if(type!=BD_ADDR_TYPE_UNKNOWN)gap_delete_bonding(type,address);
 }
 const char *names[1]={NULL};oled_status(0,0,false,0,false,names,NULL,NULL);
 cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN,0);
 watchdog_reboot(0,0,0);
 while(1)tight_loop_contents();
}
static bool __no_inline_not_in_flash_func(bootsel)(void){
 uint32_t flags=save_and_disable_interrupts();
 hw_write_masked(&ioqspi_hw->io[1].ctrl,GPIO_OVERRIDE_LOW<<IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB,IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS);
 for(volatile int i=0;i<1000;i++){}
 bool pressed=!(sio_hw->gpio_hi_in&SIO_GPIO_HI_IN_QSPI_CSN_BITS);
 hw_write_masked(&ioqspi_hw->io[1].ctrl,GPIO_OVERRIDE_NORMAL<<IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB,IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS);
 restore_interrupts(flags);return pressed;
}
void bridge_command(const uint8_t *data,uint16_t len){
 if(!len)return;
 if(data[0]==4||data[0]==5){
  if(len<(data[0]==5?10:9))return;
  command_slot=data[1];command_type=data[2];memcpy(command_addr,data+3,6);if(data[0]==5)command_magic_mode=data[9];
 }
 command=data[0];command_due=to_ms_since_boot(get_absolute_time())+100;
}
void bridge_status(uint8_t *data){
 static unsigned index;
 unsigned page=index++;unsigned i=(page/4)%SLOTS;
 memset(data,0,64);
 data[0]=2;data[1]=count();data[2]=pairing;data[3]=(pending>=0||classic_pending>=0||stratus_probe.active)|(registered_count()<<1);data[4]=pairing_pin_flags();
 little_endian_store_32(data,5,passkey);
 if((page%4)==1){
  data[9]=0xfe;data[10]=(uint8_t)i;data[11]=0xff;
  if(bonds[i].valid){
   peer_t *p=by_address(bonds[i].addr,bonds[i].type);
   if(p&&p->ready&&p->battery_valid)data[11]=p->battery_level;
   data[12]=bonds[i].type;memcpy(data+13,bonds[i].addr,6);
   data[19]=bond_kinds[i];
  }
  return;
 }
 if((page%4)!=0&&diagnostic_sequence){
  static uint32_t next_unsent=1,replay_cursor=1;
  uint32_t oldest=diagnostic_sequence>=LOG_CAPACITY?diagnostic_sequence-LOG_CAPACITY+1:1;
  if(next_unsent<oldest)next_unsent=oldest;
  uint32_t cursor;
  if(next_unsent<=diagnostic_sequence)cursor=next_unsent++;
  else{
   if(replay_cursor<oldest||replay_cursor>diagnostic_sequence)replay_cursor=oldest;
   cursor=replay_cursor++;
  }
  const diagnostic_t *d=&diagnostics[(cursor-1)%LOG_CAPACITY];
  data[9]=0xff;little_endian_store_32(data,10,d->sequence);memcpy(data+14,d->text,LOG_TEXT_BYTES);
  return;
 }
 data[9]=i;data[10]=bonds[i].valid;
 if(!bonds[i].valid)return;
 peer_t *p=by_address(bonds[i].addr,bonds[i].type);
 data[10]|=(magic_modes[i]&3u)<<1;data[10]|=(magic_modes[i]&4u)<<3;if(p){data[10]|=((uint8_t)p->magic_model&3u)<<3;data[10]|=((uint8_t)p->magic_model&4u)<<4;}data[11]=p?(p->ready?2:1):0;
 data[12]=bonds[i].type;memcpy(data+13,bonds[i].addr,6);
 memcpy(data+19,bond_names[i],NAME_BYTES);
}
static void usb_send(void){
 static bool previous_ptp;
 bool ptp=usb_touchpad_mode();
 if(previous_ptp!=ptp){
  while(trackpad_peek())trackpad_consume();
  trackpad_release(to_ms_since_boot(get_absolute_time()));
  if(trackpad_owner>=0)input_state_clear_device((unsigned)trackpad_owner);
  trackpad_fallback_down=false;
  previous_ptp=ptp;
  diagnostic(NULL,ptp?"USB Precision Touchpad mode":"USB touchpad mouse mode",0,0);
 }
 const uint8_t *touch=trackpad_peek();
 if(touch&&(!ptp||(usb_ready(3)&&usb_touchpad(touch))))trackpad_consume();

 static bool keyboard_sent,mouse_sent;
 uint8_t keys[8];
 if(usb_ready(0)&&input_state_keyboard_peek(keys)&&usb_keyboard(keys)){
  input_state_keyboard_consume();
  if(!keyboard_sent&&(keys[0]||keys[2])){keyboard_sent=true;diagnostic(NULL,"USB keyboard sent",0,0);}
 }
 input_mouse_packet_t mouse;
 if(usb_ready(1)&&input_state_mouse_peek(&mouse)&&usb_mouse(mouse.buttons,mouse.x,mouse.y,mouse.wheel,mouse.pan)){
  input_state_mouse_consume(&mouse);
  if(!mouse_sent){mouse_sent=true;diagnostic(NULL,"USB mouse sent",0,0);}
 }
}
int main(void){
 input_state_init();stdio_init_all();if(!async_context_poll_init_with_defaults(&poll_context))return 1;cyw43_arch_set_async_context(&poll_context.core);if(cyw43_arch_init())return 1;oled_init();usb_init();
#if BT2USB_VERBOSE_LOGS
 hci_dump_init(&stratus_hci_dump);
#endif
 l2cap_init();sdp_init();rfcomm_init();sm_init();sm_set_secure_connections_only_mode(false);gatt_client_init();att_server_init(profile_data,NULL,NULL);sm_set_io_capabilities(IO_CAPABILITY_DISPLAY_ONLY);sm_set_authentication_requirements(SM_AUTHREQ_BONDING|SM_AUTHREQ_SECURE_CONNECTION);
 hids_host_init(ble_desc,sizeof(ble_desc));hid_host_init(classic_desc,sizeof(classic_desc));hid_host_register_packet_handler(classic_event);
 hci_cb.callback=hci_event;hci_add_event_handler(&hci_cb);sm_cb.callback=security;sm_add_event_handler(&sm_cb);
 gap_ssp_set_io_capability(SSP_IO_CAPABILITY_DISPLAY_ONLY);gap_ssp_set_authentication_requirement(SSP_IO_AUTHREQ_MITM_PROTECTION_NOT_REQUIRED_GENERAL_BONDING);
 gap_set_default_link_policy_settings(LM_LINK_POLICY_ENABLE_SNIFF_MODE|LM_LINK_POLICY_ENABLE_ROLE_SWITCH);gap_connectable_control(1);gap_set_page_timeout(3200);gap_set_connection_parameters(32,24,12,24,BLE_PERIPHERAL_LATENCY,600,0,0);gap_set_local_name("BT2USB HID");hci_set_inquiry_mode(INQUIRY_MODE_RSSI_AND_EIR);hci_power_control(HCI_POWER_ON);
 if(watchdog_caused_reboot())event_log(NULL,"Watchdog reboot",0,0);watchdog_enable(5000,true);
 uint32_t tick=0,button_down_at=0;bool prev=false;
 while(1){watchdog_update();usb_task();usb_send();cyw43_arch_poll();usb_task();uint32_t now=to_ms_since_boot(get_absolute_time());
  if(command&&(int32_t)(now-command_due)>=0){uint8_t action=command;command=0;if(action==1)start_pairing();if(action==2)cancel_pairing("Pairing cancelled");if(action==4)remove_bond(command_slot,command_type,command_addr);if(action==5)change_magic_mode(command_slot,command_type,command_addr,command_magic_mode);if(action==6)refresh_batteries();}
  if(pairing&&(int32_t)(now-deadline)>=0)cancel_pairing("Pairing timed out");
  check_attempts(now);
  if((int32_t)(now-retry_at)>=0){retry_at=now+100;service_magic_mouse(now);service_batteries(now);reconnect(now);request_names();}
  if(now>=tick){tick=now+100;bool pressed=bootsel();if(pressed&&!prev)button_down_at=now;if(!pressed&&prev){if(now-button_down_at>=5000&&working)erase_all_pairings();else if(pairing)cancel_pairing("Pairing cancelled");else start_pairing();}prev=pressed;cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN,pairing?(now/250)%2:count()>0);const char *names[SLOTS];uint8_t battery_levels[SLOTS],device_kinds[SLOTS];char fallback[SLOTS][18];unsigned connected=0,registered=0;for(int i=0;i<SLOTS;i++){registered+=bonds[i].valid;if(peers[i].ready){snprintf(fallback[i],sizeof(fallback[i]),"%s",bd_addr_to_str(peers[i].addr));names[connected]=peers[i].name[0]?peers[i].name:fallback[i];battery_levels[connected]=peers[i].battery_valid?peers[i].battery_level:0xff;device_kinds[connected]=peers[i].device_kinds;connected++;}}oled_status(connected,registered,pairing,passkey,pairing_pin_flags(),names,battery_levels,device_kinds);}
 }
}





























