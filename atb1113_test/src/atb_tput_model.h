#ifndef ATB_TPUT_MODEL_H
#define ATB_TPUT_MODEL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define TP_HEADER 12u
#define TP_CONTROL 20u
#define TP_LIMIT 65535u
/* Application payload inside BLE; the ATB UART protocol is unchanged. */
enum tp_kind { TP_START=1, TP_READY, TP_GO, TP_DATA, TP_END, TP_REPORT, TP_ERRORS };
struct tp_rx {
    uint32_t run, unique, duplicates, invalid, reordered, highest;
    uint16_t size;
    uint8_t seen[8192];
};
uint32_t tp_u32(const uint8_t *p);
void tp_put32(uint8_t *p, uint32_t value);
uint32_t tp_b4_start_meta(uint16_t size, uint16_t pace_interval_ms);
uint16_t tp_b4_start_size(uint32_t packed);
uint16_t tp_b4_start_pace(uint32_t packed);
void tp_packet(uint8_t *p, size_t n, uint8_t kind, uint32_t run, uint32_t seq);
bool tp_matches(const uint8_t *p, size_t n, uint32_t run);
void tp_rx_init(struct tp_rx *s, uint32_t run, uint16_t size);
void tp_rx_data(struct tp_rx *s, const uint8_t *p, size_t n);
uint32_t tp_missing(const struct tp_rx *s, uint32_t expected);
uint64_t tp_rate(uint64_t bytes, uint32_t ms);
#endif
