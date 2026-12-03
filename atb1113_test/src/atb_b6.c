#include "atb_b6.h"
#include "atb_b6_model.h"
#include "atb_tests.h"
#include "atb_tput_model.h"
#include "atb_val007_model.h"
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include <errno.h>
#include <string.h>

#define B6_QUEUE_DEPTH 2u
#define B6_TX_TAG_PREFIX 0xb6000000u
#define B6_TX_TAG_MASK 0xff000000u
#define B6_TX_WAIT_MS 7000u
#define B6_ADC_AVG4 1u
#define B6_ADC_WARMUP_COUNT 10u /* ADC_STREAM_WARMUP_COUNT in the wire contract */
#define B6_PERIOD_MIN_US 20000u
#define B6_PERIOD_MAX_US 60000u
#define B6_BLE_REPORT_EXTRA 8u
#define B7_WRITE_REPORT 9u

struct b6_block_copy {
    uint32_t sequence,first_slot;
    uint8_t count;
    uint32_t slots[B6_MAX_BLOCK_SAMPLES];
    uint16_t raw[B6_MAX_BLOCK_SAMPLES];
};
struct b7_diag_snapshot {
    uint32_t crc,format,frame_timeout,rx_overflow,tx_backpressure,rx_high,tx_high;
    uint32_t ble_rx_accepted,ble_rx_rejected,ble_rx_high,ble_rx_used,ble_control_dropped;
};
static struct {
    bool active,failed,ready,report,errors,extra,stream_started,stream_start_attempted,go_sent,adc_started_here;
    bool concurrent,write_report;
    uint16_t ble_session,payload_limit,period_us;
    uint16_t write_interval_ms,write_size;
    uint8_t channel,profile;
    uint32_t run,stream_id,duration_ms,start_ms,packet_next,packet_attempted;
    uint32_t packets_accepted,tx_done,tx_errors,samples_received,samples_tx_done;
    uint32_t blocks_received,block_gaps,slot_gaps,duplicates,out_of_order,foreign,queue_drops;
    uint32_t done_tag;
    bool done_seen;
    uint32_t peer_packets,peer_samples,peer_expected_samples,peer_missing_packets;
    uint32_t peer_duplicates,peer_invalid,peer_out_of_order,peer_source_block_gaps,peer_slot_gaps;
    struct val007_rx write_rx;
    uint32_t write_attempted,write_accepted,write_elapsed_ms,write_missing;
    uint32_t ping_attempted,ping_ok,ping_errors,ping_rtt_total,ping_rtt_max;
    uint32_t first_adc_ms,last_adc_ms,first_write_ms,last_write_ms;
    uint32_t first_notify_ms,last_notify_ms,first_ping_ms,last_ping_ms;
    uint32_t writes_during_adc,pings_during_adc,common_activity_ms;
    struct b6_block_copy queue[B6_QUEUE_DEPTH];
    uint8_t head,tail,queued;
    struct atb_adc_config original_config,configured_config;
    bool config_changed;
} b6;

static bool capture_b7_diag(struct b7_diag_snapshot *snapshot)
{
    struct atb_diag diag;
    if (atb_get_diag(0,&diag,NULL)) { return false; }
    snapshot->crc=diag.values[ATB_D0_CRC_ERRORS];
    snapshot->format=diag.values[ATB_D0_FORMAT_ERRORS];
    snapshot->frame_timeout=diag.values[ATB_D0_FRAME_TIMEOUTS];
    snapshot->rx_overflow=diag.values[ATB_D0_RX_OVERFLOWS];
    snapshot->tx_backpressure=diag.values[ATB_D0_TX_BACKPRESSURE];
    snapshot->rx_high=diag.values[ATB_D0_RX_HIGH_WATER];
    snapshot->tx_high=diag.values[ATB_D0_TX_HIGH_WATER];
    if (atb_get_diag(1,&diag,NULL)) { return false; }
    snapshot->ble_rx_accepted=diag.values[ATB_D1_BLE_RX_ACCEPTED];
    snapshot->ble_rx_rejected=diag.values[ATB_D1_BLE_RX_REJECTED];
    snapshot->ble_rx_high=diag.values[ATB_D1_BLE_RX_HIGH_WATER];
    snapshot->ble_rx_used=diag.values[ATB_D1_BLE_RX_USED];
    snapshot->ble_control_dropped=diag.values[ATB_D1_BLE_CONTROL_DROPPED];
    return true;
}

