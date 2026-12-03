#ifndef ATB_B6_MODEL_H
#define ATB_B6_MODEL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define B6_HEADER_SIZE 12u
#define B6_META_SIZE 14u
#define B6_CRC_SIZE 2u
#define B6_SAMPLE_SIZE 6u
#define B6_MIN_PACKET_SIZE (B6_HEADER_SIZE+B6_META_SIZE+B6_CRC_SIZE+B6_SAMPLE_SIZE)
#define B6_MAX_PACKET_SIZE 62u
#define B6_MAX_SAMPLES_PER_PACKET ((B6_MAX_PACKET_SIZE-B6_HEADER_SIZE-B6_META_SIZE-B6_CRC_SIZE)/B6_SAMPLE_SIZE)
#define B6_MAX_BLOCK_SAMPLES 80u

struct b6_sample { uint32_t slot; uint16_t raw; };
uint16_t b6_crc16(const uint8_t *data, size_t length);
size_t b6_encode_fragment(uint8_t *out, size_t capacity, uint32_t run,
    uint32_t packet_sequence, uint8_t channel, uint32_t block_sequence,
    uint32_t first_slot, uint8_t fragment_index, uint8_t fragment_count,
    uint8_t sample_offset, uint8_t block_count,
    const struct b6_sample *samples, uint8_t sample_count);
bool b6_validate_fragment(const uint8_t *packet, size_t length,
    uint32_t run, uint8_t channel, uint32_t *packet_sequence,
    uint32_t *block_sequence, uint32_t *first_slot, uint8_t *fragment_index,
    uint8_t *fragment_count, uint8_t *sample_offset, uint8_t *block_count,
    struct b6_sample *samples, uint8_t sample_capacity, uint8_t *sample_count);
#endif
