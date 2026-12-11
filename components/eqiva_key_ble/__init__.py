import re

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome import automation
from esphome.components import esp32_ble, esp32_ble_tracker, esp32_ble_client
from esphome.const import (
    CONF_FROM,
    CONF_ID,
    CONF_MAC_ADDRESS,
    CONF_MODE,
    CONF_NAME,
)

CONF_EQIVA_KEY_BLE_ID = "eqiva_key_ble_id"

CONF_USER_ID = "user_id"
CONF_USER_KEY = "user_key"
CONF_CARD_KEY = "card_key"
CONF_TURN_LEFT = "turn_left"
CONF_KEY_HORIZONTAL = "key_horizontal"
CONF_LOCK_TURNS = "lock_turns"
CONF_COMMAND_TIMEOUT = "command_timeout"
CONF_POWER_MODE = "power_mode"
CONF_BALANCED_INTERVAL = "balanced_interval"
CONF_IDLE_TIMEOUT = "idle_timeout"
CONF_ECO_STATUS_INTERVAL = "eco_status_interval"

POWER_MODES = {"fast": 0, "balanced": 1, "eco": 2}

CONF_RIGHTS = "rights"
CONF_UNTIL = "until"
ADMIN_DEFINE = "USE_EQIVA_KEY_BLE_ADMIN"
USER_RIGHTS = ["blocked", "timed", "permanent", "admin"]
RELOCK_MODES = ["normal", "always", "program"]


def validate_quarter_hour(value):
    value = cv.string_strict(value)
    match = re.fullmatch(r"([01]\d|2[0-3]):([0-5]\d)", value)
    if match is None or int(match.group(2)) % 15 != 0:
        raise cv.Invalid("Time must be HH:MM in 15-minute steps (00:00-23:45), e.g. 22:00")
    return value


def validate_user_name(value):
    value = cv.string_strict(value)
    if len(value.encode("utf-8")) > 20:
        raise cv.Invalid("User names are limited to 20 bytes (UTF-8)")
    return value


def validate_eco_status_interval(value):
    value = cv.positive_time_period_milliseconds(value)
    if 0 < value.total_milliseconds < 60000:
        raise cv.Invalid("eco_status_interval must be 0s (off) or at least 60s")
    return value


AUTO_LOAD = ["esp32_ble_client", "text_sensor"]
DEPENDENCIES = ["esp32_ble_tracker"]
CODEOWNERS = ["@digaus"]

eqiva_key_ble_ns = cg.esphome_ns.namespace("eqiva_key_ble")
EqivaKeyBle = eqiva_key_ble_ns.class_("EqivaKeyBle", esp32_ble_client.BLEClientBase)

EqivaLock = eqiva_key_ble_ns.class_("EqivaLock", automation.Action)
EqivaUnlock = eqiva_key_ble_ns.class_("EqivaUnlock", automation.Action)
EqivaOpen = eqiva_key_ble_ns.class_("EqivaOpen", automation.Action)
EqivaStatus = eqiva_key_ble_ns.class_("EqivaStatus", automation.Action)
EqivaPair = eqiva_key_ble_ns.class_("EqivaPair", automation.Action)
EqivaConnect = eqiva_key_ble_ns.class_("EqivaConnect", automation.Action)
EqivaDisconnect = eqiva_key_ble_ns.class_("EqivaDisconnect", automation.Action)
EqivaSettings = eqiva_key_ble_ns.class_("EqivaSettings", automation.Action)
EqivaRequestUserList = eqiva_key_ble_ns.class_("EqivaRequestUserList", automation.Action)
EqivaSetUserName = eqiva_key_ble_ns.class_("EqivaSetUserName", automation.Action)
EqivaSetUserRights = eqiva_key_ble_ns.class_("EqivaSetUserRights", automation.Action)
EqivaRemoveUser = eqiva_key_ble_ns.class_("EqivaRemoveUser", automation.Action)
EqivaSetAutoRelockMode = eqiva_key_ble_ns.class_("EqivaSetAutoRelockMode", automation.Action)
EqivaRequestAutoRelockProgram = eqiva_key_ble_ns.class_("EqivaRequestAutoRelockProgram", automation.Action)
EqivaSetAutoRelockProgram = eqiva_key_ble_ns.class_("EqivaSetAutoRelockProgram", automation.Action)