static uint32_t le32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static unsigned ble_pending(void){return atb_ble_pending();}

bool atb_b6_event(const struct atb_event *e)
{
    if(!b6.active)return false;
    if(e->type==ATB_EVENT_ADC_STREAM_BLOCK){
        const struct atb_adc_stream_block *src=&e->value.adc_stream.block;
        if(!b6.stream_id || src->id!=b6.stream_id || src->channel!=0xff || !src->count || src->count>B6_MAX_BLOCK_SAMPLES){++b6.foreign;b6.failed=true;return true;}
        if(e->value.adc_stream.duplicate)++b6.duplicates;
        if(e->value.adc_stream.out_of_order)++b6.out_of_order;
        b6.block_gaps+=e->value.adc_stream.missing_blocks;
        b6.slot_gaps+=e->value.adc_stream.missing_slots;
        if (b6.concurrent) {
            uint32_t now=k_uptime_get_32()-b6.start_ms;
            if (!b6.blocks_received) { b6.first_adc_ms=now; }
            b6.last_adc_ms=now;
        }
        if(b6.queued==B6_QUEUE_DEPTH){++b6.queue_drops;b6.failed=true;return true;}
        struct b6_block_copy *dst=&b6.queue[b6.head];
        dst->sequence=src->sequence;dst->first_slot=src->first_slot;dst->count=src->count;
        for(unsigned i=0;i<src->count;i++){dst->slots[i]=src->slot[i];dst->raw[i]=src->raw[i];}
        b6.head=(uint8_t)((b6.head+1u)%B6_QUEUE_DEPTH);++b6.queued;++b6.blocks_received;b6.samples_received+=src->count;
        return true;
    }
    if(e->type==ATB_EVENT_TX_DONE && (e->value.tx.receipt.tag&B6_TX_TAG_MASK)==B6_TX_TAG_PREFIX){
        if(!e->value.tx.matched || e->value.tx.result){++b6.tx_errors;b6.failed=true;}
        else ++b6.tx_done;
        b6.done_tag=e->value.tx.receipt.tag;b6.done_seen=true;
        return true;
    }
    if(e->type==ATB_EVENT_STATE){
        if(e->value.state.session!=b6.ble_session ||
           (e->value.state.flags&(ATB_CONNECTED|ATB_SUBSCRIBED))!=(ATB_CONNECTED|ATB_SUBSCRIBED))b6.failed=true;
        return true;
    }
    if(e->type==ATB_EVENT_RX){
        const uint8_t *p=e->value.rx.data;size_t n=e->value.rx.length;
        if(e->value.rx.session!=b6.ble_session){++b6.foreign;return true;}
        if (b6.concurrent && tp_matches(p,n,b6.run) && n>=TP_HEADER && p[3]==TP_DATA) {
            uint32_t now=k_uptime_get_32()-b6.start_ms;
            if (!b6.write_rx.unique && !b6.write_rx.invalid && !b6.write_rx.duplicates) { b6.first_write_ms=now; }
            b6.last_write_ms=now;
            if (b6.stream_started && now<=b6.duration_ms) { ++b6.writes_during_adc; }
            (void)val007_rx_data(&b6.write_rx,p,n,b6.run);
            return true;
        }
        if(!tp_matches(p,n,b6.run) || n!=TP_CONTROL){++b6.foreign;return true;}
        if(p[3]==TP_READY && !b6.ready)b6.ready=true;
        else if(p[3]==TP_REPORT && !b6.report){b6.peer_packets=le32(p+8);b6.peer_samples=le32(p+12);b6.peer_expected_samples=le32(p+16);b6.report=true;}
        else if(p[3]==TP_ERRORS && !b6.errors){b6.peer_missing_packets=le32(p+8);b6.peer_duplicates=le32(p+12);b6.peer_invalid=le32(p+16);b6.errors=true;}
        else if(p[3]==B6_BLE_REPORT_EXTRA && !b6.extra){b6.peer_out_of_order=le32(p+8);b6.peer_source_block_gaps=le32(p+12);b6.peer_slot_gaps=le32(p+16);b6.extra=true;}
        else if(p[3]==B7_WRITE_REPORT && b6.concurrent && !b6.write_report){
            b6.write_attempted=le32(p+8);b6.write_accepted=le32(p+12);
            b6.write_elapsed_ms=le32(p+16);b6.write_report=true;
        }
        else {++b6.foreign;b6.failed=true;}
        return true;
    }
    if(e->type==ATB_EVENT_OVERFLOW || e->type==ATB_EVENT_LOCAL_RESET){b6.failed=true;return true;}
    return false;
}

