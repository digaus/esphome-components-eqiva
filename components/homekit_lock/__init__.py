import hashlib
import json
import re

from esphome import automation
import esphome.codegen as cg
from esphome.components import binary_sensor, lock, sensor, socket, switch, text_sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_MODEL,
    CONF_NAME,
    CONF_PORT,
    PLATFORM_ESP32,
    PLATFORM_HOST,
    __version__,
)
from esphome.core import CORE

# A lock entity directly in Apple Home: a small HomeKit accessory (HAP over IP) for exactly one lock.
# It runs in the ESPHome main loop and reuses the libsodium of ESPHome's API encryption.

DEPENDENCIES = ["network", "lock"]
AUTO_LOAD = ["json", "noise", "socket"]  # noise: links libsodium

CONF_LOCK_ID = "lock_id"
CONF_SETUP_CODE = "setup_code"
CONF_LOW_BATTERY = "low_battery"
CONF_DOORBELL = "doorbell"
CONF_DOOR_SENSOR = "door_sensor"
CONF_DOOR_SENSOR_BATTERY = "door_sensor_battery"
CONF_OUTLET = "outlet"
CONF_OUTLET_NAME = "outlet_name"
CONF_OUTLET_TYPE = "outlet_type"
CONF_MANUFACTURER = "manufacturer"
CONF_MAX_CONNECTIONS = "max_connections"
CONF_COMMAND_TIMEOUT = "command_timeout"
CONF_OPEN_ON_UNLOCK = "open_on_unlock"
CONF_SRP_PARAMETERS_ID = "srp_parameters_id"
CONF_HOMEKIT_LOCK_ID = "homekit_lock_id"  # in the platforms

homekit_lock_ns = cg.esphome_ns.namespace("homekit_lock")
OutletMeter = homekit_lock_ns.enum("OutletMeter")
OutletType = homekit_lock_ns.enum("OutletType")
HomeKitLock = homekit_lock_ns.class_("HomeKitLock", cg.Component)
RestartAction = homekit_lock_ns.class_("RestartAction", automation.Action)
ResetPairingsAction = homekit_lock_ns.class_("ResetPairingsAction", automation.Action)

OUTLET_TYPES = {
    "outlet": OutletType.OUTLET_OUTLET,
    "light": OutletType.OUTLET_LIGHT,
    "fan": OutletType.OUTLET_FAN,
    "switch": OutletType.OUTLET_SWITCH,
}

# Measured values of the outlet
OUTLET_METERS = {
    "outlet_power": OutletMeter.METER_POWER,  # W
    "outlet_energy": OutletMeter.METER_ENERGY,  # Wh or kWh
    "outlet_voltage": OutletMeter.METER_VOLTAGE,  # V
    "outlet_current": OutletMeter.METER_CURRENT,  # A
}

# 3072 bit group of RFC 5054 with g = 5
SRP_G = 5
SRP_N = int(
    "FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74020BBEA63B139B22514A08798E3404DD"
    "EF9519B3CD3A431B302B0A6DF25F14374FE1356D6D51C245E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7ED"
    "EE386BFB5A899FA5AE9F24117C4B1FE649286651ECE45B3DC2007CB8A163BF0598DA48361C55D39A69163FA8FD24CF5F"
    "83655D23DCA3AD961C62F356208552BB9ED529077096966D670C354E4ABC9804F1746C08CA18217C32905E462E36CE3B"
    "E39E772C180E86039B2783A2EC07A28FB5C55DF06F4C52C9DE2BCBF6955817183995497CEA956AE515D2261898FA0510"
    "15728E5A8AAAC42DAD33170D04507A33A85521ABDF1CBA64ECFB850458DBEF0A8AEA71575D060C7DB3970F85A6E1E4C7"
    "ABF5AE8CDB0933D71E8C94E04A25619DCEE3D2261AD2EE6BF12FFA06D98A0864D87602733EC86A64521F2B18177B200C"
    "BBE117577A615D6C770988C0BAD946E208E24FA074E5AB3143DB5BFCE0FD108E4B82D120A93AD2CAFFFFFFFFFFFFFFFF",
    16,
)


