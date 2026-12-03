#ifndef ATB_TEST_PROTOCOL_H
#define ATB_TEST_PROTOCOL_H
#include "puppy_protocol.h"
#include "ble_service.h"
#include "command_dispatcher.h"
#include "puppy_diag.h"

#define ATB_GET_DIAG PUPPY_GET_DIAG
#define ATB_DIAG_VERSION PUPPY_DIAG_VERSION
#define ATB_TRANSACTION_MS 2000u

enum atb_route { ATB_NONE, ATB_REPLY, ATB_EVENT, ATB_UNEXPECTED };
enum atb_outcome { ATB_WAITING, ATB_RESPONSE, ATB_TIMED_OUT };
struct atb_session {
    struct puppy_parser parser;
    struct puppy_frame response;
    uint16_t next_seq, sequence;
    uint8_t expected_type;
    bool pending;
    enum atb_outcome outcome;
    uint32_t started_ms, timeout_ms, rtt_ms;
    uint32_t requests, replies, timeouts, unexpected, events;
};
void atb_session_init(struct atb_session *s);
/* External serialization required; no allocation or platform dependencies. */
size_t atb_session_begin(struct atb_session *s, uint8_t type,
    const uint8_t *payload, uint16_t length, uint32_t now, uint32_t timeout,
    uint8_t *wire, size_t capacity);
void atb_session_tick(struct atb_session *s, uint32_t now);
enum atb_route atb_session_feed(struct atb_session *s, uint8_t byte,
    uint32_t arrival_ms, struct puppy_frame *frame);
#endif
