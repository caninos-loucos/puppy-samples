#include <atb1113.h>

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>

#include "rc_protocol.h"

#define TARGET_NAME "PoodleToy-Car"
#define SERVICE_UUID "7b3e0001-6a7b-4a1f-9e1b-5c9a21d01000"
#define RX_UUID "7b3e0002-6a7b-4a1f-9e1b-5c9a21d01000"
#define TX_PERIOD_MS 50
#define CONNECT_TIMEOUT_S 15
#define RECONNECT_DELAY_MS 2000

/* Calibrate these against the joystick fitted to the controller. */
#define JOY_X_MIN 0u
#define JOY_X_CENTER 32768u
#define JOY_X_MAX 65535u
#define JOY_Y_MIN 0u
#define JOY_Y_CENTER 32768u
#define JOY_Y_MAX 65535u
#define JOY_DEADZONE_PERCENT 8
#define JOY_INVERT_X 0
#define JOY_INVERT_Y 1

#define BUTTON_NODE DT_ALIAS(rc_button)
BUILD_ASSERT(DT_NODE_HAS_STATUS(BUTTON_NODE, okay), "RC button alias is required");
static const struct gpio_dt_spec horn_button = GPIO_DT_SPEC_GET(BUTTON_NODE, gpios);

enum link_phase {
	LINK_STARTUP,
	LINK_WAIT_MODE,
	LINK_SCANNING,
	LINK_STOP_SCAN,
	LINK_CONNECTING,
	LINK_DISCOVER_SERVICE,
	LINK_DISCOVER_RX,
	LINK_READY,
	LINK_RETRY_WAIT,
};

static enum link_phase phase = LINK_STARTUP;
static struct atb_ble_uuid service_uuid;
static struct atb_ble_uuid rx_uuid;
static struct atb_ble_address pending_address;
static bool pending_address_valid;
static uint16_t session;
static uint16_t service_start;
static uint16_t service_end;
static uint16_t rx_handle;
static uint16_t expected_gatt_operation;
static bool service_found;
static bool rx_found;
static bool scan_active;
static bool gatt_write_pending;
static int64_t retry_at_ms;
static uint16_t sequence_number;

struct button_debounce {
	bool stable_pressed;
	bool candidate_pressed;
	int64_t candidate_since_ms;
};
static struct button_debounce button_state;

static void log_rc(const char *operation, int rc, const struct atb_result *result)
{
	if (rc == 0) {
		printk("%s accepted/completed\n", operation);
	} else {
		printk("%s failed rc=%d status=%u sent=%u\n", operation, rc,
		       result != NULL ? result->status : 0u,
		       result != NULL && result->sent ? 1u : 0u);
	}
}

static int initialize_atb(void)
{
	static const uint8_t ping[] = {0x00, 0x7e, 0x7d, 0xff};
	struct atb_result result;
	/*
	int rc = atb_hw_reset();
	if (rc != 0) {
		printk("ATB reset failed: %d\n", rc);
		return rc;
	}*/
	int rc = atb_init();
	if (rc != 0) {
		printk("ATB UART initialization failed: %d\n", rc);
		return rc;
	}
	for (unsigned int attempt = 0; attempt < 20u; ++attempt) {
		rc = atb_ping(ping, sizeof(ping), &result);
		if (rc == 0) {
			break;
		}
		k_msleep(250);
	}
	if (rc != 0) {
		printk("ATB did not answer PING: %d\n", rc);
		return rc;
	}
	rc = atb_pm_wake(NULL, &result);
	if (rc != 0) {
		log_rc("ATB PM_WAKE", rc, &result);
	}
	return rc;
}

static int initialize_adc(void)
{
	struct atb_adc_config config;
	struct atb_adc_status status;
	struct atb_result result;
	int rc = atb_adc_get_status(&status, &result);
	if (rc != 0) {
		log_rc("ADC GET_STATUS", rc, &result);
		return rc;
	}
	if (status.enabled) {
		rc = atb_adc_stop(&status, &result);
		if (rc != 0) {
			log_rc("ADC STOP", rc, &result);
			return rc;
		}
	}
	rc = atb_adc_get_config(&config, &result);
	if (rc != 0) {
		log_rc("ADC GET_CONFIG", rc, &result);
		return rc;
	}
	config.mask = 0x03u; /* PoodleToy A0 and A1 */
	config.clock_source = 1u;
	config.clock_divider = 0u;
	config.avg[0] = 1u; /* four-sample average */
	config.avg[1] = 1u;
	rc = atb_adc_configure(&config, &result);
	if (rc != 0) {
		log_rc("ADC CONFIG", rc, &result);
		return rc;
	}
	rc = atb_adc_start(&status, &result);
	if (rc != 0) {
		log_rc("ADC START", rc, &result);
	}
	return rc;
}

