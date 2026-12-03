#include "atb1113.h"
#include "atb1113_test.h"
#ifdef ATB_ADC_SERVICE_INTEGRATION
#include "adc_service.h"
#endif
#include "atb_protocol.h"
#include "atb_uart.h"
#include "wire/ble_central.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include <errno.h>
static pthread_mutex_t uart_lock=PTHREAD_MUTEX_INITIALIZER;
static uint8_t input[65536];static size_t head,tail;
static struct puppy_parser decoder;
static int init_calls,fail_init=1;
static atomic_int mode,request_count,disconnect_size;
static unsigned pm_mode=ATB_PM_READY,pm_init_calls;
static uint16_t sid=1;static uint8_t flags=13;
static uint8_t ble_selected=ATB_BLE_MODE_PERIPHERAL;
static uint32_t ble_transition_id;
static struct puppy_frame last_request;
static char test_ble_name[ATB_BLE_NAME_MAX+1]="PoodleToy";
static void put16(uint8_t *p,uint16_t n){p[0]=n;p[1]=n>>8;}
static void put32(uint8_t *p,uint32_t n){put16(p,(uint16_t)n);put16(p+2,(uint16_t)(n>>16));}
static void mode_bytes(uint8_t *p,uint8_t phase,uint8_t requested){
 memset(p,0,17);p[0]=ble_selected;p[1]=ble_selected;p[2]=requested;p[3]=phase;
 put32(p+4,1);put32(p+8,ble_transition_id);
}
static void queue(const struct puppy_frame *f){uint8_t b[PUPPY_WIRE_MAX];size_t n=puppy_encode(f,b,sizeof(b));pthread_mutex_lock(&uart_lock);for(size_t i=0;i<n;i++){input[tail++%sizeof(input)]=b[i];}pthread_mutex_unlock(&uart_lock);}
static void state_bytes(uint8_t *p,uint8_t reason){memset(p,0,22);p[0]=reason;p[1]=flags;put16(p+2,sid);put16(p+4,23);put16(p+6,20);p[8]=8;p[9]=4;}
static void state_event(uint8_t reason){struct puppy_frame f={.version=1,.type=0xe0,.sequence=44,.length=22};state_bytes(f.payload,reason);queue(&f);}
static void done(uint16_t seq,uint16_t session){struct puppy_frame f={.version=1,.type=0xe2,.sequence=45,.length=9};put16(f.payload,seq);put16(f.payload+2,session);queue(&f);}
#ifdef ATB_ADC_SERVICE_INTEGRATION
/* The real firmware ADC service is used here; only electrical conversion is simulated. */
static unsigned adc_lock(void){return 0;}static void adc_unlock(unsigned k){(void)k;}
static int adc_start_hw(const struct atb_adc_config *c){(void)c;return 0;}
static int adc_stop_hw(void){return 0;}
static int adc_read_hw(uint8_t ch,struct atb_adc_sample *v){v->raw=1000+ch;v->elapsed_ms=16;return 0;}
static void adc_signal(void){}
static const struct puppy_adc_ops adc_ops={adc_lock,adc_unlock,adc_start_hw,adc_read_hw,adc_stop_hw,adc_signal};
static atomic_int adc_thread_rc[2],adc_callback_samples,adc_callback_done;
static void *adc_scanner(void *arg){uintptr_t i=(uintptr_t)arg;uint32_t id,n;atomic_store(&adc_thread_rc[i],atb_adc_scan(63,100,false,&id,&n,NULL));return NULL;}
static void adc_callback(const struct atb_event *event,void *user){(void)user;
 if(event->type==ATB_EVENT_ADC_BLOCK)atomic_fetch_add(&adc_callback_samples,event->value.adc_block.block.count);
 else {assert(event->type==ATB_EVENT_ADC_DONE&&event->value.adc_done.complete);atomic_store(&adc_callback_done,1);}
}
static uint32_t adc_time;
static void adc_progress(void){
 struct puppy_frame event;
 for(unsigned k=0;k<64;k++){
  bool progress=puppy_adc_worker_step(adc_time++);
  if(puppy_adc_next_response(&event)){queue(&event);puppy_adc_enqueued(event.type,event.sequence);progress=true;}
  if(puppy_adc_next_event(&event)){queue(&event);puppy_adc_enqueued(event.type,event.sequence);progress=true;}
  if(!progress)break;
 }
}
#endif
int atb_uart_init(void){++init_calls;return fail_init?-ENODEV:0;}
int atb_uart_send(const uint8_t *p,size_t n){
 struct puppy_frame f;
 for(size_t i=0;i<n;i++)if(puppy_parser_feed(&decoder,p[i],k_uptime_get_32(),&f)){
  last_request=f;
  atomic_fetch_add(&request_count,1);
  if(atomic_load(&mode)==1)continue;
  struct puppy_frame r={.version=1,.type=f.type|0x80,.sequence=f.sequence,.length=1,.payload={0}};
  #ifdef ATB_ADC_SERVICE_INTEGRATION
  if(f.type>=ADC_GET_CAPS && f.type<=ADC_ACK){if(puppy_adc_dispatch(&f,&r))queue(&r);adc_progress();continue;}
  #endif
  if(f.type==1){r.length=f.length+1;memcpy(r.payload+1,f.payload,f.length);}
  else if(f.type==2){const char *s="ATB1113/PoodleToy;app=Puppy v2";r.length=1+strlen(s);memcpy(r.payload+1,s,strlen(s));}
  else if(f.type==3){r.length=7;r.payload[1]=0x1f;r.payload[2]=7;if(atomic_load(&mode)!=8)r.payload[3]=0x20;put16(r.payload+5,256);}
  else if(f.type==0x1e){if(!f.length||f.length>ATB_BLE_NAME_MAX)r.payload[0]=ATB_BAD_LENGTH;else{memcpy(test_ble_name,f.payload,f.length);test_ble_name[f.length]=0;}}
  else if(f.type==0x1f){size_t n=strlen(test_ble_name);r.payload[1]=(uint8_t)n;memcpy(r.payload+2,test_ble_name,n);r.length=(uint16_t)(2+n);}
  else if(f.type==4){static const uint8_t counts[]={49,51,61,44,16};r.payload[1]=1;r.payload[2]=f.payload[0];r.payload[3]=counts[f.payload[0]];r.length=4+4*counts[f.payload[0]];}
  else if(f.type>=0x20 && f.type<=0x22){
   if(atomic_load(&mode)==7 && f.type==0x20)state_event(1);
   if(atomic_load(&mode)==6 && f.type==0x20)k_msleep(40);
   if(f.type==0x20){if(pm_mode==ATB_PM_DORMANT_IDLE)++pm_init_calls;pm_mode=ATB_PM_READY;}
   if(f.type==0x21){pm_mode=ATB_PM_DORMANT_IDLE;flags=1;}
   r.length=81;r.payload[1]=1;r.payload[2]=pm_mode;r.payload[3]=pm_mode==ATB_PM_READY?15:11;
   if(atomic_load(&mode)==5)continue; /* Applied but response lost. */
  }
  else if(f.type==0x12){r.length=23;state_bytes(r.payload+1,0);}
  else if(f.type==0x15){r.length=18;mode_bytes(r.payload+1,ATB_BLE_MODE_IDLE,0);}
  else if(f.type==0x16){
   r.length=18;
   if(f.length!=1 || f.payload[0]<ATB_BLE_MODE_PERIPHERAL || f.payload[0]>ATB_BLE_MODE_CENTRAL)r.payload[0]=ATB_BAD_LENGTH;
   else if(f.payload[0]!=ble_selected){++ble_transition_id;mode_bytes(r.payload+1,ATB_BLE_MODE_TRANSITIONING,f.payload[0]);}
   else mode_bytes(r.payload+1,ATB_BLE_MODE_IDLE,0);
  }
  else if(f.type==PUPPY_CENTRAL_SCAN_START||f.type==PUPPY_CENTRAL_CONNECT){r.length=4;put16(r.payload+1,77);r.payload[3]=f.type==PUPPY_CENTRAL_SCAN_START?2:3;}
  else if(f.type==PUPPY_CENTRAL_GET_STATE){r.length=28;r.payload[1]=ATB_CENTRAL_CONNECTED;put16(r.payload+8,5);put32(r.payload+10,9);r.payload[14]=1;memcpy(r.payload+15,(uint8_t[]){0xab,0x90,0x12,0x34,0x56,0x78},6);}
  else if(f.type==PUPPY_CENTRAL_GET_DIAG){r.length=73;}
  else if(f.type==PUPPY_CENTRAL_GATT_GET_STATE){r.length=28;r.payload[1]=1;r.payload[2]=ATB_GATT_OP_READ;put16(r.payload+3,22);put16(r.payload+5,5);put32(r.payload+7,9);r.payload[12]=1;r.payload[26]=3;}
  else if(f.type==PUPPY_CENTRAL_GATT_GET_MTU){r.length=5;memcpy(r.payload+1,f.payload,2);put16(r.payload+3,65);}
  else if(f.type>=PUPPY_CENTRAL_GATT_DISCOVER&&f.type<=PUPPY_CENTRAL_GATT_EXCHANGE_MTU){r.length=3;put16(r.payload+1,88);}
  else if(f.type==0x13){
   uint16_t s=f.payload[0]|((uint16_t)f.payload[1]<<8);
   if(s!=sid)r.payload[0]=8;
   else if(atomic_load(&mode)==2)r.payload[0]=6;
   else if(atomic_load(&mode)!=3)done(f.sequence,s); /* Completion BEFORE response. */
  } else if(f.type==0x14){atomic_store(&disconnect_size,f.length);}
  if(atomic_load(&mode)==4){r.type=0x82;} /* Wrong type cannot complete PING. */
  queue(&r);
 }
 return 0;
}
int atb_uart_get(uint8_t *b,uint32_t *stamp){pthread_mutex_lock(&uart_lock);int n=head!=tail;if(n){*b=input[head++%sizeof(input)];*stamp=k_uptime_get_32();}pthread_mutex_unlock(&uart_lock);return n;}
void atb_uart_wait(void){k_msleep(1);}
void atb_uart_stats_get(struct atb_uart_stats *s){memset(s,0,sizeof(*s));}
static struct atb_event get(void){struct atb_event e;assert(!atb_event_get(&e,K_MSEC(1000)));return e;}
static atomic_int callbacks,callback_error,callback_active;
static void callback(const struct atb_event *e,void *user){
 assert(user==&callbacks);assert(e->type==ATB_EVENT_STATE);atomic_store(&callback_active,1);
 if(atb_callback_set(NULL,NULL)!=-EDEADLK)atomic_store(&callback_error,1);
 if(atb_event_get(&(struct atb_event){0},K_NO_WAIT)!=-EBUSY)atomic_store(&callback_error,1);
 uint8_t p[]={0,0x7e,0x7d,0xff};if(atb_ping(p,4,NULL))atomic_store(&callback_error,1);
 atomic_fetch_add(&callbacks,1);atomic_store(&callback_active,0);
}
static atomic_int reset_result;
static atomic_int pm_thread_rc;
static void *pm_waker(void *arg){(void)arg;struct atb_pm_state p;atomic_store(&pm_thread_rc,atb_pm_wake(&p,NULL));return NULL;}
static void *reset_waiter(void *arg){(void)arg;uint8_t p=1;atomic_store(&reset_result,atb_ping(&p,1,NULL));return NULL;}
static void *sender(void *arg){(void)arg;for(int i=0;i<20;i++){uint8_t p[4]={0,0x7e,0x7d,0xff};assert(!atb_ping(p,4,NULL));}return NULL;}
int main(void){
 #ifdef ATB_ADC_SERVICE_INTEGRATION
 puppy_adc_init(&adc_ops);puppy_adc_admission(true);
 #endif
 puppy_parser_init(&decoder);uint8_t data[]={0,0x7e,0x7d,0xff};struct atb_result r;
 assert(atb_ping(data,4,&r)==-ENODEV);assert(atb_init()==-ENODEV);fail_init=0;assert(!atb_init());assert(!atb_init());assert(init_calls==2);
 atomic_store(&mode,7);struct atb_pm_state cold;
 assert(!atb_pm_wake(&cold,NULL)&&cold.state==ATB_PM_READY);
 assert(get().type==ATB_EVENT_STATE);atomic_store(&mode,0);
 assert(atb_ping(NULL,4,NULL)==-EINVAL);assert(atb_ping(data,256,NULL)==-EINVAL);
 assert(!atb_ping(data,4,&r)&&r.length==4&&!memcmp(r.data,data,4));
 char info[80];assert(!atb_get_info(info,sizeof(info),NULL)&&!strcmp(info,"ATB1113/PoodleToy;app=Puppy v2"));assert(atb_get_info(info,2,NULL)==-ENOSPC);
 struct atb_caps caps;assert(!atb_get_caps(&caps,NULL)&&caps.max_payload==256&&(caps.bits&ATB_CAP_BLE_DYNAMIC_NAME));
 {char name[ATB_BLE_NAME_MAX+1];size_t name_length=0;int before=atomic_load(&request_count);
  assert(!atb_ble_get_name(name,sizeof(name),&name_length,&r)&&name_length==9&&!strcmp(name,"PoodleToy"));
  assert(atb_ble_get_name(name,2,&name_length,&r)==-ENOSPC&&name_length==9&&!name[0]);
  assert(atb_ble_set_name("",&r)==-EINVAL&&atb_ble_set_name("bad\nname",&r)==-EINVAL);
  assert(atomic_load(&request_count)==before+4);
  assert(!atb_ble_set_name("x",&r)&&!strcmp(test_ble_name,"x"));
  {char max_name[ATB_BLE_NAME_MAX+1];memset(max_name,'z',ATB_BLE_NAME_MAX);max_name[ATB_BLE_NAME_MAX]=0;assert(!atb_ble_set_name(max_name,&r));}
  assert(atb_ble_set_name("x123456789012345678901234567",&r)==-EINVAL);
  atomic_store(&mode,8);before=atomic_load(&request_count);assert(atb_ble_set_name("legacy",&r)==-ENOTSUP);assert(atomic_load(&request_count)==before+1);atomic_store(&mode,0);
 }
 struct atb_diag diag;for(int i=0;i<5;i++)assert(!atb_get_diag(i,&diag,NULL));assert(atb_get_diag(5,&diag,NULL)==-EINVAL);
#ifdef ATB_ADC_SERVICE_INTEGRATION
 struct atb_adc_caps ac;struct atb_adc_config cfg;struct atb_adc_status ast;struct atb_adc_sample sample;
 assert(!atb_adc_get_caps(&ac,NULL)&&ac.channels==6&&ac.mask==63&&ac.ack_flow);
 assert(!atb_adc_get_config(&cfg,NULL)&&cfg.avg[4]==3);
 cfg.reference=1;assert(atb_adc_configure(&cfg,NULL)==ATB_IO_ERROR);cfg.reference=0;
 assert(!atb_adc_configure(&cfg,NULL));assert(!atb_adc_start(&ast,NULL)&&ast.enabled);
 assert(!atb_adc_read(5,&sample,NULL)&&sample.channel==5&&sample.raw==1003);
 uint32_t aid,total;assert(!atb_adc_scan(63,4,true,&aid,&total,NULL)&&total==24);
 unsigned adc_received=0;struct atb_event ae;
 for(unsigned i=0;i<3;i++){ae=get();if(ae.type==ATB_EVENT_ADC_BLOCK){assert(!ae.value.adc_block.ack_error);adc_received+=ae.value.adc_block.block.count;}else{assert(ae.type==ATB_EVENT_ADC_DONE&&ae.value.adc_done.complete);assert(ae.value.adc_done.received==24);}}
 assert(adc_received==24);assert(!atb_adc_get_status(&ast,NULL)&&ast.completed==24);
 assert(!atb_adc_scan(63,100,false,&aid,&total,NULL));
 assert(!atb_adc_cancel(aid,&ast,NULL));
 for(unsigned i=0;i<3;i++){ae=get();if(ae.type==ATB_EVENT_ADC_DONE){assert(ae.value.adc_done.done.cancelled);break;}}
 pthread_t adc_a,adc_b;pthread_create(&adc_a,NULL,adc_scanner,(void *)(uintptr_t)0);pthread_create(&adc_b,NULL,adc_scanner,(void *)(uintptr_t)1);pthread_join(adc_a,NULL);pthread_join(adc_b,NULL);
 assert((atomic_load(&adc_thread_rc[0])==0&&atomic_load(&adc_thread_rc[1])==ATB_BUSY)||(atomic_load(&adc_thread_rc[1])==0&&atomic_load(&adc_thread_rc[0])==ATB_BUSY));
 assert(!atb_ping(data,4,NULL));assert(!atb_adc_get_status(&ast,NULL)&&ast.busy);assert(!atb_adc_cancel(ast.id,&ast,NULL));
 for(unsigned i=0;i<3;i++){ae=get();if(ae.type==ATB_EVENT_ADC_DONE)break;}
 assert(!atb_callback_set(adc_callback,NULL));assert(!atb_adc_scan(63,4,false,&aid,&total,NULL));
 for(unsigned i=0;i<2000&&!atomic_load(&adc_callback_done);i++)k_msleep(1);
 assert(atomic_load(&adc_callback_done)&&atomic_load(&adc_callback_samples)==24);assert(!atb_callback_set(NULL,NULL));
 assert(!atb_adc_stop(&ast,NULL)&&!ast.enabled);
#endif
 struct atb_ble_state state;assert(!atb_ble_get_state(&state,NULL)&&state.session==1&&state.data_max==20);
 struct atb_ble_mode_state mode_state;
 assert(!atb_ble_get_mode(&mode_state,NULL) && mode_state.selected==ATB_BLE_MODE_PERIPHERAL);
 uint32_t transition_id=0;
 assert(atb_ble_set_mode(ATB_BLE_MODE_NONE,&transition_id,NULL)==-EINVAL);
 assert(!atb_ble_set_mode(ATB_BLE_MODE_CENTRAL,&transition_id,NULL) && transition_id==1);
 struct puppy_frame mode_event={.version=1,.type=0xe7,.sequence=46,.length=17};
 ble_selected=ATB_BLE_MODE_CENTRAL;mode_bytes(mode_event.payload,ATB_BLE_MODE_IDLE,0);queue(&mode_event);
 struct atb_event mode_done=get();assert(mode_done.type==ATB_EVENT_BLE_MODE_CHANGED && mode_done.value.mode.transition_id==1);
 assert(!atb_ble_get_mode(&mode_state,NULL) && mode_state.active==ATB_BLE_MODE_CENTRAL);
 assert(!atb_ble_set_mode(ATB_BLE_MODE_PERIPHERAL,&transition_id,NULL) && transition_id==2);
 ble_selected=ATB_BLE_MODE_PERIPHERAL;mode_bytes(mode_event.payload,ATB_BLE_MODE_IDLE,0);queue(&mode_event);
 mode_done=get();assert(mode_done.type==ATB_EVENT_BLE_MODE_CHANGED && mode_done.value.mode.active==ATB_BLE_MODE_PERIPHERAL);
 struct atb_tx_receipt receipt;assert(!atb_ble_send(data,4,123,&receipt,&r));struct atb_event e=get();assert(e.type==ATB_EVENT_TX_DONE&&e.value.tx.matched&&e.value.tx.receipt.tag==123&&e.value.tx.receipt.sequence==receipt.sequence);assert(!atb_ble_pending());
 flags=5;state_event(5);e=get();assert(e.value.state.flags==5);int sent=atomic_load(&request_count);assert(atb_ble_send(data,4,0,NULL,NULL)==ATB_NOT_SUBSCRIBED);assert(atomic_load(&request_count)==sent);
 flags=13;sid=2;state_event(3);e=get();assert(e.value.state.session==2);
 struct puppy_frame old_rx={.version=1,.type=0xe1,.length=3,.payload={2,0,0x55}};
 queue(&old_rx);k_msleep(10);sid=3;state_event(3);k_msleep(10);
 e=get();assert(e.type==ATB_EVENT_STATE&&e.value.state.session==3); /* queued old RX filtered at delivery */
 sid=2;state_event(3);e=get();
 assert(atb_ble_send_session(1,data,4,0,NULL,NULL)==ATB_STALE_SESSION);
 assert(atb_test_send_session(1,data,4,&r)==ATB_STALE_SESSION&&r.sent);assert(!atb_ble_pending());
 assert(!atb_ble_disconnect(2,NULL)&&atomic_load(&disconnect_size)==0);
 atomic_store(&mode,2);assert(atb_ble_send(data,4,0,NULL,NULL)==ATB_BUSY&&!atb_ble_pending());atomic_store(&mode,0);
 assert(!atb_callback_set(callback,&callbacks));state_event(5);
 for(int i=0;i<2000&&!atomic_load(&callbacks);i++)k_msleep(1);
 assert(atomic_load(&callbacks)==1&&!atomic_load(&callback_error));assert(!atb_callback_set(NULL,NULL));assert(!atomic_load(&callback_active));assert(atb_event_get(&e,K_NO_WAIT)==-ENOMSG);
 pthread_t a,b;pthread_create(&a,NULL,sender,NULL);pthread_create(&b,NULL,sender,NULL);pthread_join(a,NULL);pthread_join(b,NULL);
 atomic_store(&mode,1);assert(atb_ping(data,4,NULL)==-ETIMEDOUT);atomic_store(&mode,0);assert(!atb_ping(data,4,NULL));
 atomic_store(&mode,4);assert(atb_ping(data,4,NULL)==-ETIMEDOUT);atomic_store(&mode,0);
 host_isr=true;assert(atb_ping(data,4,NULL)==-EWOULDBLOCK);assert(atb_init()==-EWOULDBLOCK);host_isr=false;
 atomic_store(&mode,3);for(int i=0;i<8;i++)assert(!atb_ble_send(data,4,i,NULL,NULL));assert(atb_ble_pending()==8);assert(atb_ble_send(data,4,9,NULL,NULL)==ATB_BUSY);
 atomic_store(&mode,1);int before_reset=atomic_load(&request_count);
 pthread_t reset_thread;pthread_create(&reset_thread,NULL,reset_waiter,NULL);
 for(int i=0;i<1000&&atomic_load(&request_count)==before_reset;i++)k_msleep(1);
 assert(atomic_load(&request_count)>before_reset);
 flags=1;sid=0;state_event(1);pthread_join(reset_thread,NULL);assert(atomic_load(&reset_result)==-ECONNRESET);e=get();assert(e.invalidated_jobs==8&&!atb_ble_pending()&&e.generation>1);atomic_store(&mode,0);
 /* Stale RX is suppressed, malformed event counted, queue overflow visible. */
 struct puppy_frame rx={.version=1,.type=0xe1,.length=3,.payload={9,0,0x55}};queue(&rx);
 struct puppy_frame bad={.version=1,.type=0xe2,.length=2};queue(&bad);
 for(int i=0;i<40;i++)state_event(2);
 k_msleep(100);struct atb_client_stats stats;atb_stats_get(&stats);assert(stats.event_drops>0&&stats.stale_events>0&&stats.invalid_events>0);
 assert(!atb_confirm_reset());e=get();assert(e.type==ATB_EVENT_LOCAL_RESET&&atb_ble_cached_state(&state)==-ENODATA);
 assert(!atb_ping(data,4,NULL));
 struct atb_pm_state pm;
 assert(!atb_pm_wake(&pm,NULL));assert(!atb_ble_get_state(&state,NULL));
 assert(!atb_pm_sleep(&pm,NULL)&&pm.confirmed&&pm.state==ATB_PM_DORMANT_IDLE);
 assert(!atb_ping(data,4,NULL));assert(!atb_pm_get_state(&pm,NULL)&&pm.state==ATB_PM_DORMANT_IDLE);
 assert(atb_ble_advertise(true,NULL)==ATB_NOT_READY);
 assert(!atb_pm_sleep(&pm,NULL));assert(!atb_pm_wake(&pm,NULL)&&pm.state==ATB_PM_READY);
 unsigned inits=pm_init_calls;assert(!atb_pm_wake(&pm,NULL)&&pm_init_calls==inits);
 atomic_store(&mode,5);assert(atb_pm_sleep(&pm,NULL)==-ETIMEDOUT&&!pm.confirmed);
 assert(atb_ble_advertise(true,NULL)==ATB_NOT_READY);atomic_store(&mode,0);
 assert(!atb_pm_get_state(&pm,NULL)&&pm.confirmed&&pm.state==ATB_PM_DORMANT_IDLE);
 assert(!atb_pm_wake(&pm,NULL));
 struct atb_ble_uuid uuid;assert(!atb_ble_uuid_from_string("12345678-1234-5678-1234-56789abcdef0",&uuid));assert(uuid.length==16&&uuid.bytes[0]==0xf0&&uuid.bytes[15]==0x12);
 struct atb_ble_uuid uuid2;assert(!atb_ble_uuid_from_string("180d",&uuid2)&&uuid2.length==2&&uuid2.bytes[0]==0x0d&&uuid2.bytes[1]==0x18);assert(!atb_ble_uuid_equal(&uuid2,&uuid));
 struct atb_central_scan_config sc={.active=true,.filter_name=true,.filter_address=true,.filter_uuid=true,.duration_s=12,.interval=16,.window=12,.max_results=4,.rssi_min=-100,.address={{1,2,3,4,5,6},ATB_BLE_ADDR_RANDOM},.name="sensor",.uuid=uuid2};uint16_t op=0;
 assert(!atb_central_scan_start(&sc,&op,NULL)&&op==77&&last_request.type==PUPPY_CENTRAL_SCAN_START);assert(last_request.payload[0]==1&&last_request.payload[9]==11&&(int8_t)last_request.payload[10]==-100&&last_request.payload[11]==1&&last_request.payload[12]==6&&last_request.payload[18]==6&&last_request.payload[25]==2);
 struct atb_ble_address addr={{0x78,0x56,0x34,0x12,0x90,0xab},ATB_BLE_ADDR_RANDOM};assert(!atb_central_connect(&addr,15,&op,NULL)&&op==77&&last_request.type==PUPPY_CENTRAL_CONNECT);assert(last_request.payload[0]==1&&last_request.payload[1]==0xab&&last_request.payload[6]==0x78);
 struct atb_central_state cs;int central_rc=atb_central_get_state(&cs,NULL);assert(!central_rc&&cs.state==ATB_CENTRAL_CONNECTED&&cs.session==5&&cs.address.bytes[0]==0x78&&cs.generation==9);
 struct atb_central_diag cd;assert(!atb_central_get_diag(&cd,NULL));
 assert(!atb_central_scan_stop(NULL)&&last_request.type==PUPPY_CENTRAL_SCAN_STOP);assert(!atb_central_connect_cancel(NULL)&&last_request.type==PUPPY_CENTRAL_CONNECT_CANCEL);assert(!atb_central_disconnect(5,NULL)&&last_request.type==PUPPY_CENTRAL_DISCONNECT&&last_request.length==2);
 assert(!atb_gatt_discover(5,ATB_GATT_CHARACTERISTIC,1,65535,&uuid,&op,NULL)&&op==88&&last_request.type==PUPPY_CENTRAL_GATT_DISCOVER&&last_request.payload[7]==16);
 assert(!atb_gatt_read(5,162,22,&op,NULL)&&last_request.type==PUPPY_CENTRAL_GATT_READ&&last_request.payload[4]==22);
 uint8_t write_data[]={1,2,3};assert(!atb_gatt_write(5,162,0,write_data,sizeof(write_data),&op,NULL)&&last_request.type==PUPPY_CENTRAL_GATT_WRITE);assert(!atb_gatt_write_no_rsp(5,162,write_data,sizeof(write_data),&op,NULL)&&last_request.type==PUPPY_CENTRAL_GATT_WRITE_NO_RSP);
 assert(!atb_gatt_subscribe(5,162,163,true,&op,NULL)&&last_request.payload[6]==2);assert(!atb_gatt_unsubscribe(5,7,&op,NULL)&&last_request.type==PUPPY_CENTRAL_GATT_UNSUBSCRIBE);uint16_t mtu;assert(!atb_gatt_get_mtu(5,&mtu,NULL)&&mtu==65);assert(!atb_gatt_exchange_mtu(5,&op,NULL));struct atb_gatt_state gs;assert(!atb_gatt_get_state(&gs,NULL)&&gs.busy&&gs.operation==ATB_GATT_OP_READ&&gs.session==5);
 atomic_store(&mode,6);unsigned before_pm=atomic_load(&request_count);
 pthread_t pm_thread;pthread_create(&pm_thread,NULL,pm_waker,NULL);
 for(int i=0;i<1000&&atomic_load(&request_count)==(int)before_pm;i++)k_msleep(1);
 assert(atb_pm_sleep(&pm,NULL)==-EBUSY);assert(!atb_ping(data,4,NULL));
 pthread_join(pm_thread,NULL);assert(!atomic_load(&pm_thread_rc));atomic_store(&mode,0);
 printf("PASS: typed API, lifecycle errors, early TX_DONE, sessions/CCC, BUSY, disconnect contract, callbacks/barrier, concurrent commands, timeout recovery, reset invalidation and overflow\n");
 return 0;
}
