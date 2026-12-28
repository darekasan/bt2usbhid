#include "bridge.h"
#include "hid_input.h"
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include <string.h>
#include <stdio.h>
#define OLED_CONTRAST_IDLE 0x04u
#define OLED_CONTRAST_PAIRING 0xcfu
static bool present;
static uint8_t current_contrast;
bool oled_present(void){return present;}
static void send(uint8_t control,const uint8_t *data,unsigned n){uint8_t b[129];b[0]=control;memcpy(b+1,data,n);if(i2c_write_timeout_us(i2c0,0x3c,b,n+1,false,10000)!=(int)(n+1))present=false;}
void oled_init(void){i2c_init(i2c0,400000);gpio_set_function(4,GPIO_FUNC_I2C);gpio_set_function(5,GPIO_FUNC_I2C);gpio_pull_up(4);gpio_pull_up(5);present=true;current_contrast=OLED_CONTRAST_IDLE;const uint8_t init[]={0xae,0xd5,0x80,0xa8,31,0xd3,0,0x40,0x8d,0x14,0x20,0,0xa1,0xc8,0xda,2,0x81,OLED_CONTRAST_IDLE,0xd9,0xf1,0xdb,0x40,0xa4,0xa6,0xaf};send(0,init,sizeof(init));}
static const uint8_t digits[10][5]={{62,81,73,69,62},{0,66,127,64,0},{66,97,81,73,70},{33,65,69,75,49},{24,20,18,127,16},{39,69,69,69,57},{60,74,73,73,48},{1,113,9,5,3},{54,73,73,73,54},{6,73,73,41,30}};

static const uint8_t letters[][5]={{126,17,17,17,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},{127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},{0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},{127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},{62,65,81,33,94},{127,9,25,41,70},{70,73,73,73,49},{1,1,127,1,1},{63,64,64,64,63},{31,32,64,32,31},{127,32,24,32,127},{99,20,8,20,99},{3,4,120,4,3},{97,81,73,69,67}};
static const uint8_t lowercase[][5]={
 {32,84,84,84,120},{127,72,68,68,56},{56,68,68,68,40},{56,68,68,72,127},{56,84,84,84,24},{8,126,9,1,2},{12,82,82,82,62},{127,8,4,4,120},{0,68,125,64,0},{32,64,68,61,0},{127,16,40,68,0},{0,65,127,64,0},{124,4,24,4,120},{124,8,4,4,120},{56,68,68,68,56},{124,20,20,20,8},{8,20,20,24,124},{124,8,4,4,8},{72,84,84,84,36},{4,63,68,64,32},{60,64,64,32,124},{28,32,64,32,28},{60,64,48,64,60},{68,40,16,40,68},{12,80,80,80,60},{68,100,84,76,68}};