def srp_parameters(setup_code, salt):
    """Verifier v = g^x and k*v mod N as 384 byte big endian; the setup code itself stays out of the firmware."""

    def sha512(data):
        return hashlib.sha512(data).digest()

    x = int.from_bytes(sha512(salt + sha512(b"Pair-Setup:" + setup_code.encode())), "big")
    k = int.from_bytes(sha512(SRP_N.to_bytes(384, "big") + SRP_G.to_bytes(384, "big")), "big")
    v = pow(SRP_G, x, SRP_N)
    return v.to_bytes(384, "big"), (k * v % SRP_N).to_bytes(384, "big")


def validate_setup_code(value):
    value = cv.string_strict(value)
    if re.fullmatch(r"\d{3}-\d{2}-\d{3}", value) is None:
        raise cv.Invalid('The setup code must have the format "XXX-XX-XXX" (digits, in quotes)')
    digits = value.replace("-", "")
    if len(set(digits)) == 1 or digits in ("12345678", "87654321"):
        raise cv.Invalid("Apple Home does not accept this trivial setup code")
    return value


def validate_name(value):
    value = cv.string_strict(value).strip()
    if not 1 <= len(value.encode()) <= 63:
        raise cv.Invalid("The name must have 1-63 bytes")
    return value


def _validate_door_sensor(config):
    if CONF_DOOR_SENSOR_BATTERY in config and CONF_DOOR_SENSOR not in config:
        raise cv.Invalid("This option needs the option door_sensor", path=[CONF_DOOR_SENSOR_BATTERY])
    return config


def _validate_outlet(config):
    for option in (CONF_OUTLET_NAME, CONF_OUTLET_TYPE, *OUTLET_METERS):
        if option in config and CONF_OUTLET not in config:
            raise cv.Invalid("This option needs the option outlet", path=[option])
    return config


