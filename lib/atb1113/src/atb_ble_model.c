#include "atb_ble_model.h"
#include "ble_service.h"
#include <errno.h>
#include <string.h>
#include "ble_central.h"
static uint16_t u16(const uint8_t *p) { return p[0]|((uint16_t)p[1]<<8); }
static uint32_t u32(const uint8_t *p) { return u16(p)|((uint32_t)u16(p+2)<<16); }
static void address_from_wire(struct atb_ble_address *a,const uint8_t *p)
{
    a->type=(enum atb_ble_address_type)p[0];
    for(unsigned i=0;i<6;i++)a->bytes[i]=p[6-i];
}
int atb_decode_state(const uint8_t *p,size_t n,struct atb_ble_state *s)
{
    if (!p || !s || n!=22) { return -EBADMSG; }
    *s=(struct atb_ble_state){.valid=true,.reason=p[0],.flags=p[1],
        .session=u16(p+2),.mtu=u16(p+4),.data_max=u16(p+6),.rx_free=p[8],.tx_free=p[9],
        .control_dropped=u32(p+10),.rx_rejected=u32(p+14),.error=(int32_t)u32(p+18)};
    if (s->data_max>ATB_DATA_MAX) { return -EBADMSG; }
    return 0;
}
void atb_model_init(struct atb_ble_model *m) { memset(m,0,sizeof(*m)); m->generation=1; }
unsigned int atb_model_pending(const struct atb_ble_model *m)
{
    unsigned n=0; for (unsigned i=0;i<8;++i) { n+=m->jobs[i].used; } return n;
}
int atb_model_reserve(struct atb_ble_model *m,uint16_t seq,uint16_t session,uint32_t tag)
{
    /* A timed-out job may survive sequence wrap; never alias its receipt. */
    for (unsigned i=0;i<8;++i) {
        if (m->jobs[i].used && m->jobs[i].receipt.sequence==seq) { return ATB_BUSY; }
    }
    for (unsigned i=0;i<8;++i) {
        if (!m->jobs[i].used) {
            m->jobs[i].used=true;
            m->jobs[i].receipt=(struct atb_tx_receipt){seq,session,m->generation,tag}; return 0;
        }
    }
    return ATB_BUSY;
}
void atb_model_rejected(struct atb_ble_model *m,uint16_t seq)
{
    for (unsigned i=0;i<8;++i) { if (m->jobs[i].used && m->jobs[i].receipt.sequence==seq) { m->jobs[i].used=false; } }
}
int atb_model_event(struct atb_ble_model *m,const struct puppy_frame *f,struct atb_event *e)
{
    memset(e,0,sizeof(*e)); e->sequence=f->sequence; e->wire_type=f->type;
    e->wire_length=f->length; e->generation=m->generation;
    if (f->length>ATB_MAX_PAYLOAD) { ++m->invalid; return -EBADMSG; }
    memcpy(e->wire_data,f->payload,f->length);
    const uint8_t *p=f->payload;
    if (f->type==PUPPY_EVT_BLE_STATE) {
        struct atb_ble_state s;
        if (atb_decode_state(p,f->length,&s)) { ++m->invalid; return -EBADMSG; }
        e->type=ATB_EVENT_STATE;
        if (s.reason==ATB_BLE_INIT) {
            e->invalidated_jobs=atb_model_pending(m);
            memset(m->jobs,0,sizeof(m->jobs)); ++m->generation;
        } else if (m->state.valid && s.reason==ATB_BLE_LINK_DOWN && s.session!=m->state.session) {
            ++m->stale; return 1;
        }
        s.generation=m->generation; m->state=s; e->generation=m->generation; e->value.state=s;
    } else if (f->type==PUPPY_EVT_BLE_RX) {
        if (f->length<2 || f->length>2+ATB_DATA_MAX) { ++m->invalid; return -EBADMSG; }
        e->type=ATB_EVENT_RX; e->value.rx.session=u16(p); e->value.rx.length=f->length-2;
        if (m->state.valid && (!(m->state.flags&ATB_CONNECTED) || m->state.session!=u16(p))) { ++m->stale; return 1; }
        memcpy(e->value.rx.data,p+2,f->length-2);
    } else if (f->type==PUPPY_EVT_BLE_TX_DONE) {
        if (f->length!=9 || p[4]>ATB_TX_MTU) { ++m->invalid; return -EBADMSG; }
        e->type=ATB_EVENT_TX_DONE;
        e->value.tx.receipt=(struct atb_tx_receipt){u16(p),u16(p+2),m->generation,0};
        e->value.tx.result=p[4]; e->value.tx.sdk_error=(int32_t)u32(p+5);
        for (unsigned i=0;i<8;++i) {
            if (m->jobs[i].used && m->jobs[i].receipt.sequence==u16(p) && m->jobs[i].receipt.session==u16(p+2)) {
                e->value.tx.receipt=m->jobs[i].receipt; e->value.tx.matched=true; m->jobs[i].used=false; break;
            }
        }
        if (!e->value.tx.matched) { ++m->unknown; e->stale=true; }
    } else if (f->type==PUPPY_EVT_BLE_OVERFLOW && f->length==4) {
        e->type=ATB_EVENT_OVERFLOW; e->value.control_dropped=u32(p);
    } else if(f->type>=PUPPY_EVT_CENTRAL_DEVICE_FOUND && f->type<=PUPPY_EVT_CENTRAL_GATT_MTU) {
        struct atb_central_event *c=&e->value.central; size_t n=f->length;
        e->type=ATB_EVENT_CENTRAL; c->generation=m->central.generation;
        switch(f->type) {
        case PUPPY_EVT_CENTRAL_DEVICE_FOUND:
            if(n<15)goto central_bad;
            c->kind=ATB_CENTRAL_EVENT_DEVICE_FOUND;c->operation_id=u16(p);c->address.type=(enum atb_ble_address_type)p[2];
            if(c->address.type>ATB_BLE_ADDR_RANDOM)goto central_bad;
            address_from_wire(&c->address,p+2);c->rssi=(int8_t)p[9];c->adv_type=p[10];c->connectable=p[11];c->flags=p[12];
            c->name_length=p[13];if(c->name_length>ATB_CENTRAL_NAME_MAX || n<15u+c->name_length)goto central_bad;
            c->name_offset=14u;c->ad_offset=(uint8_t)(15u+c->name_length);
            c->ad_length=p[14u+c->name_length];if(c->ad_length>ATB_CENTRAL_AD_MAX || n!=15u+c->name_length+c->ad_length)goto central_bad;
            c->data_offset=c->ad_offset;c->data_length=c->ad_length;
            /* The AD bytes follow the variable-length name in the retained wire copy. */
            break;
        case PUPPY_EVT_CENTRAL_SCAN_DONE:
            if(n!=11) goto central_bad;
            c->kind=ATB_CENTRAL_EVENT_SCAN_DONE;
            c->operation_id=u16(p); c->reason=p[2]; c->advertisements=u32(p+3);
            c->reported=u16(p+7); c->dropped=u16(p+9);
            m->central.state=ATB_CENTRAL_IDLE; m->central.scan_operation=0;
            break;
        case PUPPY_EVT_CENTRAL_CONNECTED:
            if(n!=15) goto central_bad;
            c->kind=ATB_CENTRAL_EVENT_CONNECTED; c->operation_id=u16(p); c->session=u16(p+2);
            address_from_wire(&c->address,p+4);
            if(c->address.type>ATB_BLE_ADDR_RANDOM) goto central_bad;
            c->generation=u32(p+11);
            m->central.state=ATB_CENTRAL_CONNECTED; m->central.session=c->session;
            m->central.connect_operation=c->operation_id; m->central.generation=c->generation;
            m->central.address=c->address;
            break;
        case PUPPY_EVT_CENTRAL_CONNECT_FAILED:
            if(n!=4) goto central_bad;
            c->kind=ATB_CENTRAL_EVENT_CONNECT_FAILED; c->operation_id=u16(p);
            c->reason=p[2]; c->status=p[3]; m->central.state=ATB_CENTRAL_IDLE;
            m->central.connect_operation=0;
            break;
        case PUPPY_EVT_CENTRAL_DISCONNECTED:
            if(n!=15) goto central_bad;
            c->kind=ATB_CENTRAL_EVENT_DISCONNECTED; c->session=u16(p); c->reason=p[2]; c->status=p[3];
            address_from_wire(&c->address,p+4);
            if(c->address.type>ATB_BLE_ADDR_RANDOM) goto central_bad;
            c->generation=u32(p+11);
            m->central.state=ATB_CENTRAL_IDLE; m->central.session=0;
            m->central.connect_operation=0; m->central.generation=c->generation;
            memset(&m->gatt,0,sizeof(m->gatt));
            memset(m->subscription_ids,0,sizeof(m->subscription_ids));
            break;
        case PUPPY_EVT_CENTRAL_GATT_RESULT:
            if(n<13) goto central_bad;
            c->kind=ATB_CENTRAL_EVENT_GATT_RESULT; c->operation_id=u16(p); c->session=u16(p+2);
            c->attribute_type=p[4]; c->handle=u16(p+5); c->start_handle=u16(p+7);
            c->end_handle=u16(p+9); c->properties=p[11]; c->uuid_length=p[12];
            if((c->uuid_length!=2&&c->uuid_length!=16)||n!=13u+c->uuid_length) goto central_bad;
            c->uuid.length=c->uuid_length; memcpy(c->uuid.bytes,p+13,c->uuid_length);
            c->data_offset=13; c->data_length=c->uuid_length;
            break;
        case PUPPY_EVT_CENTRAL_GATT_DONE:
            if(n!=8) goto central_bad;
            c->kind=ATB_CENTRAL_EVENT_GATT_DONE; c->operation_id=u16(p); c->session=u16(p+2);
            c->attribute_type=p[4]; c->status=p[5]; c->att_error=p[6];
            m->gatt.busy=false; m->gatt.operation=ATB_GATT_OP_NONE;
            m->gatt.operation_id=c->operation_id; m->gatt.session=c->session;
            m->gatt.last_operation_id=c->operation_id; m->gatt.last_operation=c->attribute_type;
            m->gatt.last_status=c->status; m->gatt.last_att_error=c->att_error;
            break;
        case PUPPY_EVT_CENTRAL_GATT_READ_DATA:
            if(n<8||p[6]>ATB_CENTRAL_VALUE_MAX||n!=8u+p[6]) goto central_bad;
            c->kind=ATB_CENTRAL_EVENT_GATT_READ_DATA; c->operation_id=u16(p);
            c->session=u16(p+2); c->offset=u16(p+4); c->data_length=p[6]; c->data_offset=8;
            break;
        case PUPPY_EVT_CENTRAL_GATT_SUBSCRIPTION:
            if(n!=9) goto central_bad;
            c->kind=ATB_CENTRAL_EVENT_GATT_SUBSCRIPTION; c->subscription_id=u16(p);
            c->session=u16(p+2); c->handle=u16(p+4); c->action=p[6];
            c->status=p[7]; c->mode=p[8];
            if(c->action==1&&c->status==0) {
                unsigned i; for(i=0;i<ATB_GATT_SUBSCRIPTION_LIMIT;i++) if(!m->subscription_ids[i]) break;
                if(i<ATB_GATT_SUBSCRIPTION_LIMIT) {m->subscription_ids[i]=c->subscription_id;m->gatt.subscriptions|=(uint8_t)(1u<<i);}
            } else if(c->action==2&&c->status==0) {
                for(unsigned i=0;i<ATB_GATT_SUBSCRIPTION_LIMIT;i++) if(m->subscription_ids[i]==c->subscription_id) {
                    m->subscription_ids[i]=0;m->gatt.subscriptions&=(uint8_t)~(1u<<i);break;
                }
            }
            break;
        case PUPPY_EVT_CENTRAL_GATT_NOTIFICATION: case PUPPY_EVT_CENTRAL_GATT_INDICATION:
            if(n<10||p[9]>ATB_CENTRAL_VALUE_MAX||n!=10u+p[9]) goto central_bad;
            c->kind=f->type==PUPPY_EVT_CENTRAL_GATT_NOTIFICATION?
                ATB_CENTRAL_EVENT_GATT_NOTIFICATION:ATB_CENTRAL_EVENT_GATT_INDICATION;
            c->subscription_id=u16(p); c->session=u16(p+2); c->handle=u16(p+4);
            c->offset=u16(p+6); c->mode=p[8]; c->data_length=p[9]; c->data_offset=10;
            if(c->session!=m->central.session) { ++m->stale; return 1; }
            break;
        case PUPPY_EVT_CENTRAL_GATT_MTU:
            if(n!=7) goto central_bad;
            c->kind=ATB_CENTRAL_EVENT_GATT_MTU; c->operation_id=u16(p);
            c->session=u16(p+2); c->status=p[4]; c->mtu=u16(p+5);
            break;
        default: goto central_bad;
        }
        return 0;
central_bad:
        ++m->invalid;return -EBADMSG;
    } else { ++m->invalid; return -EBADMSG; }
    return 0;
}
const uint8_t *atb_central_event_data(const struct atb_event *e)
{
    if(!e||e->type!=ATB_EVENT_CENTRAL||e->value.central.data_offset>e->wire_length||
       e->value.central.data_length>e->wire_length-e->value.central.data_offset)return NULL;
    return e->wire_data+e->value.central.data_offset;
}
const char *atb_central_event_name(const struct atb_event *e)
{
    if(!e||e->type!=ATB_EVENT_CENTRAL||e->value.central.kind!=ATB_CENTRAL_EVENT_DEVICE_FOUND||
       e->value.central.name_offset>e->wire_length||
       e->value.central.name_length>e->wire_length-e->value.central.name_offset)return NULL;
    return (const char *)e->wire_data+e->value.central.name_offset;
}
