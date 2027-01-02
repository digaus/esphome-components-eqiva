from esphome import automation
import esphome.codegen as cg
from esphome.components import binary_sensor, lock, sensor, switch, text_sensor
import esphome.config_validation as cv
from esphome.const import CONF_ENABLE_IPV6, CONF_ID, Framework
from esphome.core import CORE
import esphome.final_validate as fv

from .sdk import ETHERNET, WIFI, add_sdk

# A lock entity as a Matter door lock: creates the Matter device (matter_node.cpp), passes the commands of the DoorLock
# cluster on to the ESPHome lock and reports its state as LockState, optionally also a door contact as DoorState, the
# batteries of both, a doorbell button and an outlet (matter_lock.cpp). Uses the official SDK of Espressif, see sdk.py.

DEPENDENCIES = ["network", "lock"]
CONFLICTS_WITH = ["matter", "openthread"]  # there is only one Matter device per ESP

CONF_LOCK_ID = "lock_id"
CONF_PRODUCT_NAME = "product_name"
CONF_VENDOR_NAME = "vendor_name"
CONF_CONNECTIVITY = "connectivity"
CONF_DOOR_SENSOR_ID = "door_sensor_id"
CONF_CONTACT_SENSOR = "contact_sensor"
CONF_LOW_BATTERY_ID = "low_battery_id"
CONF_CONTACT_BATTERY_ID = "contact_battery_id"
CONF_DOORBELL_ID = "doorbell_id"
CONF_OUTLET_ID = "outlet_id"
CONF_OUTLET_TYPE = "outlet_type"
CONF_OUTLET_POWER_ID = "outlet_power_id"
CONF_AUTO_RELOCK_CONDITION = "auto_relock_condition"
CONF_MATTER_NODE_ID = "matter_node_id"

matter_lock_ns = cg.esphome_ns.namespace("matter_lock")
MatterLock = matter_lock_ns.class_("MatterLock", cg.Component)
MatterNode = matter_lock_ns.class_("MatterNode", cg.Component)
FactoryResetAction = matter_lock_ns.class_("FactoryResetAction", automation.Action)
OpenCommissioningWindowAction = matter_lock_ns.class_("OpenCommissioningWindowAction", automation.Action)

OutletMeter = cg.global_ns.namespace("outlet").enum("Meter")
# Measured values of the outlet
OUTLET_METERS = {
    CONF_OUTLET_POWER_ID: OutletMeter.POWER,  # W
    "outlet_energy_id": OutletMeter.ENERGY,  # Wh or kWh
    "outlet_voltage_id": OutletMeter.VOLTAGE,  # V
    "outlet_current_id": OutletMeter.CURRENT,  # A
}


def validate_name(value):
    value = cv.string_strict(value).strip()
    if not 1 <= len(value.encode()) <= 32:
        raise cv.Invalid("The name must have 1-32 bytes")
    return value


def validate_contact_sensor(config):
    if config[CONF_CONTACT_SENSOR] and CONF_DOOR_SENSOR_ID not in config:
        raise cv.Invalid("contact_sensor needs door_sensor_id", path=[CONF_CONTACT_SENSOR])
    if CONF_CONTACT_BATTERY_ID in config and not config[CONF_CONTACT_SENSOR]:
        raise cv.Invalid("contact_battery_id needs contact_sensor: true", path=[CONF_CONTACT_BATTERY_ID])
    return config


def validate_outlet(config):
    for option in (CONF_OUTLET_TYPE, *OUTLET_METERS):
        if option not in config:
            continue
        if CONF_OUTLET_ID not in config:
            raise cv.Invalid(f"{option} needs outlet_id", path=[option])
        if option in ("outlet_voltage_id", "outlet_current_id") and CONF_OUTLET_POWER_ID not in config:
            raise cv.Invalid(f"{option} needs outlet_power_id", path=[option])
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(MatterLock),
            cv.GenerateID(CONF_MATTER_NODE_ID): cv.declare_id(MatterNode),
            cv.Required(CONF_LOCK_ID): cv.use_id(lock.Lock),
            # Shown while pairing, default: the name of the device
            cv.Optional(CONF_PRODUCT_NAME): validate_name,
            # The manufacturer in the apps
            cv.Optional(CONF_VENDOR_NAME, default="ESPHome"): validate_name,
            # Only needed if the configuration has both
            cv.Optional(CONF_CONNECTIVITY): cv.one_of(WIFI, ETHERNET, lower=True),
            # ON = open
            cv.Optional(CONF_DOOR_SENSOR_ID): cv.use_id(binary_sensor.BinarySensor),
            # The door also as a contact sensor of its own
            cv.Optional(CONF_CONTACT_SENSOR, default=False): cv.boolean,
            # Batteries of the lock ("true" = low, "false") and of the door contact (in %)
            cv.Optional(CONF_LOW_BATTERY_ID): cv.use_id(text_sensor.TextSensor),
            cv.Optional(CONF_CONTACT_BATTERY_ID): cv.use_id(sensor.Sensor),
            # Doorbell button (ON = pressed). InitialPress is sent for each press.
            cv.Optional(CONF_DOORBELL_ID): cv.use_id(binary_sensor.BinarySensor),
            # An outlet, e.g. of the plug that the ESP is part of, and what it measures
            cv.Optional(CONF_OUTLET_ID): cv.use_id(switch.Switch),
            cv.Optional(CONF_OUTLET_TYPE): cv.one_of("outlet", "light", lower=True),
            **{cv.Optional(option): cv.use_id(sensor.Sensor) for option in OUTLET_METERS},
            # Automatic locking (AutoRelockTime): checked when the time is over. While false it waits, for a lock that
            # keeps a command until it is reachable again. It must become true again by itself, or it never locks.
            cv.Optional(CONF_AUTO_RELOCK_CONDITION): cv.returning_lambda,
            # Earlier versions had the endpoints in matter: of esphome-matter
            cv.Optional("endpoint"): cv.invalid("Remove it together with matter:, the lock has an endpoint of its own"),
            cv.Optional("contact_endpoint"): cv.invalid("Replaced by contact_sensor: true"),
            cv.Optional("doorbell_endpoint"): cv.invalid("Remove it, doorbell_id is enough"),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on_esp32,
    cv.only_with_framework(Framework.ESP_IDF),
    validate_contact_sensor,
    validate_outlet,
)


