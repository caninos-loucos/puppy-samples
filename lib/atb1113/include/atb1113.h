#ifndef ATB1113_H
#define ATB1113_H
#include <zephyr/kernel.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "atb_diag_fields.h"
#include "atb_adc_types.h"
#define ATB_MAX_PAYLOAD 256u
#define ATB_DATA_MAX 62u
#define ATB_BLE_NAME_MAX 26u
#define ATB_DIAG_MAX_FIELDS 63u
#define ATB_RX_SIZE 1024u
#define ATB_TX_SIZE 1024u

enum atb_status {
    ATB_OK=0, ATB_UNKNOWN_COMMAND=1, ATB_BAD_LENGTH=2, ATB_NOT_READY=3,
    ATB_NOT_CONNECTED=4, ATB_NOT_SUBSCRIBED=5, ATB_BUSY=6,
    ATB_IO_ERROR=7, ATB_STALE_SESSION=8
};
enum atb_ble_reason {
    ATB_BLE_QUERY, ATB_BLE_INIT, ATB_BLE_ADV_CHANGED, ATB_BLE_LINK_UP,
    ATB_BLE_LINK_DOWN, ATB_BLE_LINK_CHANGED, ATB_BLE_CONNECT_ERROR
};
enum atb_tx_result {
    ATB_TX_OK, ATB_TX_DISCONNECTED, ATB_TX_UNSUBSCRIBED,
    ATB_TX_ERROR, ATB_TX_TIMEOUT, ATB_TX_MTU
};
#define ATB_CAP_PING (1u<<0)
#define ATB_CAP_INFO (1u<<1)
#define ATB_CAP_CAPS (1u<<2)
#define ATB_CAP_UART_IRQ (1u<<3)
#define ATB_CAP_CRC16 (1u<<4)
#define ATB_CAP_BLE_PERIPHERAL (1u<<8)
#define ATB_CAP_ASYNC_EVENTS (1u<<9)
#define ATB_CAP_DIAG (1u<<10)
#define ATB_CAP_PM (1u<<11)
#define ATB_CAP_ADC (1u<<12)
#define ATB_CAP_BLE_MODE (1u<<13)
#define ATB_CAP_BLE_CENTRAL_SCAN (1u<<14)
#define ATB_CAP_BLE_CENTRAL_CONN (1u<<15)
#define ATB_CAP_BLE_GATT_DISCOVERY (1u<<16)
#define ATB_CAP_BLE_GATT_READ (1u<<17)
#define ATB_CAP_BLE_GATT_WRITE (1u<<18)
#define ATB_CAP_BLE_GATT_SUBSCRIBE (1u<<19)
#define ATB_CAP_BLE_GATT_MTU (1u<<20)
#define ATB_CAP_BLE_DYNAMIC_NAME (1u<<21)
#define ATB_READY 1u
#define ATB_ADVERTISING 2u
#define ATB_CONNECTED 4u
#define ATB_SUBSCRIBED 8u
/* 0 = success, positive = ATB status (or equivalent local preflight), negative
 * = errno. sent distinguishes a firmware response from a local rejection. */
struct atb_result {
    bool sent;
    uint8_t type, status;
    uint16_t sequence, length; /* data length, excludes status */
    uint32_t rtt_ms, generation;
    uint8_t data[ATB_MAX_PAYLOAD-1];
};
struct atb_caps { uint32_t bits; uint16_t max_payload; };
struct atb_diag { uint8_t version, page, count; uint32_t values[ATB_DIAG_MAX_FIELDS]; };
struct atb_ble_state {
    bool valid;
    enum atb_ble_reason reason;
    uint8_t flags, rx_free, tx_free;
    uint16_t session, mtu, data_max;
    uint32_t control_dropped, rx_rejected, generation;
    int32_t error;
};
#include "atb1113_central.h"
enum atb_ble_mode { ATB_BLE_MODE_NONE=0, ATB_BLE_MODE_PERIPHERAL=1,
                    ATB_BLE_MODE_CENTRAL=2 };
enum atb_ble_mode_phase { ATB_BLE_MODE_IDLE=0,
                          ATB_BLE_MODE_TRANSITIONING=1,
                          ATB_BLE_MODE_FAILED=2 };
