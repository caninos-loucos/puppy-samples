#include "atb_throughput.h"
#include "atb_tput_model.h"
#include "atb1113.h"
#include "atb_tests.h"
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include <string.h>
#include <errno.h>

static struct {
    bool active, tx, ready, ended, report, errors, failed;
    uint16_t session, size;
    uint32_t run, expected, peer_unique, peer_ms, peer_dup, peer_bad, peer_order;
    uint32_t attempted, accepted, busy, done, done_failed, foreign, unknown;
    uint32_t data_started, data_elapsed;
    uint32_t pace_interval_ms, last_accepted_ms;
    bool paced_once;
    struct tp_rx rx;
} t;
static uint16_t le16(const uint8_t *p) { return p[0]|((uint16_t)p[1]<<8); }
static unsigned pending(void) { return atb_ble_pending(); }
bool atb_throughput_event(const struct atb_event *e)
{
    if (!t.active) { return false; }
    if (e->type==ATB_EVENT_TX_DONE) {
        if (!e->value.tx.matched || (e->value.tx.receipt.tag!=1 && e->value.tx.receipt.tag!=2)) {
            ++t.unknown; t.failed=true;
        } else if (e->value.tx.result) { ++t.done_failed; t.failed=true; }
        else if (e->value.tx.receipt.tag==1) { ++t.done; }
    } else if (e->type==ATB_EVENT_RX) {
        const uint8_t *p=e->value.rx.data;
        size_t n=e->value.rx.length;
        if (e->value.rx.session!=t.session || !tp_matches(p,n,t.run)) { ++t.foreign; return true; }
        if (p[3]==TP_DATA && !t.tx && t.ready && !t.ended) {
            if (!t.data_started) { t.data_started=k_uptime_get_32(); }
            tp_rx_data(&t.rx,p,n);
        }
        else if (n!=TP_CONTROL) { t.failed=true; }
        else if (p[3]==TP_READY && !t.ready) { t.ready=true; }
        else if (p[3]==TP_END && !t.tx && !t.ended && t.ready) {
            t.expected=tp_u32(p+8); t.peer_ms=tp_u32(p+12);
            if (t.expected>TP_LIMIT || le16(p+16)!=t.size || !t.peer_ms || !t.data_started) { t.failed=true; }
            t.ended=true; t.data_elapsed=k_uptime_get_32()-t.data_started;
        } else if (p[3]==TP_REPORT && t.tx && t.ended && !t.report) {
            t.peer_unique=tp_u32(p+8); t.peer_ms=tp_u32(p+12);
            t.expected=tp_u32(p+16); t.report=true;
        } else if (p[3]==TP_ERRORS && t.tx && t.ended && !t.errors) {
            t.peer_dup=tp_u32(p+8); t.peer_bad=tp_u32(p+12);
            t.peer_order=tp_u32(p+16); t.errors=true;
        } else { t.failed=true; }
    } else if (e->type==ATB_EVENT_STATE) {
        if (e->value.state.session!=t.session || (e->value.state.flags&(ATB_CONNECTED|ATB_SUBSCRIBED))!=(ATB_CONNECTED|ATB_SUBSCRIBED)) { t.failed=true; }
    } else { t.failed=true; }
    return true;
}
static bool service(void)
{
    if (!atb_test_service(0)) { t.failed=true; }
    return !t.failed;
}
static int send_packet(const uint8_t *data,uint16_t length,bool is_data)
{
    if (is_data) { ++t.attempted; }
    int rc=atb_ble_send_session(t.session,data,length,is_data?1:2,NULL,NULL);
    if (rc<0) { t.failed=true; printk("Vazao: timeout/erro UART=%d; envio indeterminado, sem retry\n",rc); }
    else if (!rc) { if (is_data) { ++t.accepted; } }
    else if (rc!=ATB_BUSY) { t.failed=true; printk("Vazao: status BLE=%d\n",rc); }
    return rc;
}
static bool control(uint8_t kind, uint32_t seq, uint32_t value, uint32_t extra)
{
    uint8_t data[TP_CONTROL];
    tp_packet(data,sizeof(data),kind,t.run,seq);
    tp_put32(data+12,value); tp_put32(data+16,extra);
    uint32_t start=k_uptime_get_32();
    do {
        if (!service()) { return false; }
        int rc=send_packet(data,sizeof(data),false);
        if (!rc) { return true; }
        if (rc!=ATB_BUSY) { return false; }
        k_msleep(1);
    } while ((uint32_t)(k_uptime_get_32()-start)<7000);
    t.failed=true; return false;
}
static bool drain(void)
{
    uint32_t start=k_uptime_get_32();
    while ((pending() || atb_events_pending()) && !t.failed && (uint32_t)(k_uptime_get_32()-start)<7000) {
        service(); k_msleep(1);
    }
    if (pending()) { t.failed=true; }
    return !t.failed;
}
static void rate(const char *name,uint32_t count,uint32_t ms)
{
    uint64_t bytes=(uint64_t)count*t.size, useful=(uint64_t)count*(t.size-TP_HEADER);
    uint64_t bits=tp_rate(bytes*8,ms), useful_bits=tp_rate(useful*8,ms);
    printk("%s: pacotes=%u tempo=%u ms GATT_bytes=%llu taxa=%llu B/s (%llu.%03llu kbit/s)\n",
        name,count,ms,(unsigned long long)bytes,(unsigned long long)tp_rate(bytes,ms),
        (unsigned long long)(bits/1000),(unsigned long long)(bits%1000));
    printk("Dados uteis (sem header de teste de 12 bytes): %llu B/s (%llu.%03llu kbit/s)\n",
        (unsigned long long)tp_rate(useful,ms),(unsigned long long)(useful_bits/1000),
        (unsigned long long)(useful_bits%1000));
}
void atb_throughput_run(bool transmit, bool b3_config)
{
    if (atb_test_pending_jobs()) { printk("Aguarde TX_DONE dos testes anteriores.\n"); return; }
    struct atb_ble_state state;
    int rc=atb_ble_get_state(&state,NULL);
    if (rc || (state.flags&(ATB_CONNECTED|ATB_SUBSCRIBED))!=(ATB_CONNECTED|ATB_SUBSCRIBED)) {
        printk("Conecte o peer de vazao e habilite Notify antes do teste.\n"); return;
    }
    uint16_t session=state.session, limit=MIN(state.data_max,ATB_DATA_MAX);
    if (limit<TP_CONTROL) { printk("Necessario data_max >=20 para controle do teste.\n"); return; }
    uint32_t seconds=atb_prompt_number("Duracao segundos",30,120);
    uint16_t size=atb_prompt_number("Payload GATT (minimo 13)",20,limit);
    if (!seconds || size<=TP_HEADER) { return; }
    uint32_t pace_interval_ms=0;
    if (b3_config && atb_prompt_number(
            "Politica 0=maximo throughput 1=taxa limitada",0,1)) {
        pace_interval_ms=atb_prompt_number("Intervalo minimo entre envios ms",20,60000);
        if (!pace_interval_ms) { return; }
    }
    /* Same parameter snapshot outside the measured interval. */
    struct atb_diag diag;
    int diag_before_rc=atb_get_diag(1,&diag,NULL);
    if (!diag_before_rc) {
        printk("BLE intervalo=%u unidades(1,25ms) latencia=%u supervision=%u unidades(10ms)\n",
            diag.values[ATB_D1_BLE_INTERVAL_UNITS],diag.values[ATB_D1_BLE_LATENCY],
            diag.values[ATB_D1_BLE_SUPERVISION_10MS]);
    }
    struct atb_client_stats before,after;
    struct atb_uart_stats ub,ua;
    atb_events_pump();
    atb_stats_get(&before); atb_uart_stats_get(&ub);
    static uint32_t generation;
    memset(&t,0,sizeof(t));
    t.tx=transmit; t.session=session; t.size=size;
    t.pace_interval_ms=pace_interval_ms;
    t.run=k_uptime_get_32() ^ (++generation * 2654435761u);
    if (!t.run) { t.run=1; }
    tp_rx_init(&t.rx,t.run,size);
    printk("Vazao %s run=%08x sessao=%u mtu=%u data_max=%u payload=%u politica=%s intervalo_ms=%u; q cancela. Sem impressao por pacote.\n",
        transmit?"Puppy->peer":(b3_config?"PC->Puppy":"peer->Puppy"),t.run,session,state.mtu,limit,size,
        pace_interval_ms?"limitada":"maximo",pace_interval_ms);
    t.active=true;
    uint32_t start=k_uptime_get_32();
    uint32_t start_meta=size;
    /* B4 encodes the host pacing request in START.value2[31:16]. The B3
     * notification receiver keeps the original size-only encoding. */
    if (!transmit && b3_config) { start_meta=tp_b4_start_meta(size,(uint16_t)pace_interval_ms); }
    if (!control(TP_START,transmit?1:2,seconds*1000,start_meta)) { goto finish; }
    while (!t.ready && !t.failed && (uint32_t)(k_uptime_get_32()-start)<15000) { service(); k_msleep(1); }
    if (!t.ready) { printk("Sem READY: abra o peer de vazao; nRF Connect sozinho nao executa este protocolo.\n"); t.failed=true; goto finish; }
    if (transmit) {
        t.data_started=k_uptime_get_32();
        uint8_t data[ATB_DATA_MAX];
        while (!t.failed && (uint32_t)(k_uptime_get_32()-t.data_started)<seconds*1000 && t.accepted<TP_LIMIT) {
            if (!service()) { break; }
            if (t.pace_interval_ms && t.paced_once) {
                uint32_t now=k_uptime_get_32();
                uint32_t elapsed=now-t.data_started;
                if (elapsed>=seconds*1000) { break; }
                uint32_t since=now-t.last_accepted_ms;
                if (since<t.pace_interval_ms) {
                    uint32_t wait=t.pace_interval_ms-since;
                    uint32_t remaining=seconds*1000-elapsed;
                    if (wait>=remaining) {
                        if (!atb_test_service(remaining)) { break; }
                        break;
                    }
                    if (!atb_test_service(wait)) { break; }
                }
            }
            tp_packet(data,size,TP_DATA,t.run,t.accepted);
            rc=send_packet(data,size,true);
            if (rc==ATB_BUSY) { ++t.busy; k_msleep(1); }
            else if (!rc) { t.last_accepted_ms=k_uptime_get_32(); t.paced_once=true; }
        }
        if (!drain()) { goto finish; }
        t.data_elapsed=k_uptime_get_32()-t.data_started;
        t.ended=true;
        if (t.accepted==TP_LIMIT) { printk("Limite de 65535 pacotes atingido; janela reduzida.\n"); }
        if (!control(TP_END,t.accepted,t.data_elapsed,size)) { goto finish; }
        start=k_uptime_get_32();
        while ((!t.report || !t.errors) && !t.failed && (uint32_t)(k_uptime_get_32()-start)<10000) { service(); k_msleep(1); }
        if (!t.report || !t.errors) { printk("Relatorio remoto incompleto: entrega NAO confirmada.\n"); t.failed=true; }
        if (!t.accepted || t.done!=t.accepted || t.expected!=t.accepted || t.peer_unique!=t.accepted || !t.peer_ms ||
            t.peer_dup || t.peer_bad || t.peer_order) { t.failed=true; }
    } else {
        if (!control(TP_GO,0,seconds*1000,size)) { goto finish; }
        start=k_uptime_get_32();
        while (!t.ended && !t.failed && (uint32_t)(k_uptime_get_32()-start)<seconds*1000+10000) { service(); k_msleep(1); }
        if (!t.ended) { printk("Sem END remoto: ensaio incompleto.\n"); t.failed=true; goto finish; }
        bool bad=!t.rx.unique || tp_missing(&t.rx,t.expected) || t.rx.unique!=t.expected ||
            t.rx.invalid || t.rx.duplicates || t.rx.reordered;
        /* Report observed reception even when the data audit failed. */
        control(TP_REPORT,t.rx.unique,t.data_elapsed,t.expected);
        control(TP_ERRORS,t.rx.duplicates,t.rx.invalid,t.rx.reordered);
        t.failed|=bad;
    }
    drain();
finish:
    /* Keep ownership of submitted jobs while observing their late completion;
     * never retry an indeterminate UART transaction. */
    start=k_uptime_get_32();
    while ((pending() || atb_events_pending()) && (uint32_t)(k_uptime_get_32()-start)<7000) {
        atb_events_pump(); k_msleep(1);
    }
    /* Bound cleanup; unresolved jobs remain an explicit failure. */
    if (pending()) { t.failed=true; }
    atb_stats_get(&after); atb_uart_stats_get(&ua);
    struct atb_diag diag_after;
    int diag_after_rc=-EIO;
    if (!transmit && b3_config) { diag_after_rc=atb_get_diag(1,&diag_after,NULL); }
    if (after.event_drops!=before.event_drops || after.crc_errors!=before.crc_errors ||
        after.format_errors!=before.format_errors || after.parser_timeouts!=before.parser_timeouts ||
        after.unexpected!=before.unexpected || after.timeouts!=before.timeouts ||
        ua.rx_overflows!=ub.rx_overflows || ua.hardware_errors!=ub.hardware_errors) { t.failed=true; }
    if (transmit) {
        rate("Local TX_DONE",t.done,t.data_elapsed);
        if (t.report && t.errors && t.peer_ms && t.peer_unique<=t.accepted) { rate("Recebido pelo peer",t.peer_unique,t.peer_ms); }
        printk("blocos_tentados=%u bytes_tentados=%llu aceitos=%u bytes_aceitos=%llu BUSY=%u TX_DONEok=%u falhas=%u pendentes=%u remoto=%u duplicados=%u invalidos=%u fora_ordem=%u\n",
            t.attempted,(unsigned long long)t.attempted*t.size,t.accepted,
            (unsigned long long)t.accepted*t.size,t.busy,t.done,t.done_failed,
            pending(),t.peer_unique,t.peer_dup,t.peer_bad,t.peer_order);
    } else {
        rate("Recebido no Puppy",t.rx.unique,t.data_elapsed);
        printk("peer_enviou=%u recebidos=%u ausentes=%u duplicados=%u invalidos=%u fora_ordem=%u\n",
            t.expected,t.rx.unique,tp_missing(&t.rx,t.expected),t.rx.duplicates,t.rx.invalid,t.rx.reordered);
        if (!diag_before_rc && !diag_after_rc) {
            printk("BLE RX diag delta accepted=%u rejected=%u; high_water=%u/%u\n",
                diag_after.values[ATB_D1_BLE_RX_ACCEPTED]-diag.values[ATB_D1_BLE_RX_ACCEPTED],
                diag_after.values[ATB_D1_BLE_RX_REJECTED]-diag.values[ATB_D1_BLE_RX_REJECTED],
                diag_after.values[ATB_D1_BLE_RX_HIGH_WATER],diag_after.values[ATB_D1_BLE_RX_USED]);
        } else { printk("BLE RX diagnostics unavailable before/after\n"); }
    }
    printk("UART delta RX=%u TXfifo=%u timeouts=%u eventos_perdidos=%u trafego_alheio=%u TX_DONEdesconhecido=%u\n",
        ua.rx_bytes-ub.rx_bytes,ua.tx_fifo_bytes-ub.tx_fifo_bytes,after.timeouts-before.timeouts,
        after.event_drops-before.event_drops,t.foreign,t.unknown);
    printk("Erros delta CRC=%u formato=%u parser_timeout=%u inesperadas=%u RXoverflow=%u HW=%u; picos RX=%u TX=%u\n",
        after.crc_errors-before.crc_errors,after.format_errors-before.format_errors,
        after.parser_timeouts-before.parser_timeouts,after.unexpected-before.unexpected,
        ua.rx_overflows-ub.rx_overflows,ua.hardware_errors-ub.hardware_errors,
        ua.rx_high_water,ua.tx_high_water);
    printk("Vazao: %s (maximo observado nesta configuracao; nao maximo teorico)\n",t.failed?"FAIL / INCOMPLETO":"PASS ponta a ponta");
    t.active=false;
}
