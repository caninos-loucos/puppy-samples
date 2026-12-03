#include "atb_client.h"
#include "atb_uart.h"
#include "atb_adc_internal.h"
#include "atb_ble_model.h"
#include "atb_mode.h"
#include "puppy_pm.h"
#include <zephyr/sys/util.h>
#include <errno.h>
#include <string.h>
BUILD_ASSERT(CONFIG_ATB1113_RX_PRIORITY < CONFIG_MAIN_THREAD_PRIORITY,"RX must preempt main");
BUILD_ASSERT(CONFIG_ATB1113_CALLBACK_PRIORITY > CONFIG_ATB1113_RX_PRIORITY,"RX must preempt callbacks");
static struct atb_session session;
static struct atb_ble_model model;
static struct atb_ble_mode_state mode_cache;
static bool initialized, pm_known;
static struct atb_pm_state pm_cache;
static int link_failure;
static uint8_t wire[PUPPY_WIRE_MAX];
static uint32_t event_drops,event_high_water;
K_MUTEX_DEFINE(init_lock);
K_MUTEX_DEFINE(state_lock);
K_MUTEX_DEFINE(command_lock);
K_MUTEX_DEFINE(delivery_lock);
K_SEM_DEFINE(response_ready,0,1);
K_SEM_DEFINE(event_wake,0,1);
K_MSGQ_DEFINE(events,sizeof(struct atb_event),CONFIG_ATB1113_EVENT_DEPTH,4);
K_THREAD_STACK_DEFINE(rx_stack,3072);
K_THREAD_STACK_DEFINE(dispatch_stack,4096);
static struct k_thread rx_thread,dispatch_thread;
static atb_event_callback callback;
static void *callback_user;
static bool queue_reader;

