#include "atb_central_test.h"
#include "atb_tests.h"
#include "atb1113.h"
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static void hex(const uint8_t *p,size_t n){for(size_t i=0;i<n;i++)printk("%02x",p[i]);}
static void address_print(const struct atb_ble_address *a)
{printk("%02X:%02X:%02X:%02X:%02X:%02X (%s)",a->bytes[0],a->bytes[1],a->bytes[2],a->bytes[3],a->bytes[4],a->bytes[5],a->type==ATB_BLE_ADDR_PUBLIC?"public":"random");}
static void event_print(const struct atb_event *e)
{
    const struct atb_central_event *c=&e->value.central;
    switch(c->kind){
    case ATB_CENTRAL_EVENT_DEVICE_FOUND:
        printk("\nCENTRAL found op=%u ",c->operation_id);address_print(&c->address);
        printk(" RSSI=%d connectable=%u flags=0x%02x name='%.*s' AD=",c->rssi,c->connectable,c->flags,c->name_length,atb_central_event_name(e));hex(atb_central_event_data(e),c->ad_length);printk("\n");break;
    case ATB_CENTRAL_EVENT_SCAN_DONE:printk("\nCENTRAL scan done op=%u reason=%u adv=%u reported=%u dropped=%u\n",c->operation_id,c->reason,c->advertisements,c->reported,c->dropped);break;
    case ATB_CENTRAL_EVENT_CONNECTED:printk("\nCENTRAL connected op=%u session=%u ",c->operation_id,c->session);address_print(&c->address);printk(" gen=%u\n",c->generation);break;
    case ATB_CENTRAL_EVENT_CONNECT_FAILED:printk("\nCENTRAL connect failed op=%u reason=%u cancelled=%u\n",c->operation_id,c->reason,c->status);break;
    case ATB_CENTRAL_EVENT_DISCONNECTED:printk("\nCENTRAL disconnected session=%u reason=%u local=%u ",c->session,c->reason,c->status);address_print(&c->address);printk("\n");break;
    case ATB_CENTRAL_EVENT_GATT_RESULT:
        printk("\nGATT result op=%u session=%u type=%u handle=%u start=%u end/value=%u props=0x%02x uuid=",c->operation_id,c->session,c->attribute_type,c->handle,c->start_handle,c->end_handle,c->properties);hex(c->uuid.bytes,c->uuid.length);printk("\n");break;
    case ATB_CENTRAL_EVENT_GATT_DONE:printk("\nGATT done op=%u session=%u kind=%u status=%u ATT=0x%02x\n",c->operation_id,c->session,c->attribute_type,c->status,c->att_error);break;
    case ATB_CENTRAL_EVENT_GATT_READ_DATA:printk("\nGATT read op=%u offset=%u len=%u data=",c->operation_id,c->offset,c->data_length);hex(atb_central_event_data(e),c->data_length);printk("\n");break;
    case ATB_CENTRAL_EVENT_GATT_SUBSCRIPTION:printk("\nGATT subscription id=%u session=%u handle=%u action=%u status=%u mode=%u\n",c->subscription_id,c->session,c->handle,c->action,c->status,c->mode);break;
    case ATB_CENTRAL_EVENT_GATT_NOTIFICATION:case ATB_CENTRAL_EVENT_GATT_INDICATION:
        printk("\nGATT %s id=%u session=%u handle=%u len=%u data=",c->kind==ATB_CENTRAL_EVENT_GATT_NOTIFICATION?"notification":"indication",c->subscription_id,c->session,c->handle,c->data_length);hex(atb_central_event_data(e),c->data_length);printk("\n");break;
    case ATB_CENTRAL_EVENT_GATT_MTU:printk("\nGATT MTU op=%u session=%u mtu=%u status=%u\n",c->operation_id,c->session,c->mtu,c->status);break;
    }
}
bool atb_central_test_event(const struct atb_event *event)
{if(event&&event->type==ATB_EVENT_CENTRAL){event_print(event);return true;}return false;}
static bool parse_address(const char *s,struct atb_ble_address *a)
{
    if(!s||!a)return false;
    for(unsigned i=0;i<6;i++){
        unsigned value=0;
        for(unsigned j=0;j<2;j++){
            char c=s[i*3+j];unsigned digit;
            if(c>='0'&&c<='9')digit=(unsigned)(c-'0');
            else if(c>='a'&&c<='f')digit=(unsigned)(c-'a'+10);
            else if(c>='A'&&c<='F')digit=(unsigned)(c-'A'+10);
            else return false;
            value=(value<<4)|digit;
        }
        a->bytes[i]=(uint8_t)value;
        if(i<5&&s[i*3+2]!=':')return false;
    }
    if(s[17]!='\0')return false;
    return true;
}
static bool parse_hex(const char *s,uint8_t *out,size_t max,size_t *n)
{size_t l=strlen(s);if((l&1)||l/2>max)return false;*n=l/2;for(size_t i=0;i<*n;i++){char pair[3]={s[2*i],s[2*i+1],0};char *end;unsigned long v=strtoul(pair,&end,16);if(*end)return false;out[i]=(uint8_t)v;}return true;}
static void result(const char *name,int rc,const struct atb_result *r,uint16_t id)
{printk("%s rc=%d status=%u sent=%u",name,rc,r?r->status:0,r?r->sent:0);if(id)printk(" operation=%u",id);printk("\n");}
void atb_central_test_run(void)
{
    for(;;){
        printk("\n=== BLE Central / GATT (API Puppy) ===\n"
            " 1 modo Central   2 modo Peripheral   3 consultar modo/estado\n"
            " 4 iniciar scan   5 parar scan          6 conectar por endereco\n"
            " 7 cancelar conexao 8 desconectar       9 estado/diagnosticos\n"
            "10 descobrir       11 Read              12 Write Request\n"
            "13 Write Without Response 14 Subscribe 15 Unsubscribe\n"
            "16 MTU/negociar    17 definir nome BLE 18 consultar nome BLE\n"
            " 0 voltar\n");
        uint32_t choice=atb_prompt_number("Central",0,18);if(!choice)return;
        struct atb_result r;uint16_t id=0;int rc=0;
        if(choice==1||choice==2){uint32_t transition=0;rc=atb_ble_set_mode(choice==1?ATB_BLE_MODE_CENTRAL:ATB_BLE_MODE_PERIPHERAL,&transition,&r);result("BLE mode",rc,&r,(uint16_t)transition);if(!rc)printk("Transition accepted id=%u; wait for BLE_MODE_CHANGED/FAILED or query mode.\n",transition);}
        else if(choice==3){struct atb_ble_mode_state mode;struct atb_central_state st;rc=atb_ble_get_mode(&mode,&r);result("mode",rc,&r,0);if(!rc)printk("selected=%u active=%u requested=%u phase=%u gen=%u transition=%u err=%d\n",mode.selected,mode.active,mode.requested,mode.phase,mode.generation,mode.transition_id,mode.last_error);rc=atb_central_get_state(&st,&r);result("central state",rc,&r,0);if(!rc)printk("state=%u session=%u generation=%u scan-op=%u connect-op=%u\n",st.state,st.session,st.generation,st.scan_operation,st.connect_operation);}
        else if(choice==4){struct atb_central_scan_config c={0};c.active=atb_prompt_number("Active scan? 1/0",1,1)!=0;c.duration_s=atb_prompt_number("Duration seconds (0 continuous)",15,3600);c.interval=16;c.window=16;c.max_results=atb_prompt_number("Max results (0 unlimited)",20,65535);char line[40];printk("Name filter (empty=none): ");if(atb_console_line(line,sizeof(line))>0){c.filter_name=true;c.name=line;}rc=atb_central_scan_start(&c,&id,&r);result("scan start",rc,&r,id);}
        else if(choice==5){rc=atb_central_scan_stop(&r);result("scan stop",rc,&r,0);}
        else if(choice==6){char line[32];struct atb_ble_address a={0};printk("Address AA:BB:CC:DD:EE:FF: ");if(atb_console_line(line,sizeof(line))<0||!parse_address(line,&a)){printk("Endereco invalido\n");continue;}a.type=atb_prompt_number("Address type 0 public / 1 random",1,1)?ATB_BLE_ADDR_RANDOM:ATB_BLE_ADDR_PUBLIC;uint16_t timeout=atb_prompt_number("Timeout seconds",15,30);rc=atb_central_connect(&a,timeout,&id,&r);result("connect",rc,&r,id);}
        else if(choice==7){rc=atb_central_connect_cancel(&r);result("connect cancel",rc,&r,0);}
        else if(choice==8){uint16_t s=atb_prompt_number("Session",1,65535);rc=atb_central_disconnect(s,&r);result("disconnect",rc,&r,0);}
        else if(choice==9){struct atb_central_state s;struct atb_central_diag d;struct atb_gatt_state g;rc=atb_central_get_state(&s,&r);result("state",rc,&r,0);if(!rc)printk("central=%u session=%u gen=%u status=%u reason=%u SDK=%d\n",s.state,s.session,s.generation,s.last_status,s.last_reason,s.sdk_error);rc=atb_gatt_get_state(&g,&r);result("GATT state",rc,&r,0);if(!rc)printk("busy=%u op=%u op_id=%u session=%u subscriptions=0x%02x/%u dropped=%u terminal_overflow=%u\n",g.busy,g.operation,g.operation_id,g.session,g.subscriptions,g.subscription_limit,g.dropped,g.terminal_overflow);rc=atb_central_get_diag(&d,&r);result("diag",rc,&r,0);if(!rc)printk("scans=%u stopped=%u advertisements=%u reported=%u filtered=%u duplicates=%u drops=%u connects=%u connected=%u failures=%u timeouts=%u cancels=%u\n",d.values[0],d.values[1],d.values[2],d.values[3],d.values[4],d.values[5],d.values[6],d.values[7],d.values[8],d.values[9],d.values[10],d.values[11]);}
        else if(choice==10){uint16_t s=atb_prompt_number("Session",1,65535);unsigned k=atb_prompt_number("0 service / 1 characteristic / 2 descriptor",0,2);uint16_t start=atb_prompt_number("Start handle",1,65535),end=atb_prompt_number("End handle",65535,65535);struct atb_ble_uuid u,*up=NULL;char line[40];printk("UUID filter (empty=none): ");if(atb_console_line(line,sizeof(line))>0){if(atb_ble_uuid_from_string(line,&u)){printk("UUID invalido\n");continue;}up=&u;}rc=atb_gatt_discover(s,(enum atb_gatt_kind)k,start,end,up,&id,&r);result("GATT discovery",rc,&r,id);}
        else if(choice==11){uint16_t s=atb_prompt_number("Session",1,65535),h=atb_prompt_number("Value handle",1,65535),off=atb_prompt_number("Offset",0,65535);rc=atb_gatt_read(s,h,off,&id,&r);result("GATT read",rc,&r,id);}
        else if(choice==12||choice==13){uint16_t s=atb_prompt_number("Session",1,65535),h=atb_prompt_number("Value handle",1,65535);char line[497];uint8_t data[248];size_t n;printk("Data hex: ");if(atb_console_line(line,sizeof(line))<0||!parse_hex(line,data,sizeof(data),&n)||!n){printk("Hex invalido\n");continue;}rc=choice==12?atb_gatt_write(s,h,0,data,n,&id,&r):atb_gatt_write_no_rsp(s,h,data,n,&id,&r);result("GATT write",rc,&r,id);}
        else if(choice==14){uint16_t s=atb_prompt_number("Session",1,65535),vh=atb_prompt_number("Value handle",1,65535),ccc=atb_prompt_number("CCCD handle",1,65535);bool indicate=atb_prompt_number("Indication? 1 / Notification 0",0,1)!=0;rc=atb_gatt_subscribe(s,vh,ccc,indicate,&id,&r);result("subscribe",rc,&r,id);}
        else if(choice==15){uint16_t s=atb_prompt_number("Session",1,65535),sub=atb_prompt_number("Subscription id",1,65535);rc=atb_gatt_unsubscribe(s,sub,&id,&r);result("unsubscribe",rc,&r,id);}
        else if(choice==16){uint16_t s=atb_prompt_number("Session",1,65535),mtu=0;rc=atb_gatt_get_mtu(s,&mtu,&r);result("MTU",rc,&r,0);if(!rc)printk("MTU=%u ATT payload=%u\n",mtu,mtu>=3?mtu-3:0);if(atb_prompt_number("Negotiate? 1/0",0,1)){rc=atb_gatt_exchange_mtu(s,&id,&r);result("exchange MTU",rc,&r,id);}}
        else if(choice==17){char name[ATB_BLE_NAME_MAX+2];printk("Nome BLE (1..%u ASCII imprimivel): ",ATB_BLE_NAME_MAX);if(atb_console_line(name,sizeof(name))<0){printk("Entrada invalida ou acima de %u bytes\n",ATB_BLE_NAME_MAX);continue;}rc=atb_ble_set_name(name,&r);result("BLE name set",rc,&r,0);if(!rc){char configured[ATB_BLE_NAME_MAX+1];size_t length=0;rc=atb_ble_get_name(configured,sizeof(configured),&length,&r);result("BLE name verify",rc,&r,0);if(!rc)printk("Nome configurado: '%s' (%u bytes)\n",configured,(unsigned)length);else printk("Nao foi possivel consultar o nome configurado\n");}}
        else if(choice==18){char name[ATB_BLE_NAME_MAX+1];size_t length=0;rc=atb_ble_get_name(name,sizeof(name),&length,&r);result("BLE name get",rc,&r,0);if(!rc)printk("Advertising name='%s' (%u bytes); GAP Device Name permanece PoodleToy\n",name,(unsigned)length);}
        atb_events_pump();
    }
}
