#include "atb_protocol.h"
#include <string.h>

void atb_session_init(struct atb_session *s)
{
    memset(s, 0, sizeof(*s));
    puppy_parser_init(&s->parser);
    s->next_seq = 1;
}

size_t atb_session_begin(struct atb_session *s, uint8_t type,
    const uint8_t *payload, uint16_t length, uint32_t now, uint32_t timeout,
    uint8_t *wire, size_t capacity)
{
    struct puppy_frame request = { .version = PUPPY_VERSION, .type = type,
        .sequence = s->next_seq, .length = length };
    size_t n;
    if (s->pending || length > PUPPY_MAX_PAYLOAD || (length && !payload) ||
        !timeout || timeout > INT32_MAX || type >= PUPPY_RESPONSE) {
        return 0;
    }
    if (length) {
        memcpy(request.payload, payload, length);
    }
    n = puppy_encode(&request, wire, capacity);
    if (!n) {
        return 0;
    }
    s->sequence = s->next_seq++;
    if (!s->next_seq) {
        s->next_seq = 1;
    }
    s->expected_type = type | PUPPY_RESPONSE;
    s->started_ms = now;
    s->timeout_ms = timeout;
    s->pending = true;
    s->outcome = ATB_WAITING;
    ++s->requests;
    return n;
}

void atb_session_tick(struct atb_session *s, uint32_t now)
{
    puppy_parser_expire(&s->parser, now);
    if (s->pending && (uint32_t)(now - s->started_ms) >= s->timeout_ms) {
        s->pending = false;
        s->outcome = ATB_TIMED_OUT;
        ++s->timeouts;
    }
}

enum atb_route atb_session_feed(struct atb_session *s, uint8_t byte,
    uint32_t arrival_ms, struct puppy_frame *frame)
{
    /* Arrival timestamps, not console/worker processing time, delimit frames. */
    if (!puppy_parser_feed(&s->parser, byte, arrival_ms, frame)) {
        return ATB_NONE;
    }
    if (frame->type >= PUPPY_EVT_BLE_STATE) {
        ++s->events;
        return ATB_EVENT;
    }
    if (!s->pending || frame->sequence != s->sequence ||
        frame->type != s->expected_type || !frame->length) {
        ++s->unexpected;
        return ATB_UNEXPECTED;
    }
    if ((uint32_t)(arrival_ms - s->started_ms) >= s->timeout_ms) {
        s->pending = false;
        s->outcome = ATB_TIMED_OUT;
        ++s->timeouts;
        ++s->unexpected;
        return ATB_UNEXPECTED;
    }
    s->response = *frame;
    s->pending = false;
    s->outcome = ATB_RESPONSE;
    s->rtt_ms = arrival_ms - s->started_ms;
    ++s->replies;
    return ATB_REPLY;
}
