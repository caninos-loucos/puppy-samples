#include "atb1113.h"
#include "atb_client.h"
#include "atb_ble_model.h"
#include "atb_mode.h"
#include <zephyr/sys/util.h>
#include <errno.h>
#include <string.h>
BUILD_ASSERT(ATB_DATA_MAX==PUPPY_BLE_DATA_MAX,"BLE limit drift");
BUILD_ASSERT(ATB_MAX_PAYLOAD==PUPPY_MAX_PAYLOAD,"wire size drift");
BUILD_ASSERT((int)ATB_D0_COUNT==(int)D0_COUNT && (int)ATB_D1_COUNT==(int)D1_COUNT &&
             (int)ATB_D2_COUNT==(int)D2_COUNT && (int)ATB_D3_COUNT==(int)D3_COUNT,"diag drift");
static uint16_t u16(const uint8_t *p) { return p[0]|((uint16_t)p[1]<<8); }
static uint32_t u32(const uint8_t *p) { return u16(p)|((uint32_t)u16(p+2)<<16); }
int atb_api_request(uint8_t type,const uint8_t *p,uint16_t n,struct atb_result *out,
                   uint32_t tag,bool check,uint16_t expected,int fault)
{
    struct puppy_frame f; uint32_t rtt=0;
    memset(out,0,sizeof(*out));
    int rc=atb_command(type,p,n,&f,&rtt,tag,check,expected,fault,&out->generation);
    if (rc) { return rc; }
    if (!f.length || f.length>ATB_MAX_PAYLOAD) { return -EBADMSG; }
    out->type=f.type; out->sequence=f.sequence; out->sent=f.sequence!=0;
    out->status=f.payload[0]; out->length=f.length-1; out->rtt_ms=rtt;
    memcpy(out->data,f.payload+1,out->length);
    return out->status;
}
int atb_ping(const uint8_t *p,size_t n,struct atb_result *out)
{
    struct atb_result tmp; if (!out) { out=&tmp; }
    if (n>255 || (n && !p)) { return -EINVAL; }
    int rc=atb_api_request(PUPPY_PING,p,n,out,0,false,0,-1);
    if (!rc && (out->length!=n || (n && memcmp(out->data,p,n)))) { return -EBADMSG; }
    return rc;
}
int atb_get_info(char *text,size_t capacity,struct atb_result *out)
{
    struct atb_result tmp; if (!out) { out=&tmp; }
    if (!text || !capacity) { return -EINVAL; }
    int rc=atb_api_request(PUPPY_GET_INFO,NULL,0,out,0,false,0,-1);
    if (!rc) {
        if (capacity<=out->length) { text[0]=0; return -ENOSPC; }
        memcpy(text,out->data,out->length); text[out->length]=0;
    }
    return rc;
}
int atb_get_caps(struct atb_caps *caps,struct atb_result *out)
{
    struct atb_result tmp; if (!out) { out=&tmp; }
    if (!caps) { return -EINVAL; }
    int rc=atb_api_request(PUPPY_GET_CAPS,NULL,0,out,0,false,0,-1);
    if (!rc) {
        if (out->length!=6) { return -EBADMSG; }
        caps->bits=u32(out->data); caps->max_payload=u16(out->data+4);
    }
    return rc;
}
int atb_get_diag(uint8_t page,struct atb_diag *diag,struct atb_result *out)
{
    static const uint8_t counts[]={ATB_D0_COUNT,ATB_D1_COUNT,ATB_D2_COUNT,ATB_D3_COUNT,ATB_D4_COUNT};
    struct atb_result tmp; if (!out) { out=&tmp; }
    if (!diag || page>4) { return -EINVAL; }
    int rc=atb_api_request(PUPPY_GET_DIAG,&page,1,out,0,false,0,-1);
    if (!rc) {
        if (out->length!=3+4*counts[page] || out->data[0]!=1 || out->data[1]!=page || out->data[2]!=counts[page]) { return -EBADMSG; }
        memset(diag,0,sizeof(*diag)); diag->version=1; diag->page=page; diag->count=counts[page];
        for (unsigned i=0;i<diag->count;++i) { diag->values[i]=u32(out->data+3+4*i); }
    }
    return rc;
}
int atb_ble_get_state(struct atb_ble_state *state,struct atb_result *out)
{
    struct atb_result tmp; if (!out) { out=&tmp; }
    if (!state) { return -EINVAL; }
    int rc=atb_api_request(PUPPY_BLE_GET_STATE,NULL,0,out,0,false,0,-1);
    if (!rc) {
        rc=atb_decode_state(out->data,out->length,state);
        if (!rc) { state->generation=out->generation; }
    }
    return rc;
}
int atb_ble_get_mode(struct atb_ble_mode_state *state,struct atb_result *out)
{
    struct atb_result tmp; if (!out) out=&tmp;
    if (!state) return -EINVAL;
    int rc=atb_api_request(PUPPY_BLE_GET_MODE,NULL,0,out,0,false,0,-1);
    if (!rc) rc=atb_decode_mode(out->data,out->length,state);
    return rc;
}
int atb_ble_set_mode(enum atb_ble_mode desired,uint32_t *transition_id,struct atb_result *out)
{
    struct atb_result tmp; struct atb_ble_mode_state state;
    uint8_t mode=(uint8_t)desired;
    if (!out) out=&tmp;
    if (desired!=ATB_BLE_MODE_PERIPHERAL && desired!=ATB_BLE_MODE_CENTRAL) return -EINVAL;
    int rc=atb_api_request(PUPPY_BLE_SET_MODE,&mode,1,out,0,false,0,-1);
    if (!rc) {
        rc=atb_decode_mode(out->data,out->length,&state);
        if (!rc && transition_id) *transition_id=state.transition_id;
    }
    return rc;
}
int atb_ble_advertise(bool start,struct atb_result *out)
{
    struct atb_result tmp; if (!out) { out=&tmp; }
    return atb_api_request(start?PUPPY_BLE_ADV_START:PUPPY_BLE_ADV_STOP,NULL,0,out,0,false,0,-1);
}
int atb_ble_disconnect(uint16_t expected,struct atb_result *out)
{
    struct atb_result tmp; if (!out) { out=&tmp; }
    return atb_api_request(PUPPY_BLE_DISCONNECT,NULL,0,out,0,true,expected,-1);
}
static int send(uint16_t sid,const uint8_t *p,size_t n,uint32_t tag,
    struct atb_tx_receipt *receipt,struct atb_result *out,bool check)
{
    struct atb_result tmp; if (!out) { out=&tmp; }
    if (!p || !n || n>ATB_DATA_MAX) { return -EINVAL; }
    uint8_t payload[2+ATB_DATA_MAX]; payload[0]=sid; payload[1]=sid>>8; memcpy(payload+2,p,n);
    int rc=atb_api_request(PUPPY_BLE_SEND,payload,n+2,out,tag,check,0,check?-1:-2);
    if (!rc && receipt) {
        *receipt=(struct atb_tx_receipt){out->sequence,sid,out->generation,tag};
    }
    return rc;
}
int atb_ble_send_session(uint16_t sid,const uint8_t *p,size_t n,uint32_t tag,
    struct atb_tx_receipt *receipt,struct atb_result *out)
{ return send(sid,p,n,tag,receipt,out,true); }
int atb_ble_send(const uint8_t *p,size_t n,uint32_t tag,struct atb_tx_receipt *receipt,struct atb_result *out)
{
    struct atb_pm_state pm;
    if(!atb_pm_cached_state(&pm) && (!pm.confirmed || pm.state!=ATB_PM_READY))return ATB_NOT_READY;
    struct atb_ble_state s; int rc=atb_ble_cached_state(&s);
    if (rc) { return rc; }
    return send(s.session,p,n,tag,receipt,out,true);
}
#if defined(CONFIG_ATB1113_TEST_HOOKS) && CONFIG_ATB1113_TEST_HOOKS
int atb_test_fault(unsigned which)
{
    if (which>2) { return -EINVAL; }
    static const uint8_t p[]={0,0x7e,0x7d,0xff}; struct atb_result out;
    return atb_api_request(PUPPY_PING,p,sizeof(p),&out,0,false,0,which);
}
int atb_test_send_session(uint16_t sid,const uint8_t *p,size_t n,struct atb_result *out)
{ return send(sid,p,n,0,NULL,out,false); }
#endif
