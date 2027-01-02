import esphome.codegen as cg
import esphome.config_validation as cv
from esphome import automation
from esphome.components import binary_sensor, esp32_ble_tracker, sensor
from esphome.const import (
    CONF_ID,
    CONF_MAC_ADDRESS,
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_DOOR,
    STATE_CLASS_MEASUREMENT,
    UNIT_DEGREES,
    UNIT_PERCENT,
)
from esphome.core import CORE

CODEOWNERS = ["@digaus"]
DEPENDENCIES = ["esp32_ble_tracker"]
AUTO_LOAD = ["binary_sensor", "sensor"]
MULTI_CONF = True

CONF_DOOR = "door"
CONF_BATTERY = "battery"
CONF_ROTATION = "rotation"

shelly_dw_ns = cg.esphome_ns.namespace("shelly_dw")
ShellyDW = shelly_dw_ns.class_("ShellyDW", cg.Component, esp32_ble_tracker.ESPBTDeviceListener)
SetMacAddressAction = shelly_dw_ns.class_("SetMacAddressAction", automation.Action)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(ShellyDW),
            cv.Optional(CONF_MAC_ADDRESS): cv.mac_address,
            cv.Optional(CONF_DOOR): binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_DOOR),
            cv.Optional(CONF_BATTERY): sensor.sensor_schema(
                unit_of_measurement=UNIT_PERCENT,
                accuracy_decimals=0,
                device_class=DEVICE_CLASS_BATTERY,
                state_class=STATE_CLASS_MEASUREMENT,
            ),
            cv.Optional(CONF_ROTATION): sensor.sensor_schema(
                unit_of_measurement=UNIT_DEGREES,
                accuracy_decimals=1,
                icon="mdi:angle-acute",
                state_class=STATE_CLASS_MEASUREMENT,
            ),
        }
    )
    .extend(esp32_ble_tracker.ESP_BLE_DEVICE_SCHEMA)
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await esp32_ble_tracker.register_ble_device(var, config)
    # Reports of the door can be missed while the ESP connects to one of them
    for component in ("eqiva_key_ble", "ble_client"):
        for client in CORE.config.get(component, []):
            cg.add(var.add_client(await cg.get_variable(client[CONF_ID])))
    if CONF_MAC_ADDRESS in config:
        cg.add(var.set_address(config[CONF_MAC_ADDRESS].as_hex))
    if CONF_DOOR in config:
        cg.add(var.set_door(await binary_sensor.new_binary_sensor(config[CONF_DOOR])))
    if CONF_BATTERY in config:
        cg.add(var.set_battery(await sensor.new_sensor(config[CONF_BATTERY])))
    if CONF_ROTATION in config:
        cg.add(var.set_rotation(await sensor.new_sensor(config[CONF_ROTATION])))


@automation.register_action(
    "shelly_dw.set_mac_address",
    SetMacAddressAction,
    cv.Schema(
        {
            cv.GenerateID(): cv.use_id(ShellyDW),
            cv.Required(CONF_MAC_ADDRESS): cv.templatable(cv.string),
        }
    ),
    synchronous=True,
)
async def shelly_dw_set_mac_address_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    cg.add(var.set_mac_address(await cg.templatable(config[CONF_MAC_ADDRESS], args, cg.std_string)))
    return var
