#ifndef ATB_TEMPERATURE_PROTOCOL_H
#define ATB_TEMPERATURE_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#define TEMP_MONITOR_PERIOD_COUNT 5U

enum temp_monitor_message_type {
	TEMP_MONITOR_MSG_TEMPERATURE = 0x01,
	TEMP_MONITOR_MSG_SET_PERIOD = 0x10,
	TEMP_MONITOR_MSG_PERIOD_CONFIRMED = 0x11,
	TEMP_MONITOR_MSG_GET_PERIOD = 0x12,
	TEMP_MONITOR_MSG_ERROR = 0x7f,
};

enum temp_monitor_error {
	TEMP_MONITOR_ERROR_BAD_LENGTH = 1,
	TEMP_MONITOR_ERROR_BAD_COMMAND = 2,
	TEMP_MONITOR_ERROR_BAD_PERIOD = 3,
	TEMP_MONITOR_ERROR_SENSOR_INIT = 4,
	TEMP_MONITOR_ERROR_SENSOR_READ = 5,
};

struct temp_monitor_command {
	uint8_t type;
	uint16_t period_seconds;
};

extern const uint16_t temp_monitor_periods[TEMP_MONITOR_PERIOD_COUNT];

int temp_monitor_decode_command(const uint8_t *data, size_t length,
				struct temp_monitor_command *command);
size_t temp_monitor_encode_temperature(uint8_t *out, size_t capacity,
				       int16_t temperature_centi_c);
size_t temp_monitor_encode_period(uint8_t *out, size_t capacity,
				  uint16_t period_seconds);
size_t temp_monitor_encode_error(uint8_t *out, size_t capacity,
				 uint8_t operation, uint8_t error);

#endif
