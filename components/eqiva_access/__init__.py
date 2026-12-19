import re

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome import automation
from esphome.components import text_sensor
from esphome.components.eqiva_key_ble import validate_user_program
from esphome.const import CONF_EVENT, CONF_ID, CONF_KEY
from esphome.core import Lambda

# Access entries: the ESP decides per opener (fingerprint, Home Assistant user, ...) whether it may
# open the lock - permanent, timed with an own week program, or blocked. Stored in preferences.

DEPENDENCIES = ["eqiva_key_ble"]
AUTO_LOAD = ["text_sensor"]

CONF_MAX_ENTRIES = "max_entries"
CONF_ENTRIES = "entries"
CONF_PROGRAM = "program"
CONF_RIGHTS = "rights"
CONF_PREFIX = "prefix"
CONF_UNKNOWN = "unknown"

RIGHTS = ["permanent", "timed", "blocked"]
KEY_RE = re.compile(r"[A-Za-z0-9_.:@-]{1,31}")

eqiva_access_ns = cg.esphome_ns.namespace("eqiva_access")
EqivaAccess = eqiva_access_ns.class_("EqivaAccess", cg.Component)
EqivaAccessSetAction = eqiva_access_ns.class_("EqivaAccessSetAction", automation.Action)
EqivaAccessRemoveAction = eqiva_access_ns.class_("EqivaAccessRemoveAction", automation.Action)
EqivaAccessRemovePrefixAction = eqiva_access_ns.class_("EqivaAccessRemovePrefixAction", automation.Action)
EqivaAccessRequestAction = eqiva_access_ns.class_("EqivaAccessRequestAction", automation.Action)
EqivaAllowedCondition = eqiva_access_ns.class_("EqivaAllowedCondition", automation.Condition)


def validate_key(value):
    value = cv.string_strict(value)
    if KEY_RE.fullmatch(value) is None:
        raise cv.Invalid("Access keys are 1-31 characters of A-Z a-z 0-9 _ . : @ - (e.g. finger:3, ha:dirk)")
    return value


def validate_prefix(value):
    value = cv.string_strict(value)
    if not value:
        raise cv.Invalid("An empty prefix would remove every entry; use e.g. 'finger:'")
    return value


def _validate_set_program(config):
    """The C++ ignores the program for permanent/blocked: validate a static one only when it can be used."""
    rights, program = config[CONF_RIGHTS], config[CONF_PROGRAM]
    if isinstance(program, Lambda) or (not isinstance(rights, Lambda) and rights != "timed"):
        return config
    try:
        validate_user_program(program)
    except cv.Invalid as err:
        raise cv.Invalid(err.msg, path=[CONF_PROGRAM]) from err
    return config


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(EqivaAccess),
        cv.Optional(CONF_MAX_ENTRIES, default=20): cv.int_range(min=1, max=50),
        cv.Optional(CONF_ENTRIES): text_sensor.text_sensor_schema(),
        cv.Optional(CONF_PROGRAM): text_sensor.text_sensor_schema(),
        cv.Optional(CONF_EVENT): text_sensor.text_sensor_schema(),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    cg.add_define("USE_EQIVA_ACCESS")
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_max_entries(config[CONF_MAX_ENTRIES]))
    for conf_key, setter in (
        (CONF_ENTRIES, var.set_entries_sensor),
        (CONF_PROGRAM, var.set_program_sensor),
        (CONF_EVENT, var.set_event_sensor),
    ):
        if conf_key in config:
            sens = await text_sensor.new_text_sensor(config[conf_key])
            cg.add(setter(sens))


ACCESS_ID_SCHEMA = cv.Schema({cv.GenerateID(): cv.use_id(EqivaAccess)})


async def _parented(config, action_id, template_arg):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    return var


@automation.register_action(
    "eqiva_access.set",
    EqivaAccessSetAction,
    cv.All(
        ACCESS_ID_SCHEMA.extend(
            {
                cv.Required(CONF_KEY): cv.templatable(validate_key),
                cv.Required(CONF_RIGHTS): cv.templatable(cv.one_of(*RIGHTS, lower=True)),
                cv.Optional(CONF_PROGRAM, default="none"): cv.templatable(cv.string_strict),
            }
        ),
        _validate_set_program,
    ),
    synchronous=False,
)
async def eqiva_access_set_to_code(config, action_id, template_arg, args):
    var = await _parented(config, action_id, template_arg)
    cg.add(var.set_key(await cg.templatable(config[CONF_KEY], args, cg.std_string)))
    cg.add(var.set_rights(await cg.templatable(config[CONF_RIGHTS], args, cg.std_string)))
    cg.add(var.set_program(await cg.templatable(config[CONF_PROGRAM], args, cg.std_string)))
    return var


@automation.register_action(
    "eqiva_access.remove",
    EqivaAccessRemoveAction,
    ACCESS_ID_SCHEMA.extend({cv.Required(CONF_KEY): cv.templatable(validate_key)}),
    synchronous=False,
)
async def eqiva_access_remove_to_code(config, action_id, template_arg, args):
    var = await _parented(config, action_id, template_arg)
    cg.add(var.set_key(await cg.templatable(config[CONF_KEY], args, cg.std_string)))
    return var


@automation.register_action(
    "eqiva_access.remove_prefix",
    EqivaAccessRemovePrefixAction,
    ACCESS_ID_SCHEMA.extend({cv.Required(CONF_PREFIX): cv.templatable(validate_prefix)}),
    synchronous=False,
)
async def eqiva_access_remove_prefix_to_code(config, action_id, template_arg, args):
    var = await _parented(config, action_id, template_arg)
    cg.add(var.set_prefix(await cg.templatable(config[CONF_PREFIX], args, cg.std_string)))
    return var


@automation.register_action(
    "eqiva_access.request",
    EqivaAccessRequestAction,
    ACCESS_ID_SCHEMA.extend({cv.Required(CONF_KEY): cv.templatable(validate_key)}),
    synchronous=False,
)
async def eqiva_access_request_to_code(config, action_id, template_arg, args):
    var = await _parented(config, action_id, template_arg)
    cg.add(var.set_key(await cg.templatable(config[CONF_KEY], args, cg.std_string)))
    return var


@automation.register_condition(
    "eqiva_access.allowed",
    EqivaAllowedCondition,
    ACCESS_ID_SCHEMA.extend(
        {
            cv.Required(CONF_KEY): cv.templatable(validate_key),
            cv.Optional(CONF_UNKNOWN, default="deny"): cv.one_of("allow", "deny", lower=True),
        }
    ),
)
async def eqiva_access_allowed_to_code(config, condition_id, template_arg, args):
    var = cg.new_Pvariable(condition_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    cg.add(var.set_key(await cg.templatable(config[CONF_KEY], args, cg.std_string)))
    cg.add(var.set_unknown_allowed(config[CONF_UNKNOWN] == "allow"))
    return var
