#include "atb_tests.h"
#include "atb_adc_tests.h"
#include "atb_b6.h"
#include "atb_val001_int.h"
#include "atb1113.h"
#include "atb1113_test.h"
#include "atb_throughput.h"
#include "atb_central_test.h"
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "atb_diag_names.h"

static const struct device *const console = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
static bool previous_cr, quiet;
static uint32_t done_ok, done_failed, done_unknown, received;
static uint32_t ble_init_events, last_ble_init_generation;
static void hex(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        printk("%02x", p[i]);
    }
}

void atb_events_pump(void)
{
    static uint32_t reported_drops;
    struct atb_event e;
    for (unsigned i=0;i<4 && !atb_event_get(&e,K_NO_WAIT);++i) {
        if (atb_val001_int_event(&e)) { continue; }
        if (atb_central_test_event(&e)) { continue; }
        if (atb_adc_test_event(&e)) { continue; }
        if (atb_b6_event(&e)) { continue; }
        if (atb_throughput_event(&e)) { continue; }
        if (e.type==ATB_EVENT_TX_DONE) {
            if (e.value.tx.matched) {
                if (!e.value.tx.result) { ++done_ok; } else { ++done_failed; }
            } else { ++done_unknown; }
            if (!quiet) {
                printk("\nTX_DONE req=%u sessao=%u result=%u sdk_error=%d associado=%u\n",
                    e.value.tx.receipt.sequence,e.value.tx.receipt.session,
                    e.value.tx.result,e.value.tx.sdk_error,e.value.tx.matched);
            }
        } else if (e.type==ATB_EVENT_RX) {
            ++received;
            if (!quiet) {
                printk("\nBLE_RX sessao=%u data=",e.value.rx.session);
                hex(e.value.rx.data,e.value.rx.length); printk("\n");
            }
        } else if (e.type == ATB_EVENT_BLE_MODE_CHANGED || e.type == ATB_EVENT_BLE_MODE_FAILED) {
            printk("\nBLE_MODE %s id=%u selecionado=%u ativo=%u fase=%u status=%u erro=%d\n",
                e.type == ATB_EVENT_BLE_MODE_CHANGED ? "CHANGED" : "FAILED",
                e.value.mode.transition_id, e.value.mode.selected, e.value.mode.active,
                e.value.mode.phase, e.value.mode.last_status, e.value.mode.last_error);
        } else if (e.type == ATB_EVENT_STATE) {
            if (e.value.state.reason == ATB_BLE_INIT) {
                ++ble_init_events;
                last_ble_init_generation = e.generation;
                printk("\nATB_BOOT_EVENT BLE_INIT generation=%u invalidated_jobs=%u\n",
                    e.generation, e.invalidated_jobs);
            } else {
                printk("\nBLE_STATE reason=%u flags=0x%02x session=%u generation=%u error=%d\n",
                    e.value.state.reason, e.value.state.flags, e.value.state.session,
                    e.generation, e.value.state.error);
            }
        } else {
            printk("\nEVENT type=0x%02x seq=%u len=%u data=",e.wire_type,e.sequence,e.wire_length);
            hex(e.wire_data,e.wire_length); printk("\n");
        }
    }
    struct atb_client_stats stats; atb_stats_get(&stats);
    if (stats.event_drops!=reported_drops) {
        printk("\nFALHA LOCAL: fila de eventos cheia; descartados=%u\n",stats.event_drops);
        reported_drops=stats.event_drops;
    }
}

static int console_get(void)
{
    unsigned char c;
    if (uart_poll_in(console, &c)) {
        return -1;
    }
    if (c == '\n' && previous_cr) {
        previous_cr = false;
        return -1;
    }
    previous_cr = c == '\r';
    return c;
}

int atb_console_line(char *text, size_t capacity)
{
    size_t used = 0;
    bool overflow = false;
    for (;;) {
        atb_events_pump();
        int c = console_get();
        if (c < 0) { k_msleep(5); continue; }
        if (c == '\r' || c == '\n') {
            text[used] = 0; printk("\n");
            return overflow ? -ENOSPC : (int)used;
        }
        if ((c == 8 || c == 127) && used) {
            --used; printk("\b \b");
        } else if (c >= 32 && c <= 126) {
            if (used + 1 < capacity) { text[used++] = c; printk("%c", c); }
            else { overflow = true; }
        }
    }
}

