#include "bridge.h"
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include <string.h>
#include <stdio.h>
static bool present;
bool oled_present(void){return present;}
static void send(uint8_t control,const uint8_t *data,unsigned n){uint8_t b[129];b[0]=control;memcpy(b+1,data,n);if(i2c_write_timeout_us(i2c0,0x3c,b,n+1,false,10000)!=(int)(n+1))present=false;}
void oled_init(void){i2c_init(i2c0,400000);gpio_set_function(4,GPIO_FUNC_I2C);gpio_set_function(5,GPIO_FUNC_I2C);gpio_pull_up(4);gpio_pull_up(5);present=true;const uint8_t init[]={0xae,0xd5,0x80,0xa8,31,0xd3,0,0x40,0x8d,0x14,0x20,0,0xa1,0xc8,0xda,2,0x81,0x8f,0xd9,0xf1,0xdb,0x40,0xa4,0xa6,0xaf};send(0,init,sizeof(init));}
static const uint8_t digits[10][5]={{62,81,73,69,62},{0,66,127,64,0},{66,97,81,73,70},{33,65,69,75,49},{24,20,18,127,16},{39,69,69,69,57},{60,74,73,73,48},{1,113,9,5,3},{54,73,73,73,54},{6,73,73,41,30}};

static const uint8_t letters[][5]={{126,17,17,17,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},{127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},{0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},{127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},{62,65,81,33,94},{127,9,25,41,70},{70,73,73,73,49},{1,1,127,1,1},{63,64,64,64,63},{31,32,64,32,31},{127,32,24,32,127},{99,20,8,20,99},{3,4,120,4,3},{97,81,73,69,67}};
static const uint8_t lowercase[][5]={
 {32,84,84,84,120},{127,72,68,68,56},{56,68,68,68,40},{56,68,68,72,127},{56,84,84,84,24},{8,126,9,1,2},{12,82,82,82,62},{127,8,4,4,120},{0,68,125,64,0},{32,64,68,61,0},{127,16,40,68,0},{0,65,127,64,0},{124,4,24,4,120},{124,8,4,4,120},{56,68,68,68,56},{124,20,20,20,8},{8,20,20,24,124},{124,8,4,4,8},{72,84,84,84,36},{4,63,68,64,32},{60,64,64,32,124},{28,32,64,32,28},{60,64,48,64,60},{68,40,16,40,68},{12,80,80,80,60},{68,100,84,76,68}};
static const uint8_t slash[]={32,16,8,4,2},dash[]={8,8,8,8,8},dot[]={0,96,96,0,0},colon[]={0,54,54,0,0},question[]={2,1,81,9,6},percent[]={35,19,8,100,98};
static void line(unsigned page,const char *s){
 uint8_t cmd[]={0x21,0,127,0x22,page,page};uint8_t b[128]={0};
 for(unsigned i=0;s[i]&&i<21;i++){
  const uint8_t *g=NULL;unsigned char c=s[i];
  if(c>='0'&&c<='9')g=digits[c-'0'];
  else if(c>='A'&&c<='Z')g=letters[c-'A'];
  else if(c>='a'&&c<='z')g=lowercase[c-'a'];
  else if(c=='/')g=slash;else if(c=='-')g=dash;else if(c=='.')g=dot;else if(c==':')g=colon;else if(c=='%')g=percent;else if(c!=' ')g=question;
  if(g)memcpy(b+i*6,g,5);
 }
 send(0,cmd,sizeof(cmd));send(0x40,b,sizeof(b));
}
void oled_status(unsigned connected,unsigned registered,bool pairing,unsigned passkey,uint8_t pin_flags,const char *const *names,const uint8_t *battery_levels){
 static char previous[4][22];static bool first=true;
 if(!present)return;
 char rows[4][22]={{0}};
 snprintf(rows[0],sizeof(rows[0]),"%-18s%u/%u",pairing?"BT2USB PAIRING":"BT2USB READY",connected,registered);
 unsigned offset=connected>3?(to_ms_since_boot(get_absolute_time())/3000)%connected:0;
 for(unsigned i=0;i<3&&i<connected;i++){
  unsigned device=(i+offset)%connected;
  uint8_t battery=battery_levels?battery_levels[device]:0xff;
  if(battery<=100)snprintf(rows[i+1],sizeof(rows[i+1]),"%-16.16s %3u%%",names[device],(unsigned)battery);
  else snprintf(rows[i+1],sizeof(rows[i+1]),"%.21s",names[device]);
 }
 if(pairing&&pin_flags)snprintf(rows[3],sizeof(rows[3]),(pin_flags&4)?"PIN %04u":(pin_flags&2)?"PIN %06u + Enter":"PIN %06u",passkey);
 for(unsigned i=0;i<4;i++)if(first||strcmp(previous[i],rows[i])){line(i,rows[i]);memcpy(previous[i],rows[i],sizeof(rows[i]));}first=false;
}