static int wait_for_mode(enum atb_ble_mode requested)
{
	struct atb_ble_mode_state mode;
	struct atb_result result;
	int rc = atb_ble_get_mode(&mode, &result);
	if (rc != 0) {
		return rc;
	}
	if (mode.phase != ATB_BLE_MODE_IDLE || mode.active != requested) {
		uint32_t transition_id;
		rc = atb_ble_set_mode(requested, &transition_id, &result);
		if (rc != 0) {
			log_rc("BLE mode request", rc, &result);
			return rc;
		}
		printk("BLE mode transition id=%u\n", transition_id);
	}
	for (unsigned int attempt = 0; attempt < 100u; ++attempt) {
		rc = atb_ble_get_mode(&mode, &result);
		if (rc == 0 && mode.phase == ATB_BLE_MODE_IDLE &&
		    mode.active == requested) {
			return 0;
		}
		if (rc == 0 && mode.phase == ATB_BLE_MODE_FAILED) {
			printk("BLE mode transition failed error=%d status=%u\n",
			       mode.last_error, mode.last_status);
			return -EIO;
		}
		k_msleep(100);
	}
	return -ETIMEDOUT;
}

static int start_scan(void)
{
	struct atb_central_scan_config config = {
		.active = true,
		.filter_name = true,
		.filter_connectable = true,
		.duration_s = 0u,
		.interval = 16u,
		.window = 16u,
		.max_results = 0u,
		.name = TARGET_NAME,
	};
	struct atb_result result;
	int rc = atb_central_scan_start(&config, NULL, &result);
	if (rc == 0) {
		scan_active = true;
		phase = LINK_SCANNING;
		printk("Scanning for %s (GATT service will be verified after connect)\n",
		       TARGET_NAME);
	} else {
		log_rc("Central scan", rc, &result);
		phase = LINK_RETRY_WAIT;
		retry_at_ms = k_uptime_get() + RECONNECT_DELAY_MS;
	}
	return rc;
}

static void begin_connection(const struct atb_ble_address *address)
{
	struct atb_result result;
	phase = LINK_CONNECTING;
	uint16_t operation_id = 0u;
	int rc = atb_central_connect(address, CONNECT_TIMEOUT_S, &operation_id,
				     &result);
	if (rc != 0) {
		log_rc("Central connect", rc, &result);
		phase = LINK_RETRY_WAIT;
		retry_at_ms = k_uptime_get() + RECONNECT_DELAY_MS;
	} else {
		printk("Connecting operation=%u address type=%u\n", operation_id,
		       address->type);
	}
}

static void start_service_discovery(void)
{
	struct atb_result result;
	service_found = false;
	phase = LINK_DISCOVER_SERVICE;
	int rc = atb_gatt_discover(session, ATB_GATT_SERVICE, 1u, 0xffffu,
				   &service_uuid, &expected_gatt_operation, &result);
	if (rc != 0) {
		log_rc("GATT service discovery", rc, &result);
		(void)atb_central_disconnect(session, NULL);
		phase = LINK_RETRY_WAIT;
		retry_at_ms = k_uptime_get() + RECONNECT_DELAY_MS;
	} else {
		printk("Connected session=%u; verifying target service\n", session);
	}
}

static void start_rx_discovery(void)
{
	struct atb_result result;
	rx_found = false;
	phase = LINK_DISCOVER_RX;
	int rc = atb_gatt_discover(session, ATB_GATT_CHARACTERISTIC,
				   service_start, service_end, &rx_uuid,
				   &expected_gatt_operation, &result);
	if (rc != 0) {
		log_rc("GATT RX discovery", rc, &result);
		(void)atb_central_disconnect(session, NULL);
		phase = LINK_RETRY_WAIT;
		retry_at_ms = k_uptime_get() + RECONNECT_DELAY_MS;
	} else {
		printk("Target service found handles=%u..%u; discovering RX\n",
		       service_start, service_end);
	}
}

static bool device_name_matches(const struct atb_event *event)
{
	const struct atb_central_event *central = &event->value.central;
	const char *name = atb_central_event_name(event);
	size_t target_length = sizeof(TARGET_NAME) - 1u;
	return name != NULL && central->name_length == target_length &&
	       memcmp(name, TARGET_NAME, target_length) == 0;
}

