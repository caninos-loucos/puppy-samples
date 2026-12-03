#include "atb_adc_internal.h"
#include "atb_client.h"
#include <assert.h>
#include <errno.h>
#include <string.h>
#include <stdio.h>
int atb_api_request(uint8_t t,const uint8_t *p,uint16_t n,struct atb_result *r,uint32_t tag,bool check,uint16_t expected,int fault){(void)t;(void)p;(void)n;(void)r;(void)tag;(void)check;(void)expected;(void)fault;return -ENODEV;}
static struct puppy_frame block(uint32_t id,uint32_t index,uint32_t first){struct puppy_frame f={.type=ADC_EVENT_DATA,.length=24};f.payload[0]=1;adc_p32(f.payload+1,id);adc_p32(f.payload+5,index);adc_p32(f.payload+9,first);f.payload[13]=1;f.payload[18]=5;adc_p16(f.payload+20,12345);return f;}
static struct puppy_frame done(uint32_t id,uint32_t n){struct puppy_frame f={.type=ADC_EVENT_DONE,.length=21};f.payload[0]=1;adc_p32(f.payload+1,id);f.payload[5]=ADC_READY;adc_p32(f.payload+7,n);adc_p32(f.payload+11,n);adc_p32(f.payload+15,n);return f;}
int main(void){struct atb_event e;atb_adc_reset_model();struct puppy_frame f=block(12,0,0);assert(!atb_adc_event_model(&f,&e)&&e.type==ATB_EVENT_ADC_BLOCK&&e.value.adc_block.block.samples[0].channel==4&&e.value.adc_block.block.samples[0].raw==12345);f=done(12,1);assert(!atb_adc_event_model(&f,&e)&&e.value.adc_done.complete);
 atb_adc_reset_model();f=block(12,0,0);assert(!atb_adc_event_model(&f,&e));assert(!atb_adc_event_model(&f,&e)&&e.value.adc_block.duplicate);f=block(12,3,4);assert(!atb_adc_event_model(&f,&e)&&e.value.adc_block.gap&&e.value.adc_block.out_of_order);f=done(12,5);assert(!atb_adc_event_model(&f,&e)&&!e.value.adc_done.complete&&e.value.adc_done.missing==3&&e.value.adc_done.duplicates==1);
 f=block(13,0,0);assert(atb_adc_event_model(&f,&e)==1&&e.stale);atb_adc_reset_model();f=block(1,0,0);f.payload[13]=17;assert(atb_adc_event_model(&f,&e)==-EBADMSG);atb_adc_reset_model();f=block(1,0,0);f.payload[18]=6;assert(atb_adc_event_model(&f,&e)==-EBADMSG);
 atb_adc_reset_model();f=done(3,10);f.payload[6]=ADC_DONE_CANCELLED;f.payload[20]=1;assert(!atb_adc_event_model(&f,&e)&&!e.value.adc_done.complete&&e.value.adc_done.done.cancelled);
 puts("ADC typed events: raw/channel, bounds, loss, duplicate, order, completion, stale IDs and cancel OK");}
