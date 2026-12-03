#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <soc.h>

#define ATB_RESET_GPIO_NODE DT_NODELABEL(gpio0)
#define ATB_RESET_GPIO_PIN 22U
#define ATB_RESET_MUX_PAD 10U
#define ATB_RESET_ASSERT_MS 200U

static const struct device *const reset_gpio = DEVICE_DT_GET(ATB_RESET_GPIO_NODE);

int atb_hw_reset(void)
{
	if (k_is_in_isr()) {
		return -EWOULDBLOCK;
	}

	if (!device_is_ready(reset_gpio)) {
		return -ENODEV;
	}

	/* Clear pad pulls while pad 10 is not muxed to GPIO. */
	config_pad_cfg(ATB_RESET_MUX_PAD, 0U);

	/* The Puppy GPIO driver selects GPIO for line 22, writes PADOUTCLR, then
	 * enables PADDIR. Only after that LOW level is established do we connect
	 * physical mux pad 10 to its GPIO function, avoiding a high-going transient
	 * at RESET_N during mux handover. */
	int rc = gpio_pin_configure(reset_gpio, ATB_RESET_GPIO_PIN, GPIO_OUTPUT_LOW);
	if (rc != 0) {
		/* Best effort: leave the shared reset line released on an error. */
		(void)gpio_pin_configure(reset_gpio, ATB_RESET_GPIO_PIN, GPIO_INPUT);
		return rc;
	}
	config_pad_func(ATB_RESET_MUX_PAD, 1U);

	k_msleep(ATB_RESET_ASSERT_MS);

	/* Software open-drain release: disable the output driver. The external
	 * 3.3 V pull-up then returns RESET_N high; no internal pulls are enabled. */
	return gpio_pin_configure(reset_gpio, ATB_RESET_GPIO_PIN, GPIO_INPUT);
}
