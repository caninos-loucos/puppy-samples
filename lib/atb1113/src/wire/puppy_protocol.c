#include "puppy_protocol.h"
#include <string.h>

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
uint16_t puppy_crc16(const uint8_t *data, size_t length)
{
    uint16_t crc = 0xffffu;
    size_t i;
    unsigned bit;
    for (i = 0; i < length; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (bit = 0; bit < 8; ++bit) {
            crc = (uint16_t)((crc & 0x8000u) ? ((uint32_t)crc << 1) ^ 0x1021u : (uint32_t)crc << 1);
        }
    }
    return crc;
}
void puppy_parser_reset(struct puppy_parser *p)
{
    p->used = 0;
    p->active = p->escaped = p->discard = false;
}
void puppy_parser_init(struct puppy_parser *p)
{
    memset(p, 0, sizeof(*p));
}
void puppy_parser_expire(struct puppy_parser *p, uint32_t now)
{
    if (p->active && (p->used || p->escaped || p->discard) &&
        (uint32_t)(now - p->last_byte_ms) >= PUPPY_FRAME_TIMEOUT_MS) {
        ++p->timeouts;
        puppy_parser_reset(p);
    }
}
static bool finish(struct puppy_parser *p, struct puppy_frame *f)
{
    uint16_t length;
    if (p->used < PUPPY_HEADER_SIZE + 2u || p->escaped) {
        ++p->format_errors;
        return false;
    }
    length = get16(p->raw + 4);
    if (p->raw[0] != PUPPY_VERSION || length > PUPPY_MAX_PAYLOAD ||
        p->used != PUPPY_HEADER_SIZE + length + 2u) {
        ++p->format_errors;
        return false;
    }
    if (get16(p->raw + p->used - 2u) != puppy_crc16(p->raw, p->used - 2u)) {
        ++p->crc_errors;
        return false;
    }
    f->version = p->raw[0];
    f->type = p->raw[1];
    f->sequence = get16(p->raw + 2);
    f->length = length;
    memcpy(f->payload, p->raw + PUPPY_HEADER_SIZE, length);
    ++p->frames_valid;
    return true;
}
bool puppy_parser_feed(struct puppy_parser *p, uint8_t byte, uint32_t now,
                       struct puppy_frame *f)
{
    bool ready = false;
    puppy_parser_expire(p, now);
    if (byte == PUPPY_FLAG) {
        if (p->active && !p->discard && (p->used || p->escaped)) {
            ready = finish(p, f);
        }
        /* A delimiter both closes the previous frame and starts a new one. */
        puppy_parser_reset(p);
        p->active = true;
        p->last_byte_ms = now;
        return ready;
    }
    if (!p->active) {
        return false;
    }
    p->last_byte_ms = now;
    if (p->discard) {
        return false;
    }
    if (p->escaped) {
        /* Only canonical escapes are accepted. */
        if (byte != (PUPPY_FLAG ^ 0x20u) && byte != (PUPPY_ESCAPE ^ 0x20u)) {
            p->discard = true;
            ++p->format_errors;
            return false;
        }
        byte ^= 0x20u;
        p->escaped = false;
    } else if (byte == PUPPY_ESCAPE) {
        p->escaped = true;
        return false;
    }
    if (p->used == sizeof(p->raw)) {
        p->discard = true;
        ++p->format_errors;
        return false;
    }
    p->raw[p->used++] = byte;
    if (p->used == PUPPY_HEADER_SIZE &&
        (p->raw[0] != PUPPY_VERSION || get16(p->raw + 4) > PUPPY_MAX_PAYLOAD)) {
        p->discard = true;
        ++p->format_errors;
    }
    return false;
}
size_t puppy_encode(const struct puppy_frame *f, uint8_t *wire, size_t capacity)
{
    uint8_t raw[PUPPY_RAW_MAX];
    size_t i, n, needed = 2, out = 0;
    if (f->version != PUPPY_VERSION || f->length > PUPPY_MAX_PAYLOAD) {
        return 0;
    }
    raw[0] = f->version;
    raw[1] = f->type;
    put16(raw + 2, f->sequence);
    put16(raw + 4, f->length);
    memcpy(raw + PUPPY_HEADER_SIZE, f->payload, f->length);
    n = PUPPY_HEADER_SIZE + f->length;
    put16(raw + n, puppy_crc16(raw, n));
    n += 2;
    for (i = 0; i < n; ++i) {
        needed += (raw[i] == PUPPY_FLAG || raw[i] == PUPPY_ESCAPE) ? 2u : 1u;
    }
    if (capacity < needed) {
        return 0;
    }
    wire[out++] = PUPPY_FLAG;
    for (i = 0; i < n; ++i) {
        if (raw[i] == PUPPY_FLAG || raw[i] == PUPPY_ESCAPE) {
            wire[out++] = PUPPY_ESCAPE;
            wire[out++] = raw[i] ^ 0x20u;
        } else {
            wire[out++] = raw[i];
        }
    }
    wire[out++] = PUPPY_FLAG;
    return out;
}