static bool wait_ms(uint32_t ms){return atb_test_service(ms);}
static bool send_and_wait(const uint8_t *p,uint16_t length,uint32_t tag)
{
    uint32_t began=k_uptime_get_32();
    for(;;){
        if(!wait_ms(0))return false;
        b6.done_seen=false;b6.done_tag=0;
        struct atb_result result;
        int rc=atb_ble_send_session(b6.ble_session,p,length,tag,NULL,&result);
        if(!rc)break;
        if(rc!=ATB_BUSY){b6.failed=true;printk("B6 BLE_SEND falhou rc=%d; nao repetir envio indeterminado\n",rc);return false;}
        if((uint32_t)(k_uptime_get_32()-began)>=B6_TX_WAIT_MS){b6.failed=true;return false;}
        if(!wait_ms(5))return false;
    }
    began=k_uptime_get_32();
    while(!b6.done_seen || b6.done_tag!=tag){
        if(!wait_ms(5))return false;
        if((uint32_t)(k_uptime_get_32()-began)>=B6_TX_WAIT_MS){b6.failed=true;return false;}
        if(b6.tx_errors)return false;
    }
    return !b6.tx_errors;
}

static bool send_control(uint8_t kind,uint32_t sequence,uint32_t value1,uint32_t value2)
{
    uint8_t p[TP_CONTROL];tp_packet(p,sizeof(p),kind,b6.run,sequence);
    tp_put32(p+12,value1);tp_put32(p+16,value2);
    return send_and_wait(p,sizeof(p),B6_TX_TAG_PREFIX|0x00800000u|(sequence&0x007fffffu));
}

static bool send_block(const struct b6_block_copy *block)
{
    uint8_t packet[B6_MAX_PACKET_SIZE];
    struct b6_sample fragment[B6_MAX_SAMPLES_PER_PACKET];
    const uint8_t per=(uint8_t)((b6.payload_limit-B6_HEADER_SIZE-B6_META_SIZE-B6_CRC_SIZE)/B6_SAMPLE_SIZE);
    if(!per){b6.failed=true;return false;}
    uint8_t fragments=(uint8_t)((block->count+per-1u)/per);
    for(uint8_t index=0,offset=0;index<fragments;index++){
        uint8_t count=(uint8_t)MIN(per,block->count-offset);
        for(unsigned i=0;i<count;i++)fragment[i]=(struct b6_sample){block->slots[offset+i],block->raw[offset+i]};
        uint32_t sequence=b6.packet_next;
        size_t length=b6_encode_fragment(packet,sizeof(packet),b6.run,sequence,b6.channel,
            block->sequence,block->first_slot,index,fragments,offset,block->count,fragment,count);
        if(!length){b6.failed=true;return false;}
        ++b6.packet_attempted;
        if(!send_and_wait(packet,(uint16_t)length,B6_TX_TAG_PREFIX|(sequence&0x007fffffu)))return false;
        if (b6.concurrent) {
            uint32_t now=k_uptime_get_32()-b6.start_ms;
            if (!b6.packets_accepted) { b6.first_notify_ms=now; }
            b6.last_notify_ms=now;
        }
        ++b6.packet_next;++b6.packets_accepted;b6.samples_tx_done+=count;offset=(uint8_t)(offset+count);
    }
    return true;
}

