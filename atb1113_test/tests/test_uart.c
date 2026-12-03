#include "atb_uart.h"
#include <zephyr/drivers/uart.h>
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

struct device fake_device = {.ready = 1};
static uart_irq_callback_user_data_t handler;
static void *context;
static bool tx_enabled, rx_enabled;
static uint8_t input[2048], sent[4096];
static unsigned int input_used, input_pos, sent_used, credit;
static int error;
uint32_t k_uptime_get_32(void) { return 1234; }
int uart_configure(const struct device *d, const struct uart_config *c)
{
    (void)d;
    assert(c->baudrate == 115200 && c->data_bits == 8 && c->stop_bits == 1);
    assert(!c->parity && !c->flow_ctrl);
    return 0;
}
int uart_irq_callback_user_data_set(const struct device *d, uart_irq_callback_user_data_t cb, void *p)
{ (void)d; handler = cb; context = p; return 0; }
int uart_irq_update(const struct device *d) { (void)d; return 1; }
int uart_irq_rx_ready(const struct device *d) { (void)d; return input_pos < input_used; }
int uart_irq_tx_ready(const struct device *d) { (void)d; return credit > 0; }
int uart_irq_is_pending(const struct device *d)
{ return (rx_enabled && uart_irq_rx_ready(d)) || (tx_enabled && uart_irq_tx_ready(d)); }
void uart_irq_tx_enable(const struct device *d)
{
    if (!tx_enabled) {
        tx_enabled = true;
        if (credit) { handler(d, context); } /* Real driver can call inline. */
    }
}
void uart_irq_tx_disable(const struct device *d) { (void)d; tx_enabled = false; }
void uart_irq_rx_enable(const struct device *d) { (void)d; rx_enabled = true; }
void uart_irq_rx_disable(const struct device *d) { (void)d; rx_enabled = false; }
int uart_err_check(const struct device *d) { (void)d; int e = error; error = 0; return e; }
int uart_fifo_read(const struct device *d, uint8_t *p, int n)
{
    (void)d;
    int i;
    for (i = 0; i < n && input_pos < input_used; ++i) { p[i] = input[input_pos++]; }
    return i;
}
int uart_fifo_fill(const struct device *d, const uint8_t *p, int n)
{
    (void)d;
    if ((unsigned int)n > credit) { n = credit; }
    memcpy(sent + sent_used, p, n); sent_used += n; credit -= n;
    return n;
}
static void interrupt(void) { handler(&fake_device, context); }

int main(void)
{
    struct atb_uart_stats s;
    uint8_t pattern[1024], byte;
    uint32_t stamp;
    for (size_t i = 0; i < sizeof(pattern); ++i) { pattern[i] = i; }
    assert(!atb_uart_init());
    credit = 7;
    assert(!atb_uart_send(pattern, 530));
    assert(sent_used == 7); /* Inline kick saw published ring contents. */
    for (unsigned int i = 0; i < 80; ++i) { credit = 7; interrupt(); }
    assert(sent_used == 530 && !memcmp(sent, pattern, 530));
    atb_uart_stats_get(&s);
    assert(!s.tx_used && s.tx_fifo_bytes == 530);
    credit = 0;
    assert(!atb_uart_send(pattern, 1024));
    assert(atb_uart_send(pattern, 1) < 0); /* No partial frame enqueued. */
    atb_uart_stats_get(&s); assert(s.tx_used == 1024 && s.tx_full == 1);
    for (unsigned int i = 0; i < 150; ++i) { credit = 11; interrupt(); }
    assert(sent_used == 1554 && !memcmp(sent+530, pattern, 1024));
    memcpy(input, pattern, 1024); input_used = 1024;
    interrupt();
    for (unsigned int i = 0; i < 1024; ++i) {
        assert(atb_uart_get(&byte, &stamp) == 1 && byte == pattern[i] && stamp == 1234);
    }
    assert(!atb_uart_get(&byte, &stamp));
    input_pos = 0; input_used = 1025; interrupt();
    assert(atb_uart_get(&byte, &stamp) < 0);
    assert(!atb_uart_get(&byte, &stamp));
    error = 1; interrupt();
    assert(atb_uart_get(&byte, &stamp) < 0);
    atb_uart_stats_get(&s);
    assert(s.rx_overflows == 1 && s.hardware_errors == 1 && s.rx_high_water == 1024);
    puts("PASS: UART1 fake driver, inline callback, partial FIFO writes, ring wrap, whole-frame admission, RX timestamps, overflow and hardware errors");
}
