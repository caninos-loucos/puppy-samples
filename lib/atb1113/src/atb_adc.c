#include "atb_adc_internal.h"
#include "atb_client.h"
#include <errno.h>
#include <string.h>
static struct { uint32_t id,expected,next,blocks,received,missing,duplicates,order; bool invalid; } tracker;
static struct { uint32_t id,next_slot,next_sequence; bool valid; } stream_tracker;
/* Public channel indices are PoodleToy inputs A0..A5; protocol IDs are LRADC. */
static const uint8_t adc_channel_map[6]={2,1,0,4,5,3};
static uint8_t channel_to_lradc(uint8_t ch){return adc_channel_map[ch];}
static uint8_t channel_to_poodle(uint8_t ch){for(uint8_t i=0;i<6;i++)if(adc_channel_map[i]==ch)return i;return 0xff;}
static uint8_t mask_to_lradc(uint8_t mask){uint8_t out=0;for(uint8_t i=0;i<6;i++)if(mask&(1u<<i))out|=(uint8_t)(1u<<adc_channel_map[i]);return out;}
static uint8_t mask_to_poodle(uint8_t mask){uint8_t out=0;for(uint8_t i=0;i<6;i++)if(mask&(1u<<adc_channel_map[i]))out|=(uint8_t)(1u<<i);return out;}
static uint64_t read64(const uint8_t *p){return (uint64_t)adc_u32(p)|((uint64_t)adc_u32(p+4)<<32);}
bool atb_adc_result_error(const struct atb_result *r,enum atb_adc_error *error){
 if(!r || !error || !r->sent || r->length<2 || r->data[0]!=1 || r->data[1]>ADC_E_LIMIT)return false;
 *error=(enum atb_adc_error)r->data[1];return true;
}
static int request(uint8_t type,const uint8_t *p,uint16_t n,struct atb_result *out){
 int rc=atb_api_request(type,p,n,out,0,false,0,-1);
 if(!rc && out->sent && (out->length<2 || out->data[0]!=1 || out->data[1]!=ADC_E_OK))return -EBADMSG;
 return rc;
}
int atb_adc_get_caps(struct atb_adc_caps *c,struct atb_result *out){
 struct atb_result tmp;if(!out)out=&tmp;if(!c)return -EINVAL;
 int rc=request(ADC_GET_CAPS,NULL,0,out);if(rc)return rc;
 if(out->length!=2+ADC_CAPS_SIZE)return -EBADMSG;
 const uint8_t *p=out->data+2;
 if(p[2]&~ADC_MASK)return -EBADMSG;
 *c=(struct atb_adc_caps){.version=p[0],.channels=p[1],.mask=mask_to_poodle(p[2]),.clocks=p[3],.dividers=p[4],.avg_modes=p[5],.scal_modes=p[6],.references=p[7],.max_samples=adc_u32(p+8),.max_job_ms=adc_u32(p+12),.max_scans=adc_u16(p+16),.min_timeout_ms=p[18],.max_timeout_ms=p[19],.max_settle_ms=p[20],.cancellation=p[21]!=0,.ack_flow=p[22]!=0};return 0;
}
int atb_adc_get_config(struct atb_adc_config *c,struct atb_result *out){
 struct atb_result tmp;if(!out)out=&tmp;if(!c)return -EINVAL;
 int rc=request(ADC_GET_CONFIG,NULL,0,out);if(rc)return rc;
 if(!adc_config_decode(out->data+2,out->length-2,c))return -EBADMSG;
 if((c->mask|c->scal_mask)&~ADC_MASK)return -EBADMSG;
 c->mask=mask_to_poodle(c->mask);c->scal_mask=mask_to_poodle(c->scal_mask);
 uint8_t avg[6];memcpy(avg,c->avg,sizeof(avg));for(uint8_t i=0;i<6;i++)c->avg[i]=avg[adc_channel_map[i]];
 return 0;
}
int atb_adc_configure(const struct atb_adc_config *c,struct atb_result *out){
 struct atb_result tmp;if(!out)out=&tmp;if(!c||(c->mask&~ADC_MASK)||(c->scal_mask&~ADC_MASK))return -EINVAL;
 struct atb_adc_config physical=*c;physical.mask=mask_to_lradc(c->mask);physical.scal_mask=mask_to_lradc(c->scal_mask);
 for(uint8_t i=0;i<6;i++)physical.avg[adc_channel_map[i]]=c->avg[i];
 uint8_t p[ADC_CONFIG_SIZE];adc_config_encode(p,&physical);return request(ADC_CONFIG,p,sizeof(p),out);
}
static int status_request(uint8_t type,const uint8_t *p,size_t n,struct atb_adc_status *s,struct atb_result *out){
 struct atb_result tmp;if(!out)out=&tmp;if(!s)return -EINVAL;
 int rc=request(type,p,n,out);if(rc)return rc;
 return adc_status_decode(out->data+2,out->length-2,s)?0:-EBADMSG;
}
int atb_adc_get_status(struct atb_adc_status *s,struct atb_result *r){return status_request(ADC_GET_STATUS,NULL,0,s,r);}
int atb_adc_start(struct atb_adc_status *s,struct atb_result *r){return status_request(ADC_START,NULL,0,s,r);}
int atb_adc_stop(struct atb_adc_status *s,struct atb_result *r){return status_request(ADC_STOP,NULL,0,s,r);}
int atb_adc_cancel(uint32_t id,struct atb_adc_status *s,struct atb_result *r){uint8_t p[4];adc_p32(p,id);return status_request(ADC_CANCEL,p,4,s,r);}
int atb_adc_read(uint8_t channel,struct atb_adc_sample *s,struct atb_result *out){
 struct atb_result tmp;if(!out)out=&tmp;if(!s || channel>5)return -EINVAL;memset(s,0,sizeof(*s));
 uint8_t physical=channel_to_lradc(channel);int rc=request(ADC_READ,&physical,1,out);if(rc)return rc;
 if(out->length!=8 || out->data[2]!=physical || out->data[3]!=ADC_E_OK)return -EBADMSG;
 s->channel=channel_to_poodle(out->data[2]);s->status=out->data[3];s->raw=adc_u16(out->data+4);s->elapsed_ms=adc_u16(out->data+6);return s->channel==0xff?-EBADMSG:0;
}
int atb_adc_scan(uint8_t mask,uint32_t scans,bool reverse,uint32_t *id,uint32_t *expected,struct atb_result *out){
 struct atb_result tmp;if(!out)out=&tmp;if(!id || !expected || !mask || (mask&~ADC_MASK) || !scans)return -EINVAL;
 uint8_t p[6];p[0]=mask_to_lradc(mask);adc_p32(p+1,scans);p[5]=reverse;
 int rc=request(ADC_SCAN,p,6,out);if(rc)return rc;if(out->length!=10)return -EBADMSG;
 *id=adc_u32(out->data+2);*expected=adc_u32(out->data+6);return 0;
}
static int stream_stats_decode(const struct atb_result *r,struct atb_adc_stream_stats *s){
 if(r->length!=2+ADC_STREAM_STATS_SIZE || r->data[0]!=ADC_API_VERSION || r->data[1]!=ADC_E_OK)return -EBADMSG;
 const uint8_t *p=r->data+2;memset(s,0,sizeof(*s));s->active=p[1];s->channel=channel_to_poodle(p[2]);if(s->channel==0xff)return -EBADMSG;
 s->id=adc_u32(p+4);s->period_us=adc_u32(p+8);
 uint32_t *fields[]={&s->attempted,&s->completed,&s->missed_deadlines,&s->timeouts,&s->errors,&s->over_period,&s->overflow_samples,&s->blocks_generated,&s->blocks_transmitted,&s->samples_transmitted,&s->conversion_min_cycles,&s->conversion_max_cycles};
 for(unsigned i=0;i<12;i++)*fields[i]=adc_u32(p+12+4*i);
 s->conversion_total_cycles=read64(p+60);s->jitter_min_cycles=adc_u32(p+68);s->jitter_max_cycles=adc_u32(p+72);s->jitter_total_cycles=read64(p+76);
 s->interval_min_cycles=adc_u32(p+84);s->interval_max_cycles=adc_u32(p+88);s->interval_total_cycles=read64(p+92);
 s->raw_min=adc_u32(p+100);s->raw_max=adc_u32(p+104);s->raw_sum=read64(p+108);s->discarded_on_stop=adc_u32(p+116);return 0;
}
int atb_adc_stream_start(uint8_t channel,uint16_t period_us,uint8_t avg,bool transmit,struct atb_adc_stream_start *s,struct atb_result *out){
 struct atb_result tmp;if(!out)out=&tmp;if(!s||channel>5||period_us<ADC_STREAM_PERIOD_MIN_US||period_us>ADC_STREAM_PERIOD_MAX_US||avg>1)return -EINVAL;
 uint8_t physical=channel_to_lradc(channel);uint8_t p[5]={physical,0,0,avg,transmit?1u:0u};adc_p16(p+1,period_us);
 int rc=request(ADC_STREAM_START,p,sizeof(p),out);if(rc)return rc;
 if(out->length!=13 || out->data[0]!=1 || out->data[1]!=0 || !adc_u32(out->data+2) || out->data[8]!=physical || out->data[9]!=ADC_STREAM_BLOCK_SAMPLES || out->data[11]!=avg || out->data[12]!=(transmit?1u:0u))return -EBADMSG;
 *s=(struct atb_adc_stream_start){adc_u32(out->data+2),adc_u16(out->data+6),channel_to_poodle(out->data[8]),out->data[9],out->data[10],out->data[11],out->data[12]};
 return 0;
}
int atb_adc_stream_stop(struct atb_adc_stream_stats *s,struct atb_result *out){
 struct atb_result tmp;if(!out)out=&tmp;if(!s)return -EINVAL;int rc=request(ADC_STREAM_STOP,NULL,0,out);return rc?rc:stream_stats_decode(out,s);
}
int atb_adc_stream_stats(struct atb_adc_stream_stats *s,struct atb_result *out){
 struct atb_result tmp;if(!out)out=&tmp;if(!s)return -EINVAL;int rc=request(ADC_STREAM_STATS,NULL,0,out);return rc?rc:stream_stats_decode(out,s);
}
int atb_adc_ack_block(uint32_t id,uint32_t index){uint8_t p[8];struct atb_result r;adc_p32(p,id);adc_p32(p+4,index);int rc=request(ADC_ACK,p,8,&r);if(rc==-ETIMEDOUT)rc=request(ADC_ACK,p,8,&r);return rc;}
void atb_adc_reset_model(void){memset(&tracker,0,sizeof(tracker));memset(&stream_tracker,0,sizeof(stream_tracker));}
void atb_adc_reply_model(const struct puppy_frame *f){
 if(f->type==(ADC_STREAM_START|0x80) && f->length==14 && f->payload[0]==0 && f->payload[1]==1 && f->payload[2]==0)memset(&stream_tracker,0,sizeof(stream_tracker));
 if(f->type==(ADC_SCAN|0x80) && f->length==11 && f->payload[0]==0 && f->payload[1]==ADC_API_VERSION && f->payload[2]==ADC_E_OK && adc_u32(f->payload+3)!=0 && adc_u32(f->payload+7)>0 && adc_u32(f->payload+7)<=ADC_MAX_SAMPLES){atb_adc_reset_model();tracker.id=adc_u32(f->payload+3);tracker.expected=adc_u32(f->payload+7);}
}
int atb_adc_event_model(const struct puppy_frame *f,struct atb_event *e){
 memset(e,0,sizeof(*e));e->wire_type=f->type;e->sequence=f->sequence;e->wire_length=f->length;
 if(f->type==ADC_EVENT_STREAM_DATA){
  if(f->length<17 || f->length>256 || f->payload[0]!=1 || f->payload[14]!=1 || !f->payload[13] || f->payload[13]>ADC_STREAM_BLOCK_SAMPLES || f->length!=17u+3u*(f->payload[13]-1u))return -EBADMSG;
  const uint8_t *p=f->payload;uint32_t id=adc_u32(p+1),seq=adc_u32(p+5),slot=adc_u32(p+9);uint8_t count=p[13];
  if(!id)return -EBADMSG;
  struct atb_adc_stream_block *b=&e->value.adc_stream.block;b->id=id;b->sequence=seq;b->first_slot=slot;b->count=count;b->channel=0xff;
  b->slot[0]=slot;b->raw[0]=adc_u16(p+15);
  for(unsigned i=1;i<count;i++){unsigned o=17+3*(i-1);if(!p[o] || slot>UINT32_MAX-p[o])return -EBADMSG;slot+=p[o];b->slot[i]=slot;b->raw[i]=adc_u16(p+o+1);}
  e->type=ATB_EVENT_ADC_STREAM_BLOCK;
  if(stream_tracker.valid && stream_tracker.id==id){
   e->value.adc_stream.duplicate=seq<stream_tracker.next_sequence;
   e->value.adc_stream.out_of_order=seq!=stream_tracker.next_sequence;
   if(seq>stream_tracker.next_sequence)e->value.adc_stream.missing_blocks=seq-stream_tracker.next_sequence;
   if(b->first_slot>stream_tracker.next_slot)e->value.adc_stream.missing_slots=b->first_slot-stream_tracker.next_slot;
  }else if(b->first_slot)e->value.adc_stream.missing_slots=b->first_slot;
  for(unsigned i=1;i<count;i++)e->value.adc_stream.missing_slots+=b->slot[i]-b->slot[i-1]-1u;
  e->value.adc_stream.gap=e->value.adc_stream.missing_slots!=0 || e->value.adc_stream.missing_blocks!=0;
  if(!stream_tracker.valid || stream_tracker.id!=id || seq>=stream_tracker.next_sequence){stream_tracker.id=id;stream_tracker.next_sequence=seq+1;stream_tracker.next_slot=slot+1;stream_tracker.valid=true;}
  memcpy(e->wire_data,f->payload,f->length);return 0;
 }
 if(f->length>256 || f->length<5 || f->payload[0]!=1)return -EBADMSG;
 memcpy(e->wire_data,f->payload,f->length);const uint8_t *p=f->payload;uint32_t id=adc_u32(p+1);
 if(tracker.id && tracker.id!=id){e->stale=true;return 1;}
 if(!id)return -EBADMSG;
 if(f->type==ADC_EVENT_DATA){
  if(f->length<14 || !p[13] || p[13]>ADC_BLOCK_MAX || f->length!=14+10*p[13])return -EBADMSG;
  e->type=ATB_EVENT_ADC_BLOCK;struct atb_adc_block *b=&e->value.adc_block.block;
  b->id=id;b->index=adc_u32(p+5);b->first=adc_u32(p+9);b->count=p[13];
  if(b->first>ADC_MAX_SAMPLES-b->count)return -EBADMSG;
  for(unsigned i=0;i<b->count;i++){const uint8_t *v=p+14+10*i;if(v[4]>5 || v[5]>ADC_E_LIMIT)return -EBADMSG;b->samples[i]=(struct atb_adc_sample){adc_u32(v),channel_to_poodle(v[4]),v[5],adc_u16(v+6),adc_u16(v+8)};}
  /* Commit tracking only after validating the entire payload. A rejected
   * frame must not install its ID or invalidate a later legitimate stream. */
  if(!tracker.id)tracker.id=id;
  for(unsigned i=0;i<b->count;i++)if(b->samples[i].status)tracker.invalid=true;
  e->value.adc_block.duplicate=b->first<tracker.next;e->value.adc_block.gap=b->first>tracker.next;e->value.adc_block.out_of_order=b->index!=tracker.blocks;
  if(b->first>=tracker.next){tracker.missing+=b->first-tracker.next;tracker.next=b->first+b->count;tracker.received+=b->count;tracker.blocks=b->index+1;}
  else ++tracker.duplicates;
  if(e->value.adc_block.out_of_order)++tracker.order;
  return 0;
 }
 if(f->type!=ADC_EVENT_DONE || f->length!=21 || p[5]>ADC_ERROR || p[6]>ADC_DONE_ERROR || p[19]>ADC_E_LIMIT)return -EBADMSG;
 if(!tracker.id)tracker.id=id;
 e->type=ATB_EVENT_ADC_DONE;struct atb_adc_done *d=&e->value.adc_done.done;
 *d=(struct atb_adc_done){id,adc_u32(p+7),adc_u32(p+11),adc_u32(p+15),(enum atb_adc_state)p[5],(enum atb_adc_outcome)p[6],(enum atb_adc_error)p[19],p[20]!=0};
 e->value.adc_done.received=tracker.received;e->value.adc_done.missing=tracker.missing+(d->transmitted>tracker.next?d->transmitted-tracker.next:0);
 e->value.adc_done.duplicates=tracker.duplicates;e->value.adc_done.out_of_order=tracker.order;
 e->value.adc_done.complete=d->state==ADC_READY && d->outcome==ADC_DONE_OK && !d->error && !d->cancelled && !tracker.invalid && d->expected>0 && tracker.received==d->expected && d->completed==d->expected && d->transmitted==d->expected && !e->value.adc_done.missing && !tracker.duplicates && !tracker.order && (!tracker.expected || tracker.expected==d->expected);
 return 0;
}
