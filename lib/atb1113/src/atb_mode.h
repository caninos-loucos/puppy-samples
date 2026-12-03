#ifndef ATB_MODE_INTERNAL_H
#define ATB_MODE_INTERNAL_H
#include "atb1113.h"
#include "ble_mode.h"
int atb_decode_mode(const uint8_t *data,size_t length,struct atb_ble_mode_state *out);
#endif
