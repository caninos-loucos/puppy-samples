/* SPDX-License-Identifier: Apache-2.0 */
#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include <atb1113.h>

#include "bridge_core.h"

#define PC_UART_NODE DT_ALIAS(pc_uart)
#define ATB_UART_NODE DT_ALIAS(atb_uart)

BUILD_ASSERT(DT_NODE_HAS_STATUS(PC_UART_NODE, okay), "Puppy UART0 is required");
BUILD_ASSERT(DT_NODE_HAS_STATUS(ATB_UART_NODE, okay), "Puppy UART1 is required");
BUILD_ASSERT(!DT_SAME_NODE(PC_UART_NODE, ATB_UART_NODE),
	     "PC and ATB bridge UARTs must be distinct");

static const struct device *const pc_uart = DEVICE_DT_GET(PC_UART_NODE);
static const struct device *const atb_uart = DEVICE_DT_GET(ATB_UART_NODE);

/* UART0 RX -> ATB UART1 TX; ATB UART1 RX -> UART0 TX. */
static struct bridge_ring to_atb;
static struct bridge_ring to_pc;
static volatile uint32_t pc_uart_errors;
static volatile uint32_t atb_uart_errors;

static struct bridge_ring *rx_destination(const struct device *uart,
					  const struct device **peer)
{
	if (uart == pc_uart) {
		*peer = atb_uart;
		return &to_atb;
	}
	*peer = pc_uart;
	return &to_pc;
}

static struct bridge_ring *tx_source(const struct device *uart)
{
	return uart == pc_uart ? &to_pc : &to_atb;
}

static void bridge_uart_callback(const struct device *uart, void *user_data)
{
	ARG_UNUSED(user_data);
	const struct device *peer;
	struct bridge_ring *rx_ring = rx_destination(uart, &peer);
	struct bridge_ring *tx_ring = tx_source(uart);
	bool kick_peer_tx = false;
	unsigned int key = irq_lock();

	while (uart_irq_update(uart) && uart_irq_is_pending(uart)) {
		bool progress = false;

		if (uart_irq_rx_ready(uart)) {
			uint8_t bytes[64];
			int count;

			while ((count = uart_fifo_read(uart, bytes, sizeof(bytes))) > 0) {
				bool queued = false;
				for (int i = 0; i < count; ++i) {
					queued |= bridge_ring_push(rx_ring, bytes[i]);
				}
				kick_peer_tx |= queued;
				progress = true;
			}
		}

		if (uart_irq_tx_ready(uart)) {
			const uint8_t *data;
			size_t count = bridge_ring_peek(tx_ring, &data);

			if (count == 0u) {
				uart_irq_tx_disable(uart);
			} else {
				int sent = uart_fifo_fill(uart, data, count);
				if (sent > 0) {
					bridge_ring_consume(tx_ring, (size_t)sent);
					progress = true;
				}
			}
		}

		if (!progress) {
			break;
		}
	}

	int errors = uart_err_check(uart);
	if (errors != 0) {
		if (uart == pc_uart) {
			++pc_uart_errors;
		} else {
			++atb_uart_errors;
		}
	}
	irq_unlock(key);

	/* Enable outside the critical section: some UART drivers may invoke the
	 * peer callback synchronously from uart_irq_tx_enable(). */
	if (kick_peer_tx) {
		uart_irq_tx_enable(peer);
	}
}

static int prepare_uart(const struct device *uart)
{
	const struct uart_config config = {
		.baudrate = 115200,
		.parity = UART_CFG_PARITY_NONE,
		.stop_bits = UART_CFG_STOP_BITS_1,
		.data_bits = UART_CFG_DATA_BITS_8,
		.flow_ctrl = UART_CFG_FLOW_CTRL_NONE,
	};

	if (!device_is_ready(uart)) {
		return -ENODEV;
	}

	int rc = uart_configure(uart, &config);
	if (rc != 0) {
		return rc;
	}

	uart_irq_rx_disable(uart);
	uart_irq_tx_disable(uart);
	rc = uart_irq_callback_user_data_set(uart, bridge_uart_callback, NULL);
	if (rc == 0) {
		return 0;
	}
	return rc;
}

int main(void)
{
	/*int rc = atb_hw_reset();
	if (rc != 0) {
		return rc;
	}*/
	
	/* This image is a raw UART bridge, so it cannot issue protocol PINGs
	 * without corrupting the transparent byte stream. Give the ATB firmware
	 * a bounded startup grace period before opening either direction. */
	k_msleep(1000);
	int rc = prepare_uart(pc_uart);
	if (rc != 0) {
		return rc;
	}
	rc = prepare_uart(atb_uart);
	if (rc != 0) {
		return rc;
	}

	/* Start both directions only after both devices are configured. */
	uart_irq_rx_enable(pc_uart);
	uart_irq_rx_enable(atb_uart);

	/* No output is permitted: both UARTs are carrying unmodified protocol bytes. */
	for (;;) {
		k_sleep(K_FOREVER);
	}
	return 0;
}
