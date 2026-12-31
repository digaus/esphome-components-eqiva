import esphome.codegen as cg
from esphome.components import binary_sensor, lock, sensor, text_sensor
import esphome.config_validation as cv
from esphome.const import CONF_ID

# Bridges the commands of the Matter DoorLock cluster to an ESPHome lock and reports its state as LockState,
# optionally also a door contact as DoorState, the batteries of both and a doorbell button.
# esphome-matter has no YAML trigger for incoming DoorLock commands, so this provides the C++ hook.

DEPENDENCIES = ["matter", "lock"]

CONF_LOCK_ID = "lock_id"
CONF_ENDPOINT = "endpoint"
CONF_DOOR_SENSOR_ID = "door_sensor_id"
CONF_CONTACT_ENDPOINT = "contact_endpoint"
CONF_LOW_BATTERY_ID = "low_battery_id"
CONF_CONTACT_BATTERY_ID = "contact_battery_id"
CONF_DOORBELL_ID = "doorbell_id"
CONF_DOORBELL_ENDPOINT = "doorbell_endpoint"
CONF_AUTO_RELOCK_CONDITION = "auto_relock_condition"

matter_lock_ns = cg.esphome_ns.namespace("matter_lock")
MatterLock = matter_lock_ns.class_("MatterLock", cg.Component)


def validate_contact_endpoint(config):
    if CONF_CONTACT_ENDPOINT in config:
        if CONF_DOOR_SENSOR_ID not in config:
            raise cv.Invalid("contact_endpoint needs door_sensor_id", path=[CONF_CONTACT_ENDPOINT])
        # It gets disabled as a whole: never the root node or the lock
        if config[CONF_CONTACT_ENDPOINT] in (0, config[CONF_ENDPOINT]):
            raise cv.Invalid("The contact sensor needs an endpoint of its own", path=[CONF_CONTACT_ENDPOINT])
    elif CONF_CONTACT_BATTERY_ID in config:
        raise cv.Invalid("contact_battery_id needs contact_endpoint", path=[CONF_CONTACT_BATTERY_ID])
    return config


def validate_doorbell_endpoint(config):
    # It gets disabled as a whole, too
    if config.get(CONF_DOORBELL_ENDPOINT) in (0, config[CONF_ENDPOINT], config.get(CONF_CONTACT_ENDPOINT, 0)):
        raise cv.Invalid("The doorbell needs an endpoint of its own", path=[CONF_DOORBELL_ENDPOINT])
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(MatterLock),
            cv.Required(CONF_LOCK_ID): cv.use_id(lock.Lock),
            cv.Optional(CONF_ENDPOINT, default=1): cv.uint16_t,
            # ON = open. Needs the DoorState attribute: matter: door_lock: with_features: [door_position_sensor].
            # This is not checked here; without the feature the writes fail, which is only logged.
            cv.Optional(CONF_DOOR_SENSOR_ID): cv.use_id(binary_sensor.BinarySensor),
            # Endpoint with an empty "contact_sensor:" in matter:. Its BooleanState is set here from door_sensor_id:
            # esphome-matter drops the updates of a disabled endpoint, so its value would be outdated once it is shown.
            cv.Optional(CONF_CONTACT_ENDPOINT): cv.uint16_t,
            # Batteries of the lock ("true" = low, "false") and of the door contact (in %), each reported on its own
            # endpoint. That endpoint needs "power_source: with_features: [battery]" in matter:, after its main device
            # type. This is not checked here; without any power_source it does not link.
            cv.Optional(CONF_LOW_BATTERY_ID): cv.use_id(text_sensor.TextSensor),
            cv.Optional(CONF_CONTACT_BATTERY_ID): cv.use_id(sensor.Sensor),
            # Doorbell button (ON = pressed) and its endpoint, which needs "generic_switch: with_features:
            # [momentary_switch]" in matter:. Not checked here either. InitialPress is sent for each press.
            cv.Inclusive(CONF_DOORBELL_ID, "doorbell"): cv.use_id(binary_sensor.BinarySensor),
            cv.Inclusive(CONF_DOORBELL_ENDPOINT, "doorbell"): cv.uint16_t,
            # Automatic locking (AutoRelockTime): checked when the time is over. While false it waits, for a lock that
            # keeps a command until it is reachable again. It must become true again by itself, or it never locks.
            cv.Optional(CONF_AUTO_RELOCK_CONDITION): cv.returning_lambda,
        }
    ).extend(cv.COMPONENT_SCHEMA),
    validate_contact_endpoint,
    validate_doorbell_endpoint,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_lock(await cg.get_variable(config[CONF_LOCK_ID])))
    cg.add(var.set_endpoint(config[CONF_ENDPOINT]))
    if CONF_DOOR_SENSOR_ID in config:
        cg.add_define("USE_MATTER_LOCK_DOOR")
        cg.add(var.set_door_sensor(await cg.get_variable(config[CONF_DOOR_SENSOR_ID])))
    if CONF_CONTACT_ENDPOINT in config:
        cg.add_define("USE_MATTER_LOCK_CONTACT")
        cg.add(var.set_contact_endpoint(config[CONF_CONTACT_ENDPOINT]))
    if CONF_LOW_BATTERY_ID in config:
        cg.add_define("USE_MATTER_LOCK_LOW_BATTERY")
        cg.add(var.set_low_battery(await cg.get_variable(config[CONF_LOW_BATTERY_ID])))
    if CONF_CONTACT_BATTERY_ID in config:
        cg.add_define("USE_MATTER_LOCK_CONTACT_BATTERY")
        cg.add(var.set_contact_battery(await cg.get_variable(config[CONF_CONTACT_BATTERY_ID])))
    if CONF_DOORBELL_ID in config:
        cg.add_define("USE_MATTER_LOCK_DOORBELL")
        cg.add(var.set_doorbell(await cg.get_variable(config[CONF_DOORBELL_ID]), config[CONF_DOORBELL_ENDPOINT]))
    if CONF_AUTO_RELOCK_CONDITION in config:
        condition = await cg.process_lambda(config[CONF_AUTO_RELOCK_CONDITION], [], return_type=cg.bool_)
        cg.add(var.set_auto_relock_condition(condition))
