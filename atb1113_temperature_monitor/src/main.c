#include <atb1113.h>

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include "aht10.h"
#include "temperature_protocol.h"

LOG_MODULE_REGISTER(atb_temperature_monitor, LOG_LEVEL_INF);

#define AHT_BUS DEVICE_DT_GET(DT_NODELABEL(i2c0))
#define ATB_PING_ATTEMPTS 12U
#define ATB_PING_RETRY_MS 250U
#define BLE_MODE_WAIT_ATTEMPTS 50U
#define BLE_MODE_RETRY_MS 100U
#define APP_NOTIFY_QUEUE_DEPTH 8U
#define APP_COMMAND_QUEUE_DEPTH 8U

struct app_item {
	uint16_t session;
	uint8_t length;
	uint8_t data[ATB_DATA_MAX];
};

K_MSGQ_DEFINE(app_commands, sizeof(struct app_item), APP_COMMAND_QUEUE_DEPTH, 4);
K_MSGQ_DEFINE(app_notifications, sizeof(struct app_item), APP_NOTIFY_QUEUE_DEPTH, 4);
K_SEM_DEFINE(sensor_wakeup, 0, 1);
K_THREAD_STACK_DEFINE(sensor_stack, 2048);
static struct k_thread sensor_thread;

static atomic_t ble_session = ATOMIC_INIT(0);
static atomic_t ble_ready_for_notify = ATOMIC_INIT(0);
static atomic_t sampling_period_seconds = ATOMIC_INIT(5);
static atomic_t schedule_generation = ATOMIC_INIT(0);
static atomic_t immediate_sample = ATOMIC_INIT(0);

static bool is_allowed_period(uint16_t seconds)
{
	for (size_t i = 0U; i < TEMP_MONITOR_PERIOD_COUNT; ++i) {
		if (seconds == temp_monitor_periods[i]) {
			return true;
		}
	}
	return false;
}

static void enqueue_notify(uint16_t session, const uint8_t *data, size_t length)
{
	if (data == NULL || length == 0U || length > ATB_DATA_MAX ||
	    atomic_get(&ble_ready_for_notify) == 0 ||
	    session != (uint16_t)atomic_get(&ble_session)) {
		return;
	}

	struct app_item item = {.session = session, .length = (uint8_t)length};
	memcpy(item.data, data, length);
	if (k_msgq_put(&app_notifications, &item, K_NO_WAIT) != 0) {
		LOG_WRN("Notification queue full; sample dropped");
	}
}

static void notify_sensor_event(uint8_t operation, uint8_t error)
{
	uint8_t payload[3];
	size_t length = temp_monitor_encode_error(payload, sizeof(payload),
						 operation, error);
	enqueue_notify((uint16_t)atomic_get(&ble_session), payload, length);
}

static void atb_event_handler(const struct atb_event *event, void *user_data)
{
	ARG_UNUSED(user_data);

	if (event->type == ATB_EVENT_RX) {
		if (event->value.rx.length > ATB_DATA_MAX) {
			return;
		}
		struct app_item item = {
			.session = event->value.rx.session,
			.length = (uint8_t)event->value.rx.length,
		};
		memcpy(item.data, event->value.rx.data, item.length);
		if (k_msgq_put(&app_commands, &item, K_NO_WAIT) != 0) {
			LOG_WRN("BLE command queue full; write dropped");
		}
	} else if (event->type == ATB_EVENT_STATE) {
		const struct atb_ble_state *state = &event->value.state;
		bool subscribed = (state->flags & (ATB_CONNECTED | ATB_SUBSCRIBED)) ==
				  (ATB_CONNECTED | ATB_SUBSCRIBED);
		uint16_t previous_session = (uint16_t)atomic_get(&ble_session);
		int was_subscribed = atomic_get(&ble_ready_for_notify);
		atomic_set(&ble_session, state->session);
		atomic_set(&ble_ready_for_notify, subscribed ? 1 : 0);
		if (subscribed &&
		    (was_subscribed == 0 || previous_session != state->session)) {
			atomic_set(&immediate_sample, 1);
			k_sem_give(&sensor_wakeup);
		} else if (!subscribed) {
			k_msgq_purge(&app_notifications);
		}
	} else if (event->type == ATB_EVENT_LOCAL_RESET) {
		atomic_set(&ble_ready_for_notify, 0);
		atomic_set(&ble_session, 0);
		k_msgq_purge(&app_commands);
		k_msgq_purge(&app_notifications);
	}
}

