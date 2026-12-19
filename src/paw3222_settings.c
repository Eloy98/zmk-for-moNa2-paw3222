/*
 * SPDX-License-Identifier: MIT
 *
 * Runtime PAW3222 settings (CPI, force awake) on top of zmk-feature-custom-settings.
 *
 * The settings are registered under the custom subsystem id "cormoran__pmw3610"
 * on purpose: DYA Studio's Trackball page shows a generic settings card for
 * that identifier ("PMW3610 Drivers"), so the PAW3222 options appear there
 * without any client-side change. The sekigon-gonnoc/zmk-driver-paw3222 driver
 * is used as-is through its two public functions.
 *
 * Boot flow (same reasoning as cormoran's PMW3610 module): custom settings are
 * reset to defaults at APPLICATION init and persisted values are loaded later
 * from main() without a "changed" event, so the persisted values are applied on
 * zmk_custom_settings_initialized, and again on every zmk_custom_setting_changed.
 */

#define DT_DRV_COMPAT pixart_paw3222

#include <zephyr/devicetree.h>

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

#include <string.h>

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/pm/device_runtime.h>
#include <zephyr/sys/util.h>

#include <cormoran/zmk/custom_settings.h>
#include <zmk/event_manager.h>

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(paw3222_settings, CONFIG_ZMK_LOG_LEVEL);

/* Public functions of zmk-driver-paw3222 (include/paw3222.h is not on our include path). */
int paw32xx_set_resolution(const struct device *dev, uint16_t res_cpi);
int paw32xx_force_awake(const struct device *dev, bool enable);

#define PAW3222_NODE DT_INST(0, pixart_paw3222)
#define PAW3222_SETTINGS_SUBSYSTEM_ID "cormoran__pmw3610"

/* Hardware limits from the driver: register = cpi / 38, register range 16..127. */
#define PAW3222_CPI_STEP 38
#define PAW3222_CPI_MIN (16 * PAW3222_CPI_STEP)
#define PAW3222_CPI_MAX (127 * PAW3222_CPI_STEP)
#define PAW3222_CPI_DEFAULT                                                                        \
    CLAMP(DT_PROP_OR(PAW3222_NODE, res_cpi, 950), PAW3222_CPI_MIN, PAW3222_CPI_MAX)

#if IS_ENABLED(CONFIG_ZMK_STUDIO_RPC)
#include <zmk/studio/custom.h>

/* Empty subsystem: only provides the numeric index custom settings are addressed by.
 * Put your own web UI URL in ZMK_RPC_CUSTOM_SUBSYSTEM_UI_URLS() to link a page. */
static struct zmk_rpc_custom_subsystem_meta paw3222_settings_meta = {
    ZMK_RPC_CUSTOM_SUBSYSTEM_UI_URLS(),
    .security = ZMK_STUDIO_RPC_HANDLER_UNSECURED,
};

static bool paw3222_settings_handle_request(const zmk_custom_CallRequest *req,
                                            pb_callback_t *res) {
    ARG_UNUSED(req);
    ARG_UNUSED(res);
    return false;
}

ZMK_RPC_CUSTOM_SUBSYSTEM(cormoran__pmw3610, &paw3222_settings_meta,
                         paw3222_settings_handle_request);
#endif /* CONFIG_ZMK_STUDIO_RPC */

ZMK_CUSTOM_SETTING_DEFINE(paw3222_setting_cpi, PAW3222_SETTINGS_SUBSYSTEM_ID, "cpi",
                          ZMK_CUSTOM_SETTING_VALUE_TYPE_INT32,
                          ZMK_CUSTOM_SETTING_VALUE_INT32(PAW3222_CPI_DEFAULT),
                          ZMK_CUSTOM_SETTING_CONFIDENTIALITY_RPC_PUBLIC,
                          ZMK_CUSTOM_SETTING_PERMISSION_UNSECURE,
                          ZMK_CUSTOM_SETTING_PERMISSION_SECURE,
                          ZMK_CUSTOM_SETTING_RANGE_INT32(PAW3222_CPI_MIN, PAW3222_CPI_MAX));

