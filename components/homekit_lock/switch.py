import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG
import esphome.final_validate as fv

from . import (
    CONF_DOOR_SENSOR,
    CONF_DOORBELL,
    CONF_HOMEKIT_LOCK_ID,
    CONF_OPEN_ON_UNLOCK,
    HomeKitLock,
    homekit_lock_ns,
)

# Settings that can be changed at runtime.

DEPENDENCIES = ["homekit_lock"]

CONF_ENABLED = "enabled"
CONF_PULL_LATCH = "pull_latch"

EnabledSwitch = homekit_lock_ns.class_("EnabledSwitch", switch.Switch, cg.Component)
DoorSensorSwitch = homekit_lock_ns.class_("DoorSensorSwitch", switch.Switch, cg.Component)
DoorbellSwitch = homekit_lock_ns.class_("DoorbellSwitch", switch.Switch, cg.Component)
PullLatchSwitch = homekit_lock_ns.class_("PullLatchSwitch", switch.Switch, cg.Component)


def setting_schema(class_, icon, restore_mode="RESTORE_DEFAULT_OFF"):
    return switch.switch_schema(
        class_,
        block_inverted=True,
        default_restore_mode=restore_mode,
        entity_category=ENTITY_CATEGORY_CONFIG,
        icon=icon,
    )


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(CONF_HOMEKIT_LOCK_ID): cv.use_id(HomeKitLock),
            # OFF: the lock is not in Apple Home at all. The pairings stay.
            cv.Optional(CONF_ENABLED): setting_schema(EnabledSwitch, "mdi:apple", "RESTORE_DEFAULT_ON"),
            # ON: the door_sensor of homekit_lock is a contact sensor in Apple Home
            cv.Optional(CONF_DOOR_SENSOR): setting_schema(DoorSensorSwitch, "mdi:door"),
            # ON: the doorbell of homekit_lock rings in Apple Home
            cv.Optional(CONF_DOORBELL): setting_schema(DoorbellSwitch, "mdi:doorbell"),
            # ON: "unlock" in Apple Home also pulls the latch
            cv.Optional(CONF_PULL_LATCH): setting_schema(PullLatchSwitch, "mdi:door-open"),
        }
    ),
    cv.has_at_least_one_key(CONF_ENABLED, CONF_DOOR_SENSOR, CONF_DOORBELL, CONF_PULL_LATCH),
)


def _final_validate(config):
    parent = fv.full_config.get()["homekit_lock"]
    for key in (CONF_DOOR_SENSOR, CONF_DOORBELL):
        if key in config and key not in parent:
            raise cv.Invalid(f"This switch needs the option {key} of homekit_lock", path=[key])
    if CONF_PULL_LATCH in config and parent[CONF_OPEN_ON_UNLOCK]:
        raise cv.Invalid("This switch replaces the option open_on_unlock of homekit_lock", path=[CONF_PULL_LATCH])
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    for key in (CONF_ENABLED, CONF_DOOR_SENSOR, CONF_DOORBELL, CONF_PULL_LATCH):
        if key in config:
            var = await switch.new_switch(config[key])
            await cg.register_component(var, config[key])
            await cg.register_parented(var, config[CONF_HOMEKIT_LOCK_ID])
