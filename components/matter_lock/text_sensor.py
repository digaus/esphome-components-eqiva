# Based on esphome-matter (https://github.com/DavidvtWout/esphome-matter), Apache License 2.0, see LICENSE-APACHE-2.0.
# Changed: belongs to the node of matter_lock, without the sensors for the fabrics (apps).

import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from . import CONF_MATTER_NODE_ID, MatterNode

# What is needed to add the lock in an app. Always the same, also after a factory reset.

DEPENDENCIES = ["matter_lock"]

CONF_PAIRING_CODE = "pairing_code"
CONF_QR_CODE = "qr_code"

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(CONF_MATTER_NODE_ID): cv.use_id(MatterNode),
            cv.Optional(CONF_PAIRING_CODE): text_sensor.text_sensor_schema(
                icon="mdi:numeric", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
            ),
            # Content of the Matter QR code; the web UI draws it
            cv.Optional(CONF_QR_CODE): text_sensor.text_sensor_schema(
                icon="mdi:qrcode", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
            ),
        }
    ),
    cv.has_at_least_one_key(CONF_PAIRING_CODE, CONF_QR_CODE),
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_MATTER_NODE_ID])
    for key in (CONF_PAIRING_CODE, CONF_QR_CODE):
        if key in config:
            sens = await text_sensor.new_text_sensor(config[key])
            cg.add(getattr(parent, f"set_{key}_sensor")(sens))
