#include <atb1113.h>

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#include "rc_protocol.h"

#define CAR_NAME "PoodleToy-Car"
#define WATCHDOG_MS 500
#define MOTOR_PWM_PERIOD_NS 50000u
#define MOTOR_REVERSE_DEADTIME_MS 20
#define STATE_POLL_MS 250

#define AIN1_NODE DT_ALIAS(rc_ain1)
#define AIN2_NODE DT_ALIAS(rc_ain2)
#define BIN1_NODE DT_ALIAS(rc_bin1)
#define BIN2_NODE DT_ALIAS(rc_bin2)
#define STBY_NODE DT_ALIAS(rc_standby)
#define PWMA_NODE DT_ALIAS(rc_pwma)
#define PWMB_NODE DT_ALIAS(rc_pwmb)

BUILD_ASSERT(DT_NODE_HAS_STATUS(AIN1_NODE, okay), "AIN1 GPIO alias missing");
BUILD_ASSERT(DT_NODE_HAS_STATUS(AIN2_NODE, okay), "AIN2 GPIO alias missing");
BUILD_ASSERT(DT_NODE_HAS_STATUS(BIN1_NODE, okay), "BIN1 GPIO alias missing");
BUILD_ASSERT(DT_NODE_HAS_STATUS(BIN2_NODE, okay), "BIN2 GPIO alias missing");
BUILD_ASSERT(DT_NODE_HAS_STATUS(STBY_NODE, okay), "STBY GPIO alias missing");

static const struct gpio_dt_spec ain1 = GPIO_DT_SPEC_GET(AIN1_NODE, gpios);
static const struct gpio_dt_spec ain2 = GPIO_DT_SPEC_GET(AIN2_NODE, gpios);
static const struct gpio_dt_spec bin1 = GPIO_DT_SPEC_GET(BIN1_NODE, gpios);
static const struct gpio_dt_spec bin2 = GPIO_DT_SPEC_GET(BIN2_NODE, gpios);
static const struct gpio_dt_spec standby = GPIO_DT_SPEC_GET(STBY_NODE, gpios);
static const struct pwm_dt_spec pwma = PWM_DT_SPEC_GET(PWMA_NODE);
static const struct pwm_dt_spec pwmb = PWM_DT_SPEC_GET(PWMB_NODE);

enum app_event_kind { APP_RX, APP_LINK_UP, APP_LINK_DOWN, APP_LOCAL_RESET };
struct app_event {
	enum app_event_kind kind;
	uint16_t session;
	uint16_t length;
	uint8_t data[RC_PACKET_LENGTH];
};
K_MSGQ_DEFINE(app_events, sizeof(struct app_event), 4, 4);
static atomic_t link_is_active;
static atomic_t observed_session;
static atomic_t emergency_stop;

struct motor_state {
	const struct gpio_dt_spec *in1;
	const struct gpio_dt_spec *in2;
	const struct pwm_dt_spec *pwm;
	int8_t direction;
	bool reversing;
	int64_t reverse_deadline_ms;
};

static struct motor_state left_motor = { .in1 = &ain1, .in2 = &ain2, .pwm = &pwma };
static struct motor_state right_motor = { .in1 = &bin1, .in2 = &bin2, .pwm = &pwmb };
static uint16_t active_session;
static bool command_armed;
static bool sequence_valid;
static uint16_t last_sequence;
static bool watchdog_started;
static int64_t last_valid_command_ms;
static int8_t target_left;
static int8_t target_right;
static bool horn_requested;
static int64_t next_state_poll_ms;
static uint32_t malformed_packets;
static uint32_t stale_packets;

static void queue_event(const struct app_event *event)
{
	if (k_msgq_put(&app_events, event, K_NO_WAIT) != 0) {
		/* Never let queued, stale motor commands accumulate. */
		k_msgq_purge(&app_events);
		(void)k_msgq_put(&app_events, event, K_NO_WAIT);
	}
}