static void queue_period_response(uint16_t session, uint16_t seconds)
{
	uint8_t payload[3];
	size_t length = temp_monitor_encode_period(payload, sizeof(payload), seconds);
	enqueue_notify(session, payload, length);
}

static void handle_ble_command(const struct app_item *item)
{
	if (item->session != (uint16_t)atomic_get(&ble_session) ||
	    atomic_get(&ble_ready_for_notify) == 0) {
		return;
	}
	struct temp_monitor_command command;
	int rc = temp_monitor_decode_command(item->data, item->length, &command);
	if (rc != 0) {
		uint8_t error = rc == -EMSGSIZE ? TEMP_MONITOR_ERROR_BAD_LENGTH :
				(rc == -ERANGE ? TEMP_MONITOR_ERROR_BAD_PERIOD :
				 TEMP_MONITOR_ERROR_BAD_COMMAND);
		notify_sensor_event(item->length > 0U ? item->data[0] : 0U, error);
		return;
	}

	if (command.type == TEMP_MONITOR_MSG_SET_PERIOD) {
		if (!is_allowed_period(command.period_seconds)) {
			notify_sensor_event(command.type, TEMP_MONITOR_ERROR_BAD_PERIOD);
			return;
		}
		atomic_set(&sampling_period_seconds, command.period_seconds);
		atomic_inc(&schedule_generation);
		k_sem_give(&sensor_wakeup);
	}
	queue_period_response(item->session,
			      (uint16_t)atomic_get(&sampling_period_seconds));
}

static int initialize_atb(void)
{
	static const uint8_t ping[] = {0x00, 0x7e, 0x7d, 0xff};
	struct atb_result result;
	/*int rc = atb_hw_reset();
	if (rc != 0) {
		LOG_ERR("ATB hardware reset failed: %d", rc);
		return rc;
	}*/

	int rc = atb_init();
	if (rc != 0) {
		LOG_ERR("ATB UART initialization failed: %d", rc);
		return rc;
	}

	for (unsigned int attempt = 0U; attempt < ATB_PING_ATTEMPTS; ++attempt) {
		rc = atb_ping(ping, sizeof(ping), &result);
		if (rc == 0) {
			break;
		}
		k_msleep(ATB_PING_RETRY_MS);
	}
	if (rc != 0) {
		LOG_ERR("ATB1113 did not answer PING: %d", rc);
		return rc;
	}

	struct atb_pm_state pm;
	rc = atb_pm_wake(&pm, &result);
	if (rc != 0) {
		LOG_ERR("ATB PM wake failed: %d (status %u)", rc, result.status);
		return rc;
	}

	rc = atb_callback_set(atb_event_handler, NULL);
	if (rc != 0) {
		LOG_ERR("ATB callback registration failed: %d", rc);
		return rc;
	}

	uint32_t transition_id = 0U;
	rc = atb_ble_set_mode(ATB_BLE_MODE_PERIPHERAL, &transition_id, &result);
	if (rc != 0) {
		LOG_ERR("Peripheral mode request failed: %d (status %u)", rc,
			result.status);
		return rc;
	}

	bool mode_ready = false;
	for (unsigned int attempt = 0U; attempt < BLE_MODE_WAIT_ATTEMPTS; ++attempt) {
		struct atb_ble_mode_state mode;
		rc = atb_ble_get_mode(&mode, &result);
		if (rc == 0 && mode.phase == ATB_BLE_MODE_IDLE &&
		    mode.active == ATB_BLE_MODE_PERIPHERAL) {
			mode_ready = true;
			break;
		}
		k_msleep(BLE_MODE_RETRY_MS);
	}
	if (!mode_ready) {
		LOG_ERR("Peripheral mode transition %u did not complete", transition_id);
		return rc != 0 ? rc : -ETIMEDOUT;
	}

	rc = atb_ble_set_name("PoodleToy-AHT", &result);
	if (rc != 0) {
		LOG_ERR("Advertising name configuration failed: %d (status %u)", rc,
			result.status);
		return rc;
	}
	rc = atb_ble_advertise(true, &result);
	if (rc != 0) {
		LOG_ERR("BLE advertising start failed: %d (status %u)", rc,
			result.status);
		return rc;
	}
	LOG_INF("ATB1113 Peripheral advertising as PoodleToy-AHT");
	return 0;
}