static void handle_event(const struct atb_event *event)
{
	if (event->type != ATB_EVENT_CENTRAL) {
		return;
	}
	const struct atb_central_event *central = &event->value.central;
	switch (central->kind) {
	case ATB_CENTRAL_EVENT_DEVICE_FOUND:
		if (phase == LINK_SCANNING && central->connectable &&
		    device_name_matches(event)) {
			printk("Found target %s; verifying service UUID over GATT\n",
			       TARGET_NAME);
			pending_address = central->address;
			pending_address_valid = true;
			phase = LINK_STOP_SCAN;
			struct atb_result result;
			int rc = atb_central_scan_stop(&result);
			if (rc != 0) {
				log_rc("Central scan stop", rc, &result);
				pending_address_valid = false;
				phase = LINK_RETRY_WAIT;
				retry_at_ms = k_uptime_get() + RECONNECT_DELAY_MS;
			}
		}
		break;
	case ATB_CENTRAL_EVENT_SCAN_DONE:
		scan_active = false;
		if (phase == LINK_STOP_SCAN && pending_address_valid) {
			pending_address_valid = false;
			begin_connection(&pending_address);
		} else if (phase == LINK_SCANNING) {
			phase = LINK_RETRY_WAIT;
			retry_at_ms = k_uptime_get() + RECONNECT_DELAY_MS;
		}
		break;
	case ATB_CENTRAL_EVENT_CONNECTED:
		session = central->session;
		gatt_write_pending = false;
		start_service_discovery();
		break;
	case ATB_CENTRAL_EVENT_CONNECT_FAILED:
		printk("Connect failed reason=%u\n", central->reason);
		session = 0u;
		phase = LINK_RETRY_WAIT;
		retry_at_ms = k_uptime_get() + RECONNECT_DELAY_MS;
		break;
	case ATB_CENTRAL_EVENT_DISCONNECTED:
		printk("Disconnected reason=%u; retrying\n", central->reason);
		session = 0u;
		rx_handle = 0u;
		gatt_write_pending = false;
		phase = LINK_RETRY_WAIT;
		retry_at_ms = k_uptime_get() + RECONNECT_DELAY_MS;
		break;
	case ATB_CENTRAL_EVENT_GATT_RESULT:
		if (central->session != session ||
		    central->operation_id != expected_gatt_operation) {
			break;
		}
		if (phase == LINK_DISCOVER_SERVICE && central->attribute_type == 0u &&
		    atb_ble_uuid_equal(&central->uuid, &service_uuid)) {
			service_start = central->start_handle;
			service_end = central->end_handle;
			service_found = true;
		} else if (phase == LINK_DISCOVER_RX &&
			   central->attribute_type == 3u &&
			   atb_ble_uuid_equal(&central->uuid, &rx_uuid)) {
			rx_handle = central->end_handle;
			rx_found = rx_handle != 0u;
		}
		break;
	case ATB_CENTRAL_EVENT_GATT_DONE:
		if (central->session != session) {
			break;
		}
		if (central->operation_id == expected_gatt_operation &&
		    central->attribute_type == ATB_GATT_OP_DISCOVER) {
			if (central->status != 0u) {
				printk("GATT discovery failed status=%u ATT=0x%02x\n",
				       central->status, central->att_error);
				(void)atb_central_disconnect(session, NULL);
				phase = LINK_RETRY_WAIT;
				retry_at_ms = k_uptime_get() + RECONNECT_DELAY_MS;
			} else if (phase == LINK_DISCOVER_SERVICE && service_found) {
				start_rx_discovery();
			} else if (phase == LINK_DISCOVER_RX && rx_found) {
				phase = LINK_READY;
				gatt_write_pending = false;
				printk("Control link ready session=%u RX handle=%u\n",
				       session, rx_handle);
			} else {
				printk("Expected GATT attribute not found; disconnecting\n");
				(void)atb_central_disconnect(session, NULL);
				phase = LINK_RETRY_WAIT;
				retry_at_ms = k_uptime_get() + RECONNECT_DELAY_MS;
			}
		} else if (gatt_write_pending &&
			   central->operation_id == expected_gatt_operation) {
			gatt_write_pending = false;
			if (central->status != 0u) {
				printk("Control write status=%u ATT=0x%02x\n",
				       central->status, central->att_error);
			}
		}
		break;
	default:
		break;
	}
}

static int read_axis(uint8_t channel, uint16_t *raw)
{
	struct atb_adc_sample sample;
	int rc = atb_adc_read(channel, &sample, NULL);
	if (rc == 0 && sample.status == 0u) {
		*raw = sample.raw;
	} else if (rc == 0) {
		rc = -EIO;
	}
	return rc;
}

static int normalize_axis(uint16_t raw, uint16_t minimum, uint16_t center,
			  uint16_t maximum, bool invert)
{
	int value;
	if (raw >= center) {
		uint32_t span = (uint32_t)maximum - center;
		value = span == 0u ? 0 : (int)(((uint32_t)(raw - center) * 100u) / span);
	} else {
		uint32_t span = (uint32_t)center - minimum;
		value = span == 0u ? 0 : -(int)(((uint32_t)(center - raw) * 100u) / span);
	}
	if (value > 100) {
		value = 100;
	} else if (value < -100) {
		value = -100;
	}
	if (invert) {
		value = -value;
	}
	if (value >= -JOY_DEADZONE_PERCENT && value <= JOY_DEADZONE_PERCENT) {
		return 0;
	}
	int magnitude = abs(value) - JOY_DEADZONE_PERCENT;
	int usable = 100 - JOY_DEADZONE_PERCENT;
	value = (magnitude * 100 / usable) * (value < 0 ? -1 : 1);
	return value;
}

