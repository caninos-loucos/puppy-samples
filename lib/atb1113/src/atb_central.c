#include "atb1113.h"
#include "atb_client.h"
#include "wire/ble_central.h"
#include <errno.h>
#include <string.h>

static void wr16(uint8_t *p,uint16_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);}
static uint16_t rd16(const uint8_t *p){return (uint16_t)p[0]|((uint16_t)p[1]<<8);}
static int request(uint8_t type,const uint8_t *p,uint16_t n,struct atb_result *out)
{ struct atb_result tmp;if(!out)out=&tmp;return atb_api_request(type,p,n,out,0,false,0,-1); }
static int accepted(uint8_t type,const uint8_t *p,uint16_t n,uint16_t *id,struct atb_result *out)
{
    struct atb_result tmp;
    if(!out) out=&tmp;
    int rc=request(type,p,n,out);
    if(!rc){if(out->length<2)return -EBADMSG;if(id)*id=rd16(out->data);}
    return rc;
}
static void address_to_wire(uint8_t *p,const struct atb_ble_address *a)
{p[0]=(uint8_t)a->type;for(unsigned i=0;i<6;i++)p[i+1]=a->bytes[5-i];}
static void address_from_wire(struct atb_ble_address *a,const uint8_t *p)
{a->type=(enum atb_ble_address_type)p[0];for(unsigned i=0;i<6;i++)a->bytes[i]=p[6-i];}
int atb_ble_uuid_from_string(const char *s,struct atb_ble_uuid *u)
{
    if(!s||!u) return -EINVAL;
    size_t n=strlen(s);
    memset(u,0,sizeof(*u));
    if(n==4){
        unsigned v=0;
        for(unsigned i=0;i<4;i++){
            char c=s[i];
            unsigned d=c>='0'&&c<='9'?(unsigned)(c-'0'):
                c>='a'&&c<='f'?(unsigned)(c-'a'+10):
                c>='A'&&c<='F'?(unsigned)(c-'A'+10):16;
            if(d>15) return -EINVAL;
            v=(v<<4)|d;
        }
        u->length=2;u->bytes[0]=(uint8_t)v;u->bytes[1]=(uint8_t)(v>>8);
        return 0;
    }
    if(n!=36) return -EINVAL;
    unsigned j=0;uint8_t b[16];
    for(unsigned i=0;i<n;){
        if(i==8||i==13||i==18||i==23){if(s[i++]!='-')return -EINVAL;continue;}
        if(i+1>=n||j>=16)return -EINVAL;
        unsigned v=0;
        for(unsigned k=0;k<2;k++){
            char c=s[i++];
            unsigned d=c>='0'&&c<='9'?(unsigned)(c-'0'):
                c>='a'&&c<='f'?(unsigned)(c-'a'+10):
                c>='A'&&c<='F'?(unsigned)(c-'A'+10):16;
            if(d>15)return -EINVAL;
            v=(v<<4)|d;
        }
        b[j++]=(uint8_t)v;
    }
    if(j!=16)return -EINVAL;
    u->length=16;
    for(unsigned i=0;i<16;i++)u->bytes[i]=b[15-i];
    return 0;
}
bool atb_ble_uuid_equal(const struct atb_ble_uuid *a,const struct atb_ble_uuid *b)
{return a&&b&&(a->length==2||a->length==16)&&a->length==b->length&&!memcmp(a->bytes,b->bytes,a->length);}
int atb_central_scan_start(const struct atb_central_scan_config *c,uint16_t *id,struct atb_result *out)
{
    if(!c||c->duration_s>3600||(c->filter_name&&(!c->name||!strlen(c->name)||strlen(c->name)>24))||
       (c->name&&!c->filter_name)||
       (c->filter_address&&c->address.type>ATB_BLE_ADDR_RANDOM)||
       (c->filter_uuid&&(!c->uuid.length||(c->uuid.length!=2&&c->uuid.length!=16)))||
       ((c->interval||c->window)&&((c->interval<4||c->interval>0x4000||c->window<4||c->window>0x4000||c->window>c->interval))))return -EINVAL;
    uint8_t p[10+1+1+6+1+24+1+16];size_t n=0;uint8_t flags=(c->active?1u:0u)|(c->duplicates?2u:0u),ff=(c->filter_name?1u:0u)|(c->filter_address?2u:0u)|(c->filter_rssi?4u:0u)|(c->filter_uuid?8u:0u)|(c->filter_connectable?16u:0u);
    p[n++]=flags;wr16(p+n,c->duration_s);n+=2;wr16(p+n,c->interval);n+=2;wr16(p+n,c->window);n+=2;wr16(p+n,c->max_results);n+=2;p[n++]=ff;p[n++]=(uint8_t)c->rssi_min;
    if(c->filter_address)address_to_wire(p+n,&c->address);else memset(p+n,0,7);n+=7;
    size_t nl=c->filter_name?strlen(c->name):0;p[n++]=(uint8_t)nl;if(nl){memcpy(p+n,c->name,nl);n+=nl;}
    uint8_t ul=c->filter_uuid?c->uuid.length:0;p[n++]=ul;if(ul){memcpy(p+n,c->uuid.bytes,ul);n+=ul;}
    return accepted(PUPPY_CENTRAL_SCAN_START,p,(uint16_t)n,id,out);
}
int atb_central_scan_stop(struct atb_result *out){return request(PUPPY_CENTRAL_SCAN_STOP,NULL,0,out);}
int atb_central_connect(const struct atb_ble_address *a,uint16_t timeout,uint16_t *id,struct atb_result *out)
{if(!a||a->type>ATB_BLE_ADDR_RANDOM||!timeout||timeout>30)return -EINVAL;uint8_t p[9];address_to_wire(p,a);wr16(p+7,timeout);return accepted(PUPPY_CENTRAL_CONNECT,p,sizeof(p),id,out);}
int atb_central_connect_cancel(struct atb_result *out){return request(PUPPY_CENTRAL_CONNECT_CANCEL,NULL,0,out);}
int atb_central_disconnect(uint16_t session,struct atb_result *out)
{if(!session)return -EINVAL;uint8_t p[2];wr16(p,session);return request(PUPPY_CENTRAL_DISCONNECT,p,2,out);}
int atb_central_get_state(struct atb_central_state *s,struct atb_result *out)
{
    struct atb_result tmp;if(!out)out=&tmp;if(!s)return -EINVAL;int rc=request(PUPPY_CENTRAL_GET_STATE,NULL,0,out);if(rc)return rc;
    if(out->length!=PUPPY_CENTRAL_STATE_SIZE||out->data[0]>ATB_CENTRAL_DISCONNECTING)return -EBADMSG;
    memset(s,0,sizeof(*s));s->state=(enum atb_central_phase)out->data[0];s->scan_stop_pending=out->data[1]!=0;s->connect_cancel_pending=out->data[2]!=0;s->scan_operation=rd16(out->data+3);s->connect_operation=rd16(out->data+5);s->session=rd16(out->data+7);s->generation=(uint32_t)out->data[9]|((uint32_t)out->data[10]<<8)|((uint32_t)out->data[11]<<16)|((uint32_t)out->data[12]<<24);address_from_wire(&s->address,out->data+13);s->last_status=out->data[20];s->last_reason=out->data[21];s->sdk_error=(int32_t)((uint32_t)out->data[22]|((uint32_t)out->data[23]<<8)|((uint32_t)out->data[24]<<16)|((uint32_t)out->data[25]<<24));
    /* Firmware state is 27 bytes; final byte is reserved for forward compatibility. */
    return 0;
}
int atb_central_get_diag(struct atb_central_diag *d,struct atb_result *out)
{struct atb_result tmp;if(!out)out=&tmp;if(!d)return -EINVAL;int rc=request(PUPPY_CENTRAL_GET_DIAG,NULL,0,out);if(rc)return rc;if(out->length!=ATB_CENTRAL_DIAG_COUNT*4)return -EBADMSG;for(unsigned i=0;i<ATB_CENTRAL_DIAG_COUNT;i++)d->values[i]=(uint32_t)out->data[i*4]|((uint32_t)out->data[i*4+1]<<8)|((uint32_t)out->data[i*4+2]<<16)|((uint32_t)out->data[i*4+3]<<24);return 0;}
int atb_gatt_discover(uint16_t sid,enum atb_gatt_kind k,uint16_t start,uint16_t end,const struct atb_ble_uuid *u,uint16_t *id,struct atb_result *out)
{if(!sid||k>ATB_GATT_DESCRIPTOR||!start||end<start||(u&&u->length!=2&&u->length!=16))return -EINVAL;uint8_t p[24];wr16(p,sid);p[2]=(uint8_t)k;wr16(p+3,start);wr16(p+5,end);p[7]=u?u->length:0;if(u)memcpy(p+8,u->bytes,u->length);return accepted(PUPPY_CENTRAL_GATT_DISCOVER,p,(uint16_t)(8+p[7]),id,out);}
int atb_gatt_read(uint16_t sid,uint16_t h,uint16_t off,uint16_t *id,struct atb_result *out)
{if(!sid||!h)return -EINVAL;uint8_t p[6];wr16(p,sid);wr16(p+2,h);wr16(p+4,off);return accepted(PUPPY_CENTRAL_GATT_READ,p,6,id,out);}
static int write_common(uint8_t cmd,uint16_t sid,uint16_t h,uint16_t off,const uint8_t *d,size_t n,uint16_t *id,struct atb_result *out)
{if(!sid||!h||!d||!n||n>248)return -EINVAL;uint8_t p[255];wr16(p,sid);wr16(p+2,h);wr16(p+4,off);p[6]=(uint8_t)n;memcpy(p+7,d,n);return accepted(cmd,p,(uint16_t)(7+n),id,out);}
int atb_gatt_write(uint16_t s,uint16_t h,uint16_t o,const uint8_t *d,size_t n,uint16_t *id,struct atb_result *r){return write_common(PUPPY_CENTRAL_GATT_WRITE,s,h,o,d,n,id,r);}
int atb_gatt_write_no_rsp(uint16_t s,uint16_t h,const uint8_t *d,size_t n,uint16_t *id,struct atb_result *r){return write_common(PUPPY_CENTRAL_GATT_WRITE_NO_RSP,s,h,0,d,n,id,r);}
int atb_gatt_subscribe(uint16_t sid,uint16_t vh,uint16_t ch,bool indicate,uint16_t *id,struct atb_result *out)
{if(!sid||!vh||!ch)return -EINVAL;uint8_t p[7];wr16(p,sid);wr16(p+2,vh);wr16(p+4,ch);p[6]=indicate?2:1;return accepted(PUPPY_CENTRAL_GATT_SUBSCRIBE,p,7,id,out);}
int atb_gatt_unsubscribe(uint16_t sid,uint16_t sub,uint16_t *id,struct atb_result *out)
{if(!sid||!sub)return -EINVAL;uint8_t p[4];wr16(p,sid);wr16(p+2,sub);return accepted(PUPPY_CENTRAL_GATT_UNSUBSCRIBE,p,4,id,out);}
int atb_gatt_get_mtu(uint16_t sid,uint16_t *mtu,struct atb_result *out)
{struct atb_result tmp;if(!out)out=&tmp;if(!sid||!mtu)return -EINVAL;uint8_t p[2];wr16(p,sid);int rc=request(PUPPY_CENTRAL_GATT_GET_MTU,p,2,out);if(rc)return rc;if(out->length!=4||rd16(out->data)!=sid)return -EBADMSG;*mtu=rd16(out->data+2);return 0;}
int atb_gatt_exchange_mtu(uint16_t sid,uint16_t *id,struct atb_result *out)
{if(!sid)return -EINVAL;uint8_t p[2];wr16(p,sid);return accepted(PUPPY_CENTRAL_GATT_EXCHANGE_MTU,p,2,id,out);}
int atb_gatt_get_state(struct atb_gatt_state *s,struct atb_result *out)
{struct atb_result tmp;if(!out)out=&tmp;if(!s)return -EINVAL;int rc=request(PUPPY_CENTRAL_GATT_GET_STATE,NULL,0,out);if(rc)return rc;if(out->length!=27)return -EBADMSG;const uint8_t*p=out->data;memset(s,0,sizeof(*s));s->busy=p[0];s->operation=p[1];s->operation_id=rd16(p+2);s->session=rd16(p+4);s->generation=(uint32_t)p[6]|((uint32_t)p[7]<<8)|((uint32_t)p[8]<<16)|((uint32_t)p[9]<<24);s->canceling=p[10];s->subscriptions=p[11];s->dropped=(uint32_t)p[12]|((uint32_t)p[13]<<8)|((uint32_t)p[14]<<16)|((uint32_t)p[15]<<24);s->terminal_overflow=(uint32_t)p[16]|((uint32_t)p[17]<<8)|((uint32_t)p[18]<<16)|((uint32_t)p[19]<<24);s->last_operation_id=rd16(p+20);s->last_operation=p[22];s->last_status=p[23];s->last_att_error=p[24];s->subscription_limit=p[25];s->queue_high_water=p[26];return 0;}