uint32_t atb_prompt_number(const char *prompt, uint32_t fallback, uint32_t maximum)
{
    char line[24], *end;
    for (;;) {
        printk("%s [%u, max %u]: ", prompt, fallback, maximum);
        if (atb_console_line(line, sizeof(line)) < 0) { continue; }
        if (!line[0]) { return fallback; }
        errno = 0;
        unsigned long n = strtoul(line, &end, 0);
        if (line[0] != '-' && end != line && !*end && !errno && n <= maximum) {
            return (uint32_t)n;
        }
        printk("Valor invalido.\n");
    }
}

static bool service_for(uint32_t ms)
{
    uint32_t start = k_uptime_get_32();
    do {
        atb_events_pump();
        int c = console_get();
        if (c == 'q' || c == 'Q' || c == 3) { return false; }
        if (!ms) { return true; }
        k_msleep(5);
    } while ((uint32_t)(k_uptime_get_32() - start) < ms);
    return true;
}

static int show_result(int rc,const struct atb_result *r,bool show)
{
    if (rc<0) { printk("FALHA transporte=%d\n",rc); return rc; }
    if (show || (rc && !quiet)) {
        printk("Resposta type=0x%02x seq=%u status=%u RTT=%u ms data=",
            r->type,r->sequence,r->status,r->rtt_ms);
        hex(r->data,r->length); printk("%s\n",r->sent?"":" (validacao local)");
    }
    return rc;
}
static bool state(struct atb_ble_state *s)
{
    struct atb_result r;
    int rc=atb_ble_get_state(s,&r);
    if (show_result(rc,&r,true)) { return false; }
    printk("BLE flags=0x%02x sessao=%u MTU=%u data_max=%u RXlivre=%u TXlivre=%u\n",
        s->flags,s->session,s->mtu,s->data_max,s->rx_free,s->tx_free);
    return true;
}

static void stats_print(void)
{
    struct atb_uart_stats u;
    struct atb_client_stats c;
    atb_uart_stats_get(&u); atb_stats_get(&c);
    printk("UART1 RX=%u TXfifo=%u TXenqueued=%u IRQ=%u RXoverflow=%u TXfull=%u HWerrors=%u\n",
        u.rx_bytes, u.tx_fifo_bytes, u.tx_enqueued, u.irq_calls, u.rx_overflows, u.tx_full, u.hardware_errors);
    printk("Rings RX=%u/%u pico=%u TX=%u/%u pico=%u\n", u.rx_used, ATB_RX_SIZE,
        u.rx_high_water, u.tx_used, ATB_TX_SIZE, u.tx_high_water);
    printk("Cmd=%u respostas=%u timeouts=%u inesperadas=%u CRC=%u formato=%u parser_timeout=%u\n",
        c.requests, c.replies, c.timeouts, c.unexpected, c.crc_errors, c.format_errors, c.parser_timeouts);
    printk("Eventos=%u drops=%u pico=%u/16 BLE_RX=%u TXdone_ok=%u failed=%u sem_job=%u\n",
        c.events, c.event_drops, c.event_high_water, received, done_ok, done_failed, done_unknown);
}

static void ping_loop(bool binary)
{
    uint8_t payload[ATB_MAX_PAYLOAD];
    struct atb_result reply;
    /* The reply needs one status byte inside the 256-byte payload limit. */
    uint32_t n = atb_prompt_number("Tamanho", binary ? 255 : 4, ATB_MAX_PAYLOAD - 1);
    uint32_t count = atb_prompt_number("Repeticoes", binary ? 1 : 1000, 1000000);
    uint32_t interval = atb_prompt_number("Intervalo ms", 0, 60000);
    uint32_t ok = 0, failed = 0, maximum = 0;
    uint64_t total = 0;
    struct atb_client_stats before, after;
    atb_stats_get(&before);
    for (uint32_t j = 0; j < n; ++j) { payload[j] = j; }
    if (n >= 4) { payload[0] = 0; payload[1] = 0x7e; payload[2] = 0x7d; payload[3] = 0xff; }
    printk("q interrompe; eventos continuam sendo recebidos.\n");
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t rtt;
        int rc = atb_ping(payload, n, &reply);
        rtt=reply.rtt_ms;
        if (!rc && reply.length == n && !reply.status &&
            !memcmp(reply.data, payload, n)) {
            ++ok; total += rtt; maximum = MAX(maximum, rtt);
        } else {
            ++failed; printk("PING falhou transacao=%u transporte=%d\n", i + 1, rc);
            break; /* Preserve first failure, no automatic retry. */
        }
        if (!((i + 1) % 100)) { printk("OK %u/%u\n", i + 1, count); }
        if (!service_for(interval)) { break; }
    }
    atb_stats_get(&after);
    printk("PING ok=%u falhas=%u RTTmedio=%u ms max=%u ms eventos=%u drops=%u\n",
        ok, failed, ok ? (uint32_t)(total / ok) : 0, maximum,
        after.events-before.events, after.event_drops-before.event_drops);
    if (after.event_drops != before.event_drops) { printk("FALHA: perda local de eventos\n"); }
}