static void publish(const struct atb_event *event)
{
    if (k_msgq_put(&events,event,K_NO_WAIT)) { ++event_drops; }
    else { event_high_water=MAX(event_high_water,k_msgq_num_used_get(&events)); k_sem_give(&event_wake); }
}
static bool obsolete_rx(const struct atb_event *e)
{
    bool adc=e->type==ATB_EVENT_ADC_BLOCK || e->type==ATB_EVENT_ADC_DONE || e->type==ATB_EVENT_ADC_STREAM_BLOCK;
    if (e->type!=ATB_EVENT_RX && !adc) { return false; }
    k_mutex_lock(&state_lock,K_FOREVER);
    bool stale=e->generation!=model.generation || (!adc && model.state.valid &&
        (!(model.state.flags&ATB_CONNECTED) || e->value.rx.session!=model.state.session));
    if (stale) { ++model.stale; }
    k_mutex_unlock(&state_lock); return stale;
}
static void dispatch(void *a,void *b,void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    struct atb_event event;
    for (;;) {
        k_sem_take(&event_wake,K_FOREVER);
        for (;;) {
            k_mutex_lock(&delivery_lock,K_FOREVER);
            if (!callback || k_msgq_get(&events,&event,K_NO_WAIT)) { k_mutex_unlock(&delivery_lock); break; }
            /* No client/model/command lock is held; RX remains independent. */
            if (!obsolete_rx(&event)) {
                callback(&event,callback_user);
                if(event.type==ATB_EVENT_ADC_BLOCK)(void)atb_adc_ack_block(event.value.adc_block.block.id,event.value.adc_block.block.index);
            }
            k_mutex_unlock(&delivery_lock);
        }
    }
}
static void receive(void *a,void *b,void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    struct puppy_frame frame;
    struct atb_event event;
    for (;;) {
        uint8_t byte; uint32_t arrival; int rc;
        while ((rc=atb_uart_get(&byte,&arrival))!=0) {
            k_mutex_lock(&state_lock,K_FOREVER);
            if (rc<0) { puppy_parser_reset(&session.parser); }
            else {
                enum atb_route route=atb_session_feed(&session,byte,arrival,&frame);
                if (route==ATB_REPLY) {
                    atb_adc_reply_model(&frame);
                    if (frame.type==(PUPPY_BLE_SEND|PUPPY_RESPONSE) && frame.payload[0]) { atb_model_rejected(&model,frame.sequence); }
                    if (frame.type==(PUPPY_BLE_GET_STATE|PUPPY_RESPONSE) && !frame.payload[0]) {
                        struct atb_ble_state s;
                        if (!atb_decode_state(frame.payload+1,frame.length-1,&s)) { s.generation=model.generation; model.state=s; }
                    }
                    if ((frame.type==(PUPPY_BLE_GET_MODE|PUPPY_RESPONSE) ||
                         frame.type==(PUPPY_BLE_SET_MODE|PUPPY_RESPONSE)) &&
                        frame.length==1u+PUPPY_BLE_MODE_STATE_SIZE && !frame.payload[0]) {
                        struct atb_ble_mode_state s;
                        if(!atb_decode_mode(frame.payload+1,PUPPY_BLE_MODE_STATE_SIZE,&s)) mode_cache=s;
                    }
                    if(frame.type>=(PUPPY_PM_WAKE|PUPPY_RESPONSE) && frame.type<=(PUPPY_PM_GET_STATE|PUPPY_RESPONSE) && frame.length==1+PUPPY_PM_STATE_SIZE) {
                        if(!atb_pm_decode(frame.payload+1,frame.length-1,&pm_cache)) {
                            pm_known=true;
                            if(pm_cache.state==ATB_PM_DORMANT_IDLE || pm_cache.state==ATB_PM_ARMING) {
                                model.state.valid=false;model.state.flags=0;model.state.mtu=0;model.state.data_max=0;
                                memset(&model.central,0,sizeof(model.central));
                                memset(&model.gatt,0,sizeof(model.gatt));
                                memset(model.subscription_ids,0,sizeof(model.subscription_ids));
                            }
                        }
                    }
                    k_sem_give(&response_ready);
                } else if (route==ATB_EVENT) {
                    bool known_boot=model.state.valid || model.generation>1;
                    bool adc_event=frame.type==ADC_EVENT_DATA || frame.type==ADC_EVENT_DONE || frame.type==ADC_EVENT_STREAM_DATA;
                    bool mode_event=frame.type==PUPPY_EVT_BLE_MODE_CHANGED || frame.type==PUPPY_EVT_BLE_MODE_FAILED;
                    int decoded;
                    if(mode_event) {
                        struct atb_ble_mode_state s;
                        decoded=atb_decode_mode(frame.payload,frame.length,&s);
                        if(!decoded && ((frame.type==PUPPY_EVT_BLE_MODE_CHANGED &&
                            (s.phase!=ATB_BLE_MODE_IDLE || s.active!=s.selected)) ||
                            (frame.type==PUPPY_EVT_BLE_MODE_FAILED && s.phase!=ATB_BLE_MODE_FAILED))) decoded=-EBADMSG;
                        if(!decoded && mode_cache.valid &&
                           ((int32_t)(s.transition_id-mode_cache.transition_id)<0 ||
                            (s.transition_id==mode_cache.transition_id &&
                             mode_cache.phase!=ATB_BLE_MODE_TRANSITIONING))) decoded=1;
                        if(!decoded) {
                            mode_cache=s; memset(&event,0,sizeof(event));
                            event.type=frame.type==PUPPY_EVT_BLE_MODE_CHANGED?
                                ATB_EVENT_BLE_MODE_CHANGED:ATB_EVENT_BLE_MODE_FAILED;
                            event.value.mode=s; event.sequence=frame.sequence;
                            event.wire_type=frame.type; event.wire_length=frame.length;
                            memcpy(event.wire_data,frame.payload,frame.length);
                            event.generation=model.generation;
                            if(s.phase==ATB_BLE_MODE_IDLE) {
                                memset(&model.central,0,sizeof(model.central));
                                memset(&model.gatt,0,sizeof(model.gatt));
                                memset(model.subscription_ids,0,sizeof(model.subscription_ids));
                                model.central.state=s.active==ATB_BLE_MODE_CENTRAL?
                                    ATB_CENTRAL_IDLE:ATB_CENTRAL_INACTIVE;
                                model.central.generation=s.generation;
                                model.gatt.generation=s.generation;
                            }
                        }
                    } else decoded=adc_event?atb_adc_event_model(&frame,&event):atb_model_event(&model,&frame,&event);
                    if(decoded){if(adc_event || mode_event){if(decoded>0)++model.stale;else ++model.invalid;}k_mutex_unlock(&state_lock);continue;}
                    if(adc_event)event.generation=model.generation;
                    if (event.type==ATB_EVENT_STATE && event.value.state.reason==ATB_BLE_INIT && session.pending && known_boot) {
                        link_failure=-ECONNRESET; session.pending=false; k_sem_give(&response_ready);
                    }
                    if (event.type==ATB_EVENT_STATE && event.value.state.reason==ATB_BLE_INIT) {
                        memset(&pm_cache,0,sizeof(pm_cache)); memset(&mode_cache,0,sizeof(mode_cache));
                        memset(&model.central,0,sizeof(model.central));memset(&model.gatt,0,sizeof(model.gatt));
                        memset(model.subscription_ids,0,sizeof(model.subscription_ids));
                        atb_adc_reset_model(); k_msgq_purge(&events);
                    }
                    publish(&event);
                }
            }
            k_mutex_unlock(&state_lock);
        }
        k_mutex_lock(&state_lock,K_FOREVER);
        atb_session_tick(&session,k_uptime_get_32());
        if (session.outcome==ATB_TIMED_OUT) { k_sem_give(&response_ready); }
        k_mutex_unlock(&state_lock);
        atb_uart_wait();
    }
}
int atb_init(void)
{
    if (k_is_in_isr()) { return -EWOULDBLOCK; }
    k_mutex_lock(&init_lock,K_FOREVER);
    if (initialized) { k_mutex_unlock(&init_lock); return 0; }
    k_mutex_lock(&state_lock,K_FOREVER);
    atb_session_init(&session); atb_model_init(&model);
    k_mutex_unlock(&state_lock);
    int rc=atb_uart_init();
    if (!rc) {
        k_mutex_lock(&state_lock,K_FOREVER); initialized=true; k_mutex_unlock(&state_lock);
        k_thread_create(&rx_thread,rx_stack,K_THREAD_STACK_SIZEOF(rx_stack),receive,NULL,NULL,NULL,CONFIG_ATB1113_RX_PRIORITY,0,K_NO_WAIT);
        k_thread_create(&dispatch_thread,dispatch_stack,K_THREAD_STACK_SIZEOF(dispatch_stack),dispatch,NULL,NULL,NULL,CONFIG_ATB1113_CALLBACK_PRIORITY,0,K_NO_WAIT);
    }
    k_mutex_unlock(&init_lock); return rc;
}
static int preflight(uint8_t type,const uint8_t *p,uint16_t n,uint16_t expected)
{
    if (type>=PUPPY_BLE_ADV_START && type<=PUPPY_BLE_DISCONNECT && pm_known &&
        (!pm_cache.confirmed || pm_cache.state!=ATB_PM_READY)) { return ATB_NOT_READY; }
    if (type!=PUPPY_BLE_SEND && type!=PUPPY_BLE_DISCONNECT) { return 0; }
    if (!model.state.valid) { return -ENODATA; }
    if (!(model.state.flags&ATB_CONNECTED)) { return ATB_NOT_CONNECTED; }
    if (type==PUPPY_BLE_DISCONNECT) { return expected && expected!=model.state.session ? ATB_STALE_SESSION:0; }
    if (n<3 || n>2+ATB_DATA_MAX) { return ATB_BAD_LENGTH; }
    uint16_t sid=p[0]|((uint16_t)p[1]<<8);
    if (sid!=model.state.session) { return ATB_STALE_SESSION; }
    if (!(model.state.flags&ATB_SUBSCRIBED)) { return ATB_NOT_SUBSCRIBED; }
    return n>2+model.state.data_max ? ATB_BAD_LENGTH:0;
}
int atb_command(uint8_t type,const uint8_t *payload,uint16_t length,struct puppy_frame *reply,
    uint32_t *rtt,uint32_t tag,bool check_ble,uint16_t expected,int fault,uint32_t *generation)
{
    if (k_is_in_isr()) { return -EWOULDBLOCK; }
    if (!reply || length>PUPPY_MAX_PAYLOAD || (length && !payload)) { return -EINVAL; }
    if (k_mutex_lock(&command_lock,K_MSEC(CONFIG_ATB1113_TRANSACTION_MS))) { return -EBUSY; }
    k_mutex_lock(&state_lock,K_FOREVER);
    if (!initialized) { k_mutex_unlock(&state_lock); k_mutex_unlock(&command_lock); return -ENODEV; }
    if (generation) { *generation=model.generation; }
    int status=(check_ble || (type>=PUPPY_BLE_ADV_START && type<=PUPPY_BLE_DISCONNECT && fault==-1))?preflight(type,payload,length,expected):0;
    if (status) {
        memset(reply,0,sizeof(*reply)); reply->type=type|0x80; reply->length=1;
        if (status>0) { reply->payload[0]=status; }
        k_mutex_unlock(&state_lock); k_mutex_unlock(&command_lock); return status<0?status:0;
    }
    if(type==PUPPY_PM_WAKE || type==PUPPY_PM_SLEEP) {
        pm_known=true;pm_cache.confirmed=false;
        pm_cache.state=type==PUPPY_PM_WAKE?ATB_PM_WAKING:ATB_PM_QUIESCING;
    }
    k_sem_reset(&response_ready); link_failure=0;
    size_t n=atb_session_begin(&session,type,payload,length,k_uptime_get_32(),CONFIG_ATB1113_TRANSACTION_MS,wire,sizeof(wire));
    if (n && type==PUPPY_BLE_SEND) {
        status=atb_model_reserve(&model,session.sequence,payload[0]|((uint16_t)payload[1]<<8),tag);
        if (status) {
            session.pending=false; --session.requests;
            memset(reply,0,sizeof(*reply)); reply->type=type|0x80; reply->length=1; reply->payload[0]=status;
            k_mutex_unlock(&state_lock); k_mutex_unlock(&command_lock); return 0;
        }
    }
    uint16_t seq=session.sequence;
    k_mutex_unlock(&state_lock);
#if defined(CONFIG_ATB1113_TEST_HOOKS) && CONFIG_ATB1113_TEST_HOOKS
    if (n && fault==0) { n=5; }
    else if (n && fault==1) { wire[2]^=0x10; }
    else if (n && fault==2) { static const uint8_t invalid[]={0x7e,1,0x7d,1,0x7e}; memcpy(wire,invalid,sizeof(invalid)); n=sizeof(invalid); }
#else
    ARG_UNUSED(fault);
#endif
    int rc=n?atb_uart_send(wire,n):-EINVAL;
    if (!rc) { (void)k_sem_take(&response_ready,K_MSEC(CONFIG_ATB1113_TRANSACTION_MS)); }
    k_mutex_lock(&state_lock,K_FOREVER);
    if (!rc) {
        atb_session_tick(&session,k_uptime_get_32());
        if (link_failure) { rc=link_failure; }
        else if (session.outcome==ATB_RESPONSE) { if(generation)*generation=model.generation; *reply=session.response; if (rtt) { *rtt=session.rtt_ms; } }
        else { rc=-ETIMEDOUT; } /* Retain send reservation: outcome indeterminate. */
    } else if (type==PUPPY_BLE_SEND) { atb_model_rejected(&model,seq); }
    if(rc && type>=PUPPY_PM_WAKE && type<=PUPPY_PM_GET_STATE)pm_cache.confirmed=false;
    session.pending=false;
    k_mutex_unlock(&state_lock); k_mutex_unlock(&command_lock); return rc;
}
int atb_event_get(struct atb_event *out,k_timeout_t timeout)
{
    if (k_is_in_isr()) { return -EWOULDBLOCK; }
    if (!out) { return -EINVAL; }
    k_mutex_lock(&state_lock,K_FOREVER); bool ready=initialized; k_mutex_unlock(&state_lock);
    if (!ready) { return -ENODEV; }
    k_mutex_lock(&delivery_lock,K_FOREVER);
    if (callback || queue_reader) { k_mutex_unlock(&delivery_lock); return -EBUSY; }
    queue_reader=true; k_mutex_unlock(&delivery_lock);
    int rc=k_msgq_get(&events,out,timeout);
    while (!rc && obsolete_rx(out)) { rc=k_msgq_get(&events,out,K_NO_WAIT); }
    if(!rc && out->type==ATB_EVENT_ADC_BLOCK)out->value.adc_block.ack_error=atb_adc_ack_block(out->value.adc_block.block.id,out->value.adc_block.block.index);
    k_mutex_lock(&delivery_lock,K_FOREVER); queue_reader=false; k_mutex_unlock(&delivery_lock); return rc;
}
int atb_callback_set(atb_event_callback cb,void *user)
{
    if (k_is_in_isr()) { return -EWOULDBLOCK; }
    if (k_current_get()==&dispatch_thread) { return -EDEADLK; }
    k_mutex_lock(&delivery_lock,K_FOREVER);
    if (queue_reader) { k_mutex_unlock(&delivery_lock); return -EBUSY; }
    callback=cb; callback_user=user; k_sem_give(&event_wake);
    k_mutex_unlock(&delivery_lock); return 0;
}
int atb_ble_cached_state(struct atb_ble_state *out)
{
    if (k_is_in_isr()) { return -EWOULDBLOCK; }
    if (!out) { return -EINVAL; }
    k_mutex_lock(&state_lock,K_FOREVER); *out=model.state;
    k_mutex_unlock(&state_lock); return out->valid?0:-ENODATA;
}
unsigned int atb_ble_pending(void)
{
    k_mutex_lock(&state_lock,K_FOREVER); unsigned n=atb_model_pending(&model); k_mutex_unlock(&state_lock); return n;
}
void atb_stats_get(struct atb_client_stats *s)
{
    if (!s) { return; }
    k_mutex_lock(&state_lock,K_FOREVER);
    *s=(struct atb_client_stats){.requests=session.requests,.replies=session.replies,.timeouts=session.timeouts,
        .unexpected=session.unexpected,.events=session.events,.event_drops=event_drops,
        .crc_errors=session.parser.crc_errors,.format_errors=session.parser.format_errors,.parser_timeouts=session.parser.timeouts,
        .event_high_water=event_high_water,.invalid_events=model.invalid,.stale_events=model.stale,
        .pending_tx=atb_model_pending(&model),.tx_done_unknown=model.unknown};
    k_mutex_unlock(&state_lock);
}

