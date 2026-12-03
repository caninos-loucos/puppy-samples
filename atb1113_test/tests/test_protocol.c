#include "atb_protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t encoded[PUPPY_WIRE_MAX];
static struct puppy_frame output;

static void begin(struct atb_session *s, uint32_t now)
{
    static const uint8_t p[] = {0, 0x7e, 0x7d, 0xff};
    assert(atb_session_begin(s, PUPPY_PING, p, sizeof(p), now, 2000,
        encoded, sizeof(encoded)));
}

static enum atb_route feed(struct atb_session *s, const struct puppy_frame *f, uint32_t now)
{
    uint8_t data[PUPPY_WIRE_MAX];
    size_t n = puppy_encode(f, data, sizeof(data));
    enum atb_route result = ATB_NONE;
    assert(n);
    for (size_t i = 0; i < n; ++i) {
        enum atb_route route = atb_session_feed(s, data[i], now, &output);
        if (route != ATB_NONE) { result = route; }
    }
    return result;
}

static struct puppy_frame response(uint16_t seq)
{
    struct puppy_frame f = {.version = 1, .type = 0x81, .sequence = seq,
        .length = 5, .payload = {0, 0, 0x7e, 0x7d, 0xff}};
    return f;
}

static void codec(void)
{
    assert(puppy_crc16((const uint8_t *)"123456789", 9) == 0x29b1);
    struct puppy_parser parser;
    puppy_parser_init(&parser);
    for (unsigned int length = 0; length <= 256; ++length) {
        struct puppy_frame f = {.version = 1, .type = 1, .sequence = 0x7e7d,
            .length = length};
        for (unsigned int i = 0; i < length; ++i) { f.payload[i] = i; }
        size_t n = puppy_encode(&f, encoded, sizeof(encoded));
        assert(n && encoded[0] == 0x7e && encoded[n-1] == 0x7e);
        unsigned int decoded = 0;
        for (size_t i = 0; i < n; ++i) {
            if (puppy_parser_feed(&parser, encoded[i], i, &output)) {
                ++decoded;
                assert(output.sequence == f.sequence && output.type == f.type);
                assert(output.length == length && !memcmp(output.payload, f.payload, length));
            }
        }
        assert(decoded == 1);
        assert(!puppy_encode(&f, encoded, n-1));
    }
    struct puppy_frame f = response(1);
    size_t n = puppy_encode(&f, encoded, sizeof(encoded));
    encoded[8] ^= 1; /* Payload corruption, framing/header remain valid. */
    for (size_t i = 0; i < n; ++i) { assert(!puppy_parser_feed(&parser, encoded[i], 1000, &output)); }
    assert(parser.crc_errors == 1);
    const uint8_t bad[] = {0x7e, 1, 0x7d, 1, 0x7e};
    for (size_t i = 0; i < sizeof(bad); ++i) { (void)puppy_parser_feed(&parser, bad[i], 1001, &output); }
    assert(parser.format_errors == 1);
}

static void transactions(void)
{
    struct atb_session s;
    atb_session_init(&s);
    begin(&s, 100);
    uint16_t seq = s.sequence;
    assert(!atb_session_begin(&s, 1, NULL, 0, 100, 2000, encoded, sizeof(encoded)));
    struct puppy_frame event = {.version = 1, .type = PUPPY_EVT_BLE_RX,
        .sequence = seq, .length = 4, .payload = {1, 0, 0x7e, 0x7d}};
    assert(feed(&s, &event, 101) == ATB_EVENT && s.pending);
    struct puppy_frame f = response(seq+1);
    assert(feed(&s, &f, 102) == ATB_UNEXPECTED && s.pending);
    f.sequence = seq; f.type = 0x82;
    assert(feed(&s, &f, 102) == ATB_UNEXPECTED && s.pending);
    f.type = 0x81; f.length = 0;
    assert(feed(&s, &f, 102) == ATB_UNEXPECTED && s.pending);
    f = response(seq);
    assert(feed(&s, &f, 110) == ATB_REPLY);
    assert(s.outcome == ATB_RESPONSE && s.rtt_ms == 10 && s.response.length == 5);
    assert(feed(&s, &f, 111) == ATB_UNEXPECTED); /* Duplicate cannot complete again. */
    begin(&s, 200);
    /* Buffered stale data timestamped before the new request must not timeout it. */
    assert(feed(&s, &f, 190) == ATB_UNEXPECTED && s.pending);
    atb_session_tick(&s, 2199); assert(s.pending);
    atb_session_tick(&s, 2200); assert(!s.pending && s.timeouts == 1);
    f = response(s.sequence);
    assert(feed(&s, &f, 2201) == ATB_UNEXPECTED);
    begin(&s, 2202);
    assert(feed(&s, &f, 2203) == ATB_UNEXPECTED && s.pending);
    f = response(s.sequence);
    assert(feed(&s, &f, 2204) == ATB_REPLY && s.timeouts == 1);
    begin(&s, 3000);
    f = response(s.sequence);
    assert(feed(&s, &f, 5000) == ATB_UNEXPECTED && s.timeouts == 2);
}

static void wraps_and_delays(void)
{
    struct atb_session s;
    atb_session_init(&s);
    s.next_seq = 65535;
    begin(&s, UINT32_MAX - 10);
    assert(s.sequence == 65535 && s.next_seq == 1);
    struct puppy_frame f = response(s.sequence);
    assert(feed(&s, &f, 9) == ATB_REPLY && s.rtt_ms == 20);
    begin(&s, UINT32_MAX - 10);
    assert(s.sequence == 1);
    atb_session_tick(&s, 1988); assert(s.pending);
    atb_session_tick(&s, 1989); assert(!s.pending && s.timeouts == 1);
    begin(&s, 5000);
    f = response(s.sequence);
    size_t n = puppy_encode(&f, encoded, sizeof(encoded));
    /* A frame buffered continuously but processed in two batches. Arrival
     * timestamps remain 5001..5015 despite a simulated 500ms worker delay. */
    for (size_t i = 0; i < n; ++i) {
        enum atb_route r = atb_session_feed(&s, encoded[i], 5001+i, &output);
        assert(r == (i == n-1 ? ATB_REPLY : ATB_NONE));
    }
    atb_session_tick(&s, 5500);
    assert(s.outcome == ATB_RESPONSE && !s.parser.timeouts);
    begin(&s, 6000);
    f = response(s.sequence);
    n = puppy_encode(&f, encoded, sizeof(encoded));
    for (size_t i = 0; i < 4; ++i) { (void)atb_session_feed(&s, encoded[i], 6001, &output); }
    for (size_t i = 4; i < n; ++i) { (void)atb_session_feed(&s, encoded[i], 6301, &output); }
    assert(s.pending && s.parser.timeouts == 1);
    assert(feed(&s, &f, 6302) == ATB_REPLY); /* Recovery without reset. */
}

int main(void)
{
    codec(); transactions(); wraps_and_delays();
    puts("PASS: CRC, 257 payload sizes, escaping/framing, corrupt frames, events, sequences, late/duplicate replies, timeouts, wrap and arrival timestamps");
    return 0;
}