static const uint8_t slash[]={32,16,8,4,2},dash[]={8,8,8,8,8},dot[]={0,96,96,0,0},colon[]={0,54,54,0,0},question[]={2,1,81,9,6},percent[]={35,19,8,100,98};
// Eight-pixel-tall monochrome icons, stored in SSD1306 column order.
#define OLED_KIND_UNKNOWN 0x80u
#define OLED_ICON_WIDTH 8u
#define OLED_ICON_STEP 9u
static const uint8_t device_icon_bits[]={HID_KIND_KEYBOARD,HID_KIND_MOUSE,HID_KIND_GAMEPAD,HID_KIND_TOUCHPAD,OLED_KIND_UNKNOWN};
static const uint8_t device_icons[][OLED_ICON_WIDTH]={
 {0x7e,0x42,0x6a,0x62,0x6a,0x62,0x4a,0x7e},
 {0x00,0x3e,0x41,0x4f,0x41,0x41,0x3e,0x00},
 {0x3c,0x4a,0x5d,0x01,0x01,0x55,0x42,0x3c},
 {0xff,0xa1,0xa1,0xe1,0xe1,0xa1,0xa1,0xff},
 {0x00,0x06,0x01,0xb1,0xb9,0x0d,0x06,0x00}
};
static unsigned icon_columns(uint8_t kinds){
 unsigned pixels=0;
 for(unsigned i=0;i<sizeof(device_icon_bits);i++)if(kinds&device_icon_bits[i])pixels+=OLED_ICON_STEP;
 return (pixels+5)/6;
}
static void line(unsigned page,const char *s,uint8_t kinds){
 uint8_t cmd[]={0x21,0,127,0x22,page,page};uint8_t b[128]={0};
 for(unsigned i=0;s[i]&&i<21;i++){
  const uint8_t *g=NULL;unsigned char c=s[i];
  if(c>='0'&&c<='9')g=digits[c-'0'];
  else if(c>='A'&&c<='Z')g=letters[c-'A'];
  else if(c>='a'&&c<='z')g=lowercase[c-'a'];
  else if(c=='/')g=slash;else if(c=='-')g=dash;else if(c=='.')g=dot;else if(c==':')g=colon;else if(c=='%')g=percent;else if(c!=' ')g=question;
  if(g)memcpy(b+i*6,g,5);
 }
 unsigned x=0;
 for(unsigned i=0;i<sizeof(device_icon_bits);i++)if(kinds&device_icon_bits[i]){
  memcpy(b+x,device_icons[i],OLED_ICON_WIDTH);
  x+=OLED_ICON_STEP;
 }
 send(0,cmd,sizeof(cmd));send(0x40,b,sizeof(b));
}
void oled_status(unsigned connected,unsigned registered,bool pairing,unsigned passkey,uint8_t pin_flags,const char *const *names,const uint8_t *battery_levels,const uint8_t *device_kinds){
 static char previous[4][22];static uint8_t previous_icons[4];static bool first=true;
 if(!present)return;
 uint8_t contrast=(pairing||pin_flags)?OLED_CONTRAST_PAIRING:OLED_CONTRAST_IDLE;
 if(contrast!=current_contrast){
  const uint8_t command[]={0x81,contrast};
  send(0,command,sizeof(command));
  if(!present)return;
  current_contrast=contrast;
 }
 char rows[4][22]={{0}};uint8_t row_icons[4]={0};
 snprintf(rows[0],sizeof(rows[0]),"%-18s%u/%u",pairing?"BT2USB PAIRING":"BT2USB READY",connected,registered);
 unsigned offset=connected>3?(to_ms_since_boot(get_absolute_time())/3000)%connected:0;
 for(unsigned i=0;i<3&&i<connected;i++){
  unsigned device=(i+offset)%connected;
  uint8_t battery=battery_levels?battery_levels[device]:0xff;
  uint8_t kinds=device_kinds?(device_kinds[device]&HID_KIND_MASK):0;
  row_icons[i+1]=kinds?kinds:OLED_KIND_UNKNOWN;
  unsigned prefix=icon_columns(row_icons[i+1]);
  char *text=rows[i+1]+prefix;
  memset(rows[i+1],' ',prefix);
  int name_width=21-(int)prefix-(battery<=100?5:0);
  if(battery<=100)snprintf(text,sizeof(rows[i+1])-prefix,"%-*.*s %3u%%",name_width,name_width,names[device],(unsigned)battery);
  else snprintf(text,sizeof(rows[i+1])-prefix,"%.*s",name_width,names[device]);
 }
 if(pairing&&pin_flags){row_icons[3]=0;snprintf(rows[3],sizeof(rows[3]),(pin_flags&4)?"PIN %04u":(pin_flags&2)?"PIN %06u + Enter":"PIN %06u",passkey);}
 for(unsigned i=0;i<4;i++)if(first||previous_icons[i]!=row_icons[i]||strcmp(previous[i],rows[i])){line(i,rows[i],row_icons[i]);memcpy(previous[i],rows[i],sizeof(rows[i]));previous_icons[i]=row_icons[i];}first=false;
}

