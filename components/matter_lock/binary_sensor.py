# Based on esphome-matter (https://github.com/DavidvtWout/esphome-matter), Apache License 2.0, see LICENSE-APACHE-2.0.
# Changed: belongs to the node of matter_lock.

import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from . import CONF_MATTER_NODE_ID, MatterNode

DEPENDENCIES = ["matter_lock"]

CONF_COMMISSIONING_WINDOW = "commissioning_window"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_MATTER_NODE_ID): cv.use_id(MatterNode),
        # ON: an app can add the lock
        cv.Required(CONF_COMMISSIONING_WINDOW): binary_sensor.binary_sensor_schema(
            icon="mdi:access-point", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
        ),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_MATTER_NODE_ID])
    sens = await binary_sensor.new_binary_sensor(config[CONF_COMMISSIONING_WINDOW])
    cg.add(parent.set_commissioning_window_sensor(sens))