ZMK_CUSTOM_SETTING_DEFINE(paw3222_setting_force_awake, PAW3222_SETTINGS_SUBSYSTEM_ID,
                          "force_awake", ZMK_CUSTOM_SETTING_VALUE_TYPE_BOOL,
                          ZMK_CUSTOM_SETTING_VALUE_BOOL(DT_PROP(PAW3222_NODE, force_awake)),
                          ZMK_CUSTOM_SETTING_CONFIDENTIALITY_RPC_PUBLIC,
                          ZMK_CUSTOM_SETTING_PERMISSION_UNSECURE,
                          ZMK_CUSTOM_SETTING_PERMISSION_SECURE,
                          ZMK_CUSTOM_SETTING_NO_CONSTRAINT);

static int32_t read_int32(const char *key, int32_t fallback) {
    struct zmk_custom_setting_value value;

    if (zmk_custom_setting_read_by_key(PAW3222_SETTINGS_SUBSYSTEM_ID, key, &value) != 0 ||
        value.type != ZMK_CUSTOM_SETTING_VALUE_TYPE_INT32) {
        return fallback;
    }
    return value.int32_value;
}

static bool read_bool(const char *key, bool fallback) {
    struct zmk_custom_setting_value value;

    if (zmk_custom_setting_read_by_key(PAW3222_SETTINGS_SUBSYSTEM_ID, key, &value) != 0 ||
        value.type != ZMK_CUSTOM_SETTING_VALUE_TYPE_BOOL) {
        return fallback;
    }
    return value.bool_value;
}

static void paw3222_settings_apply(void) {
    const struct device *dev = DEVICE_DT_GET(PAW3222_NODE);
    int ret;

    if (!device_is_ready(dev)) {
        LOG_WRN("PAW3222 not ready, settings not applied");
        return;
    }

    int32_t cpi = CLAMP(read_int32("cpi", PAW3222_CPI_DEFAULT), PAW3222_CPI_MIN, PAW3222_CPI_MAX);
    bool force_awake = read_bool("force_awake", DT_PROP(PAW3222_NODE, force_awake));

    (void)pm_device_runtime_get(dev);
    ret = paw32xx_set_resolution(dev, (uint16_t)cpi);
    if (ret < 0) {
        LOG_ERR("set cpi %d failed: %d", cpi, ret);
    }
    ret = paw32xx_force_awake(dev, force_awake);
    if (ret < 0) {
        LOG_ERR("set force_awake %d failed: %d", force_awake, ret);
    }
    (void)pm_device_runtime_put(dev);

    LOG_INF("PAW3222 applied: cpi=%d (effective %d) force_awake=%d", cpi,
            (cpi / PAW3222_CPI_STEP) * PAW3222_CPI_STEP, force_awake);
}

static int paw3222_settings_event_listener(const zmk_event_t *eh) {
    if (as_zmk_custom_settings_initialized(eh) != NULL) {
        paw3222_settings_apply();
        return 0;
    }

    const struct zmk_custom_setting_changed *ev = as_zmk_custom_setting_changed(eh);
    if (ev == NULL || ev->setting == NULL) {
        return 0;
    }

    if (strncmp(ev->setting->custom_subsystem_id, PAW3222_SETTINGS_SUBSYSTEM_ID,
                CONFIG_ZMK_CUSTOM_SETTINGS_CUSTOM_SUBSYSTEM_ID_MAX_LEN) != 0) {
        return 0;
    }

    /* VALUE_UPDATED / SAVED / DISCARDED / RESET all mean "re-read and push". */
    paw3222_settings_apply();
    return 0;
}

ZMK_LISTENER(paw3222_settings, paw3222_settings_event_listener);
ZMK_SUBSCRIPTION(paw3222_settings, zmk_custom_setting_changed);
ZMK_SUBSCRIPTION(paw3222_settings, zmk_custom_settings_initialized);

#endif /* DT_HAS_COMPAT_STATUS_OKAY(pixart_paw3222) */
