#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "../src/bridge_core.h"

static void test_bidirectional_binary_round_trip(void)
{
	static struct bridge_ring uart0_to_uart1;
	static struct bridge_ring uart1_to_uart0;
	const uint8_t tx_pc[] = {0x7e, 0x01, 0x7d, 0x5e, 0x7d, 0x5d, 0x00, 0xff, 0x7e};
	const uint8_t tx_atb[] = {0x7e, 0x81, 0x7d, 0x5e, 0x11, 0x22, 0x7e};
	uint8_t output[sizeof(tx_pc)];

	for (size_t i = 0; i < sizeof(tx_pc); ++i) {
		assert(bridge_ring_push(&uart0_to_uart1, tx_pc[i]));
	}
	for (size_t i = 0; i < sizeof(tx_atb); ++i) {
		assert(bridge_ring_push(&uart1_to_uart0, tx_atb[i]));
	}
	size_t count = 0;
	const uint8_t *run;
	size_t n;
	while ((n = bridge_ring_peek(&uart0_to_uart1, &run)) != 0u) {
		for (size_t i = 0; i < n; ++i) {
			output[count++] = run[i];
		}
		bridge_ring_consume(&uart0_to_uart1, n);
	}
	assert(count == sizeof(tx_pc));
	for (size_t i = 0; i < count; ++i) {
		assert(output[i] == tx_pc[i]);
	}

	count = 0;
	while ((n = bridge_ring_peek(&uart1_to_uart0, &run)) != 0u) {
		for (size_t i = 0; i < n; ++i) {
			output[count++] = run[i];
		}
		bridge_ring_consume(&uart1_to_uart0, n);
	}
	assert(count == sizeof(tx_atb));
	for (size_t i = 0; i < count; ++i) {
		assert(output[i] == tx_atb[i]);
	}
}

static void test_wraparound_and_overflow(void)
{
	static struct bridge_ring ring;
	const uint32_t rounds = BRIDGE_RING_CAPACITY * 3u;
	for (uint32_t i = 0; i < rounds; ++i) {
		assert(bridge_ring_push(&ring, (uint8_t)i));
		const uint8_t *data;
		assert(bridge_ring_peek(&ring, &data) == 1u);
		assert(*data == (uint8_t)i);
		bridge_ring_consume(&ring, 1u);
	}
	for (uint32_t i = 0; i < BRIDGE_RING_CAPACITY; ++i) {
		assert(bridge_ring_push(&ring, (uint8_t)i));
	}
	assert(!bridge_ring_push(&ring, 0xaa));
	assert(ring.overflow_bytes == 1u);
}

int main(void)
{
	test_bidirectional_binary_round_trip();
	test_wraparound_and_overflow();
	puts("UART bridge core: bidirectional binary passthrough, sync/escape bytes, wrap and overflow OK");
	return 0;
}
