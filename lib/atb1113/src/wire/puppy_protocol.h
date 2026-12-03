#ifndef PUPPY_PROTOCOL_H
#define PUPPY_PROTOCOL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PUPPY_VERSION 1u
#define PUPPY_MAX_PAYLOAD 256u
#define PUPPY_HEADER_SIZE 6u
#define PUPPY_RAW_MAX (PUPPY_HEADER_SIZE + PUPPY_MAX_PAYLOAD + 2u)
#define PUPPY_WIRE_MAX (2u * PUPPY_RAW_MAX + 2u)
#define PUPPY_FRAME_TIMEOUT_MS 250u
#define PUPPY_FLAG 0x7eu
#define PUPPY_ESCAPE 0x7du
#define PUPPY_RESPONSE 0x80u
#define PUPPY_PING 0x01u
#define PUPPY_GET_INFO 0x02u
#define PUPPY_GET_CAPS 0x03u

enum puppy_status {
    PUPPY_OK = 0, PUPPY_UNKNOWN_COMMAND = 1, PUPPY_BAD_LENGTH = 2,
    PUPPY_NOT_READY = 3, PUPPY_NOT_CONNECTED = 4, PUPPY_NOT_SUBSCRIBED = 5,
    PUPPY_BUSY = 6, PUPPY_IO_ERROR = 7, PUPPY_STALE_SESSION = 8
};
struct puppy_frame {
    uint8_t version, type;
    uint16_t sequence, length;
    uint8_t payload[PUPPY_MAX_PAYLOAD];
};
struct puppy_parser {
    uint8_t raw[PUPPY_RAW_MAX];
    size_t used;
    uint32_t last_byte_ms;
    bool active, escaped, discard;
    uint32_t crc_errors, format_errors, timeouts, frames_valid;
};
uint16_t puppy_crc16(const uint8_t *data, size_t length);
void puppy_parser_init(struct puppy_parser *parser);
/* Reset partial input while preserving diagnostic counters. */
void puppy_parser_reset(struct puppy_parser *parser);
void puppy_parser_expire(struct puppy_parser *parser, uint32_t now_ms);
/* Output is valid only when true is returned. Caller owns frame storage. */
bool puppy_parser_feed(struct puppy_parser *parser, uint8_t byte,
                       uint32_t now_ms, struct puppy_frame *frame);
/* Returns encoded byte count, or zero for invalid input/capacity. */
size_t puppy_encode(const struct puppy_frame *frame, uint8_t *wire, size_t capacity);
#endif