struct atb_ble_mode_state {
    bool valid;
    enum atb_ble_mode selected, active, requested;
    enum atb_ble_mode_phase phase;
    uint32_t generation, transition_id;
    int32_t last_error;
    uint8_t last_status;
};
struct atb_tx_receipt { uint16_t sequence, session; uint32_t generation, tag; };
enum atb_event_type { ATB_EVENT_STATE, ATB_EVENT_RX, ATB_EVENT_TX_DONE, ATB_EVENT_OVERFLOW, ATB_EVENT_LOCAL_RESET, ATB_EVENT_ADC_BLOCK, ATB_EVENT_ADC_DONE, ATB_EVENT_ADC_STREAM_BLOCK, ATB_EVENT_BLE_MODE_CHANGED, ATB_EVENT_BLE_MODE_FAILED, ATB_EVENT_CENTRAL };
struct atb_event {
    enum atb_event_type type;
    uint16_t sequence;
    uint8_t wire_type;
    uint16_t wire_length;
    uint8_t wire_data[ATB_MAX_PAYLOAD]; /* presentation/advanced diagnostics only */
    uint32_t generation, invalidated_jobs;
    bool stale;
    union {
        struct atb_ble_state state;
        struct atb_ble_mode_state mode;
        struct { uint16_t session, length; uint8_t data[ATB_DATA_MAX]; } rx;
        struct { struct atb_tx_receipt receipt; enum atb_tx_result result; int32_t sdk_error; bool matched; } tx;
        struct { struct atb_adc_block block; bool gap,duplicate,out_of_order; int ack_error; } adc_block;
        struct { struct atb_adc_done done; uint32_t received,missing,duplicates,out_of_order; bool complete; } adc_done;
        struct { struct atb_adc_stream_block block; bool gap,duplicate,out_of_order; uint32_t missing_slots,missing_blocks; } adc_stream;
        struct atb_central_event central;
        uint32_t control_dropped;
    } value;
};
struct atb_client_stats {
    uint32_t requests, replies, timeouts, unexpected, events, event_drops;
    uint32_t crc_errors, format_errors, parser_timeouts, event_high_water;
    uint32_t invalid_events, stale_events, pending_tx, tx_done_unknown;
};
struct atb_uart_stats {
    uint32_t rx_bytes, tx_fifo_bytes, tx_enqueued, irq_calls;
    uint32_t rx_overflows, tx_full, hardware_errors;
    uint32_t rx_used, tx_used, rx_high_water, tx_high_water;
};
enum atb_pm_mode { ATB_PM_BOOT_MIN, ATB_PM_DORMANT_IDLE, ATB_PM_WAKING,
    ATB_PM_READY, ATB_PM_QUIESCING, ATB_PM_ARMING, ATB_PM_FAULT };
#define ATB_PM_COUNTER_COUNT 18u
enum atb_pm_counter { ATB_PM_TRANSITION, ATB_PM_WAKE_REQUESTS, ATB_PM_SLEEP_REQUESTS,
    ATB_PM_WAKES, ATB_PM_SLEEPS, ATB_PM_ABORTED, ATB_PM_INIT_ERRORS,
    ATB_PM_QUIESCE_TIMEOUTS, ATB_PM_CANCELLED_JOBS, ATB_PM_DRAIN_FAILURES,
    ATB_PM_INIT_MS, ATB_PM_SLEEP_MS, ATB_PM_STARTED_MS, ATB_PM_DRAIN_RAW,
    ATB_PM_DRAIN_CHECKS, ATB_PM_INIT_CALLS, ATB_PM_SUPERVISOR_TIMEOUTS,
    ATB_PM_CONTROL_ERRORS };
#define ATB_PM_UART_READY 1u
#define ATB_PM_STACK_READY 2u
#define ATB_PM_SERVICE_READY 4u
#define ATB_PM_DRAIN_UNVERIFIED 8u
struct atb_pm_state {
    bool confirmed; /* false after timeout/reset; state is only local expectation */
    enum atb_pm_mode state;
    uint16_t flags;
    int32_t error;
    uint32_t counters[ATB_PM_COUNTER_COUNT];
};
/* PM calls never retry lifecycle commands. Sleep follows ACK with GET_STATE.
 * A confirmed logical state does not prove physical WFI or measured savings. */
int atb_pm_wake(struct atb_pm_state *state, struct atb_result *result);
int atb_pm_sleep(struct atb_pm_state *state, struct atb_result *result);
int atb_pm_get_state(struct atb_pm_state *state, struct atb_result *result);
int atb_pm_cached_state(struct atb_pm_state *state);
/* Thread context only. Singleton. A successful repeated init is a no-op.
 * UART failures may be retried; no thread exists until UART init succeeds. */
int atb_init(void);
/* Thread context only. Assert ATB1113 RESET_N through Puppy GPIO22 for 200 ms,
 * then release it to high impedance. Uses software open-drain; never drives
 * the line high. Call before atb_init(). */
