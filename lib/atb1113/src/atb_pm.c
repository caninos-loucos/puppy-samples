#include "atb1113.h"
#include "atb_client.h"
#include "puppy_pm.h"
#include <errno.h>
#include <zephyr/sys/util.h>
BUILD_ASSERT(PUPPY_PM_STATE_SIZE==8+4*ATB_PM_COUNTER_COUNT,"PM schema drift");
BUILD_ASSERT((int)ATB_PM_FAULT==(int)PM_FAULT,"PM state drift");
#include <string.h>
K_MUTEX_DEFINE(pm_operation);
static uint32_t get32(const uint8_t *p) {return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
int atb_pm_decode(const uint8_t *p,size_t n,struct atb_pm_state *s)
{
    if(n!=PUPPY_PM_STATE_SIZE || p[0]!=1 || p[1]>ATB_PM_FAULT)return -EBADMSG;
    memset(s,0,sizeof(*s));s->confirmed=true;s->state=p[1];s->flags=p[2]|((uint16_t)p[3]<<8);
    s->error=(int32_t)get32(p+4);
    for(unsigned i=0;i<ATB_PM_COUNTER_COUNT;i++)s->counters[i]=get32(p+8+4*i);
    return 0;
}
static int query(uint8_t type,struct atb_pm_state *state,struct atb_result *result)
{
    struct atb_result temp;if(!result)result=&temp;
    memset(state,0,sizeof(*state));
    int rc=atb_api_request(type,NULL,0,result,0,false,0,-1);
    if(result->length==PUPPY_PM_STATE_SIZE){
        int decoded=atb_pm_decode(result->data,result->length,state);
        if(!rc && decoded){atb_pm_mark_unknown();return decoded;}
    }else if(!rc){atb_pm_mark_unknown();return -EBADMSG;}
    if(rc<0) { atb_pm_mark_unknown();(void)atb_pm_cached_state(state);state->confirmed=false; }
    return rc;
}
int atb_pm_get_state(struct atb_pm_state *state,struct atb_result *r)
{ if(!state)return -EINVAL;return query(PUPPY_PM_GET_STATE,state,r); }
static int transition(uint8_t type,struct atb_pm_state *state,struct atb_result *r)
{
    struct atb_pm_state local;if(!state)state=&local;
    if(k_is_in_isr())return -EWOULDBLOCK;
    if(k_mutex_lock(&pm_operation,K_NO_WAIT))return -EBUSY;
    memset(state,0,sizeof(*state));
    int rc=query(type,state,r);
    /* ACK means quiescent/arming, not WFI. Confirm the remote logical state.
     * No retry of WAKE/SLEEP, no holding client/model locks over waits. */
    uint32_t started=k_uptime_get_32();
    while(!rc && type==PUPPY_PM_SLEEP && state->state==ATB_PM_ARMING){
        if((uint32_t)(k_uptime_get_32()-started)>=750u){rc=-ETIMEDOUT;break;}
        k_msleep(10);
        rc=atb_pm_get_state(state,NULL);
    }
    if(!rc && state->state!=(type==PUPPY_PM_WAKE?ATB_PM_READY:ATB_PM_DORMANT_IDLE))rc=-EIO;
    if(rc==-ETIMEDOUT){state->confirmed=false;atb_pm_mark_unknown();}
    else if(rc<0 && !state->confirmed)atb_pm_mark_unknown();
    k_mutex_unlock(&pm_operation);return rc;
}
int atb_pm_wake(struct atb_pm_state *s,struct atb_result *r){return transition(PUPPY_PM_WAKE,s,r);}
int atb_pm_sleep(struct atb_pm_state *s,struct atb_result *r){return transition(PUPPY_PM_SLEEP,s,r);}
