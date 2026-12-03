/* SPDX-License-Identifier: Apache-2.0 */
#ifndef ATB1113_UART_BRIDGE_CORE_H
#define ATB1113_UART_BRIDGE_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BRIDGE_RING_CAPACITY 2048u
#define BRIDGE_RING_MASK (BRIDGE_RING_CAPACITY - 1u)

#if (BRIDGE_RING_CAPACITY & BRIDGE_RING_MASK) != 0
#error "BRIDGE_RING_CAPACITY must be a power of two"
#endif

/* Single-core ISR producer/consumer ring. Callers serialize operations with
 * irq_lock(), as the Puppy UART callbacks can be nested by TX kickups. */
struct bridge_ring {
	uint8_t data[BRIDGE_RING_CAPACITY];
	uint16_t head;
	uint16_t tail;
	uint32_t overflow_bytes;
};

static inline uint16_t bridge_ring_used(const struct bridge_ring *ring)
{
	return (uint16_t)(ring->head - ring->tail);
}

static inline bool bridge_ring_push(struct bridge_ring *ring, uint8_t byte)
{
	if (bridge_ring_used(ring) >= BRIDGE_RING_CAPACITY) {
		++ring->overflow_bytes;
		return false;
	}
	ring->data[ring->head & BRIDGE_RING_MASK] = byte;
	++ring->head;
	return true;
}

/* Return the first contiguous run currently queued. */
static inline size_t bridge_ring_peek(const struct bridge_ring *ring,
				      const uint8_t **data)
{
	uint16_t used = bridge_ring_used(ring);
	uint16_t index = ring->tail & BRIDGE_RING_MASK;
	size_t contiguous = BRIDGE_RING_CAPACITY - index;

	if (used == 0u) {
		*data = NULL;
		return 0u;
	}
	if (contiguous > used) {
		contiguous = used;
	}
	*data = &ring->data[index];
	return contiguous;
}

static inline void bridge_ring_consume(struct bridge_ring *ring, size_t count)
{
	uint16_t used = bridge_ring_used(ring);
	if (count > used) {
		count = used;
	}
	ring->tail = (uint16_t)(ring->tail + count);
}

#endif
