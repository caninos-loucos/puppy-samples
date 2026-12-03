#ifndef ATB_CLIENT_INTERNAL_H
#define ATB_CLIENT_INTERNAL_H
#include "atb_protocol.h"
#include "atb1113.h"
int atb_command(uint8_t type,const uint8_t *payload,uint16_t length,
    struct puppy_frame *reply,uint32_t *rtt,uint32_t tag,bool check_ble,uint16_t expected,int fault,uint32_t *generation);
int atb_api_request(uint8_t type,const uint8_t *p,uint16_t n,struct atb_result *out,
    uint32_t tag,bool check,uint16_t expected,int fault);
int atb_pm_decode(const uint8_t *p,size_t n,struct atb_pm_state *state);
void atb_pm_mark_unknown(void);
#endif