int atb_hw_reset(void);
/* ADC API v1. Channels and masks use LRADC indices 0..5, NOT hardware IDs 2..7.
 * Config is logical and may be changed only while disabled. START requires PM
 * READY; WAKE never starts ADC. READ is bounded synchronous; SCAN returns an ID
 * immediately and publishes ADC_BLOCK/ADC_DONE through the existing exclusive
 * callback-or-queue delivery policy. No buffer proportional to scan count.
 * Blocks are ACKed after callback return / before event_get returns. Drain the
 * queue or return from callbacks within 5 seconds. ACK failure is exposed on
 * queue events; callbacks see the eventual terminal transport error instead.
 * Do not infer remote delivery from status.transmitted (UART ring admission).
 * Return conventions match BLE: negative local error, positive remote status.
 */
bool atb_adc_result_error(const struct atb_result *result, enum atb_adc_error *error);
int atb_adc_get_caps(struct atb_adc_caps *,struct atb_result *);
int atb_adc_get_config(struct atb_adc_config *,struct atb_result *);
int atb_adc_configure(const struct atb_adc_config *,struct atb_result *);
int atb_adc_get_status(struct atb_adc_status *,struct atb_result *);
int atb_adc_start(struct atb_adc_status *,struct atb_result *);
int atb_adc_stop(struct atb_adc_status *,struct atb_result *);
int atb_adc_read(uint8_t channel,struct atb_adc_sample *,struct atb_result *);
int atb_adc_scan(uint8_t mask,uint32_t scans,bool reverse,uint32_t *id,uint32_t *expected,struct atb_result *);
int atb_adc_cancel(uint32_t id,struct atb_adc_status *,struct atb_result *);
int atb_adc_stream_start(uint8_t channel,uint16_t period_us,uint8_t avg,bool transmit,struct atb_adc_stream_start *,struct atb_result *);
int atb_adc_stream_stop(struct atb_adc_stream_stats *,struct atb_result *);
int atb_adc_stream_stats(struct atb_adc_stream_stats *,struct atb_result *);
/* After a known physical reset (not a retry API): abandon local jobs/cache and
 * preserve UART sequences. Does not reset hardware or transmit a command. */
int atb_confirm_reset(void);
int atb_ping(const uint8_t *data, size_t length, struct atb_result *result);
int atb_get_info(char *text, size_t capacity, struct atb_result *result);
int atb_get_caps(struct atb_caps *caps, struct atb_result *result);
int atb_get_diag(uint8_t page, struct atb_diag *diag, struct atb_result *result);
int atb_ble_get_state(struct atb_ble_state *state, struct atb_result *result);
/* Changes only the advertising Complete Local Name; GAP 0x2A00 remains PoodleToy. */
int atb_ble_set_name(const char *name, struct atb_result *result);
int atb_ble_get_name(char *buffer, size_t capacity, size_t *name_length,
                     struct atb_result *result);
int atb_ble_get_mode(struct atb_ble_mode_state *state,struct atb_result *result);
/* OK means accepted; wait for a mode event or query GET_MODE for completion. */
int atb_ble_set_mode(enum atb_ble_mode desired,uint32_t *transition_id,
                     struct atb_result *result);
int atb_ble_cached_state(struct atb_ble_state *state);
int atb_ble_advertise(bool start, struct atb_result *result);
/* Firmware DISCONNECT takes no payload; expected_session is checked locally. */
int atb_ble_disconnect(uint16_t expected_session, struct atb_result *result);
/* Uses current cached state; call get_state or consume state first. tag belongs
 * to caller and is returned with TX_DONE, even if completion precedes return. */
int atb_ble_send(const uint8_t *data, size_t length, uint32_t tag,
                struct atb_tx_receipt *receipt, struct atb_result *result);
int atb_ble_send_session(uint16_t session, const uint8_t *data, size_t length,
                        uint32_t tag, struct atb_tx_receipt *receipt, struct atb_result *result);
unsigned int atb_ble_pending(void);
unsigned int atb_events_pending(void);
void atb_stats_get(struct atb_client_stats *stats);
void atb_uart_stats_get(struct atb_uart_stats *stats);
/* Default queue mode: one consumer; callback mode rejects queue reads -EBUSY.
 * Data is copied to out. Modes never deliver the same event twice. */
int atb_event_get(struct atb_event *out, k_timeout_t timeout);
typedef void (*atb_event_callback)(const struct atb_event *event, void *user);
/* Separate dispatch thread, not RX/ISR. May call synchronous APIs. Do not block
 * indefinitely. NULL unregisters and waits for an in-flight callback to finish.
 * Registration/removal from inside a callback returns -EDEADLK. user must stay
 * valid until unregister returns. event is valid only during the call. */
int atb_callback_set(atb_event_callback callback, void *user);
#endif
