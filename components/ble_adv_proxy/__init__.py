"""BLE ADV proxy, with optional on-demand RW.LIGHT advertising sessions.

Derived from NicoIIT/esphome-ble_adv_proxy (MIT). Targets ESPHome 2026.10.0.
"""
import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.components.esp32_ble import (
    CONF_BLE_ID, ESP32BLE, register_gap_event_handler,
    register_gap_scan_event_handler,
)
from esphome.components.text_sensor import new_text_sensor, text_sensor_schema
from esphome.const import CONF_ENTITY_CATEGORY, CONF_ID, CONF_NAME, ENTITY_CATEGORY_DIAGNOSTIC

# Do not monkey-patch the API schema. Enable the two API options explicitly.
AUTO_LOAD = ["esp32_ble", "esp32_ble_tracker", "bluetooth_proxy", "api", "text_sensor"]
DEPENDENCIES = ["esp32", "api"]
MULTI_CONF = False
ns = cg.esphome_ns.namespace("ble_adv_proxy")
BleAdvProxy = ns.class_("BleAdvProxy", cg.Component, cg.Parented.template(ESP32BLE))


def _rw_options(config):
    name = config["scan_response_name"]
    if not name or len(name.encode("utf-8")) > 29 or "\0" in name:
        raise cv.Invalid("scan_response_name must contain 1–29 UTF-8 bytes and no NUL")
    limits = {"advertising_interval": (20, 100), "command_duration": (100, 5000),
              "pairing_duration": (100, 5000)}
    for key, (low, high) in limits.items():
        n = config[key].total_milliseconds
        if not low <= n <= high:
            raise cv.Invalid(f"{key} must be {low}–{high} ms")
    if config["pairing_duration"].total_milliseconds < config["command_duration"].total_milliseconds:
        raise cv.Invalid("pairing_duration must not be shorter than command_duration")
    if not config["advertise_only_on_request"]:
        raise cv.Invalid("Always-on advertising is not supported by this proxy")
    if config["enabled"] and not config["continuous_advertising"]:
        raise cv.Invalid("RW.LIGHT mode requires continuous_advertising: true; disable rw_light to use legacy bursts")
    return config


RW_SCHEMA = cv.All(cv.Schema({
    cv.Optional("enabled", default=False): cv.boolean,
    cv.Optional("scan_response_name", default="RWBCLIGHT"): cv.string_strict,
    cv.Optional("advertising_interval", default="30ms"): cv.positive_time_period_milliseconds,
    cv.Optional("command_duration", default="750ms"): cv.positive_time_period_milliseconds,
    cv.Optional("pairing_duration", default="2000ms"): cv.positive_time_period_milliseconds,
    cv.Optional("continuous_advertising", default=True): cv.boolean,
    cv.Optional("advertise_only_on_request", default=True): cv.boolean,
}), _rw_options)

CONFIG_SCHEMA = cv.All(cv.Schema({
    cv.GenerateID(): cv.declare_id(BleAdvProxy),
    cv.GenerateID(CONF_BLE_ID): cv.use_id(ESP32BLE),
    cv.Optional("use_max_tx_power", default=False): cv.boolean,
    cv.Optional("adapter_name"): cv.valid_name,
    cv.Optional("name_sensor", default={
        CONF_ID: "ble_adv_proxy_name", CONF_NAME: "ble_adv_proxy_name",
        CONF_ENTITY_CATEGORY: ENTITY_CATEGORY_DIAGNOSTIC,
    }): text_sensor_schema(),
    cv.Optional("rw_light", default={}): RW_SCHEMA,
}), cv.require_esphome_version(2026, 10, 0))


def _final_validate(config):
    full = fv.full_config.get()
    # ESP-IDF has one legacy advertising set. Refuse known competing advertisers.
    for component in ("esp32_ble_beacon", "esp32_ble_server", "esp32_improv"):
        if component in full:
            raise cv.Invalid(f"ble_adv_proxy cannot share the legacy advertiser with {component}")
    api = full.get("api", {})
    if not api.get("custom_services", False) or not api.get("homeassistant_services", False):
        raise cv.Invalid("ble_adv_proxy requires api.custom_services: true and api.homeassistant_services: true")
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_use_max_tx_power(config["use_max_tx_power"]))
    parent = await cg.get_variable(config[CONF_BLE_ID])
    register_gap_scan_event_handler(parent, var)
    register_gap_event_handler(parent, var)
    cg.add(var.set_parent(parent))
    sens = await new_text_sensor(config["name_sensor"])
    cg.add(var.set_sensor_name(sens, config.get("adapter_name", "")))
    rw = config["rw_light"]
    cg.add(var.set_rw_light(rw["enabled"], rw["scan_response_name"],
                           rw["advertising_interval"].total_milliseconds,
                           rw["command_duration"].total_milliseconds,
                           rw["pairing_duration"].total_milliseconds))