def _consume_sockets(config):
    socket.consume_sockets(config[CONF_MAX_CONNECTIONS], "homekit_lock")(config)
    socket.consume_sockets(1, "homekit_lock", socket.SocketType.TCP_LISTEN)(config)
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(HomeKitLock),
            cv.Required(CONF_LOCK_ID): cv.use_id(lock.Lock),
            # Without a code the device generates one for every pairing (text sensors setup_code / setup_uri, log)
            cv.Optional(CONF_SETUP_CODE): cv.sensitive(validate_setup_code),
            cv.Optional(CONF_NAME): validate_name,
            cv.Optional(CONF_MANUFACTURER, default="eQ-3"): validate_name,
            cv.Optional(CONF_MODEL, default="eqiva"): validate_name,
            cv.Optional(CONF_LOW_BATTERY): cv.use_id(text_sensor.TextSensor),
            cv.Optional(CONF_DOORBELL): cv.use_id(binary_sensor.BinarySensor),
            cv.Optional(CONF_DOOR_SENSOR): cv.use_id(binary_sensor.BinarySensor),  # ON: open
            cv.Optional(CONF_DOOR_SENSOR_BATTERY): cv.use_id(sensor.Sensor),  # %
            cv.Optional(CONF_OUTLET): cv.use_id(switch.Switch),
            cv.Optional(CONF_OUTLET_NAME): validate_name,
            cv.Optional(CONF_OUTLET_TYPE): cv.enum(OUTLET_TYPES, lower=True),
            **{cv.Optional(option): cv.use_id(sensor.Sensor) for option in OUTLET_METERS},
            cv.Optional(CONF_OPEN_ON_UNLOCK, default=False): cv.boolean,
            cv.Optional(CONF_COMMAND_TIMEOUT, default="20s"): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_PORT, default=51827): cv.port,
            cv.Optional(CONF_MAX_CONNECTIONS, default=8): cv.int_range(min=2, max=16),
            cv.GenerateID(CONF_SRP_PARAMETERS_ID): cv.declare_id(cg.uint8),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on([PLATFORM_ESP32, PLATFORM_HOST]),
    _validate_door_sensor,
    _validate_outlet,
    _consume_sockets,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_lock(await cg.get_variable(config[CONF_LOCK_ID])))

    name = config.get(CONF_NAME) or CORE.friendly_name or CORE.name

    def js(value):
        return json.dumps(value, ensure_ascii=False)

    firmware = ".".join((re.findall(r"\d+", __version__) + ["0", "0"])[:3])
    cg.add(
        var.set_info(
            name, js(name), js(config[CONF_MANUFACTURER]), js(config[CONF_MODEL]), config[CONF_MODEL], firmware
        )
    )

    if CONF_SETUP_CODE in config:
        # Fixed per device, so that the same configuration gives the same firmware. The salt is sent to everybody
        # who starts a pairing, so it must not depend on the setup code.
        salt = hashlib.sha512(f"homekit_lock:{CORE.name}".encode()).digest()[:16]
        verifier, kv = srp_parameters(config[CONF_SETUP_CODE], salt)
        # Layout of struct SrpParameters
        cg.add(var.set_setup(cg.progmem_array(config[CONF_SRP_PARAMETERS_ID], list(salt + verifier + kv))))

    if CONF_LOW_BATTERY in config:
        cg.add_define("USE_HOMEKIT_LOCK_BATTERY")
        cg.add(var.set_low_battery(await cg.get_variable(config[CONF_LOW_BATTERY])))
    if CONF_DOORBELL in config:
        cg.add_define("USE_HOMEKIT_LOCK_DOORBELL")
        cg.add(var.set_doorbell(await cg.get_variable(config[CONF_DOORBELL])))
    if CONF_DOOR_SENSOR in config:
        cg.add_define("USE_HOMEKIT_LOCK_DOOR_SENSOR")
        cg.add(var.set_door_sensor(await cg.get_variable(config[CONF_DOOR_SENSOR])))
    if CONF_DOOR_SENSOR_BATTERY in config:
        cg.add_define("USE_HOMEKIT_LOCK_DOOR_SENSOR_BATTERY")
        cg.add(var.set_door_sensor_battery(await cg.get_variable(config[CONF_DOOR_SENSOR_BATTERY])))
    if CONF_OUTLET in config:
        cg.add_define("USE_HOMEKIT_LOCK_OUTLET")
        cg.add(var.set_outlet(await cg.get_variable(config[CONF_OUTLET]), js(config.get(CONF_OUTLET_NAME, "Outlet"))))
    if CONF_OUTLET_TYPE in config:
        cg.add(var.set_outlet_type(config[CONF_OUTLET_TYPE]))
    for option, meter in OUTLET_METERS.items():
        if option in config:
            cg.add_define("USE_HOMEKIT_LOCK_OUTLET_METER")
            cg.add(var.set_outlet_meter(meter, await cg.get_variable(config[option])))
    cg.add(var.set_open_on_unlock(config[CONF_OPEN_ON_UNLOCK]))
    cg.add(var.set_command_timeout(config[CONF_COMMAND_TIMEOUT]))
    cg.add(var.set_port(config[CONF_PORT]))
    cg.add(var.set_max_connections(config[CONF_MAX_CONNECTIONS]))


HOMEKIT_LOCK_ACTION_SCHEMA = automation.maybe_simple_id({cv.GenerateID(): cv.use_id(HomeKitLock)})


@automation.register_action("homekit_lock.restart", RestartAction, HOMEKIT_LOCK_ACTION_SCHEMA, synchronous=True)
@automation.register_action(
    "homekit_lock.reset_pairings", ResetPairingsAction, HOMEKIT_LOCK_ACTION_SCHEMA, synchronous=True
)
async def homekit_lock_action_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    return var