CONFIG_SCHEMA = cv.ensure_list(
    cv.All(
        cv.Schema(
            {
                cv.GenerateID(): cv.declare_id(EqivaKeyBle),
                cv.Optional(CONF_MAC_ADDRESS): cv.templatable(cv.mac_address),
                cv.Optional(CONF_USER_ID, default=255): cv.one_of(0, 1, 2, 3, 4, 5, 6, 7, 255),
                cv.Optional(CONF_USER_KEY, default=""): cv.sensitive(cv.string),
                cv.Optional(CONF_COMMAND_TIMEOUT, default="20s"): cv.positive_time_period_milliseconds,
                cv.Optional(CONF_POWER_MODE, default="fast"): cv.enum(POWER_MODES, lower=True),
                cv.Optional(CONF_BALANCED_INTERVAL, default="100ms"): cv.All(
                    cv.positive_time_period_milliseconds,
                    cv.Range(min=cv.TimePeriod(milliseconds=10), max=cv.TimePeriod(milliseconds=500)),
                ),
                cv.Optional(CONF_IDLE_TIMEOUT, default="10s"): cv.All(
                    cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(seconds=5))
                ),
                cv.Optional(CONF_ECO_STATUS_INTERVAL, default="1h"): validate_eco_status_interval,
            }
        )
        .extend(cv.COMPONENT_SCHEMA)
        .extend(esp32_ble_tracker.ESP_BLE_DEVICE_SCHEMA),
        # Every lock holds one BLE connection; ESPHome validates the sum against max_connections.
        esp32_ble.consume_connection_slots(1, "eqiva_key_ble"),
    )
)


async def to_code(configs):
    for config in configs:
        var = cg.new_Pvariable(config[CONF_ID])
        await cg.register_component(var, config)
        await esp32_ble_tracker.register_client(var, config)
        if mac_address := config.get(CONF_MAC_ADDRESS):
            cg.add(var.set_address(mac_address.as_hex))
        cg.add(var.set_user_id(config[CONF_USER_ID]))
        cg.add(var.set_user_key(config[CONF_USER_KEY]))
        cg.add(var.set_command_timeout(config[CONF_COMMAND_TIMEOUT]))
        cg.add(var.set_auto_connect(True))
        # After set_auto_connect: set_power_mode(eco) turns auto_connect off again.
        cg.add(var.set_balanced_interval(config[CONF_BALANCED_INTERVAL]))
        cg.add(var.set_idle_timeout(config[CONF_IDLE_TIMEOUT]))
        cg.add(var.set_eco_status_interval(config[CONF_ECO_STATUS_INTERVAL]))
        cg.add(var.set_power_mode(config[CONF_POWER_MODE]))


@automation.register_action(
    "eqiva_key_ble.settings",
    EqivaSettings,
    cv.Schema(
        {
            cv.GenerateID(): cv.use_id(EqivaKeyBle),
            cv.Required(CONF_TURN_LEFT): cv.templatable(cv.boolean),
            cv.Required(CONF_KEY_HORIZONTAL): cv.templatable(cv.boolean),
            cv.Required(CONF_LOCK_TURNS): cv.templatable(cv.int_range(min=1, max=4)),
        }
    ),
    synchronous=False,
)
async def eqiva_key_ble_settings_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    template_ = await cg.templatable(config[CONF_TURN_LEFT], args, bool)
    cg.add(var.set_turn_left(template_))
    template_ = await cg.templatable(config[CONF_KEY_HORIZONTAL], args, bool)
    cg.add(var.set_key_horizontal(template_))
    template_ = await cg.templatable(config[CONF_LOCK_TURNS], args, cg.int_)
    cg.add(var.set_lock_turns(template_))
    return var

