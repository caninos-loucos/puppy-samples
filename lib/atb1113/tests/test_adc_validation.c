/* Malformed wire payloads must not mutate valid tracking or become success. */
#include "atb_adc_internal.h"
#include "atb_client.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
static struct atb_result injected;
static uint8_t request_type,request_data[32];static uint16_t request_len;
int atb_api_request(uint8_t t,const uint8_t *p,uint16_t n,struct atb_result *r,
                    uint32_t tag,bool check,uint16_t expected,int fault)
{(void)tag;(void)check;(void)expected;(void)fault;request_type=t;request_len=n;
 if(p && n<=sizeof(request_data)){memcpy(request_data,p,n);}
 *r=injected;return 0;}
static struct puppy_frame block(uint32_t id){
 struct puppy_frame f={.type=ADC_EVENT_DATA,.length=24};f.payload[0]=1;
 adc_p32(f.payload+1,id);f.payload[13]=1;return f;
}
static struct puppy_frame done(uint32_t id){
 struct puppy_frame f={.type=ADC_EVENT_DONE,.length=21};f.payload[0]=1;
 adc_p32(f.payload+1,id);f.payload[5]=ADC_READY;
 adc_p32(f.payload+7,1);adc_p32(f.payload+11,1);adc_p32(f.payload+15,1);return f;
}
static void invalid_event(void){
 struct atb_event e;struct puppy_frame f=block(99);atb_adc_reset_model();f.payload[13]=17;
 assert(atb_adc_event_model(&f,&e)==-EBADMSG);
 f=block(12);assert(!atb_adc_event_model(&f,&e)); /* Invalid ID 99 must not stick. */
 atb_adc_reset_model();f=block(99);f.payload[18]=6;
 assert(atb_adc_event_model(&f,&e)==-EBADMSG);f=block(12);assert(!atb_adc_event_model(&f,&e));
 atb_adc_reset_model();f=block(12);assert(!atb_adc_event_model(&f,&e));
 f=(struct puppy_frame){.type=ADC_SCAN|0x80,.length=11,.payload={0,2,0}};adc_p32(f.payload+3,99);adc_p32(f.payload+7,1);atb_adc_reply_model(&f);
 f=done(12);assert(!atb_adc_event_model(&f,&e)&&e.value.adc_done.complete);
 atb_adc_reset_model();f=block(12);adc_p32(f.payload+9,UINT32_MAX);
 assert(atb_adc_event_model(&f,&e)==-EBADMSG);
}
static void completion(void){
 struct atb_event e;struct puppy_frame f;
 for(unsigned mode=0;mode<3;mode++){
  atb_adc_reset_model();f=block(12);if(mode==2)f.payload[19]=ADC_E_TIMEOUT;
  assert(!atb_adc_event_model(&f,&e));f=done(12);
  if(mode==0)f.payload[20]=1; /* Contradictory cancellation flag. */
  if(mode==1)f.payload[5]=ADC_ERROR;
  assert(!atb_adc_event_model(&f,&e));assert(!e.value.adc_done.complete);
 }
}
static void response(void){
 struct atb_adc_sample sample;
 for(uint8_t a=0;a<6;a++){static const uint8_t physical[]={2,1,0,4,5,3};injected=(struct atb_result){.sent=true,.length=8,.data={1,0,0,0,0x34,0x12,16,0}};injected.data[2]=physical[a];
  assert(!atb_adc_read(a,&sample,NULL)&&sample.raw==0x1234&&sample.channel==a);assert(request_type==ADC_READ&&request_len==1&&request_data[0]==physical[a]);}
 injected.data[2]=0;assert(atb_adc_read(0,&sample,NULL)==-EBADMSG);
 injected.data[2]=2;injected.data[3]=ADC_E_TIMEOUT;assert(atb_adc_read(0,&sample,NULL)==-EBADMSG);
 injected.data[3]=0;injected.data[1]=ADC_E_HARDWARE;assert(atb_adc_read(2,&sample,NULL)==-EBADMSG);
 assert(atb_adc_read(6,&sample,NULL)==-EINVAL);
}
static void config_mapping(void){
 struct atb_adc_config c={.mask=0x05,.scal_mask=0x09,.avg={10,11,12,13,14,15}};
 injected=(struct atb_result){.sent=true,.length=20,.data={1,0,1,0x05,0,0,0,0,0,0x14,12,11,10,15,13,14,0,0,0,0}};
 assert(!atb_adc_configure(&c,NULL));assert(request_data[1]==0x05&&request_data[7]==0x14);
 assert(request_data[8]==12&&request_data[9]==11&&request_data[10]==10&&request_data[11]==15&&request_data[12]==13&&request_data[13]==14);
 struct atb_adc_config got;assert(!atb_adc_get_config(&got,NULL));assert(got.mask==0x05&&got.scal_mask==0x09);
 for(unsigned i=0;i<6;i++)assert(got.avg[i]==10+i);
 c.mask=0x40;assert(atb_adc_configure(&c,NULL)==-EINVAL);
 c.mask=0x03;c.scal_mask=0;assert(!atb_adc_configure(&c,NULL));assert(request_data[1]==0x06);
}
static void caps_and_event_mapping(void){
 static const uint8_t physical_to_a[]={2,1,0,5,3,4};
 injected=(struct atb_result){.sent=true,.length=26,.data={1,0,1,6,0x03}};
 struct atb_adc_caps caps;assert(!atb_adc_get_caps(&caps,NULL)&&caps.mask==0x06);
 struct atb_event e;
 for(uint8_t physical=0;physical<6;physical++){
  struct puppy_frame f=block(44);f.payload[13]=1;f.length=24;f.payload[18]=physical;
  atb_adc_reset_model();assert(!atb_adc_event_model(&f,&e));
  assert(e.value.adc_block.block.samples[0].channel==physical_to_a[physical]);
 }
}
static void mask_mapping(void){
 static const uint8_t logical_to_physical[]={2,1,0,4,5,3};
 uint32_t id,n;injected=(struct atb_result){.sent=true,.length=10,.data={1,0,1}};
 for(uint8_t a=0;a<6;a++){assert(!atb_adc_scan((uint8_t)(1u<<a),2,false,&id,&n,NULL));assert(request_data[0]==(uint8_t)(1u<<logical_to_physical[a]));}
 assert(!atb_adc_scan(0x05,2,false,&id,&n,NULL));assert(request_data[0]==0x05);
 assert(!atb_adc_scan(0x03,2,false,&id,&n,NULL));assert(request_data[0]==0x06);
 assert(!atb_adc_scan(0x3f,2,false,&id,&n,NULL));assert(request_data[0]==0x3f);
 assert(atb_adc_scan(0,2,false,&id,&n,NULL)==-EINVAL);
}
static void stream(void){
 struct atb_event e;struct puppy_frame f={.type=ADC_EVENT_STREAM_DATA,.length=20};
 f.payload[0]=1;adc_p32(f.payload+1,7);adc_p32(f.payload+5,0);adc_p32(f.payload+9,3);f.payload[13]=2;f.payload[14]=1;adc_p16(f.payload+15,123);f.payload[17]=2;adc_p16(f.payload+18,456);
 atb_adc_reset_model();assert(!atb_adc_event_model(&f,&e));assert(e.type==ATB_EVENT_ADC_STREAM_BLOCK);
 assert(e.value.adc_stream.block.slot[0]==3 && e.value.adc_stream.block.slot[1]==5 && e.value.adc_stream.missing_slots==4);
 adc_p32(f.payload+5,2);adc_p32(f.payload+9,8);assert(!atb_adc_event_model(&f,&e));assert(e.value.adc_stream.missing_blocks==1 && e.value.adc_stream.missing_slots==3);
 f.payload[17]=0;assert(atb_adc_event_model(&f,&e)==-EBADMSG);
 f.payload[17]=2;f.length=19;assert(atb_adc_event_model(&f,&e)==-EBADMSG);
 struct atb_adc_stream_start start;assert(atb_adc_stream_start(6,2000,1,true,&start,NULL)==-EINVAL);
 injected=(struct atb_result){.sent=true,.length=13,.data={1,0}};adc_p32(injected.data+2,42);adc_p16(injected.data+6,2000);injected.data[8]=2;injected.data[9]=80;injected.data[10]=10;injected.data[11]=1;injected.data[12]=1;
 assert(!atb_adc_stream_start(0,2000,1,true,&start,NULL) && start.id==42 && start.block_samples==80&&start.channel==0);
 assert(request_type==ADC_STREAM_START && request_len==5 && request_data[0]==2 && adc_u16(request_data+1)==2000 && request_data[3]==1 && request_data[4]==1);
 struct atb_adc_stream_stats stats;injected=(struct atb_result){.sent=true,.length=122,.data={1,0,1,0,3}};adc_p32(injected.data+2+12,99);
 assert(!atb_adc_stream_stats(&stats,NULL) && stats.attempted==99&&stats.channel==5);
 assert(request_type==ADC_STREAM_STATS && request_len==0);
 assert(!atb_adc_stream_stop(&stats,NULL) && request_type==ADC_STREAM_STOP);
}
int main(int argc,char **argv){
 if(argc==1 || !strcmp(argv[1],"event"))invalid_event();
 if(argc==1 || !strcmp(argv[1],"done"))completion();
 if(argc==1 || !strcmp(argv[1],"response"))response();
 if(argc==1 || !strcmp(argv[1],"map")){config_mapping();mask_mapping();caps_and_event_mapping();}
 if(argc==1 || !strcmp(argv[1],"stream"))stream();
 puts("ADC validation: invalid frames do not poison ID, contradictory DONE/READ never succeed");return 0;
}