static bool read_horn_button(void)
{
	int raw = gpio_pin_get_dt(&horn_button);
	if (raw < 0) {
		return false;
	}
	bool pressed = raw == 0;
	int64_t now = k_uptime_get();
	if (pressed != button_state.candidate_pressed) {
		button_state.candidate_pressed = pressed;
		button_state.candidate_since_ms = now;
	} else if (pressed != button_state.stable_pressed &&
		   now - button_state.candidate_since_ms >= 20) {
		button_state.stable_pressed = pressed;
	}
	return button_state.stable_pressed;
}

static struct rc_command sample_controls(void)
{
	uint16_t x_raw = JOY_X_CENTER;
	uint16_t y_raw = JOY_Y_CENTER;
	int x = 0;
	int y = 0;
	int rc_x = read_axis(0u, &x_raw);
	int rc_y = read_axis(1u, &y_raw);
	if (rc_x == 0 && rc_y == 0) {
		x = normalize_axis(x_raw, JOY_X_MIN, JOY_X_CENTER,
				   JOY_X_MAX, JOY_INVERT_X != 0);
		y = normalize_axis(y_raw, JOY_Y_MIN, JOY_Y_CENTER,
				   JOY_Y_MAX, JOY_INVERT_Y != 0);
	} else {
		printk("Joystick ADC read failed X=%d Y=%d; sending neutral\n",
		       rc_x, rc_y);
	}

	/* Differential mix: Y controls translation, X adds left/right steering. */
	int left = y + x;
	int right = y - x;
	int peak = abs(left) > abs(right) ? abs(left) : abs(right);
	if (peak > 100) {
		left = left * 100 / peak;
		right = right * 100 / peak;
	}
	return (struct rc_command) {
		.sequence = ++sequence_number,
		.left = (int8_t)left,
		.right = (int8_t)right,
		.horn = read_horn_button(),
	};
}

static void transmit_latest_command(void)
{
	if (phase != LINK_READY || session == 0u || rx_handle == 0u ||
	    gatt_write_pending) {
		return;
	}
	struct rc_command command = sample_controls();
	uint8_t packet[RC_PACKET_LENGTH];
	rc_encode(packet, &command);
	struct atb_result result;
	uint16_t operation_id = 0u;
	int rc = atb_gatt_write(session, rx_handle, 0u, packet, sizeof(packet),
				&operation_id, &result);
	if (rc == 0) {
		expected_gatt_operation = operation_id;
		gatt_write_pending = true;
	} else if (rc != ATB_BUSY) {
		log_rc("GATT control write", rc, &result);
	}
}

int main(void)
{
	int rc = gpio_is_ready_dt(&horn_button) ?
		gpio_pin_configure_dt(&horn_button, GPIO_INPUT | GPIO_PULL_UP) : -ENODEV;
	if (rc != 0) {
		printk("Horn button GPIO setup failed: %d\n", rc);
		return rc;
	}
	rc = initialize_atb();
	if (rc != 0) {
		return rc;
	}
	rc = initialize_adc();
	if (rc != 0) {
		return rc;
	}
	rc = atb_ble_uuid_from_string(SERVICE_UUID, &service_uuid);
	if (rc == 0) {
		rc = atb_ble_uuid_from_string(RX_UUID, &rx_uuid);
	}
	if (rc != 0) {
		printk("BLE UUID configuration failed: %d\n", rc);
		return rc;
	}
	rc = wait_for_mode(ATB_BLE_MODE_CENTRAL);
	if (rc != 0) {
		printk("Central mode not ready: %d\n", rc);
		return rc;
	}
	phase = LINK_RETRY_WAIT;
	retry_at_ms = 0;
	printk("RC controller ready: target=%s, rate=%u Hz, service=%s\n",
	       TARGET_NAME, 1000u / TX_PERIOD_MS, SERVICE_UUID);
	int64_t next_tx_ms = k_uptime_get();

	for (;;) {
		struct atb_event event;
		while (atb_event_get(&event, K_NO_WAIT) == 0) {
			handle_event(&event);
		}

		int64_t now = k_uptime_get();
		if (phase == LINK_RETRY_WAIT && now >= retry_at_ms) {
			(void)start_scan();
		}
		if (phase == LINK_READY && now >= next_tx_ms) {
			transmit_latest_command();
			do {
				next_tx_ms += TX_PERIOD_MS;
			} while (next_tx_ms <= now);
		}
		k_msleep(2);
	}
	return 0;
}
