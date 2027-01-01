import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG
import esphome.final_validate as fv

from . import CONF_CONTACT_SENSOR, CONF_DOORBELL_ID, MatterLock, matter_lock_ns

# What Matter controllers may see and do, switchable at runtime.

DEPENDENCIES = ["matter_lock"]

CONF_MATTER_LOCK_ID = "matter_lock_id"
CONF_DOOR_SENSOR = "door_sensor"
CONF_DOORBELL = "doorbell"
CONF_PULL_LATCH = "pull_latch"

DoorSensorSwitch = matter_lock_ns.class_("DoorSensorSwitch", switch.Switch, cg.Component)
DoorbellSwitch = matter_lock_ns.class_("DoorbellSwitch", switch.Switch, cg.Component)
PullLatchSwitch = matter_lock_ns.class_("PullLatchSwitch", switch.Switch, cg.Component)


def setting_schema(class_, icon):
    return switch.switch_schema(
        class_, icon=icon, entity_category=ENTITY_CATEGORY_CONFIG, default_restore_mode="RESTORE_DEFAULT_OFF"
    ).extend(cv.COMPONENT_SCHEMA)


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_MATTER_LOCK_ID): cv.use_id(MatterLock),
        # ON: the contact sensor is part of the Matter device
        cv.Optional(CONF_DOOR_SENSOR): setting_schema(DoorSensorSwitch, "mdi:door"),
        # ON: the doorbell button is part of the Matter device
        cv.Optional(CONF_DOORBELL): setting_schema(DoorbellSwitch, "mdi:doorbell"),
        # ON: UnlockDoor opens the door (lock.open) instead of only unlocking it
        cv.Optional(CONF_PULL_LATCH): setting_schema(PullLatchSwitch, "mdi:door-open"),
    }
)


def _final_validate(config):
    parent = fv.get_declaring_config(config[CONF_MATTER_LOCK_ID])
    for key, option in ((CONF_DOOR_SENSOR, CONF_CONTACT_SENSOR), (CONF_DOORBELL, CONF_DOORBELL_ID)):
        if key in config and not parent.get(option):
            raise cv.Invalid(f"{key} needs {option} in matter_lock", path=[key])
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    cg.add_define("USE_MATTER_LOCK_SWITCH")
    for key in (CONF_DOOR_SENSOR, CONF_DOORBELL, CONF_PULL_LATCH):
        if key in config:
            var = await switch.new_switch(config[key])
            await cg.register_component(var, config[key])
            await cg.register_parented(var, config[CONF_MATTER_LOCK_ID])
