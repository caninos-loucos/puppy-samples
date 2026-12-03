#ifndef ATB_BLE_MODEL_H
#define ATB_BLE_MODEL_H
#include "atb1113.h"
#include "puppy_protocol.h"
#include "ble_central.h"
struct atb_ble_model {
    struct atb_ble_state state;
    uint32_t generation, unknown, stale, invalid;
    struct atb_central_state central;
    struct atb_gatt_state gatt;
    uint16_t subscription_ids[ATB_GATT_SUBSCRIPTION_LIMIT];
    struct { bool used; struct atb_tx_receipt receipt; } jobs[8];
};
int atb_decode_state(const uint8_t *p, size_t length, struct atb_ble_state *out);
void atb_model_init(struct atb_ble_model *m);
unsigned int atb_model_pending(const struct atb_ble_model *m);
int atb_model_reserve(struct atb_ble_model *m, uint16_t seq, uint16_t session, uint32_t tag);
void atb_model_rejected(struct atb_ble_model *m, uint16_t seq);
/* Serialized externally. 0 valid, 1 stale RX/state suppressed, negative invalid. */
int atb_model_event(struct atb_ble_model *m, const struct puppy_frame *wire, struct atb_event *event);
#endif