@automation.register_action(
    "eqiva_key_ble.connect",
    EqivaConnect,
    cv.Schema(
        {
            cv.GenerateID(): cv.use_id(EqivaKeyBle),
            cv.Required(CONF_MAC_ADDRESS): cv.templatable(cv.string),
            cv.Required(CONF_USER_ID): cv.templatable(cv.one_of(0, 1, 2, 3, 4, 5, 6, 7, int=True)),
            cv.Required(CONF_USER_KEY): cv.sensitive(cv.templatable(cv.string)),
        }
    ),
    synchronous=False,
)
async def eqiva_key_ble_connect_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    template_ = await cg.templatable(config[CONF_MAC_ADDRESS], args, cg.std_string)
    cg.add(var.set_mac_address(template_))
    template_ = await cg.templatable(config[CONF_USER_ID], args, cg.int_)
    cg.add(var.set_user_id(template_))
    template_ = await cg.templatable(config[CONF_USER_KEY], args, cg.std_string)
    cg.add(var.set_user_key(template_))
    return var

@automation.register_action(
    "eqiva_key_ble.disconnect",
    EqivaDisconnect,
    cv.Schema(
        {
            cv.GenerateID(): cv.use_id(EqivaKeyBle),
        }
    ),
    synchronous=False,
)
async def eqiva_key_ble_disconnect_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    return var

@automation.register_action(
    "eqiva_key_ble.pair",
    EqivaPair,
    cv.Schema(
        {
            cv.GenerateID(): cv.use_id(EqivaKeyBle),
            cv.Required(CONF_CARD_KEY): cv.sensitive(cv.templatable(cv.string)),
            cv.Required(CONF_MAC_ADDRESS): cv.templatable(cv.string),
        }
    ),
    synchronous=False,
)
async def eqiva_key_ble_pair_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    template_ = await cg.templatable(config[CONF_CARD_KEY], args, cg.std_string)
    cg.add(var.set_card_key(template_))
    template_ = await cg.templatable(config[CONF_MAC_ADDRESS], args, cg.std_string)
    cg.add(var.set_mac_address(template_))
    return var

@automation.register_action(
    "eqiva_key_ble.lock",
    EqivaLock,
    cv.Schema(
        {
            cv.GenerateID(): cv.use_id(EqivaKeyBle),
        }
    ),
    synchronous=False,
)
async def eqiva_key_ble_lock_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    return var


@automation.register_action(
    "eqiva_key_ble.unlock",
    EqivaUnlock,
    cv.Schema(
        {
            cv.GenerateID(): cv.use_id(EqivaKeyBle),
        }
    ),
    synchronous=False,
)
async def eqiva_key_ble_unlock_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    return var

@automation.register_action(
    "eqiva_key_ble.open",
    EqivaOpen,
    cv.Schema(
        {
            cv.GenerateID(): cv.use_id(EqivaKeyBle),
        }
    ),
    synchronous=False,
)
async def eqiva_key_ble_open_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    return var

@automation.register_action(
    "eqiva_key_ble.status",
    EqivaStatus,
    cv.Schema(
        {
            cv.GenerateID(): cv.use_id(EqivaKeyBle),
        }
    ),
    synchronous=False,
)
async def eqiva_key_ble_status_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    return var


ADMIN_ID_SCHEMA = cv.Schema({cv.GenerateID(): cv.use_id(EqivaKeyBle)})
USER_ID_VALUE = cv.templatable(cv.int_range(min=0, max=7))


async def _admin_action(config, action_id, template_arg):
    # Administration code is compiled only when the YAML uses it.
    cg.add_define(ADMIN_DEFINE)
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    return var


