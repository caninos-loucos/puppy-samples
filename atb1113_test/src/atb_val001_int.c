#include "atb_val001_int.h"
#include "atb1113.h"
#include "atb_tests.h"
#include "atb_diag_names.h"
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include <errno.h>
#include <string.h>

#define TRACE_CAPACITY 2048u
#define KIND_PING 1u
#define KIND_BLE_SEND 2u
#define KIND_TX_DONE 3u
#define KIND_LINK 4u
#define KIND_ADV_START 5u

struct trace_record {
    uint32_t uptime_ms;
    uint32_t iteration;
    uint16_t uart_sequence;
    uint16_t ble_session;
    uint16_t latency_ms;
    int16_t rc;
    uint8_t kind;
    uint8_t ble_flags;
    uint8_t status;
    uint8_t sent;
};
BUILD_ASSERT(sizeof(struct trace_record) == 20, "VAL001 trace record layout changed");

static struct trace_record records[TRACE_CAPACITY];
static uint16_t write_pos, record_count;
static uint32_t overwritten, next_iteration, run_id;
static bool active;
static bool restart_adv_needed, restart_adv_issued;
static bool link_down_diag_pending;
static struct atb_ble_state latest_ble;
static uint32_t tx_done_ok, tx_done_error, tx_done_unmatched, link_events;
static uint32_t adv_restart_attempts, adv_restart_ok, adv_restart_errors;
static uint32_t link_down_snapshots;

static void record_add(uint8_t kind, uint32_t iteration, uint16_t seq, uint16_t session,
                       uint32_t started_ms, int rc, const struct atb_result *result,
                       uint8_t flags)
{
    struct trace_record *r = &records[write_pos];
    r->uptime_ms = started_ms;
    r->iteration = iteration;
    r->uart_sequence = seq;
    r->ble_session = session;
    r->latency_ms = result ? (uint16_t)MIN(result->rtt_ms, UINT16_MAX) :
        (uint16_t)MIN((uint32_t)(k_uptime_get_32() - started_ms), UINT16_MAX);
    r->rc = (int16_t)CLAMP(rc, INT16_MIN, INT16_MAX);
    r->kind = kind;
    r->ble_flags = flags;
    r->status = result ? result->status : 0xff;
    r->sent = result && result->sent;
    write_pos = (uint16_t)((write_pos + 1u) % TRACE_CAPACITY);
    if (record_count < TRACE_CAPACITY) { ++record_count; }
    else { ++overwritten; }
}

bool atb_val001_int_event(const struct atb_event *event)
{
    if (!active || !event) { return false; }
    if (event->type == ATB_EVENT_STATE) {
        latest_ble = event->value.state;
        ++link_events;
        if (event->value.state.reason == ATB_BLE_LINK_DOWN) {
            restart_adv_needed = true;
            restart_adv_issued = false;
            link_down_diag_pending = true;
        } else if (event->value.state.reason == ATB_BLE_ADV_CHANGED ||
                   event->value.state.reason == ATB_BLE_LINK_UP) {
            if (event->value.state.flags & (ATB_ADVERTISING | ATB_CONNECTED)) {
                restart_adv_needed = false;
                restart_adv_issued = false;
            }
        }
        record_add(KIND_LINK, next_iteration, event->sequence,
                   event->value.state.session,
                   k_uptime_get_32(),
                   event->value.state.error, NULL, event->value.state.flags);
        records[(write_pos + TRACE_CAPACITY - 1u) % TRACE_CAPACITY].status =
            event->value.state.reason;
        return true;
    }
    if (event->type == ATB_EVENT_TX_DONE) {
        if (event->value.tx.matched && event->value.tx.result == ATB_TX_OK) { ++tx_done_ok; }
        else if (event->value.tx.matched) { ++tx_done_error; }
        else { ++tx_done_unmatched; }
        record_add(KIND_TX_DONE, next_iteration,
                   event->value.tx.receipt.sequence,
                   event->value.tx.receipt.session,
                   k_uptime_get_32(),
                   event->value.tx.matched ? (int)event->value.tx.result : -ENOENT,
                   NULL, latest_ble.flags);
        return true;
    }
    return false;
}