static void car_event_callback(const struct atb_event *event, void *user)
{
	ARG_UNUSED(user);
	if (event->type == ATB_EVENT_RX) {
		struct app_event copy = {
			.kind = APP_RX,
			.session = event->value.rx.session,
			.length = event->value.rx.length,
		};
		size_t copy_length = copy.length;
		if (copy_length > sizeof(copy.data)) {
			copy_length = sizeof(copy.data);
		}
		memcpy(copy.data, event->value.rx.data, copy_length);
		queue_event(&copy);
	} else if (event->type == ATB_EVENT_STATE) {
		if ((event->value.state.flags & ATB_CONNECTED) != 0u) {
			atomic_set(&link_is_active, 1);
			atomic_set(&observed_session, event->value.state.session);
			struct app_event copy = {
				.kind = APP_LINK_UP,
				.session = event->value.state.session,
			};
			queue_event(&copy);
		} else if (atomic_cas(&link_is_active, 1, 0)) {
			atomic_set(&observed_session, 0);
			atomic_set(&emergency_stop, 1);
			(void)gpio_pin_set_dt(&standby, 0);
			struct app_event copy = { .kind = APP_LINK_DOWN };
			queue_event(&copy);
		}
	} else if (event->type == ATB_EVENT_LOCAL_RESET) {
		atomic_set(&link_is_active, 0);
		atomic_set(&observed_session, 0);
		atomic_set(&emergency_stop, 1);
		(void)gpio_pin_set_dt(&standby, 0);
		struct app_event copy = { .kind = APP_LOCAL_RESET };
		queue_event(&copy);
	}
}

static void motor_write_pwm(const struct motor_state *motor, int8_t percent)
{
	uint32_t pulse = (uint32_t)(((uint64_t)MOTOR_PWM_PERIOD_NS *
				     (uint8_t)abs(percent)) / 100u);
	int rc = pwm_set_dt(motor->pwm, MOTOR_PWM_PERIOD_NS, pulse);
	if (rc != 0) {
		printk("PWM output failure rc=%d; disabling STBY\n", rc);
		(void)gpio_pin_set_dt(&standby, 0);
		atomic_set(&emergency_stop, 1);
	}
}

static void motor_set_direction(struct motor_state *motor, int8_t direction)
{
	int rc;
	if (direction > 0) {
		rc = gpio_pin_set_dt(motor->in1, 1);
		if (rc == 0) rc = gpio_pin_set_dt(motor->in2, 0);
	} else if (direction < 0) {
		rc = gpio_pin_set_dt(motor->in1, 0);
		if (rc == 0) rc = gpio_pin_set_dt(motor->in2, 1);
	} else {
		rc = gpio_pin_set_dt(motor->in1, 0);
		if (rc == 0) rc = gpio_pin_set_dt(motor->in2, 0);
	}
	if (rc != 0) {
		printk("Motor GPIO failure rc=%d; disabling STBY\n", rc);
		(void)gpio_pin_set_dt(&standby, 0);
		atomic_set(&emergency_stop, 1);
	}
}

static void motor_stop(struct motor_state *motor)
{
	motor_write_pwm(motor, 0);
	motor_set_direction(motor, 0);
	motor->direction = 0;
	motor->reversing = false;
}

static void safe_stop(void)
{
	(void)gpio_pin_set_dt(&standby, 0);
	motor_stop(&left_motor);
	motor_stop(&right_motor);
	target_left = 0;
	target_right = 0;
	horn_requested = false;
	command_armed = false;
	watchdog_started = false;
}

static void motor_apply(struct motor_state *motor, int8_t target, int64_t now)
{
	int8_t direction = target > 0 ? 1 : (target < 0 ? -1 : 0);
	if (motor->reversing) {
		motor_write_pwm(motor, 0);
		if (now < motor->reverse_deadline_ms) {
			return;
		}
		motor->reversing = false;
		motor->direction = 0;
	}
	if (direction != 0 && motor->direction != 0 && direction != motor->direction) {
		motor_write_pwm(motor, 0);
		motor_set_direction(motor, 0);
		motor->direction = 0;
		motor->reversing = true;
		motor->reverse_deadline_ms = now + MOTOR_REVERSE_DEADTIME_MS;
		return;
	}
	if (direction == 0) {
		motor_write_pwm(motor, 0);
		motor_set_direction(motor, 0);
		motor->direction = 0;
		return;
	}
	motor_set_direction(motor, direction);
	motor->direction = direction;
	motor_write_pwm(motor, target);
}