static unsigned int pending_jobs(void) { return atb_ble_pending(); }
unsigned int atb_test_pending_jobs(void)
{
    for (unsigned i=0;i<8;++i) { atb_events_pump(); }
    return pending_jobs();
}
uint32_t atb_test_ble_init_event_count(void) { return ble_init_events; }
uint32_t atb_test_last_ble_init_generation(void) { return last_ble_init_generation; }
bool atb_test_service(uint32_t ms) { return service_for(ms); }
static int show_ble_send(uint16_t sid,const uint8_t *data,uint16_t length,bool show)
{
    struct atb_result r;
    int rc=atb_ble_send_session(sid,data,length,0,NULL,&r);
    show_result(rc,&r,show);
    if (!rc && show) { printk("ACEITO; aguarde TX_DONE. Recebimento no celular exige verificacao remota.\n"); }
    return rc;
}

static void ble_tx(bool continuous, bool stale)
{
    struct atb_result f;
    struct atb_ble_state bs;
    if (!state(&bs)) { return; }
    if ((bs.flags & (ATB_CONNECTED | ATB_SUBSCRIBED)) !=
        (ATB_CONNECTED | ATB_SUBSCRIBED)) {
        printk("Conecte o celular e habilite Notify antes deste teste.\n"); return;
    }
    uint16_t session = bs.session, limit = MIN(bs.data_max, ATB_DATA_MAX);
    if (!limit) { return; }
    uint8_t data[ATB_DATA_MAX] = {0, 0x7e, 0x7d, 0xff};
    uint32_t length = MIN(4u, limit), count = 1, interval = 0, ping = 0;
    if (continuous) {
        if (limit < 4) { printk("Limite insuficiente para contador u32\n"); return; }
        length = atb_prompt_number("Tamanho (minimo 4)", MIN(20u, limit), limit);
        if (length < 4) { return; }
        count = atb_prompt_number("Tentativas", 1000, 1000000);
        interval = atb_prompt_number("Intervalo ms (0 para carga)", 0, 60000);
        ping = atb_prompt_number("Intercalar PING (0/1)", 0, 1);
    } else if (!stale) {
        char line[2 * ATB_DATA_MAX + 1];
        printk("Hex sem espacos (vazio=007e7dff, max=%u bytes): ", limit);
        int n = atb_console_line(line, sizeof(line));
        if (n < 0 || (n & 1) || n > 2 * limit) { printk("Hex invalido\n"); return; }
        if (n) {
            length = n / 2;
            for (int i = 0; i < n; i += 2) {
                char pair[3] = {line[i], line[i+1], 0}, *end;
                unsigned long v = strtoul(pair, &end, 16);
                if (*end || pair[0] == '+' || pair[0] == '-') { printk("Hex invalido\n"); return; }
                data[i/2] = v;
            }
        }
    }
    if (stale) {
        uint16_t old = session - 1;
        struct atb_result probe;
        int rc=atb_test_send_session(old,data,length,&probe);
        show_result(rc,&probe,true);
        printk("Sessao antiga %u: %s (esperado status=8)\n", old,
            rc == ATB_STALE_SESSION ? "PASS" : "FAIL");
        return;
    }
    uint32_t accepted = 0, busy = 0, failures = 0;
    uint32_t initial_ok = done_ok, initial_fail = done_failed;
    struct atb_client_stats before, after;
    atb_stats_get(&before);
    unsigned int initial_pending = pending_jobs();
    if (initial_pending) { printk("Aguarde os TX_DONE pendentes antes de iniciar.\n"); return; }
    quiet = continuous;
    for (uint32_t i = 0; i < count; ++i) {
        if (continuous) {
            for (uint32_t j = 0; j < length; ++j) { data[j] = i + j; }
            data[0] = i; data[1] = i >> 8; data[2] = i >> 16; data[3] = i >> 24;
        }
        int rc = show_ble_send(session, data, length, !continuous);
        if (!rc) { ++accepted; }
        else if (rc == ATB_BUSY) { ++busy; }
        else { ++failures; printk("BLE_SEND interrompido status/erro=%d\n", rc); break; }
        if (ping) {
            static const uint8_t probe[] = {0, 0x7e, 0x7d, 0xff};
            int prc = atb_ping(probe,sizeof(probe),&f);
            if (prc || f.length != 4 || memcmp(f.data, probe, 4)) {
                ++failures; printk("PING intercalado falhou rc=%d\n", prc); break;
            }
        }
        if (!service_for(interval)) { break; }
    }
    uint32_t start = k_uptime_get_32();
    while ((pending_jobs() || atb_events_pending()) && (uint32_t)(k_uptime_get_32()-start) < 7000) {
        if (!service_for(5)) { break; }
    }
    atb_events_pump();
    quiet = false;
    printk("BLE aceitos=%u BUSY=%u falhas_comando=%u TX_DONEok=%u TX_DONEfalha=%u pendentes=%u\n",
        accepted, busy, failures, done_ok-initial_ok, done_failed-initial_fail, pending_jobs());
    if (continuous && busy && !pending_jobs() && !failures && done_failed == initial_fail) {
        /* Explicitly prove queue recovery on the SAME session, no reconnect. */
        uint32_t recovered = done_ok;
        int rc = show_ble_send(session, data, length, true);
        uint32_t recovery_start = k_uptime_get_32();
        while (!rc && pending_jobs() && (uint32_t)(k_uptime_get_32()-recovery_start) < 7000) {
            if (!service_for(5)) { break; }
        }
        printk("Recuperacao apos BUSY na mesma sessao: %s\n",
            !rc && !pending_jobs() && done_ok == recovered+1 ? "PASS local" : "FAIL");
    }
    atb_stats_get(&after);
    if (after.event_drops != before.event_drops) { printk("FALHA: perda local de eventos\n"); }
    printk("TX_DONE nao comprova entrega remota. BUSY rejeita o envio; nao ha retry automatico.\n");
    stats_print();
}

