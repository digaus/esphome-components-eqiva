import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC
from esphome.core import CORE

from . import CONF_SETUP_CODE, HomeKitLock

# What is needed to add the lock in Apple Home: "PAIRED" once it is paired.

DEPENDENCIES = ["homekit_lock"]

CONF_HOMEKIT_LOCK_ID = "homekit_lock_id"
CONF_SETUP_URI = "setup_uri"

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(CONF_HOMEKIT_LOCK_ID): cv.use_id(HomeKitLock),
            cv.Optional(CONF_SETUP_CODE): text_sensor.text_sensor_schema(
                icon="mdi:numeric", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
            ),
            # Content of the HomeKit QR code; the web UI draws it
            cv.Optional(CONF_SETUP_URI): text_sensor.text_sensor_schema(
                icon="mdi:qrcode", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
            ),
        }
    ),
    cv.has_at_least_one_key(CONF_SETUP_CODE, CONF_SETUP_URI),
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_HOMEKIT_LOCK_ID])
    cg.add_define("USE_HOMEKIT_LOCK_SETUP_SENSOR")
    # A code of the YAML is only in the firmware if it is to be shown
    if (code := CORE.config["homekit_lock"].get(CONF_SETUP_CODE)) is not None:
        cg.add(parent.set_setup_code(int(code.replace("-", ""))))
    for key in (CONF_SETUP_CODE, CONF_SETUP_URI):
        if key in config:
            sens = await text_sensor.new_text_sensor(config[key])
            cg.add(getattr(parent, f"set_{key}_sensor")(sens))
