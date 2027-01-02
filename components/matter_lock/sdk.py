"""The Matter SDK of Espressif (espressif/esp_matter): version, options and platform layer.

Based on esphome-matter (https://github.com/DavidvtWout/esphome-matter, Apache License 2.0, see LICENSE-APACHE-2.0),
reduced to what a lock over Wi-Fi or Ethernet needs.
"""

from pathlib import Path

from esphome.components.esp32 import (
    add_idf_component,
    add_idf_sdkconfig_option,
    require_certificate_bundle,
    require_mbedtls_tls_extras,
)
import esphome.codegen as cg
from esphome.core import CORE
from esphome.helpers import copy_file_if_changed, cpp_string_escape, write_file_if_changed

# sdk_platform/external_platform.cmake belongs to this version, see there before changing it
ESP_MATTER_VERSION = "1.6.1~1"

WIFI = "wifi"
ETHERNET = "ethernet"

# In the build folder. The SDK resolves relative paths from there.
PLATFORM_DIR = "matter_lock_platform"
PROJECT_CONFIG = "matter_lock_project_config.h"

# CONFIG_SUPPORT_<name>_CLUSTER: everything is on by default, which costs a lot of flash
CLUSTERS = {
    # Every Matter device
    "ACCESS_CONTROL",
    "ADMINISTRATOR_COMMISSIONING",
    "BASIC_INFORMATION",
    "DESCRIPTOR",
    "GENERAL_COMMISSIONING",
    "GENERAL_DIAGNOSTICS",
    "GROUP_KEY_MANAGEMENT",
    "OPERATIONAL_CREDENTIALS",
    # The lock and its battery
    "DOOR_LOCK",
    "IDENTIFY",
    "POWER_SOURCE",
    # Not used, but the SDK does not link without them
    "BINDING",
    "COLOR_CONTROL",
    "LEVEL_CONTROL",
    "SCENES",
    "TLS_CERTIFICATE_MANAGEMENT",
}
CONTACT_CLUSTERS = {"BOOLEAN_STATE"}
DOORBELL_CLUSTERS = {"FIXED_LABEL", "SWITCH", "USER_LABEL"}
OUTLET_CLUSTERS = {"GROUPS", "ON_OFF"}
OUTLET_METER_CLUSTERS = {"ELECTRICAL_ENERGY_MEASUREMENT", "ELECTRICAL_POWER_MEASUREMENT", "POWER_TOPOLOGY"}
WIFI_CLUSTERS = {"NETWORK_COMMISSIONING"}
# Switched off. The SDK has a few more, which stay at their default: this is what esphome-matter switches off as well, and
# not every combination links.
OTHER_CLUSTERS = {
    "ACTIONS",
    "ACTIVATED_CARBON_FILTER_MONITORING",
    "AIR_QUALITY",
    "APPLICATION_BASIC",
    "BOOLEAN_STATE_CONFIGURATION",
    "BRIDGED_DEVICE_BASIC_INFORMATION",
    "CAMERA_AV_SETTINGS_USER_LEVEL_MANAGEMENT",
    "CAMERA_AV_STREAM_MANAGEMENT",
    "CARBON_DIOXIDE_CONCENTRATION_MEASUREMENT",
    "CARBON_MONOXIDE_CONCENTRATION_MEASUREMENT",
    "CHIME",
    "CLOSURE_CONTROL",
    "CLOSURE_DIMENSION",
    "COMMISSIONER_CONTROL",
    "COMMODITY_METERING",
    "COMMODITY_PRICE",
    "COMMODITY_TARIFF",
    "DEVICE_ENERGY_MANAGEMENT",
    "DEVICE_ENERGY_MANAGEMENT_MODE",
    "DIAGNOSTIC_LOGS",
    "ECOSYSTEM_INFORMATION",
    "ELECTRICAL_GRID_CONDITIONS",
    "ENERGY_EVSE",
    "ENERGY_EVSE_MODE",
    "ENERGY_PREFERENCE",
    "ETHERNET_NETWORK_DIAGNOSTICS",
    "FAN_CONTROL",
    "FLOW_MEASUREMENT",
    "FORMALDEHYDE_CONCENTRATION_MEASUREMENT",
    "GROUPCAST",
    "HEPA_FILTER_MONITORING",
    "ICD_MANAGEMENT",
    "ILLUMINANCE_MEASUREMENT",
    "KEYPAD_INPUT",
    "LAUNDRY_DRYER_CONTROLS",
    "LAUNDRY_WASHER_CONTROLS",
    "LAUNDRY_WASHER_MODE",
    "LOCALIZATION_CONFIGURATION",
    "MEDIA_FILE_MANAGEMENT",
    "METER_IDENTIFICATION",
    "MICROWAVE_OVEN_CONTROL",
    "MICROWAVE_OVEN_MODE",
    "MODE_SELECT",
    "NITROGEN_DIOXIDE_CONCENTRATION_MEASUREMENT",
    "OCCUPANCY_SENSING",
    "OPERATIONAL_STATE",
    "OPERATIONAL_STATE_RVC",
    "OTA_SOFTWARE_UPDATE_PROVIDER",
    "OTA_SOFTWARE_UPDATE_REQUESTOR",
    "OZONE_CONCENTRATION_MEASUREMENT",
    "PM10_CONCENTRATION_MEASUREMENT",
    "PM1_CONCENTRATION_MEASUREMENT",
    "PM2_5_CONCENTRATION_MEASUREMENT",
    "PRESSURE_MEASUREMENT",
    "PUMP_CONFIGURATION_AND_CONTROL",
    "PUSH_AV_STREAM_TRANSPORT",
    "RADON_CONCENTRATION_MEASUREMENT",
    "REFRIGERATOR_ALARM",
    "RELATIVE_HUMIDITY_MEASUREMENT",
    "RVC_CLEAN_MODE",
    "RVC_RUN_MODE",
    "SERVICE_AREA",
    "SMOKE_CO_ALARM",
    "SOFTWARE_DIAGNOSTICS",
    "SOIL_MEASUREMENT",
    "TEMPERATURE_CONTROL",
    "TEMPERATURE_MEASUREMENT",
    "THERMOSTAT",
    "THERMOSTAT_USER_INTERFACE_CONFIGURATION",
    "THREAD_BORDER_ROUTER_MANAGEMENT",
    "THREAD_NETWORK_DIAGNOSTICS",
    "THREAD_NETWORK_DIRECTORY",
    "TIME_FORMAT_LOCALIZATION",
    "TIME_SYNCHRONIZATION",
    "TLS_CLIENT_MANAGEMENT",
    "TVOC_CONCENTRATION_MEASUREMENT",
    "UNIT_LOCALIZATION",
    "VALVE_CONFIGURATION_AND_CONTROL",
    "WATER_HEATER_MANAGEMENT",
    "WATER_HEATER_MODE",
    "WEB_RTC_TRANSPORT_PROVIDER",
    "WEB_RTC_TRANSPORT_REQUESTOR",
    "WIFI_NETWORK_DIAGNOSTICS",
    "WIFI_NETWORK_MANAGEMENT",
    "WINDOW_COVERING",
    "ZONE_MANAGEMENT",
}