static void sensor_worker(void *arg1, void *arg2, void *arg3)
{
	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);

	const struct device *bus = AHT_BUS;
	bool initialized = false;
	int handled_generation = 0;
	int64_t next_sample = k_uptime_get() +
			      (int64_t)atomic_get(&sampling_period_seconds) * 1000;
	int previous_init_error = 0;

	for (;;) {
		int64_t now = k_uptime_get();
		k_timeout_t wait = now >= next_sample ? K_NO_WAIT :
				   K_MSEC(next_sample - now);
		(void)k_sem_take(&sensor_wakeup, wait);

		bool sample_now = atomic_cas(&immediate_sample, 1, 0);
		int generation = atomic_get(&schedule_generation);
		if (!sample_now && generation != 0) {
			if (generation != handled_generation) {
				handled_generation = generation;
				next_sample = k_uptime_get() +
					(int64_t)atomic_get(&sampling_period_seconds) * 1000;
				continue;
			}
		} else if (sample_now) {
			handled_generation = generation;
		}
		if (!sample_now && k_uptime_get() < next_sample) {
			continue;
		}

		struct aht10_reading reading;
		int rc;
		uint8_t sensor_error = TEMP_MONITOR_ERROR_SENSOR_READ;
		if (!device_is_ready(bus)) {
			rc = -ENODEV;
			sensor_error = TEMP_MONITOR_ERROR_SENSOR_INIT;
		} else if (!initialized) {
			rc = aht10_init(bus);
			if (rc == 0) {
				initialized = true;
				previous_init_error = 0;
				rc = aht10_read(bus, &reading);
			} else if (rc != previous_init_error) {
				previous_init_error = rc;
				LOG_ERR("AHT10 initialization failed: %d", rc);
				sensor_error = TEMP_MONITOR_ERROR_SENSOR_INIT;
			} else {
				sensor_error = TEMP_MONITOR_ERROR_SENSOR_INIT;
			}
		} else {
			rc = aht10_read(bus, &reading);
		}

		if (rc == 0) {
			uint8_t payload[3];
			size_t length = temp_monitor_encode_temperature(payload,
								 sizeof(payload),
								 reading.temperature_centi);
			enqueue_notify((uint16_t)atomic_get(&ble_session), payload,
					      length);
			LOG_INF("Temperature: %s%d.%02d C",
				reading.temperature_centi < 0 ? "-" : "",
				abs(reading.temperature_centi) / 100,
				abs(reading.temperature_centi) % 100);
		} else {
			initialized = false;
			LOG_ERR("AHT10 read failed: %d", rc);
			notify_sensor_event(TEMP_MONITOR_MSG_TEMPERATURE,
					    sensor_error);
		}

		next_sample = k_uptime_get() +
			      (int64_t)atomic_get(&sampling_period_seconds) * 1000;
	}
}

int main(void)
{
	int rc = initialize_atb();
	if (rc != 0) {
		return rc;
	}

	k_thread_create(&sensor_thread, sensor_stack,
			K_THREAD_STACK_SIZEOF(sensor_stack), sensor_worker,
			NULL, NULL, NULL, 10, 0, K_NO_WAIT);

	for (;;) {
		struct app_item command;
		if (k_msgq_get(&app_commands, &command, K_MSEC(25)) == 0) {
			handle_ble_command(&command);
		}

		struct app_item notification;
		while (k_msgq_get(&app_notifications, &notification, K_NO_WAIT) == 0) {
			if (notification.session != (uint16_t)atomic_get(&ble_session) ||
			    atomic_get(&ble_ready_for_notify) == 0) {
				continue;
			}
			rc = atb_ble_send_session(notification.session,
						  notification.data,
						  notification.length, 0U, NULL, NULL);
			if (rc != 0) {
				LOG_WRN("BLE Notify send failed: %d", rc);
			}
		}

		struct atb_ble_state state;
		if (atb_ble_cached_state(&state) == 0 &&
		    (state.flags & ATB_READY) != 0U &&
		    (state.flags & (ATB_ADVERTISING | ATB_CONNECTED)) == 0U) {
			int adv_rc = atb_ble_advertise(true, NULL);
			if (adv_rc != 0 && adv_rc != ATB_BUSY) {
				LOG_WRN("Advertising restart failed: %d", adv_rc);
			}
		}
	}
}