def _connectivity(config):
    available = [name for name in (WIFI, ETHERNET) if name in CORE.loaded_integrations]
    if not available:
        raise cv.Invalid("matter_lock needs wifi: or ethernet:")
    if (wanted := config.get(CONF_CONNECTIVITY)) is None:
        if len(available) > 1:
            raise cv.Invalid("Set connectivity to wifi or ethernet, Matter only uses one of them")
        return available[0]
    if wanted not in available:
        raise cv.Invalid(f"{wanted}: is missing in the configuration", path=[CONF_CONNECTIVITY])
    return wanted


def _final_validate(config):
    cv.validate_esphome_version("2026.10.0")
    _connectivity(config)
    if not fv.full_config.get().get("network", {}).get(CONF_ENABLE_IPV6, False):
        raise cv.Invalid("Matter needs IPv6, set enable_ipv6: true in network:")
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


def _shelly_dw_id(door_sensor_id):
    """The shelly_dw that the door sensor belongs to, None for any other binary sensor."""
    for shelly in CORE.config.get("shelly_dw", []):
        if "door" in shelly and shelly["door"][CONF_ID] == door_sensor_id:
            return shelly[CONF_ID]
    return None


async def to_code(config):
    add_sdk(
        _connectivity(config),
        # CHIP has room for 32 bytes
        product_name=config.get(CONF_PRODUCT_NAME) or CORE.name[:32],
        vendor_name=config[CONF_VENDOR_NAME],
        contact=config[CONF_CONTACT_SENSOR],
        doorbell=CONF_DOORBELL_ID in config,
        outlet=CONF_OUTLET_ID in config,
        outlet_meter=any(option in config for option in OUTLET_METERS),
    )
    node = cg.new_Pvariable(config[CONF_MATTER_NODE_ID])
    await cg.register_component(node, {})

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_lock(await cg.get_variable(config[CONF_LOCK_ID])))
    if CONF_DOOR_SENSOR_ID in config:
        cg.add_define("USE_MATTER_LOCK_DOOR")
        cg.add(var.set_door_sensor(await cg.get_variable(config[CONF_DOOR_SENSOR_ID])))
        # It knows when a report may have been missed: no automatic locking until the next one
        if (shelly_dw_id := _shelly_dw_id(config[CONF_DOOR_SENSOR_ID])) is not None:
            cg.add_define("USE_MATTER_LOCK_DOOR_SHELLY")
            cg.add(var.set_door_shelly(await cg.get_variable(shelly_dw_id)))
    if config[CONF_CONTACT_SENSOR]:
        cg.add_define("USE_MATTER_LOCK_CONTACT")
    if CONF_LOW_BATTERY_ID in config:
        cg.add_define("USE_MATTER_LOCK_LOW_BATTERY")
        cg.add(var.set_low_battery(await cg.get_variable(config[CONF_LOW_BATTERY_ID])))
    if CONF_CONTACT_BATTERY_ID in config:
        cg.add_define("USE_MATTER_LOCK_CONTACT_BATTERY")
        cg.add(var.set_contact_battery(await cg.get_variable(config[CONF_CONTACT_BATTERY_ID])))
    if CONF_DOORBELL_ID in config:
        cg.add_define("USE_MATTER_LOCK_DOORBELL")
        cg.add(var.set_doorbell(await cg.get_variable(config[CONF_DOORBELL_ID])))
    if CONF_OUTLET_ID in config:
        cg.add_define("USE_MATTER_LOCK_OUTLET")
        cg.add(var.set_outlet(await cg.get_variable(config[CONF_OUTLET_ID])))
    if CONF_OUTLET_TYPE in config:
        cg.add(var.set_outlet_light(config[CONF_OUTLET_TYPE] == "light"))
    for option, meter in OUTLET_METERS.items():
        if option in config:
            cg.add_define("USE_MATTER_LOCK_OUTLET_METER")
            cg.add(var.set_outlet_meter(meter, await cg.get_variable(config[option])))
    if CONF_AUTO_RELOCK_CONDITION in config:
        condition = await cg.process_lambda(config[CONF_AUTO_RELOCK_CONDITION], [], return_type=cg.bool_)
        cg.add(var.set_auto_relock_condition(condition))


MATTER_LOCK_ACTION_SCHEMA = cv.Schema({cv.GenerateID(CONF_MATTER_NODE_ID): cv.use_id(MatterNode)})


@automation.register_action(
    "matter_lock.factory_reset", FactoryResetAction, MATTER_LOCK_ACTION_SCHEMA, synchronous=True
)
@automation.register_action(
    "matter_lock.open_commissioning_window",
    OpenCommissioningWindowAction,
    MATTER_LOCK_ACTION_SCHEMA,
    synchronous=True,
)
async def matter_lock_action_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_MATTER_NODE_ID])
    return var