static void pm_print(const struct atb_pm_state *s,int rc)
{
    printk("PM rc=%d confirmado=%u estado=%u flags=0x%04x erro=%d\n",
        rc,s->confirmed,s->state,s->flags,s->error);
    for(unsigned i=0;i<ATB_PM_COUNTER_COUNT;i++)printk("PM[%u]=%u\n",i,s->counters[i]);
}
static void pm_test(unsigned choice)
{
    struct atb_pm_state s={0};int rc;
    if(choice==20){rc=atb_pm_wake(&s,NULL);pm_print(&s,rc);return;}
    if(choice==21){rc=atb_pm_sleep(&s,NULL);pm_print(&s,rc);return;}
    if(choice==22){rc=atb_pm_get_state(&s,NULL);pm_print(&s,rc);return;}
    unsigned count=choice==23?atb_prompt_number("Ciclos",100,100000):1;
    unsigned ok=0;
    static const uint8_t ping[]={0,0x7e,0x7d,0xff};
    for(unsigned i=0;i<count;i++){
        if(!service_for(0))break;
        rc=atb_pm_sleep(&s,NULL);
        if(rc || s.state!=ATB_PM_DORMANT_IDLE) {pm_print(&s,rc);break;}
        rc=atb_ping(ping,sizeof(ping),NULL);
        if(rc || atb_pm_get_state(&s,NULL) || s.state!=ATB_PM_DORMANT_IDLE){pm_print(&s,rc);break;}
        rc=atb_ble_advertise(true,NULL);
        if(rc!=ATB_NOT_READY){printk("FAIL: BLE dormente rc=%d\n",rc);break;}
        if(choice==23){
            rc=atb_pm_wake(&s,NULL);
            struct atb_ble_state bs;
            if(rc || atb_ble_get_state(&bs,NULL) || (bs.flags&ATB_ADVERTISING)){
                printk("FAIL: wake/advertising automatico\n");pm_print(&s,rc);break;
            }
            if(atb_pm_sleep(&s,NULL)){pm_print(&s,-1);break;}
        }
        ++ok;atb_events_pump();
        if(!(ok%100))printk("PM OK %u/%u\n",ok,count);
    }
    printk("PM ciclos/testes ok=%u/%u (estado final dormente)\n",ok,count);
}

