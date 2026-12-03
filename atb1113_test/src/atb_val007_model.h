#ifndef ATB_VAL007_MODEL_H
#define ATB_VAL007_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VAL007_MAX_WRITES 2048u
#define VAL007_SEEN_BYTES (VAL007_MAX_WRITES / 8u)

struct val007_rx {
    uint16_t size;
    uint32_t unique, duplicates, invalid, reordered, highest;
    uint8_t seen[VAL007_SEEN_BYTES];
};

void val007_rx_init(struct val007_rx *rx, uint16_t size);
bool val007_rx_data(struct val007_rx *rx, const uint8_t *packet, size_t length,
                    uint32_t run);
uint32_t val007_rx_missing(const struct val007_rx *rx, uint32_t expected);

#endif