unsigned int atb_events_pending(void) { return k_msgq_num_used_get(&events); }

int atb_confirm_reset(void)
{
    if (k_is_in_isr()) { return -EWOULDBLOCK; }
    if (k_mutex_lock(&command_lock,K_MSEC(CONFIG_ATB1113_TRANSACTION_MS))) { return -EBUSY; }
    k_mutex_lock(&state_lock,K_FOREVER);
    if (!initialized) { k_mutex_unlock(&state_lock); k_mutex_unlock(&command_lock); return -ENODEV; }
    struct atb_event e={.type=ATB_EVENT_LOCAL_RESET,.invalidated_jobs=atb_model_pending(&model)};
    memset(model.jobs,0,sizeof(model.jobs)); memset(&model.state,0,sizeof(model.state));
    memset(&pm_cache,0,sizeof(pm_cache));atb_adc_reset_model();
    memset(&mode_cache,0,sizeof(mode_cache));
    e.generation=++model.generation;
    k_msgq_purge(&events);
    puppy_parser_reset(&session.parser);
    publish(&e);
    k_mutex_unlock(&state_lock); k_mutex_unlock(&command_lock); return 0;
}

int atb_pm_cached_state(struct atb_pm_state *s)
{
    if(k_is_in_isr())return -EWOULDBLOCK;
    if(!s)return -EINVAL;
    k_mutex_lock(&state_lock,K_FOREVER);*s=pm_cache;bool known=pm_known;k_mutex_unlock(&state_lock);
    return known?0:-ENODATA;
}
void atb_pm_mark_unknown(void)
{
    k_mutex_lock(&state_lock,K_FOREVER);pm_known=true;pm_cache.confirmed=false;k_mutex_unlock(&state_lock);
}
