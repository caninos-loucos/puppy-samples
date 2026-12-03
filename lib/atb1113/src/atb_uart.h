#ifndef ATB_TEST_UART_H
#define ATB_TEST_UART_H
#include <stddef.h>
#include <stdint.h>
#include "atb1113.h"
int atb_uart_init(void);
int atb_uart_send(const uint8_t *bytes, size_t length);
/* Arrival timestamp recorded when draining the driver's RX FIFO. */
int atb_uart_get(uint8_t *byte, uint32_t *arrival_ms);
void atb_uart_wait(void);
void atb_uart_stats_get(struct atb_uart_stats *out);
#endif