@automation.register_action("eqiva_key_ble.request_user_list", EqivaRequestUserList, ADMIN_ID_SCHEMA, synchronous=False)
async def eqiva_key_ble_request_user_list_to_code(config, action_id, template_arg, args):
    return await _admin_action(config, action_id, template_arg)


@automation.register_action(
    "eqiva_key_ble.set_user_name",
    EqivaSetUserName,
    ADMIN_ID_SCHEMA.extend(
        {
            cv.Required(CONF_USER_ID): USER_ID_VALUE,
            cv.Required(CONF_NAME): cv.templatable(validate_user_name),
        }
    ),
    synchronous=False,
)
async def eqiva_key_ble_set_user_name_to_code(config, action_id, template_arg, args):
    var = await _admin_action(config, action_id, template_arg)
    cg.add(var.set_user_id(await cg.templatable(config[CONF_USER_ID], args, cg.int_)))
    cg.add(var.set_name(await cg.templatable(config[CONF_NAME], args, cg.std_string)))
    return var


@automation.register_action(
    "eqiva_key_ble.set_user_rights",
    EqivaSetUserRights,
    ADMIN_ID_SCHEMA.extend(
        {
            cv.Required(CONF_USER_ID): USER_ID_VALUE,
            cv.Required(CONF_RIGHTS): cv.templatable(cv.one_of(*USER_RIGHTS, lower=True)),
        }
    ),
    synchronous=False,
)
async def eqiva_key_ble_set_user_rights_to_code(config, action_id, template_arg, args):
    var = await _admin_action(config, action_id, template_arg)
    cg.add(var.set_user_id(await cg.templatable(config[CONF_USER_ID], args, cg.int_)))
    cg.add(var.set_rights(await cg.templatable(config[CONF_RIGHTS], args, cg.std_string)))
    return var


@automation.register_action(
    "eqiva_key_ble.remove_user",
    EqivaRemoveUser,
    ADMIN_ID_SCHEMA.extend({cv.Required(CONF_USER_ID): USER_ID_VALUE}),
    synchronous=False,
)
async def eqiva_key_ble_remove_user_to_code(config, action_id, template_arg, args):
    var = await _admin_action(config, action_id, template_arg)
    cg.add(var.set_user_id(await cg.templatable(config[CONF_USER_ID], args, cg.int_)))
    return var


@automation.register_action(
    "eqiva_key_ble.set_auto_relock_mode",
    EqivaSetAutoRelockMode,
    ADMIN_ID_SCHEMA.extend({cv.Required(CONF_MODE): cv.templatable(cv.one_of(*RELOCK_MODES, lower=True))}),
    synchronous=False,
)
async def eqiva_key_ble_set_auto_relock_mode_to_code(config, action_id, template_arg, args):
    var = await _admin_action(config, action_id, template_arg)
    cg.add(var.set_mode(await cg.templatable(config[CONF_MODE], args, cg.std_string)))
    return var


@automation.register_action(
    "eqiva_key_ble.request_auto_relock_program", EqivaRequestAutoRelockProgram, ADMIN_ID_SCHEMA, synchronous=False
)
async def eqiva_key_ble_request_auto_relock_program_to_code(config, action_id, template_arg, args):
    return await _admin_action(config, action_id, template_arg)


@automation.register_action(
    "eqiva_key_ble.set_auto_relock_program",
    EqivaSetAutoRelockProgram,
    ADMIN_ID_SCHEMA.extend(
        {
            cv.Required(CONF_FROM): cv.templatable(validate_quarter_hour),
            cv.Required(CONF_UNTIL): cv.templatable(validate_quarter_hour),
        }
    ),
    synchronous=False,
)
async def eqiva_key_ble_set_auto_relock_program_to_code(config, action_id, template_arg, args):
    var = await _admin_action(config, action_id, template_arg)
    cg.add(var.set_from(await cg.templatable(config[CONF_FROM], args, cg.std_string)))
    cg.add(var.set_until(await cg.templatable(config[CONF_UNTIL], args, cg.std_string)))
    return var
