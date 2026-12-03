#include "atb_mode.h"
#include <errno.h>
static uint32_t u32(const uint8_t *p)
{
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
int atb_decode_mode(const uint8_t *p,size_t n,struct atb_ble_mode_state *s)
{
    if(!p || !s || n!=PUPPY_BLE_MODE_STATE_SIZE) return -EBADMSG;
    if(p[0]<ATB_BLE_MODE_PERIPHERAL || p[0]>ATB_BLE_MODE_CENTRAL ||
       p[1]>ATB_BLE_MODE_CENTRAL || p[2]>ATB_BLE_MODE_CENTRAL ||
       p[3]>ATB_BLE_MODE_FAILED || !u32(p+4) || p[16]>ATB_STALE_SESSION ||
       (p[3]==ATB_BLE_MODE_TRANSITIONING && p[2]==ATB_BLE_MODE_NONE) ||
       (p[3]!=ATB_BLE_MODE_TRANSITIONING && p[2]!=ATB_BLE_MODE_NONE)) return -EBADMSG;
    *s=(struct atb_ble_mode_state){.valid=true,.selected=p[0],.active=p[1],
        .requested=p[2],.phase=p[3],.generation=u32(p+4),
        .transition_id=u32(p+8),.last_error=(int32_t)u32(p+12),
        .last_status=p[16]};
    return 0;
}
