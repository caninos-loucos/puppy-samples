#include "temperature_protocol.h"

#include <errno.h>

const uint16_t temp_monitor_periods[TEMP_MONITOR_PERIOD_COUNT] = {
	5U, 30U, 60U, 300U, 600U,
};

static void put_u16_le(uint8_t *out, uint16_t value)
{
	out[0] = (uint8_t)value;
	out[1] = (uint8_t)(value >> 8);
}

int temp_monitor_decode_command(const uint8_t *data, size_t length,
				struct temp_monitor_command *command)
{
	if (data == NULL || command == NULL || length == 0U) {
		return -EINVAL;
	}

	command->type = data[0];
	command->period_seconds = 0U;

	switch (command->type) {
	case TEMP_MONITOR_MSG_SET_PERIOD:
		if (length != 3U) {
			return -EMSGSIZE;
		}
		command->period_seconds = (uint16_t)data[1] |
					  ((uint16_t)data[2] << 8);
		for (size_t i = 0U; i < TEMP_MONITOR_PERIOD_COUNT; ++i) {
			if (command->period_seconds == temp_monitor_periods[i]) {
				return 0;
			}
		}
		return -ERANGE;
	case TEMP_MONITOR_MSG_GET_PERIOD:
		return length == 1U ? 0 : -EMSGSIZE;
	default:
		return -ENOTSUP;
	}
}

size_t temp_monitor_encode_temperature(uint8_t *out, size_t capacity,
				       int16_t temperature_centi_c)
{
	if (out == NULL || capacity < 3U) {
		return 0U;
	}
	out[0] = TEMP_MONITOR_MSG_TEMPERATURE;
	put_u16_le(&out[1], (uint16_t)temperature_centi_c);
	return 3U;
}

size_t temp_monitor_encode_period(uint8_t *out, size_t capacity,
				  uint16_t period_seconds)
{
	if (out == NULL || capacity < 3U) {
		return 0U;
	}
	out[0] = TEMP_MONITOR_MSG_PERIOD_CONFIRMED;
	put_u16_le(&out[1], period_seconds);
	return 3U;
}

size_t temp_monitor_encode_error(uint8_t *out, size_t capacity,
				 uint8_t operation, uint8_t error)
{
	if (out == NULL || capacity < 3U) {
		return 0U;
	}
	out[0] = TEMP_MONITOR_MSG_ERROR;
	out[1] = operation;
	out[2] = error;
	return 3U;
}