static bool process_queued(void)
{
    while(b6.queued){
        struct b6_block_copy copy=b6.queue[b6.tail];
        b6.tail=(uint8_t)((b6.tail+1u)%B6_QUEUE_DEPTH);--b6.queued;
        if(!send_block(&copy))return false;
    }
    return true;
}

static bool configure_adc(uint8_t channel,bool *started_here)
{
    struct atb_result result;struct atb_adc_status status;struct atb_adc_config config;
    *started_here=false;
    int rc=atb_adc_get_config(&config,&result);if(rc){printk("B6 ADC_GET_CONFIG falhou rc=%d\n",rc);return false;}
    b6.original_config=config;
    rc=atb_adc_get_status(&status,&result);if(rc){printk("B6 ADC_GET_STATUS falhou rc=%d\n",rc);return false;}
    bool match=config.clock_source==1 && config.clock_divider==0 && config.avg[channel]==B6_ADC_AVG4 && config.settle_ms==0 && (config.mask&(1u<<channel));
    if(status.enabled){
        if(!match || status.state!=ADC_READY){printk("B6: ADC ja habilitado com estado/config incompativel; ajuste ADC_CONFIG (HOSC/2/32, /1, AVG4, settle=0) antes.\n");return false;}
        b6.configured_config=config;return true;
    }
    config.mask|=(uint8_t)(1u<<channel);config.clock_source=1;config.clock_divider=0;
    config.avg[channel]=B6_ADC_AVG4;config.settle_ms=0;
    if(memcmp(&config,&b6.original_config,sizeof(config))){
        rc=atb_adc_configure(&config,&result);if(rc){printk("B6 ADC_CONFIG falhou rc=%d\n",rc);return false;}
        b6.config_changed=true;
    }
    b6.configured_config=config;
    rc=atb_adc_start(&status,&result);if(rc || !status.enabled || status.state!=ADC_READY){printk("B6 ADC_START falhou rc=%d\n",rc);return false;}
    *started_here=true;b6.adc_started_here=true;return true;
}

static void restore_adc(void)
{
    struct atb_result result;struct atb_adc_status status;
    if(b6.adc_started_here || b6.config_changed){
        int rc=atb_adc_get_status(&status,&result);
        if(!rc && status.enabled){
            rc=atb_adc_stop(&status,&result);
            if(rc)printk("B6 cleanup ADC_STOP falhou rc=%d\n",rc);
            else printk("B6 cleanup ADC_STOP enabled=%u state=%u\n",status.enabled,status.state);
        }else if(rc)printk("B6 cleanup ADC_GET_STATUS falhou rc=%d\n",rc);
    }
    if(b6.config_changed){
        int rc=atb_adc_configure(&b6.original_config,&result);
        if(rc)printk("B6 cleanup restore ADC_CONFIG falhou rc=%d\n",rc);
        else printk("B6 ADC_CONFIG original restaurada\n");
    }
}

