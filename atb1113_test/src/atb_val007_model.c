#include "atb_val007_model.h"
#include "atb_tput_model.h"
#include <string.h>

void val007_rx_init(struct val007_rx *rx, uint16_t size)
{
    memset(rx, 0, sizeof(*rx));
    rx->size = size;
}

bool val007_rx_data(struct val007_rx *rx, const uint8_t *p, size_t n,
                    uint32_t run)
{
    if (!rx || !p || !tp_matches(p, n, run) || p[3] != TP_DATA ||
        n != rx->size || n < TP_HEADER) {
        if (rx) { ++rx->invalid; }
        return false;
    }
    uint32_t seq = tp_u32(p + 8);
    if (seq >= VAL007_MAX_WRITES) {
        ++rx->invalid;
        return false;
    }
    for (size_t i = TP_HEADER; i < n; ++i) {
        if (p[i] != (uint8_t)(seq + i)) {
            ++rx->invalid;
            return false;
        }
    }
    uint8_t mask = (uint8_t)(1u << (seq & 7u));
    uint8_t *byte = &rx->seen[seq >> 3];
    if (*byte & mask) {
        ++rx->duplicates;
        return false;
    }
    *byte |= mask;
    if (rx->unique && seq < rx->highest) { ++rx->reordered; }
    if (!rx->unique || seq > rx->highest) { rx->highest = seq; }
    ++rx->unique;
    return true;
}

uint32_t val007_rx_missing(const struct val007_rx *rx, uint32_t expected)
{
    if (!rx || expected > VAL007_MAX_WRITES) { return UINT32_MAX; }
    uint32_t present = 0;
    for (uint32_t i = 0; i < expected; ++i) {
        present += (rx->seen[i >> 3] >> (i & 7u)) & 1u;
    }
    return expected - present;
}