static void handle_command(const struct app_event *event)
{
	if (event->session == 0u || event->session != active_session) {
		return;
	}
	struct rc_command command;
	if (!rc_decode(event->data, event->length, &command)) {
		++malformed_packets;
		if ((malformed_packets % 10u) == 1u) {
			printk("Rejected malformed RC command count=%u\n", malformed_packets);
		}
		return;
	}
	if (sequence_valid && !rc_sequence_is_newer(command.sequence, last_sequence)) {
		++stale_packets;
		if ((stale_packets % 20u) == 1u) {
			printk("Rejected stale RC sequence count=%u\n", stale_packets);
		}
		return;
	}
	sequence_valid = true;
	last_sequence = command.sequence;

	if (!command_armed) {
		if (!rc_is_neutral(&command)) {
			return;
		}
		command_armed = true;
		watchdog_started = true;
		last_valid_command_ms = k_uptime_get();
		(void)gpio_pin_set_dt(&standby, 1);
		printk("Neutral command received; motor driver armed\n");
	}
	target_left = command.left;
	target_right = command.right;
	if (command.horn != horn_requested) {
		horn_requested = command.horn;
		printk("Horn request=%s (no physical buzzer output fitted)\n",
		       horn_requested ? "on" : "off");
	}
	last_valid_command_ms = k_uptime_get();
	watchdog_started = true;
}

static int gpio_outputs_init(void)
{
	const struct gpio_dt_spec *outputs[] = { &ain1, &ain2, &bin1, &bin2, &standby };
	for (size_t i = 0; i < ARRAY_SIZE(outputs); ++i) {
		if (!gpio_is_ready_dt(outputs[i])) {
			return -ENODEV;
		}
		int rc = gpio_pin_configure_dt(outputs[i], GPIO_OUTPUT_INACTIVE);
		if (rc != 0) {
			return rc;
		}
	}
	return 0;
}

static int pwm_outputs_init(void)
{
	if (!pwm_is_ready_dt(&pwma) || !pwm_is_ready_dt(&pwmb)) {
		return -ENODEV;
	}
	int rc = pwm_set_dt(&pwma, MOTOR_PWM_PERIOD_NS, 0u);
	if (rc == 0) {
		rc = pwm_set_dt(&pwmb, MOTOR_PWM_PERIOD_NS, 0u);
	}
	return rc;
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
		printk("PM_WAKE failed rc=%d status=%u\n", rc, result.status);
		return rc;
	}
	return 0;
}

static int enter_peripheral_mode(void)
{
	struct atb_ble_mode_state mode;
	struct atb_result result;
	int rc = atb_ble_get_mode(&mode, &result);
	if (rc != 0) {
		return rc;
	}
	if (mode.phase != ATB_BLE_MODE_IDLE ||
	    mode.active != ATB_BLE_MODE_PERIPHERAL) {
		uint32_t transition;
		rc = atb_ble_set_mode(ATB_BLE_MODE_PERIPHERAL, &transition, &result);
		if (rc != 0) {
			return rc;
		}
		printk("Peripheral transition id=%u\n", transition);
	}
	for (unsigned int attempt = 0; attempt < 100u; ++attempt) {
		rc = atb_ble_get_mode(&mode, &result);
		if (rc == 0 && mode.phase == ATB_BLE_MODE_IDLE &&
		    mode.active == ATB_BLE_MODE_PERIPHERAL) {
			return 0;
		}
		if (rc == 0 && mode.phase == ATB_BLE_MODE_FAILED) {
			return -EIO;
		}
		k_msleep(100);
	}
	return -ETIMEDOUT;
}

