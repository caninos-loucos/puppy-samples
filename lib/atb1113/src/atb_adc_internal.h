#ifndef ATB_ADC_INTERNAL_H
#define ATB_ADC_INTERNAL_H
#include "atb1113.h"
#include "puppy_protocol.h"
void atb_adc_reset_model(void);
void atb_adc_reply_model(const struct puppy_frame *);
int atb_adc_event_model(const struct puppy_frame *,struct atb_event *);
int atb_adc_ack_block(uint32_t id,uint32_t index);
#endif
