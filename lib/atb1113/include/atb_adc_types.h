/* ADC UART API v1 plus Puppy public models; shared wire definitions are checked semantically. */
#ifndef ATB_ADC_TYPES_H
#define ATB_ADC_TYPES_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define ADC_API_VERSION 1u
#define ADC_GET_CAPS 0x30u
#define ADC_GET_CONFIG 0x31u
#define ADC_GET_STATUS 0x32u
#define ADC_CONFIG 0x33u
#define ADC_START 0x34u
#define ADC_STOP 0x35u
#define ADC_READ 0x36u
#define ADC_SCAN 0x37u
#define ADC_CANCEL 0x38u
#define ADC_ACK 0x39u
#define ADC_STREAM_START 0x3au
#define ADC_STREAM_STOP 0x3bu
#define ADC_STREAM_STATS 0x3cu
#define ADC_EVENT_DATA 0xe4u
#define ADC_EVENT_DONE 0xe5u
#define ADC_EVENT_STREAM_DATA 0xe6u
#define ADC_STREAM_BLOCK_SAMPLES 80u
#define ADC_STREAM_STATS_SIZE 120u
#define ADC_STREAM_PERIOD_MIN_US 500u
#define ADC_STREAM_PERIOD_MAX_US 60000u
#define ADC_MASK 0x3fu
#define ADC_BLOCK_MAX 16u
#define ADC_CONFIG_SIZE 18u
#define ADC_STATUS_SIZE 24u
#define ADC_CAPS_SIZE 24u
#define ADC_MAX_SCANS 10000u
#define ADC_MAX_SAMPLES 60000u
#define ADC_MAX_JOB_MS 120000u
#define ADC_STREAM_MS 5000u
#define ADC_MIN_TIMEOUT_MS 10u
#define ADC_MAX_TIMEOUT_MS 200u
#define ADC_MAX_SETTLE_MS 20u
enum atb_adc_state { ADC_DISABLED, ADC_READY, ADC_BUSY, ADC_ERROR };
enum atb_adc_error { ADC_E_OK, ADC_E_ARGUMENT, ADC_E_UNSUPPORTED, ADC_E_PM,
 ADC_E_NOT_STARTED, ADC_E_TIMEOUT, ADC_E_CANCELLED, ADC_E_HARDWARE,
 ADC_E_TRANSPORT, ADC_E_STOP, ADC_E_LIMIT };
enum atb_adc_outcome { ADC_DONE_OK, ADC_DONE_CANCELLED, ADC_DONE_ERROR };
struct atb_adc_config {
 /* Public masks/indexed AVG entries use PoodleToy A0..A5 numbering. */
 uint8_t mask,clock_source,clock_divider,ibias_buf,ibias_adc,reference,scal_mask,avg[6];
 uint16_t timeout_ms,settle_ms;
};
struct atb_adc_caps {
 uint8_t version,channels,mask,clocks,dividers,avg_modes,scal_modes,references;
 uint32_t max_samples,max_job_ms;
 uint16_t max_scans,min_timeout_ms,max_timeout_ms,max_settle_ms;
 bool cancellation,ack_flow;
};
struct atb_adc_status {
 enum atb_adc_state state;
 bool enabled,busy,cancel_requested;
 uint32_t id,expected,completed,transmitted;
 enum atb_adc_error error;
};
/* Typed API samples report PoodleToy A0..A5 channel numbers. */
struct atb_adc_sample { uint32_t scan; uint8_t channel,status; uint16_t raw,elapsed_ms; };
struct atb_adc_block {
 uint32_t id,index,first;
 uint8_t count;
 struct atb_adc_sample samples[ADC_BLOCK_MAX];
};
struct atb_adc_done {
 uint32_t id,expected,completed,transmitted;
 enum atb_adc_state state;
 enum atb_adc_outcome outcome;
 enum atb_adc_error error;
 bool cancelled;
};
struct atb_adc_stream_start { uint32_t id; uint16_t period_us; uint8_t channel,block_samples,warmup,avg,transmit; };
struct atb_adc_stream_block {
 uint32_t id,sequence,first_slot;
 uint8_t count,channel;
 uint16_t raw[ADC_STREAM_BLOCK_SAMPLES];
 uint32_t slot[ADC_STREAM_BLOCK_SAMPLES];
};
struct atb_adc_stream_stats {
 uint32_t id,period_us,attempted,completed,missed_deadlines,timeouts,errors,over_period;
 uint32_t overflow_samples,blocks_generated,blocks_transmitted,samples_transmitted;
 uint32_t conversion_min_cycles,conversion_max_cycles,jitter_min_cycles,jitter_max_cycles;
 uint32_t interval_min_cycles,interval_max_cycles,raw_min,raw_max,discarded_on_stop;
 uint64_t conversion_total_cycles,jitter_total_cycles,interval_total_cycles,raw_sum;
 uint8_t active,channel; /* channel is A0..A5 */
};
static inline uint16_t adc_u16(const uint8_t *p) { return p[0]|((uint16_t)p[1]<<8); }
static inline uint32_t adc_u32(const uint8_t *p) { return adc_u16(p)|((uint32_t)adc_u16(p+2)<<16); }
static inline void adc_p16(uint8_t *p,uint16_t v) { p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8); }
static inline void adc_p32(uint8_t *p,uint32_t v) { adc_p16(p,(uint16_t)v);adc_p16(p+2,(uint16_t)(v>>16)); }
static inline void adc_config_encode(uint8_t *p,const struct atb_adc_config *c) {
 p[0]=1;p[1]=c->mask;p[2]=c->clock_source;p[3]=c->clock_divider;p[4]=c->ibias_buf;
 p[5]=c->ibias_adc;p[6]=c->reference;p[7]=c->scal_mask;
 for(unsigned i=0;i<6;i++)p[8+i]=c->avg[i];
 adc_p16(p+14,c->timeout_ms);adc_p16(p+16,c->settle_ms);
}
static inline bool adc_config_decode(const uint8_t *p,size_t n,struct atb_adc_config *c) {
 if(n!=18 || p[0]!=1)return false;
 c->mask=p[1];c->clock_source=p[2];c->clock_divider=p[3];c->ibias_buf=p[4];
 c->ibias_adc=p[5];c->reference=p[6];c->scal_mask=p[7];
 for(unsigned i=0;i<6;i++)c->avg[i]=p[8+i];
 c->timeout_ms=adc_u16(p+14);c->settle_ms=adc_u16(p+16);return true;
}
static inline void adc_status_encode(uint8_t *p,const struct atb_adc_status *s) {
 p[0]=1;p[1]=(uint8_t)s->state;p[2]=s->enabled;p[3]=s->busy;p[4]=s->cancel_requested;
 p[5]=(uint8_t)s->error;p[6]=p[7]=0;
 adc_p32(p+8,s->id);adc_p32(p+12,s->expected);adc_p32(p+16,s->completed);adc_p32(p+20,s->transmitted);
}
static inline bool adc_status_decode(const uint8_t *p,size_t n,struct atb_adc_status *s) {
 if(n!=24 || p[0]!=1 || p[1]>ADC_ERROR || p[5]>ADC_E_LIMIT)return false;
 s->state=(enum atb_adc_state)p[1];s->enabled=p[2]!=0;s->busy=p[3]!=0;s->cancel_requested=p[4]!=0;
 s->error=(enum atb_adc_error)p[5];s->id=adc_u32(p+8);s->expected=adc_u32(p+12);
 s->completed=adc_u32(p+16);s->transmitted=adc_u32(p+20);return true;
}
#endif
