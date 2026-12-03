#ifndef ATB1113_TEST_H
#define ATB1113_TEST_H
#include "atb1113.h"
#if !defined(CONFIG_ATB1113_TEST_HOOKS) || !CONFIG_ATB1113_TEST_HOOKS
#error "Test hooks must be explicitly enabled"
#endif
int atb_test_fault(unsigned int which);
/* Deliberate stale-session probe bypasses BLE preflight, not wire validation. */
int atb_test_send_session(uint16_t session, const uint8_t *data, size_t length,
                         struct atb_result *result);
#endif