static void diag_snapshot(const char *label, uint8_t page)
{
    struct atb_diag d;
    struct atb_result r;
    memset(&r, 0, sizeof(r));
    int rc = atb_get_diag(page, &d, &r);
    printk("VAL001_INT_DIAG %s page=%u rc=%d sent=%u seq=%u\n",
           label, page, rc, r.sent, r.sequence);
    if (rc) { return; }
    for (uint8_t i = 0; i < d.count; ++i) {
        printk("DIAG %s p%u[%u] %s=%u\n", label, page, i,
               diag_names[page][i], d.values[i]);
    }
}

static bool ping_one(uint32_t iteration, uint32_t *ok, uint32_t *errors)
{
    uint8_t payload[9] = {'V','1','E','I'};
    struct atb_result r;
    memcpy(payload + 4, &run_id, sizeof(run_id));
    payload[8] = (uint8_t)iteration;
    memset(&r, 0, sizeof(r));
    uint32_t started = k_uptime_get_32();
    int rc = atb_ping(payload, sizeof(payload), &r);
    bool valid = !rc && r.sent && !r.status && r.length == sizeof(payload) &&
                 !memcmp(r.data, payload, sizeof(payload));
    record_add(KIND_PING, iteration, r.sequence, latest_ble.session, started,
               rc, &r, latest_ble.flags);
    if (valid) { ++*ok; }
    else {
        ++*errors;
        printk("VAL001_INT_PING_FAILURE i=%u rc=%d sent=%u seq=%u status=%u rtt_ms=%u; collecting diagnostics\n",
               iteration, rc, r.sent, r.sequence, r.status, r.rtt_ms);
        diag_snapshot("ON_PING_ERROR", 0);
        diag_snapshot("ON_PING_ERROR", 1);
    }
    return valid;
}

static void restart_advertising_if_needed(uint32_t iteration)
{
    struct atb_result r;
    if (!active || !restart_adv_needed || restart_adv_issued ||
        !(latest_ble.flags & ATB_READY) || (latest_ble.flags & ATB_CONNECTED)) {
        return;
    }
    memset(&r, 0, sizeof(r));
    uint32_t started = k_uptime_get_32();
    ++adv_restart_attempts;
    int rc = atb_ble_advertise(true, &r);
    record_add(KIND_ADV_START, iteration, r.sequence, latest_ble.session,
               started, rc, &r, latest_ble.flags);
    restart_adv_issued = true;
    if (!rc && r.sent && !r.status) { ++adv_restart_ok; }
    else { ++adv_restart_errors; }
}

static void snapshot_link_down_if_needed(void)
{
    if (!active || !link_down_diag_pending) { return; }
    link_down_diag_pending = false;
    ++link_down_snapshots;
    diag_snapshot("LINK_DOWN", 0);
    diag_snapshot("LINK_DOWN", 1);
}

static void print_records(void)
{
    uint16_t start = record_count == TRACE_CAPACITY ? write_pos : 0;
    printk("VAL001_INT_TRACE count=%u overwritten=%u record_bytes=%u\n",
           record_count, overwritten, (unsigned)sizeof(records[0]));
    for (uint16_t i = 0; i < record_count; ++i) {
        const struct trace_record *r = &records[(start + i) % TRACE_CAPACITY];
        const char *kind = r->kind == KIND_PING ? "PING" :
                           r->kind == KIND_BLE_SEND ? "BLE_SEND" :
                           r->kind == KIND_TX_DONE ? "TX_DONE" :
                           r->kind == KIND_ADV_START ? "ADV_START" : "BLE_STATE";
        printk("VAL001_INT_TX start_ms=%u end_ms=%u i=%u kind=%s uart_seq=%u ble_session=%u rc=%d sent=%u status_or_reason=%u latency_ms=%u ble_flags=0x%02x\n",
               r->uptime_ms, r->uptime_ms + r->latency_ms, r->iteration, kind, r->uart_sequence, r->ble_session, r->rc,
               r->sent, r->status, r->latency_ms, r->ble_flags);
    }
}