static void b6_run(bool concurrent, uint8_t profile, uint8_t channel,
                   uint32_t seconds, uint32_t period)
{
    if(atb_test_pending_jobs()){printk("B6/VAL-007: aguarde TX_DONE de operacoes anteriores.\n");return;}
    memset(&b6,0,sizeof(b6));
    if(!seconds || period<B6_PERIOD_MIN_US){printk("B6 exige periodo entre 20000 e 60000 us.\n");return;}
    uint32_t first_block_ms=(period*(ADC_STREAM_BLOCK_SAMPLES+B6_ADC_WARMUP_COUNT)+999u)/1000u;
    if(seconds*1000u<first_block_ms){printk("B6 requer ao menos %u s para formar o primeiro bloco nesta configuracao.\n",(first_block_ms+999u)/1000u);return;}
    b6.concurrent=concurrent;b6.profile=profile;b6.channel=channel;
    b6.period_us=(uint16_t)period;b6.duration_ms=seconds*1000u;
    if (concurrent) {
        b6.write_size=(profile==2u)?62u:20u;
        b6.write_interval_ms=(profile==2u)?50u:100u;
        val007_rx_init(&b6.write_rx,b6.write_size);
    }
    struct atb_pm_state pm;struct atb_ble_state ble;struct atb_result result;
    int rc=atb_pm_get_state(&pm,&result);
    if(rc || !pm.confirmed || pm.state!=ATB_PM_READY){printk("B6 exige PM READY confirmado; execute PM_WAKE primeiro.\n");return;}
    rc=atb_ble_get_state(&ble,&result);
    if(rc || (ble.flags&(ATB_CONNECTED|ATB_SUBSCRIBED))!=(ATB_CONNECTED|ATB_SUBSCRIBED)){
        printk("B6 exige Central BLE conectado e Notify habilitado.\n");return;
    }
    b6.ble_session=ble.session;b6.payload_limit=MIN(ble.data_max,ATB_DATA_MAX);
    if(b6.payload_limit<B6_MIN_PACKET_SIZE){printk("B6 BLE data_max=%u; precisa >=%u bytes para enviar amostra com metadados.\n",b6.payload_limit,B6_MIN_PACKET_SIZE);return;}
    if (concurrent && ble.data_max<b6.write_size) {
        printk("VAL-007 precisa suportar BLE Write de %u bytes; data_max=%u.\n",b6.write_size,ble.data_max);return;
    }
    struct atb_client_stats client_before,client_after;struct atb_uart_stats uart_before,uart_after;
    struct b7_diag_snapshot device_diag_before,device_diag_after;
    bool device_diag_before_ok=false,device_diag_after_ok=false;
    atb_events_pump();atb_stats_get(&client_before);atb_uart_stats_get(&uart_before);
    static uint32_t generation;
    b6.run=k_uptime_get_32()^(++generation*2654435761u);if(!b6.run)b6.run=1;
    if (concurrent) {
        printk("VAL-007 C%u run=%08x sessao=%u ADC=A%u/AVG4/%u us duracao=%u s BLEwrite=%u B/%u ms PING=2000 ms; peer --mode b7; q cancela.\n",
            profile,b6.run,b6.ble_session,b6.channel,b6.period_us,seconds,
            b6.write_size,b6.write_interval_ms);
    } else {
        printk("B6 ADC->Puppy->BLE run=%08x sessao=%u canal=A%u AVG4 periodo=%u us duracao=%u s BLEdata_max=%u; peer --mode b6 conectado/Notify ativo; q interrompe.\n",
            b6.run,b6.ble_session,b6.channel,b6.period_us,seconds,b6.payload_limit);
    }
    if(!configure_adc(channel,&b6.adc_started_here)){restore_adc();return;}
    b6.active=true;
    uint32_t packed=(uint32_t)channel|((uint32_t)B6_ADC_AVG4<<8)|((uint32_t)b6.period_us<<16);
    if(!send_control(TP_START,concurrent?(uint32_t)(7u+profile):6u,b6.duration_ms,packed)){b6.failed=true;goto cleanup;}
    {uint32_t began=k_uptime_get_32();while(!b6.ready && !b6.failed && (uint32_t)(k_uptime_get_32()-began)<15000){if(!wait_ms(5))break;}}
    if(!b6.ready || b6.failed){printk("B6: nao recebeu READY do peer.\n");b6.failed=true;goto cleanup;}
    if(!send_control(TP_GO,0,b6.duration_ms,packed)){b6.failed=true;goto cleanup;}
    b6.go_sent=true;
    if (concurrent) {
        device_diag_before_ok = capture_b7_diag(&device_diag_before);
    }
    {
        struct atb_adc_stream_start start;
        /* START may reach the ATB even if its reply is malformed or times out.
         * Always issue STREAM_STOP in cleanup after attempting the command. */
        b6.stream_start_attempted=true;
        rc=atb_adc_stream_start(channel,b6.period_us,B6_ADC_AVG4,true,&start,&result);
        if(rc){printk("B6 ADC_STREAM_START falhou rc=%d rsp_status=%u data_len=%u api=%u adc_error=%u\n",rc,result.status,result.length,result.length?result.data[0]:255u,result.length>1?result.data[1]:255u);b6.failed=true;goto cleanup;}
        b6.stream_id=start.id;b6.stream_started=true;b6.start_ms=k_uptime_get_32();
        uint32_t run_start=b6.start_ms;
        uint32_t next_ping_ms=2000u;
        while(!b6.failed && (uint32_t)(k_uptime_get_32()-run_start)<b6.duration_ms){
            atb_events_pump();
            uint32_t elapsed=(uint32_t)(k_uptime_get_32()-run_start);
            if (b6.concurrent && elapsed>=next_ping_ms) {
                static const uint8_t ping_data[]={0,0x7e,0x7d,0xff};
                struct atb_result ping_result;
                uint32_t ping_begin=k_uptime_get_32();
                if (!b6.ping_attempted) { b6.first_ping_ms=ping_begin-run_start; }
                ++b6.ping_attempted;
                int ping_rc=atb_ping(ping_data,sizeof(ping_data),&ping_result);
                uint32_t ping_end=k_uptime_get_32();
                b6.last_ping_ms=ping_end-run_start;
                if (ping_rc || ping_result.length!=sizeof(ping_data) ||
                    memcmp(ping_result.data,ping_data,sizeof(ping_data))) {
                    ++b6.ping_errors;
                    printk("VAL-007 PING falhou rc=%d len=%u durante concorrencia\n",
                        ping_rc,ping_result.length);
                    b6.failed=true;
                    break;
                }
                ++b6.ping_ok;b6.ping_rtt_total+=ping_result.rtt_ms;
                if (b6.stream_started && b6.last_ping_ms<=b6.duration_ms) { ++b6.pings_during_adc; }
                if (ping_result.rtt_ms>b6.ping_rtt_max) b6.ping_rtt_max=ping_result.rtt_ms;
                next_ping_ms=elapsed+2000u;
            }
            if(!process_queued())break;
            if(!wait_ms(5))break;
        }
        if((uint32_t)(k_uptime_get_32()-run_start)<b6.duration_ms)b6.failed=true;
    }
cleanup:
    {
        struct atb_adc_stream_stats stats;memset(&stats,0,sizeof(stats));
        if(b6.stream_start_attempted){
            rc=atb_adc_stream_stop(&stats,&result);
            if(rc){printk("B6 ADC_STREAM_STOP cleanup falhou rc=%d\n",rc);b6.failed=true;}
            else printk("B6 cleanup ADC_STREAM_STOP id=%u completed=%u transmitted=%u\n",stats.id,stats.completed,stats.samples_transmitted);
            for(unsigned i=0;i<2000 && (b6.queued || atb_events_pending() || ble_pending());i++){
                atb_events_pump();
                if(!process_queued())break;
                if(ble_pending())wait_ms(2);
                else if(atb_events_pending())wait_ms(2);
                else if(b6.queued)wait_ms(2);
                else break;
            }
            if(b6.queued || atb_events_pending() || ble_pending())b6.failed=true;
        }
        restore_adc();
        if(b6.stream_start_attempted){
            printk("B6 ADC stream=%u attempted=%u completed=%u blocks_generated=%u blocks_UART=%u samples_UART=%u missed_deadlines=%u conversion_errors=%u timeouts=%u over_period=%u overflow=%u discarded_stop=%u\n",
                stats.id,stats.attempted,stats.completed,stats.blocks_generated,stats.blocks_transmitted,stats.samples_transmitted,stats.missed_deadlines,stats.errors,stats.timeouts,stats.over_period,stats.overflow_samples,stats.discarded_on_stop);
        }
        if(b6.active && b6.go_sent && !ble_pending()){
            uint32_t packed_end=stats.missed_deadlines;
            if(send_control(TP_END,b6.packet_next,b6.samples_tx_done,packed_end)){
                uint32_t began=k_uptime_get_32();
                while((!b6.report || !b6.errors || !b6.extra ||
                       (b6.concurrent && !b6.write_report)) && !b6.failed &&
                      (uint32_t)(k_uptime_get_32()-began)<20000)if(!wait_ms(5))break;
                if(!b6.report || !b6.errors || !b6.extra ||
                   (b6.concurrent && !b6.write_report))b6.failed=true;
            }else b6.failed=true;
        }
        if(b6.report && b6.errors && b6.extra){
            if(b6.peer_packets!=b6.packet_next || b6.peer_samples!=b6.samples_tx_done ||
               b6.peer_expected_samples!=b6.samples_tx_done || b6.peer_missing_packets ||
               b6.peer_duplicates || b6.peer_invalid || b6.peer_out_of_order || b6.foreign ||
               b6.duplicates || b6.out_of_order || b6.queue_drops)b6.failed=true;
        }else if(b6.stream_started)b6.failed=true;
        if(b6.stream_started && (stats.blocks_transmitted!=b6.blocks_received ||
           stats.samples_transmitted!=b6.samples_received))b6.failed=true;
        if(b6.stream_started && (stats.blocks_generated!=stats.blocks_transmitted ||
           stats.overflow_samples || stats.discarded_on_stop))b6.failed=true;
        if (concurrent) {
            device_diag_after_ok = capture_b7_diag(&device_diag_after);
        }
        atb_events_pump();atb_stats_get(&client_after);atb_uart_stats_get(&uart_after);
        if(client_after.event_drops!=client_before.event_drops ||
           client_after.timeouts!=client_before.timeouts || client_after.crc_errors!=client_before.crc_errors ||
           client_after.format_errors!=client_before.format_errors || client_after.parser_timeouts!=client_before.parser_timeouts ||
           client_after.unexpected!=client_before.unexpected || uart_after.rx_overflows!=uart_before.rx_overflows ||
           uart_after.hardware_errors!=uart_before.hardware_errors)b6.failed=true;
        uint32_t elapsed=b6.stream_started?k_uptime_get_32()-b6.start_ms:0;
        uint64_t useful=(uint64_t)b6.samples_tx_done*2u;
        uint64_t useful_Bps=elapsed?useful*1000u/elapsed:0;
        uint64_t useful_kbit_milli=elapsed?useful*8u*1000u/elapsed:0;
        printk("B6 Puppy stream_blocks=%u stream_samples=%u blocks_ble=%u packets_accepted=%u TX_DONE=%u tx_errors=%u samples_TX_DONE=%u block_gaps=%u slot_gaps=%u queue_drops=%u\n",
            b6.blocks_received,b6.samples_received,b6.packet_next,b6.packets_accepted,b6.tx_done,b6.tx_errors,b6.samples_tx_done,b6.block_gaps,b6.slot_gaps,b6.queue_drops);
        printk("B6 peer packets=%u samples=%u missing_packets=%u duplicates=%u invalid=%u out_of_order=%u source_block_gaps=%u slot_gaps=%u\n",
            b6.peer_packets,b6.peer_samples,b6.peer_missing_packets,b6.peer_duplicates,b6.peer_invalid,b6.peer_out_of_order,b6.peer_source_block_gaps,b6.peer_slot_gaps);
        printk("B6 throughput útil=%llu B/s (%llu.%03llu kbit/s) janela_ADC=%u ms; UARTevent_drops=%u\n",
            (unsigned long long)useful_Bps,(unsigned long long)(useful_kbit_milli/1000u),(unsigned long long)(useful_kbit_milli%1000u),elapsed,client_after.event_drops-client_before.event_drops);
        if (concurrent) {
            b6.write_missing=b6.write_report?val007_rx_missing(&b6.write_rx,b6.write_attempted):0;
            uint32_t common_begin=MAX(MAX(b6.first_adc_ms,b6.first_write_ms),
                                      MAX(b6.first_notify_ms,b6.first_ping_ms));
            uint32_t common_end=MIN(MIN(b6.last_adc_ms,b6.last_write_ms),
                                    MIN(b6.last_notify_ms,b6.last_ping_ms));
            b6.common_activity_ms=common_end>common_begin?common_end-common_begin:0;
            printk("VAL-007 PING attempted=%u ok=%u errors=%u RTTmedia/max=%u/%u ms\n",
                b6.ping_attempted,b6.ping_ok,b6.ping_errors,
                b6.ping_ok?b6.ping_rtt_total/b6.ping_ok:0,b6.ping_rtt_max);
            printk("VAL-007 BLEwrite attempted=%u accepted=%u received=%u missing=%u duplicate=%u invalid=%u reorder=%u peer_elapsed=%u ms\n",
                b6.write_attempted,b6.write_accepted,b6.write_rx.unique,b6.write_missing,
                b6.write_rx.duplicates,b6.write_rx.invalid,b6.write_rx.reordered,b6.write_elapsed_ms);
            printk("VAL-007 activity_ms rel_ADC_start ADC=%u..%u WriteRX=%u..%u NotifyTX=%u..%u PING=%u..%u\n",
                b6.first_adc_ms,b6.last_adc_ms,b6.first_write_ms,b6.last_write_ms,
                b6.first_notify_ms,b6.last_notify_ms,b6.first_ping_ms,b6.last_ping_ms);
            printk("VAL-007 overlap common=%u ms Writes_during_ADC=%u PINGs_during_ADC=%u\n",
                b6.common_activity_ms,b6.writes_during_adc,b6.pings_during_adc);
            if (device_diag_before_ok && device_diag_after_ok) {
                printk("VAL-007 ATB UART diag delta crc=%u format=%u frame_timeout=%u rx_overflow=%u tx_backpressure=%u; RX/TX high_water=%u/%u\n",
                    device_diag_after.crc-device_diag_before.crc,
                    device_diag_after.format-device_diag_before.format,
                    device_diag_after.frame_timeout-device_diag_before.frame_timeout,
                    device_diag_after.rx_overflow-device_diag_before.rx_overflow,
                    device_diag_after.tx_backpressure-device_diag_before.tx_backpressure,
                    device_diag_after.rx_high,device_diag_after.tx_high);
                printk("VAL-007 ATB BLE RX accepted=%u rejected=%u high_water=%u used_final=%u control_dropped=%u\n",
                    device_diag_after.ble_rx_accepted-device_diag_before.ble_rx_accepted,
                    device_diag_after.ble_rx_rejected-device_diag_before.ble_rx_rejected,
                    device_diag_after.ble_rx_high,device_diag_after.ble_rx_used,
                    device_diag_after.ble_control_dropped-device_diag_before.ble_control_dropped);
            } else {
                printk("VAL-007 ATB GET_DIAG page 0/1 indisponivel; usar diagnosticos do host e contadores de aplicacao.\n");
            }
            if (!b6.write_report || !b6.write_attempted ||
                b6.write_accepted!=b6.write_attempted || b6.write_rx.unique!=b6.write_accepted ||
                b6.write_missing || b6.write_rx.duplicates || b6.write_rx.invalid ||
                b6.write_rx.reordered || !b6.ping_attempted || b6.ping_errors ||
                !b6.writes_during_adc || !b6.pings_during_adc ||
                !b6.common_activity_ms) b6.failed=true;
            printk("VAL-007 C%u: %s funcional%s\n",profile,
                b6.failed?"FAIL / INCOMPLETO":"PASS",
                stats.missed_deadlines?" (deadlines ADC registrados separadamente)":"");
        } else {
            printk("VAL-005/B6: %s ponta a ponta%s\n",b6.failed?"FAIL / INCOMPLETO":"PASS",stats.missed_deadlines?" (deadlines ADC perdidos registrados separadamente)":"");
        }
    }
    b6.active=false;
}

void atb_b6_run(void)
{
    uint8_t channel=(uint8_t)atb_prompt_number("Entrada PoodleToy A0-A5 (0..5)",0,5);
    uint32_t seconds=atb_prompt_number("Duracao segundos",30,120);
    uint32_t period=atb_prompt_number("Periodo ADC us (envelope validado >=20000)",20000,B6_PERIOD_MAX_US);
    b6_run(false,0,channel,seconds,period);
}

void atb_val007_run(void)
{
    uint8_t profile=(uint8_t)atb_prompt_number("Perfil 1=C1 nominal, 2=C2 maior BLE, 3=C3 ADC 40ms",1,3);
    uint32_t seconds=atb_prompt_number("Duracao segundos",30,120);
    if (!profile) { printk("VAL-007 perfil deve ser 1, 2 ou 3.\n");return; }
    uint32_t period=(profile==3u)?40000u:60000u;
    b6_run(true,profile,0,seconds,period);
}