def _write_project_config(vendor_name, product_name):
    write_file_if_changed(
        CORE.relative_build_path(PROJECT_CONFIG),
        "#pragma once\n"
        f"#define CHIP_DEVICE_CONFIG_DEVICE_VENDOR_NAME {cpp_string_escape(vendor_name)}\n"
        f"#define CHIP_DEVICE_CONFIG_DEVICE_PRODUCT_NAME {cpp_string_escape(product_name)}\n",
    )
    add_idf_sdkconfig_option("CONFIG_CHIP_PROJECT_CONFIG", PROJECT_CONFIG)


def _add_platform_layer():
    name = "external_platform.cmake"
    copy_file_if_changed(
        Path(__file__).parent / "sdk_platform" / name, CORE.relative_build_path(PLATFORM_DIR, name)
    )
    add_idf_sdkconfig_option("CONFIG_CHIP_ENABLE_EXTERNAL_PLATFORM", True)
    add_idf_sdkconfig_option("CONFIG_CHIP_EXTERNAL_PLATFORM_DIR", PLATFORM_DIR)


def add_sdk(connectivity, *, product_name, vendor_name, contact, doorbell, outlet, outlet_meter):
    wifi = connectivity == WIFI
    add_idf_component(name="espressif/esp_matter", ref=ESP_MATTER_VERSION)
    # The app component of ESPHome is "src", the SDK expects "main"
    cg.add_cmake_arg("EXECUTABLE_COMPONENT_NAME", "src")
    _add_platform_layer()
    _write_project_config(vendor_name, product_name)

    # The crypto of Matter; ESPHome leaves AES-CCM out if nobody asks for it
    add_idf_sdkconfig_option("CONFIG_MBEDTLS_HKDF_C", True)
    require_mbedtls_tls_extras(("CONFIG_MBEDTLS_CCM_C",))
    require_certificate_bundle()

    # Apps see a door lock (device type 10) while searching
    add_idf_sdkconfig_option("CONFIG_ENABLE_COMMISSIONABLE_DEVICE_TYPE", True)
    add_idf_sdkconfig_option("CONFIG_DEVICE_TYPE", 10)
    # Pairing is allowed for 48 h after a start instead of 15 min, as long as no app has the lock
    add_idf_sdkconfig_option("CONFIG_ENABLE_BLE_EXT_ANNOUNCEMENT", True)
    add_idf_sdkconfig_option("CONFIG_CHIP_DISCOVERY_TIMEOUT_SECS", 48 * 3600)

    # Shares the mDNS component with ESPHome, pairing only over the network: Bluetooth belongs to the lock
    add_idf_sdkconfig_option("CONFIG_USE_MINIMAL_MDNS", False)
    add_idf_sdkconfig_option("CONFIG_ENABLE_CHIPOBLE", False)
    add_idf_sdkconfig_option("CONFIG_ENABLE_MATTER_OVER_THREAD", False)
    enable_ipv4 = CORE.config.get("network", {}).get("enable_ipv4", True)
    add_idf_sdkconfig_option("CONFIG_DISABLE_IPV4", not enable_ipv4)
    # Routes to apps and hubs in a Thread network
    add_idf_sdkconfig_option("CONFIG_LWIP_IPV6_ND6_ROUTE_INFO_OPTION_SUPPORT", True)

    add_idf_sdkconfig_option("CONFIG_ENABLE_WIFI_AP", False)
    add_idf_sdkconfig_option("CONFIG_ENABLE_WIFI_STATION", wifi)
    # Despite its name the switch for Matter over Ethernet
    add_idf_sdkconfig_option("CONFIG_ENABLE_ETHERNET_TELEMETRY", not wifi)
    if not wifi:
        # ESPHome runs the Ethernet hardware. Matter allows to leave out the cluster that would do it.
        add_idf_sdkconfig_option("CONFIG_CUSTOM_NETWORK_CONFIG", True)
        add_idf_sdkconfig_option("CONFIG_ETHERNET_NETWORK_COMMISSIONING_DRIVER", False)

    clusters = set(CLUSTERS)
    if contact:
        clusters |= CONTACT_CLUSTERS
    if doorbell:
        clusters |= DOORBELL_CLUSTERS
    if outlet:
        clusters |= OUTLET_CLUSTERS
    if outlet_meter:
        clusters |= OUTLET_METER_CLUSTERS
    if wifi:
        clusters |= WIFI_CLUSTERS
    for cluster in sorted(
        CLUSTERS
        | CONTACT_CLUSTERS
        | DOORBELL_CLUSTERS
        | OUTLET_CLUSTERS
        | OUTLET_METER_CLUSTERS
        | WIFI_CLUSTERS
        | OTHER_CLUSTERS
    ):
        add_idf_sdkconfig_option(f"CONFIG_SUPPORT_{cluster}_CLUSTER", cluster in clusters)
