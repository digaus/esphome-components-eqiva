import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import text_sensor
from esphome.const import (
    ENTITY_CATEGORY_NONE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    ICON_BATTERY,
    ICON_SIGNAL_DISTANCE_VARIANT,
)
from . import ADMIN_DEFINE, CONF_EQIVA_KEY_BLE_ID, EqivaKeyBle

DEPENDENCIES = ["eqiva_key_ble"]

CONF_LOCK_BLE_STATE = "lock_ble_state"
CONF_LOW_BATTERY = "low_battery"
CONF_LOCK_STATUS = "lock_status"
CONF_USER_KEY = "user_key"
CONF_USER_ID = "user_id"
CONF_MAC_ADDRESS = "mac_address"
CONF_USER_RIGHTS = "user_rights"
CONF_AUTO_RELOCK_MODE = "auto_relock_mode"
CONF_USER_LIST = "user_list"
CONF_AUTO_RELOCK_PROGRAM = "auto_relock_program"
CONF_MOUNT_OPTIONS = "mount_options"
CONF_USER_PROGRAM = "user_program"
CONF_LOCK_LOG = "lock_log"
CONF_LAST_LOG_ENTRY = "last_log_entry"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_EQIVA_KEY_BLE_ID): cv.use_id(EqivaKeyBle),
        cv.Optional(CONF_LOCK_BLE_STATE): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_LOW_BATTERY): text_sensor.text_sensor_schema(
            icon=ICON_BATTERY,
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_LOCK_STATUS): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_USER_KEY): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_USER_ID): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_MAC_ADDRESS): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_USER_RIGHTS): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_AUTO_RELOCK_MODE): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_USER_LIST): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_AUTO_RELOCK_PROGRAM): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_MOUNT_OPTIONS): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_USER_PROGRAM): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_LOCK_LOG): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
        cv.Optional(CONF_LAST_LOG_ENTRY): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_NONE,
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_EQIVA_KEY_BLE_ID])

    # These sensors need the administration code.
    if any(k in config for k in (
        CONF_USER_LIST,
        CONF_AUTO_RELOCK_PROGRAM,
        CONF_MOUNT_OPTIONS,
        CONF_USER_PROGRAM,
        CONF_LOCK_LOG,
        CONF_LAST_LOG_ENTRY,
    )):
        cg.add_define(ADMIN_DEFINE)

    for key in [
        CONF_LOCK_BLE_STATE,
        CONF_LOW_BATTERY,
        CONF_LOCK_STATUS,
        CONF_USER_KEY,
        CONF_USER_ID,
        CONF_MAC_ADDRESS,
        CONF_USER_RIGHTS,
        CONF_AUTO_RELOCK_MODE,
        CONF_USER_LIST,
        CONF_AUTO_RELOCK_PROGRAM,
        CONF_MOUNT_OPTIONS,
        CONF_USER_PROGRAM,
        CONF_LOCK_LOG,
        CONF_LAST_LOG_ENTRY,
    ]:
        if key not in config:
            continue
        conf = config[key]
        sens = await text_sensor.new_text_sensor(conf)
        cg.add(getattr(hub, f"set_{key}_sensor")(sens))