static void process_app_event(const struct app_event *event)
{
	switch (event->kind) {
	case APP_RX:
		handle_command(event);
		break;
	case APP_LINK_UP:
		if (event->session != 0u && event->session != active_session) {
			safe_stop();
			active_session = event->session;
			sequence_valid = false;
			atomic_set(&emergency_stop, 0);
			printk("Remote controller connected session=%u; waiting for neutral\n",
			       active_session);
		}
		break;
	case APP_LINK_DOWN:
	case APP_LOCAL_RESET:
		if (active_session != 0u || event->kind == APP_LOCAL_RESET) {
			safe_stop();
			active_session = 0u;
			sequence_valid = false;
			printk("Link lost; motors and STBY disabled\n");
		}
		break;
	}
}

static void ensure_advertising(void)
{
	struct atb_ble_state state;
	struct atb_result result;
	int rc = atb_ble_get_state(&state, &result);
	if (rc != 0 || !state.valid || (state.flags & ATB_CONNECTED) != 0u ||
	    (state.flags & ATB_ADVERTISING) != 0u) {
		return;
	}
	rc = atb_ble_advertise(true, &result);
	if (rc == 0) {
		printk("Advertising resumed as %s\n", CAR_NAME);
	}
}

int main(void)
{
	int rc = gpio_outputs_init();
	if (rc != 0) {
		printk("Safe motor GPIO initialization failed: %d\n", rc);
		return rc;
	}
	(void)gpio_pin_set_dt(&standby, 0);
	rc = pwm_outputs_init();
	if (rc != 0) {
		printk("Motor PWM initialization failed: %d\n", rc);
		return rc;
	}
	rc = initialize_atb();
	if (rc != 0) {
		return rc;
	}
	rc = enter_peripheral_mode();
	if (rc != 0) {
		printk("Peripheral mode not ready: %d\n", rc);
		return rc;
	}
	rc = atb_callback_set(car_event_callback, NULL);
	if (rc != 0) {
		printk("ATB event callback setup failed: %d\n", rc);
		return rc;
	}
	rc = atb_ble_set_name(CAR_NAME, NULL);
	if (rc != 0) {
		printk("Advertising name setup failed: %d\n", rc);
		return rc;
	}
	rc = atb_ble_advertise(true, NULL);
	if (rc != 0) {
		printk("Advertising start failed: %d\n", rc);
		return rc;
	}
	printk("RC car advertising as %s; software horn only, no buzzer pin assigned\n",
	       CAR_NAME);
	next_state_poll_ms = k_uptime_get() + STATE_POLL_MS;

	for (;;) {
		struct app_event event;
		while (k_msgq_get(&app_events, &event, K_NO_WAIT) == 0) {
			process_app_event(&event);
		}
		/* Keep link state correct even if a full queue dropped a link event. */
		uint16_t observed = (uint16_t)atomic_get(&observed_session);
		if (observed != active_session) {
			safe_stop();
			active_session = observed;
			sequence_valid = false;
			if (active_session != 0u) {
				atomic_set(&emergency_stop, 0);
				printk("Remote controller connected session=%u; waiting for neutral\n",
				       active_session);
			} else {
				printk("Link lost; motors and STBY disabled\n");
			}
		}
		if (atomic_cas(&emergency_stop, 1, 0)) {
			safe_stop();
			active_session = 0u;
		}

		int64_t now = k_uptime_get();
		if (command_armed && watchdog_started &&
		    now - last_valid_command_ms > WATCHDOG_MS) {
			printk("Command watchdog expired; requiring neutral before re-arm\n");
			safe_stop();
		}
		if (command_armed && (atomic_get(&link_is_active) != 0)) {
			motor_apply(&left_motor, target_left, now);
			motor_apply(&right_motor, target_right, now);
		} else {
			(void)gpio_pin_set_dt(&standby, 0);
			motor_write_pwm(&left_motor, 0);
			motor_write_pwm(&right_motor, 0);
		}

		if (now >= next_state_poll_ms) {
			if (atomic_get(&link_is_active) == 0) {
				ensure_advertising();
			} else {
				struct atb_ble_state state;
				if (atb_ble_get_state(&state, NULL) == 0 &&
				    (state.flags & ATB_CONNECTED) == 0u) {
					atomic_set(&emergency_stop, 1);
					(void)gpio_pin_set_dt(&standby, 0);
				}
			}
			next_state_poll_ms = now + STATE_POLL_MS;
		}
		k_msleep(5);
	}
	return 0;
}