void atb_val001_int_run(void)
{
    struct atb_ble_state state;
    struct atb_pm_state pm;
    struct atb_result r;
    uint32_t duration_s, interval_ms, send_every, ping_ok = 0, ping_errors = 0;
    uint32_t send_accepted = 0, send_ble_rejected = 0, send_uart_errors = 0, send_timeouts = 0;
    uint32_t send_skipped = 0, iterations = 0, ble_send_index = 0;
    uint32_t run_start;
    struct atb_client_stats client_before, client_after;
    struct atb_uart_stats uart_before, uart_after;

    for (unsigned i = 0; i < 16 && atb_events_pending(); ++i) { atb_events_pump(); }
    memset(&r, 0, sizeof(r));
    if (atb_ble_get_state(&state, &r)) {
        printk("VAL001-E-INT: BLE_STATE indisponivel rc=%d\n", r.status); return;
    }
    if (atb_pm_get_state(&pm, NULL)) {
        printk("VAL001-E-INT: PM_GET_STATE falhou.\n"); return;
    }
    if (pm.state != ATB_PM_READY) {
        printk("VAL001-E-INT exige PM READY; estado atual=%u. Execute PM_WAKE e confirme advertising antes.\n",
               pm.state); return;
    }
    if (!(state.flags & (ATB_ADVERTISING | ATB_CONNECTED))) {
        printk("VAL001-E-INT exige advertising ativo ou conexao BLE. Execute opcao 7 (ADV_START) e tente novamente.\n");
        return;
    }
    duration_s = atb_prompt_number("Duracao segundos", 30, 600);
    interval_ms = atb_prompt_number("Espera entre iteracoes ms (0=maximo)", 100, 1000);
    send_every = atb_prompt_number("BLE_SEND a cada N PINGs", 5, 1000);
    if (!duration_s || !send_every) { printk("Parametros invalidos.\n"); return; }

    memset(records, 0, sizeof(records));
    write_pos = record_count = 0; overwritten = next_iteration = 0;
    tx_done_ok = tx_done_error = tx_done_unmatched = link_events = 0;
    restart_adv_needed = restart_adv_issued = false;
    link_down_diag_pending = false;
    adv_restart_attempts = adv_restart_ok = adv_restart_errors = 0;
    link_down_snapshots = 0;
    run_id = k_uptime_get_32() ^ 0x56414c31u;
    latest_ble = state;
    atb_stats_get(&client_before);
    atb_uart_stats_get(&uart_before);
    diag_snapshot("PRE", 0); diag_snapshot("PRE", 1);
    printk("VAL001-E-INT run=%08x duracao=%u s intervalo=%u ms BLE_SEND_every=%u;\n"
           "Windows: --mode baseline para E-INT-01, --mode disconnect para E-INT-02,\n"
           "--mode phase-sweep para E-INT-03. Notificacao contem run/indice; q encerra.\n",
           run_id, duration_s, interval_ms, send_every);
    active = true;
    run_start = k_uptime_get_32();
    while ((uint32_t)(k_uptime_get_32() - run_start) < duration_s * 1000u) {
        uint32_t i = ++iterations;
        next_iteration = i;
        (void)ping_one(i, &ping_ok, &ping_errors);

        bool sent_marker = false;
        if ((i % send_every) == 0) {
            struct atb_ble_state cached;
            if (!atb_ble_cached_state(&cached)) { latest_ble = cached; }
            if ((latest_ble.flags & (ATB_CONNECTED | ATB_SUBSCRIBED)) ==
                (ATB_CONNECTED | ATB_SUBSCRIBED) && latest_ble.session) {
                uint8_t marker[16] = {'V','1','E','I'};
                struct atb_tx_receipt receipt;
                uint32_t serial = ++ble_send_index;
                memcpy(marker + 4, &run_id, 4);
                memcpy(marker + 8, &serial, 4);
                memcpy(marker + 12, &i, 4);
                memset(&r, 0, sizeof(r));
                uint32_t send_started = k_uptime_get_32();
                int rc = atb_ble_send_session(latest_ble.session, marker, sizeof(marker),
                                              serial, &receipt, &r);
                record_add(KIND_BLE_SEND, i, r.sequence, latest_ble.session,
                           send_started,
                           rc, &r, latest_ble.flags);
                if (!rc && r.sent && !r.status) { ++send_accepted; }
                else {
                    if (rc > 0) { ++send_ble_rejected; }
                    else { ++send_uart_errors; }
                    if (rc == -ETIMEDOUT) { ++send_timeouts; }
                    if (rc < 0) {
                        diag_snapshot("ON_BLE_SEND_ERROR", 0);
                        diag_snapshot("ON_BLE_SEND_ERROR", 1);
                    }
                }
                sent_marker = true;
            } else { ++send_skipped; }
        }
        atb_events_pump();
        snapshot_link_down_if_needed();
        restart_advertising_if_needed(i);
        uint32_t wait_ms = sent_marker ? 1u : interval_ms;
        if (wait_ms && !atb_test_service(wait_ms)) { break; }
        if (!wait_ms && !atb_test_service(1)) { break; }
    }
    uint32_t drain_start = k_uptime_get_32();
    do {
        atb_events_pump();
        snapshot_link_down_if_needed();
        restart_advertising_if_needed(iterations);
        if (!atb_ble_pending() && !atb_events_pending()) { break; }
        k_msleep(10);
    } while ((uint32_t)(k_uptime_get_32() - drain_start) < 3000u);
    active = false;
    atb_events_pump();
    diag_snapshot("POST", 0); diag_snapshot("POST", 1);
    atb_stats_get(&client_after);
    atb_uart_stats_get(&uart_after);
    printk("VAL001_INT_SUMMARY run=%08x duration_ms=%u iterations=%u ping_ok=%u ping_errors=%u BLEaccepted=%u BLEstatus_rejected=%u UARTerrors=%u BLEskipped_disconnected=%u BLE_timeout=%u TX_DONE_ok=%u TX_DONE_error=%u TX_DONE_unmatched=%u link_events=%u link_down_snapshots=%u ADVrestart=%u/%u errors=%u pending=%u\n",
           run_id, (uint32_t)(k_uptime_get_32() - run_start), iterations,
           ping_ok, ping_errors, send_accepted, send_ble_rejected, send_uart_errors, send_skipped,
           send_timeouts, tx_done_ok, tx_done_error, tx_done_unmatched,
           link_events, link_down_snapshots, adv_restart_ok, adv_restart_attempts,
           adv_restart_errors, atb_ble_pending());
    printk("VAL001_INT_LOCAL_DELTA requests=%u replies=%u timeouts=%u unexpected=%u crc=%u format=%u parser_timeouts=%u event_drops=%u invalid_events=%u stale_events=%u tx_done_unknown=%u uart_rx_bytes=%u uart_tx_fifo_bytes=%u uart_tx_enqueued=%u uart_rx_overflow=%u uart_tx_full=%u uart_hw_errors=%u\n",
           client_after.requests - client_before.requests,
           client_after.replies - client_before.replies,
           client_after.timeouts - client_before.timeouts,
           client_after.unexpected - client_before.unexpected,
           client_after.crc_errors - client_before.crc_errors,
           client_after.format_errors - client_before.format_errors,
           client_after.parser_timeouts - client_before.parser_timeouts,
           client_after.event_drops - client_before.event_drops,
           client_after.invalid_events - client_before.invalid_events,
           client_after.stale_events - client_before.stale_events,
           client_after.tx_done_unknown - client_before.tx_done_unknown,
           uart_after.rx_bytes - uart_before.rx_bytes,
           uart_after.tx_fifo_bytes - uart_before.tx_fifo_bytes,
           uart_after.tx_enqueued - uart_before.tx_enqueued,
           uart_after.rx_overflows - uart_before.rx_overflows,
           uart_after.tx_full - uart_before.tx_full,
           uart_after.hardware_errors - uart_before.hardware_errors);
    print_records();
    printk("VAL001_INT_RECOVERY PING/INFO/CAPS follows; no reset is automatic.\n");
    memset(&r, 0, sizeof(r));
    int rc = atb_ping((const uint8_t *)"V1EI-recovery", 13, &r);
    printk("VAL001_INT_RECOVERY_PING rc=%d sent=%u seq=%u status=%u rtt_ms=%u\n",
           rc, r.sent, r.sequence, r.status, r.rtt_ms);
    char info[96]; struct atb_caps caps = {0};
    rc = atb_get_info(info, sizeof(info), &r);
    printk("VAL001_INT_RECOVERY_INFO rc=%d sent=%u\n", rc, r.sent);
    rc = atb_get_caps(&caps, &r);
    printk("VAL001_INT_RECOVERY_CAPS rc=%d sent=%u caps=0x%08x max=%u\n",
           rc, r.sent, caps.bits, caps.max_payload);
}
