#include "atb_ble_model.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put16(uint8_t *p,unsigned n){p[0]=n;p[1]=n>>8;}
static struct puppy_frame state(unsigned session,unsigned reason){
 struct puppy_frame f={.version=1,.type=0xe0,.length=22};f.payload[0]=reason;f.payload[1]=13;put16(f.payload+2,session);put16(f.payload+4,23);put16(f.payload+6,20);return f;
}
int main(void){
 struct atb_ble_model m;atb_model_init(&m);struct atb_event e;
 struct puppy_frame f=state(1,3);assert(!atb_model_event(&m,&f,&e));assert(e.value.state.session==1&&m.state.flags==13);
 assert(!atb_model_reserve(&m,65535,1,42));
 assert(atb_model_reserve(&m,65535,2,99)==ATB_BUSY);assert(atb_model_pending(&m)==1);
 f=state(2,3);assert(!atb_model_event(&m,&f,&e));
 f=(struct puppy_frame){.version=1,.type=0xe2,.length=9};put16(f.payload,65535);put16(f.payload+2,1);f.payload[4]=2;
 assert(!atb_model_event(&m,&f,&e));assert(e.value.tx.matched&&e.value.tx.receipt.tag==42&&e.value.tx.result==ATB_TX_UNSUBSCRIBED);
 assert(!atb_model_event(&m,&f,&e));assert(!e.value.tx.matched&&e.stale&&m.unknown==1);
 f=(struct puppy_frame){.version=1,.type=0xe1,.length=3,.payload={1,0,0xff}};
 assert(atb_model_event(&m,&f,&e)==1);f.payload[0]=2;assert(!atb_model_event(&m,&f,&e)&&e.value.rx.data[0]==0xff);
 f.length=65;assert(atb_model_event(&m,&f,&e)<0);
 f=(struct puppy_frame){.version=1,.type=0xe2,.length=9};f.payload[4]=99;assert(atb_model_event(&m,&f,&e)<0);
 assert(!atb_model_reserve(&m,3,2,1));f=state(0,1);assert(!atb_model_event(&m,&f,&e));assert(e.invalidated_jobs==1&&e.generation==2&&!atb_model_pending(&m));
 f=state(1,4);assert(atb_model_event(&m,&f,&e)==1); /* late old link-down */
 f=(struct puppy_frame){.version=1,.type=PUPPY_EVT_CENTRAL_CONNECTED,.length=15};put16(f.payload,7);put16(f.payload+2,5);f.payload[4]=1;memcpy(f.payload+5,(uint8_t[]){0x78,0x56,0x34,0x12,0x90,0xab},6);f.payload[11]=9;
 assert(!atb_model_event(&m,&f,&e)&&e.value.central.kind==ATB_CENTRAL_EVENT_CONNECTED&&m.central.session==5&&m.central.state==ATB_CENTRAL_CONNECTED);
 f=(struct puppy_frame){.version=1,.type=PUPPY_EVT_CENTRAL_DEVICE_FOUND,.length=21};put16(f.payload,4);f.payload[2]=1;memcpy(f.payload+3,(uint8_t[]){1,2,3,4,5,6},6);f.payload[9]=(uint8_t)-55;f.payload[11]=1;f.payload[13]=3;memcpy(f.payload+14,"tag",3);f.payload[17]=3;memcpy(f.payload+18,(uint8_t[]){2,1,6},3);
 assert(!atb_model_event(&m,&f,&e)&&e.value.central.kind==ATB_CENTRAL_EVENT_DEVICE_FOUND&&e.value.central.rssi==-55&&!memcmp(atb_central_event_name(&e),"tag",3)&&!memcmp(atb_central_event_data(&e),(uint8_t[]){2,1,6},3));
 f=(struct puppy_frame){.version=1,.type=PUPPY_EVT_CENTRAL_GATT_RESULT,.length=15};put16(f.payload,3);put16(f.payload+2,5);f.payload[4]=3;put16(f.payload+5,17);put16(f.payload+7,17);put16(f.payload+9,18);f.payload[11]=0x0a;f.payload[12]=2;f.payload[13]=0x0d;f.payload[14]=0x18;
 assert(!atb_model_event(&m,&f,&e)&&e.value.central.uuid.length==2&&e.value.central.uuid.bytes[0]==0x0d&&e.value.central.handle==17);
 f=(struct puppy_frame){.version=1,.type=PUPPY_EVT_CENTRAL_GATT_NOTIFICATION,.length=13};put16(f.payload,1);put16(f.payload+2,4);put16(f.payload+4,17);f.payload[9]=3;memcpy(f.payload+10,(uint8_t[]){0xa1,0xb2,0xc3},3);
 assert(atb_model_event(&m,&f,&e)==1);put16(f.payload+2,5);assert(!atb_model_event(&m,&f,&e)&&e.value.central.kind==ATB_CENTRAL_EVENT_GATT_NOTIFICATION&&e.value.central.data_length==3&&atb_central_event_data(&e)[2]==0xc3);
 f=(struct puppy_frame){.version=1,.type=PUPPY_EVT_CENTRAL_GATT_DONE,.length=8};put16(f.payload,3);put16(f.payload+2,5);f.payload[4]=1;assert(!atb_model_event(&m,&f,&e)&&m.gatt.last_operation_id==3&&!m.gatt.busy);
 puts("PASS: typed event schema, current/stale sessions, old-session cancellation, duplicate completion, bounds and boot generation");
}
