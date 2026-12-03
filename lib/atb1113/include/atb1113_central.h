#ifndef ATB1113_CENTRAL_H
#define ATB1113_CENTRAL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
struct atb_event;
struct atb_result;

#define ATB_CENTRAL_NAME_MAX 24u
#define ATB_CENTRAL_AD_MAX 24u
#define ATB_CENTRAL_VALUE_MAX 240u
#define ATB_CENTRAL_DIAG_COUNT 18u
#define ATB_GATT_SUBSCRIPTION_LIMIT 3u
enum atb_ble_address_type { ATB_BLE_ADDR_PUBLIC=0, ATB_BLE_ADDR_RANDOM=1 };
struct atb_ble_address { uint8_t bytes[6]; enum atb_ble_address_type type; };
struct atb_ble_uuid { uint8_t length; uint8_t bytes[16]; };
enum atb_central_phase { ATB_CENTRAL_INACTIVE, ATB_CENTRAL_IDLE,
    ATB_CENTRAL_SCANNING, ATB_CENTRAL_CONNECTING, ATB_CENTRAL_CONNECTED,
    ATB_CENTRAL_DISCONNECTING };
struct atb_central_scan_config {
    bool active, duplicates, filter_name, filter_address, filter_rssi,
         filter_uuid, filter_connectable;
    uint16_t duration_s, interval, window, max_results;
    int8_t rssi_min;
    struct atb_ble_address address;
    const char *name;
    struct atb_ble_uuid uuid;
};
struct atb_central_state {
    enum atb_central_phase state;
    bool scan_stop_pending, connect_cancel_pending;
    uint16_t scan_operation, connect_operation, session;
    uint32_t generation;
    struct atb_ble_address address;
    uint8_t last_status, last_reason;
    int32_t sdk_error;
};
enum atb_gatt_kind { ATB_GATT_SERVICE=0, ATB_GATT_CHARACTERISTIC=1, ATB_GATT_DESCRIPTOR=2 };
enum atb_gatt_operation { ATB_GATT_OP_NONE=0, ATB_GATT_OP_DISCOVER=1,
    ATB_GATT_OP_READ=2, ATB_GATT_OP_WRITE=3, ATB_GATT_OP_WRITE_NO_RSP=4,
    ATB_GATT_OP_SUBSCRIBE=5, ATB_GATT_OP_UNSUBSCRIBE=6, ATB_GATT_OP_MTU=7 };
enum atb_gatt_event_kind { ATB_CENTRAL_EVENT_DEVICE_FOUND, ATB_CENTRAL_EVENT_SCAN_DONE,
    ATB_CENTRAL_EVENT_CONNECTED, ATB_CENTRAL_EVENT_CONNECT_FAILED,
    ATB_CENTRAL_EVENT_DISCONNECTED, ATB_CENTRAL_EVENT_GATT_RESULT,
    ATB_CENTRAL_EVENT_GATT_DONE, ATB_CENTRAL_EVENT_GATT_READ_DATA,
    ATB_CENTRAL_EVENT_GATT_SUBSCRIPTION, ATB_CENTRAL_EVENT_GATT_NOTIFICATION,
    ATB_CENTRAL_EVENT_GATT_INDICATION, ATB_CENTRAL_EVENT_GATT_MTU };
struct atb_central_event {
    enum atb_gatt_event_kind kind;
    uint16_t operation_id, session;
    struct atb_ble_address address;
    uint32_t generation;
    uint16_t handle, start_handle, end_handle, offset, subscription_id;
    uint8_t attribute_type, properties, status, att_error, reason, mode, action;
    struct atb_ble_uuid uuid;
    int8_t rssi;
    uint8_t adv_type, flags, connectable, name_length, ad_length, uuid_length;
    uint16_t advertisements, reported, dropped, mtu;
    uint8_t data_offset, data_length, name_offset, ad_offset;
    /* Variable bytes are in atb_event.wire_data; access with helper. */
};
struct atb_gatt_state {
    bool busy, canceling;
    enum atb_gatt_operation operation;
    uint16_t operation_id, session, last_operation_id;
    uint32_t generation, dropped, terminal_overflow;
    uint8_t subscriptions, last_operation, last_status, last_att_error,
            subscription_limit, queue_high_water;
};
struct atb_central_diag { uint32_t values[ATB_CENTRAL_DIAG_COUNT]; };
const uint8_t *atb_central_event_data(const struct atb_event *event);
const char *atb_central_event_name(const struct atb_event *event);
int atb_ble_uuid_from_string(const char *text, struct atb_ble_uuid *uuid);
bool atb_ble_uuid_equal(const struct atb_ble_uuid *a, const struct atb_ble_uuid *b);
int atb_central_scan_start(const struct atb_central_scan_config *config,
                           uint16_t *operation_id, struct atb_result *result);
int atb_central_scan_stop(struct atb_result *result);
int atb_central_connect(const struct atb_ble_address *address, uint16_t timeout_s,
                        uint16_t *operation_id, struct atb_result *result);
int atb_central_connect_cancel(struct atb_result *result);
int atb_central_disconnect(uint16_t session, struct atb_result *result);
int atb_central_get_state(struct atb_central_state *state, struct atb_result *result);
int atb_central_get_diag(struct atb_central_diag *diag, struct atb_result *result);
int atb_gatt_discover(uint16_t session, enum atb_gatt_kind kind,
                      uint16_t start_handle, uint16_t end_handle,
                      const struct atb_ble_uuid *uuid, uint16_t *operation_id,
                      struct atb_result *result);
int atb_gatt_read(uint16_t session, uint16_t handle, uint16_t offset,
                  uint16_t *operation_id, struct atb_result *result);
int atb_gatt_write(uint16_t session, uint16_t handle, uint16_t offset,
                   const uint8_t *data, size_t length, uint16_t *operation_id,
                   struct atb_result *result);
int atb_gatt_write_no_rsp(uint16_t session, uint16_t handle,
                          const uint8_t *data, size_t length,
                          uint16_t *operation_id, struct atb_result *result);
int atb_gatt_subscribe(uint16_t session, uint16_t value_handle,
                       uint16_t ccc_handle, bool indicate,
                       uint16_t *operation_id, struct atb_result *result);
int atb_gatt_unsubscribe(uint16_t session, uint16_t subscription_id,
                         uint16_t *operation_id, struct atb_result *result);
int atb_gatt_get_mtu(uint16_t session, uint16_t *mtu, struct atb_result *result);
int atb_gatt_exchange_mtu(uint16_t session, uint16_t *operation_id,
                          struct atb_result *result);
int atb_gatt_get_state(struct atb_gatt_state *state, struct atb_result *result);
#endif
