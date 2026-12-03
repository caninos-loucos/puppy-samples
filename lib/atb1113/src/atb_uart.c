#include "atb_uart.h"
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/util.h>
#include <errno.h>
#include <string.h>

#define ATB_NODE DT_ALIAS(atb_uart)
#if DT_HAS_CHOSEN(zephyr_console)
BUILD_ASSERT(!DT_SAME_NODE(ATB_NODE, DT_CHOSEN(zephyr_console)),
             "ATB UART must not share the console");
#endif
static const struct device *const dev = DEVICE_DT_GET(ATB_NODE);
static uint8_t rx[ATB_RX_SIZE], tx[ATB_TX_SIZE];
static uint32_t arrival[ATB_RX_SIZE];
static size_t rh, rt, th, tt;
static bool lost;
static struct atb_uart_stats stats;
K_SEM_DEFINE(rx_wake, 0, 1);

static void callback(const struct device *uart, void *context)
{
    ARG_UNUSED(context);
    unsigned int key = irq_lock();
    ++stats.irq_calls;
    while (uart_irq_update(uart) && uart_irq_is_pending(uart)) {
        bool progress = false;
        if (uart_irq_rx_ready(uart)) {
            uint8_t bytes[32];
            int n;
            while ((n = uart_fifo_read(uart, bytes, sizeof(bytes))) > 0) {
                uint32_t now = k_uptime_get_32();
                stats.rx_bytes += n;
                for (int i = 0; i < n; ++i) {
                    if (stats.rx_used == ATB_RX_SIZE) {
                        ++stats.rx_overflows;
                        lost = true;
                    } else {
                        rx[rt] = bytes[i];
                        arrival[rt] = now;
                        rt = (rt + 1) % ATB_RX_SIZE;
                        ++stats.rx_used;
                        stats.rx_high_water = MAX(stats.rx_high_water, stats.rx_used);
                    }
                }
                progress = true;
                k_sem_give(&rx_wake);
            }
        }
        if (uart_irq_tx_ready(uart)) {
            if (!stats.tx_used) {
                uart_irq_tx_disable(uart);
            } else {
                int n = uart_fifo_fill(uart, &tx[th],
                    MIN(MIN(stats.tx_used, ATB_TX_SIZE - th), 32u));
                if (n > 0) {
                    th = (th + n) % ATB_TX_SIZE;
                    stats.tx_used -= n;
                    stats.tx_fifo_bytes += n;
                    progress = true;
                }
            }
        }
        if (!progress) {
            break;
        }
    }
    int errors = uart_err_check(uart);
    if (errors > 0) {
        ++stats.hardware_errors;
        lost = true;
        k_sem_give(&rx_wake);
    }
    irq_unlock(key);
}

int atb_uart_init(void)
{
    if (!device_is_ready(dev)) {
        return -ENODEV;
    }
    const struct uart_config cfg = {
        .baudrate = DT_PROP(ATB_NODE, current_speed), .parity = UART_CFG_PARITY_NONE,
        .stop_bits = UART_CFG_STOP_BITS_1, .data_bits = UART_CFG_DATA_BITS_8,
        .flow_ctrl = UART_CFG_FLOW_CTRL_NONE,
    };
    int rc = uart_configure(dev, &cfg);
    if (rc) {
        return rc;
    }
    uart_irq_rx_disable(dev);
    uart_irq_tx_disable(dev);
    rc = uart_irq_callback_user_data_set(dev, callback, NULL);
    if (!rc) {
        uart_irq_rx_enable(dev);
    }
    return rc;
}

int atb_uart_send(const uint8_t *bytes, size_t length)
{
    if (!length || length > ATB_TX_SIZE) {
        return -EINVAL;
    }
    unsigned int key = irq_lock();
    if (length > ATB_TX_SIZE - stats.tx_used) {
        ++stats.tx_full;
        irq_unlock(key);
        return -ENOSPC;
    }
    for (size_t i = 0; i < length; ++i) {
        tx[tt] = bytes[i];
        tt = (tt + 1) % ATB_TX_SIZE;
    }
    stats.tx_used += length;
    stats.tx_enqueued += length;
    stats.tx_high_water = MAX(stats.tx_high_water, stats.tx_used);
    /* This driver may invoke callback synchronously on enable. Publish first. */
    uart_irq_tx_enable(dev);
    irq_unlock(key);
    return 0;
}

int atb_uart_get(uint8_t *byte, uint32_t *arrival_ms)
{
    unsigned int key = irq_lock();
    int rc = 0;
    if (lost) {
        /* Never concatenate bytes across a known loss. */
        stats.rx_used = 0;
        rh = rt;
        lost = false;
        rc = -EOVERFLOW;
    } else if (stats.rx_used) {
        *byte = rx[rh];
        *arrival_ms = arrival[rh];
        rh = (rh + 1) % ATB_RX_SIZE;
        --stats.rx_used;
        rc = 1;
    }
    irq_unlock(key);
    return rc;
}

void atb_uart_wait(void)
{
    (void)k_sem_take(&rx_wake, K_MSEC(20));
}

void atb_uart_stats_get(struct atb_uart_stats *out)
{
    unsigned int key = irq_lock();
    *out = stats;
    irq_unlock(key);
}
