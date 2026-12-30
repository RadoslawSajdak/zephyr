/*
 * Copyright (c) 2023 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <sample_usbd.h>

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/usb/usbd.h>
#include <zephyr/usb/bos.h>
#include <zephyr/usb/msos_desc.h>
#include <zephyr/dap/dap_link.h>

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(dap_sample, LOG_LEVEL_INF);

#include "webusb.h"
#include "msosv2.h"

#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/swdp.h>

#define SWJ_PIN_TDI 2U /* used as BBOOT */

static const struct device *const swdp = DEVICE_DT_GET_ONE(zephyr_swdp_gpio);
static const struct gpio_dt_spec bboot = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), bboot_gpios);

static struct swdp_api atm_api;
static struct device atm_dev;

static int atm_set_pins(const struct device *dev, uint8_t pins, uint8_t value)
{
	const struct swdp_api *orig = swdp->api;

	if (pins & BIT(SWJ_PIN_TDI)) {
		int ret = gpio_pin_set_dt(&bboot, !!(value & BIT(SWJ_PIN_TDI)));

		if (ret) {
			return ret;
		}
	}

	return orig->swdp_set_pins(swdp, pins, value);
}

/* Must be called before dap_link_init() */
static int atm_wrapper_init(void)
{
	if (!device_is_ready(swdp) || !gpio_is_ready_dt(&bboot)) {
		return -ENODEV;
	}

	/* Same driver, config and data; only set_pins is replaced */
	atm_api = *(const struct swdp_api *)swdp->api;
	atm_api.swdp_set_pins = atm_set_pins;
	atm_dev = *swdp;
	atm_dev.api = &atm_api;

	return gpio_pin_configure_dt(&bboot, GPIO_OUTPUT_INACTIVE);
}

DAP_LINK_CONTEXT_DEFINE(sample_dap_ctx, &atm_dev);


int main(void)
{
	struct usbd_context *sample_usbd;
	int ret;

	ret = atm_wrapper_init();
	if (ret) {
		LOG_ERR("Failed to init ATM wrapper");
		return ret;
	}

	ret = dap_link_init(&sample_dap_ctx);
	if (ret) {
		LOG_ERR("Failed to initialize DAP controller, %d", ret);
		return ret;
	}

	ret = dap_link_backend_usb_init(&sample_dap_ctx);
	if (ret) {
		LOG_ERR("Failed to initialize DAP Link USB backend, %d", ret);
		return ret;
	}

	sample_usbd = sample_usbd_setup_device(NULL);
	if (sample_usbd == NULL) {
		LOG_ERR("Failed to setup USB device");
		return -ENODEV;
	}

	ret = usbd_add_descriptor(sample_usbd, &bos_vreq_msosv2);
	if (ret) {
		LOG_ERR("Failed to add MSOSv2 capability descriptor");
		return ret;
	}

	ret = usbd_add_descriptor(sample_usbd, &bos_vreq_webusb);
	if (ret) {
		LOG_ERR("Failed to add WebUSB capability descriptor");
		return ret;
	}

	ret = usbd_init(sample_usbd);
	if (ret) {
		LOG_ERR("Failed to initialize device support");
		return ret;
	}

	ret = usbd_enable(sample_usbd);
	if (ret) {
		LOG_ERR("Failed to enable device support");
		return ret;
	}

	LOG_INF("All done. Waiting");

	return 0;
}