void atb_test_run(unsigned int choice)
{
    if (choice>=40 && choice<=42) {
        struct atb_ble_mode_state ms;
        struct atb_result result;
        uint32_t id=0;
        int rc=choice==40 ? atb_ble_get_mode(&ms,&result) :
            atb_ble_set_mode(choice==41 ? ATB_BLE_MODE_PERIPHERAL : ATB_BLE_MODE_CENTRAL,&id,&result);
        printk("BLE_MODE rc=%d status=%u",rc,result.status);
        if (choice!=40) printk(" transition_id=%u",id);
        printk("\n");
        if (choice!=40 && !rc) rc=atb_ble_get_mode(&ms,&result);
        if (!rc) printk("BLE_MODE selecionado=%u ativo=%u solicitado=%u fase=%u geracao=%u id=%u ultimo_status=%u erro=%d\n",
            ms.selected,ms.active,ms.requested,ms.phase,ms.generation,ms.transition_id,
            ms.last_status,ms.last_error);
        if (choice==42) printk("Modo Central selecionavel; scan e GATT Client serao implementados depois.\n");
        atb_events_pump();
        return;
    }
    if (choice == 39) { atb_val001_int_run(); return; }
    if (choice == 34) { atb_val002_run(); return; }
    if(choice>=20 && choice<=24){pm_test(choice);return;}
    if (choice == 18 || choice == 19) { atb_throughput_run(choice == 18, false); return; }
    if (choice == 35) { atb_throughput_run(true, true); return; }
    if (choice == 36) { atb_throughput_run(false, true); return; }
    if (choice == 37) { atb_b6_run(); return; }
    struct atb_result f;
    if (choice == 5 || choice == 13 || choice == 15) { ping_loop(choice == 13); return; }
    if (choice == 9 || choice == 12 || choice == 17) { ble_tx(choice == 12, choice == 17); return; }
    if (choice == 16) { stats_print(); return; }
    if (choice == 11) {
        uint32_t seconds = atb_prompt_number("Monitorar segundos", 60, 86400);
        (void)service_for(seconds * 1000); stats_print(); return;
    }
    if (choice == 14) {
        printk("Injecao explicita: truncado, CRC e escape invalido; contadores do ATB aumentarao.\n");
        for (unsigned int i = 0; i < 3; ++i) {
            int rc = atb_test_fault(i);
            printk("Frame invalido %u: timeout esperado: %s (rc=%d)\n",
                i, rc == -ETIMEDOUT ? "PASS" : "FAIL", rc);
            if (rc != -ETIMEDOUT || !service_for(0)) { return; }
            static const uint8_t payload[] = {0, 0x7e, 0x7d, 0xff};
            rc = atb_ping(payload,sizeof(payload),&f);
            show_result(rc,&f,true);
            bool valid = !rc && f.length == 4 && !memcmp(f.data, payload, 4);
            printk("Recuperacao apos falha %u: %s\n", i, valid ? "PASS" : "FAIL");
            if (!valid) { break; }
        }
        return;
    }
    if (choice == 6) { struct atb_ble_state bs; (void)state(&bs); return; }
    if (choice == 10) {
        struct atb_ble_state bs;
        if (state(&bs)) {
            uint16_t sid=atb_prompt_number("Sessao para desconectar",bs.session,65535);
            int rc=atb_ble_disconnect(sid,&f); show_result(rc,&f,true);
        }
        return;
    }
    if (choice == 4) {
        uint8_t page=atb_prompt_number("Pagina",0,4);
        struct atb_diag diag;
        int rc=atb_get_diag(page,&diag,&f);
        if (show_result(rc,&f,false)) { return; }
        printk("DIAG pagina=%u campos=%u\n",diag.page,diag.count);
        for (unsigned i=0;i<diag.count;++i) {
            uint32_t v=diag.values[i];
            if (strstr(diag_names[page][i],"error") && strstr(diag_names[page][i],"last")) {
                printk("[%u] %s=%d\n",i,diag_names[page][i],(int32_t)v);
            } else { printk("[%u] %s=%u\n",i,diag_names[page][i],v); }
        }
        return;
    }
    static const uint8_t ping[]={0,0x7e,0x7d,0xff};
    struct atb_caps caps; char info[256];
    int rc;
    if (choice==1) { rc=atb_ping(ping,sizeof(ping),&f); }
    else if (choice==2) { rc=atb_get_info(info,sizeof(info),&f); }
    else if (choice==3) { rc=atb_get_caps(&caps,&f); }
    else { rc=atb_ble_advertise(choice==7,&f); }
    show_result(rc,&f,true);
    if (!rc && choice==1) { printk("PING PASS\n"); }
    else if (!rc && choice==2) { printk("INFO: %s\n",info); }
    else if (!rc && choice==3) { printk("CAPS=0x%08x max_payload=%u\n",caps.bits,caps.max_payload); }
    atb_events_pump();
}
