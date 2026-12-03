#ifndef ATB1113_RC_PROTOCOL_H
#define ATB1113_RC_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RC_PACKET_VERSION 0xA1u
#define RC_PACKET_LENGTH 6u
#define RC_NEUTRAL_LIMIT 5

struct rc_command {
	uint16_t sequence;
	int8_t left;
	int8_t right;
	bool horn;
};

static inline void rc_encode(uint8_t out[RC_PACKET_LENGTH],
			     const struct rc_command *command)
{
	out[0] = RC_PACKET_VERSION;
	out[1] = (uint8_t)command->sequence;
	out[2] = (uint8_t)(command->sequence >> 8);
	out[3] = (uint8_t)command->left;
	out[4] = (uint8_t)command->right;
	out[5] = command->horn ? 1u : 0u;
}

static inline bool rc_decode(const uint8_t *data, size_t length,
			     struct rc_command *command)
{
	if (data == NULL || command == NULL || length != RC_PACKET_LENGTH ||
	    data[0] != RC_PACKET_VERSION || data[5] > 1u) {
		return false;
	}

	int8_t left = (int8_t)data[3];
	int8_t right = (int8_t)data[4];
	if (left < -100 || left > 100 || right < -100 || right > 100) {
		return false;
	}

	command->sequence = (uint16_t)data[1] | ((uint16_t)data[2] << 8);
	command->left = left;
	command->right = right;
	command->horn = data[5] != 0u;
	return true;
}

static inline bool rc_is_neutral(const struct rc_command *command)
{
	return command != NULL && command->left >= -RC_NEUTRAL_LIMIT &&
	       command->left <= RC_NEUTRAL_LIMIT &&
	       command->right >= -RC_NEUTRAL_LIMIT &&
	       command->right <= RC_NEUTRAL_LIMIT && !command->horn;
}

/* Accept strictly newer 16-bit sequence numbers, including wraparound. */
static inline bool rc_sequence_is_newer(uint16_t candidate, uint16_t previous)
{
	uint16_t delta = (uint16_t)(candidate - previous);
	return delta != 0u && delta < 0x8000u;
}

#endif
