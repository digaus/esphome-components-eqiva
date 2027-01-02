// Based on esphome-matter (https://github.com/DavidvtWout/esphome-matter), Apache License 2.0, see LICENSE-APACHE-2.0.
// Changed: reduced to one door lock over Wi-Fi or Ethernet, with fixed endpoints.

#include "matter_node.h"
#include "esphome/core/application.h"
#include "esphome/core/log.h"
#include "outlet_meter.h"

#include <app/server/Server.h>
#include <crypto/CHIPCryptoPAL.h>
#include <esp_matter.h>
#include <esp_random.h>
#include <lib/support/Base64.h>
#include <lib/support/Span.h>
#include <lib/support/logging/CHIPLogging.h>
#include <nvs.h>
#include <platform/CHIPDeviceLayer.h>
#include <platform/ConnectivityManager.h>
#include <sdkconfig.h>
#include <setup_payload/ManualSetupPayloadGenerator.h>
#include <setup_payload/QRCodeSetupPayloadGenerator.h>
#include <setup_payload/SetupPayload.h>

#include <algorithm>
#include <cinttypes>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace esphome::matter_lock {

static const char *const TAG = "matter_lock.node";
static const char *const TAG_CHIP = "chip";

static MatterNode *global_node = nullptr;  // NOLINT

// ---------- Pairing codes ----------

// The SDK reads its factory data from here on every start, so what is written here is the identity for pairing. It
// survives a factory reset. Names as in ESP32Config of CHIP.
static constexpr const char *NVS_FACTORY = "chip-factory";
static constexpr const char *NVS_DISCRIMINATOR = "discriminator";
static constexpr const char *NVS_PASSCODE = "pin-code";
static constexpr uint32_t SPAKE2P_ITERATIONS = 1000;
static constexpr size_t SPAKE2P_SALT_LENGTH = 32;

static bool is_valid_passcode(uint32_t passcode) {
  // The specification forbids these
  return passcode != 0 && passcode <= 99999998 && passcode % 11111111 != 0 && passcode != 12345678 &&
         passcode != 87654321;
}

// From NVS; on the first start random values, which are stored there
static bool load_codes(uint16_t &discriminator, uint32_t &passcode) {
  nvs_handle_t handle;
  if (nvs_open(NVS_FACTORY, NVS_READWRITE, &handle) != ESP_OK) {
    ESP_LOGE(TAG, "Could not open the NVS namespace %s", NVS_FACTORY);
    return false;
  }
  uint32_t stored_discriminator;
  if (nvs_get_u32(handle, NVS_DISCRIMINATOR, &stored_discriminator) == ESP_OK &&
      nvs_get_u32(handle, NVS_PASSCODE, &passcode) == ESP_OK) {
    discriminator = static_cast<uint16_t>(stored_discriminator);
    nvs_close(handle);
    return true;
  }

  discriminator = esp_random() & 0x0FFF;
  do {
    passcode = esp_random() % 99999998 + 1;
  } while (!is_valid_passcode(passcode));
  uint8_t salt[SPAKE2P_SALT_LENGTH];
  esp_fill_random(salt, sizeof(salt));

  // The verifier is what the SDK pairs with. Stored, because it takes a while to compute.
  chip::Crypto::Spake2pVerifier verifier;
  uint8_t verifier_bytes[chip::Crypto::kSpake2p_VerifierSerialized_Length];
  chip::MutableByteSpan verifier_span(verifier_bytes);
  if (verifier.Generate(SPAKE2P_ITERATIONS, chip::ByteSpan(salt), passcode) != CHIP_NO_ERROR ||
      verifier.Serialize(verifier_span) != CHIP_NO_ERROR) {
    ESP_LOGE(TAG, "Could not generate the pairing code");
    nvs_close(handle);
    return false;
  }
  char salt_base64[BASE64_ENCODED_LEN(SPAKE2P_SALT_LENGTH) + 1];
  salt_base64[chip::Base64Encode32(salt, sizeof(salt), salt_base64)] = '\0';
  char verifier_base64[BASE64_ENCODED_LEN(chip::Crypto::kSpake2p_VerifierSerialized_Length) + 1];
  verifier_base64[chip::Base64Encode32(verifier_bytes, sizeof(verifier_bytes), verifier_base64)] = '\0';

  const bool ok = nvs_set_u32(handle, NVS_DISCRIMINATOR, discriminator) == ESP_OK &&
                  nvs_set_u32(handle, NVS_PASSCODE, passcode) == ESP_OK &&
                  nvs_set_u32(handle, "iteration-count", SPAKE2P_ITERATIONS) == ESP_OK &&
                  nvs_set_str(handle, "salt", salt_base64) == ESP_OK &&
                  nvs_set_str(handle, "verifier", verifier_base64) == ESP_OK && nvs_commit(handle) == ESP_OK;
  nvs_close(handle);
  if (!ok)
    ESP_LOGE(TAG, "Could not store the pairing code");
  return ok;
}

static bool setup_codes(std::string &qr_code, std::string &pairing_code) {
  chip::SetupPayload payload;
  uint16_t discriminator;
  uint32_t passcode;
  if (!load_codes(discriminator, passcode))
    return false;
  payload.version = 0;
  payload.vendorID = CHIP_DEVICE_CONFIG_DEVICE_VENDOR_ID;
  payload.productID = CHIP_DEVICE_CONFIG_DEVICE_PRODUCT_ID;
  payload.commissioningFlow = chip::CommissioningFlow::kStandard;
  payload.rendezvousInformation.SetValue(chip::RendezvousInformationFlag::kOnNetwork);
  payload.discriminator.SetLongValue(discriminator);
  payload.setUpPINCode = passcode;
  if (chip::QRCodeSetupPayloadGenerator(payload).payloadBase38Representation(qr_code) != CHIP_NO_ERROR ||
      chip::ManualSetupPayloadGenerator(payload).payloadDecimalStringRepresentation(pairing_code) != CHIP_NO_ERROR) {
    ESP_LOGE(TAG, "Could not build the QR code or the pairing code");
    return false;
  }
  if (pairing_code.length() == 11)
    pairing_code.insert(7, "-").insert(4, "-");
  return true;
}

// The name that apps show while pairing, follows a new name of the ESP
static void store_device_name() {
  nvs_handle_t handle;
  if (nvs_open(NVS_FACTORY, NVS_READWRITE, &handle) != ESP_OK)
    return;
  nvs_set_str(handle, "device-name", App.get_name().c_str());
  nvs_commit(handle);
  nvs_close(handle);
}

// ---------- Endpoints ----------

static bool check(esp_err_t err, const char *what) {
  if (err == ESP_OK)
    return true;
  ESP_LOGE(TAG, "Could not create the %s: %s", what, esp_err_to_name(err));
  return false;
}

// Start of the private node struct of esp_matter (_node_t in esp_matter_data_model.cpp)
struct EspMatterNodeHeader {
  void *endpoint_list;
  uint16_t min_unused_endpoint_id;
};

static esp_matter::endpoint_t *create_endpoint(esp_matter::node_t *node, uint16_t id) {
  // resume() is the only way to choose the id, but it only takes ids that have been used before
  auto *header = reinterpret_cast<EspMatterNodeHeader *>(node);
  header->min_unused_endpoint_id = std::max<uint16_t>(header->min_unused_endpoint_id, id + 1);
  auto *endpoint = esp_matter::endpoint::resume(node, esp_matter::ENDPOINT_FLAG_NONE, id, nullptr);
  esp_matter::cluster::descriptor::config_t descriptor;
  if (endpoint == nullptr || esp_matter::cluster::descriptor::create(endpoint, &descriptor,
                                                                     esp_matter::CLUSTER_FLAG_SERVER) == nullptr) {
    ESP_LOGE(TAG, "Could not create endpoint %u", id);
    return nullptr;
  }
  return endpoint;
}

#if defined(USE_MATTER_LOCK_LOW_BATTERY) || defined(USE_MATTER_LOCK_CONTACT_BATTERY)
static bool add_battery(esp_matter::endpoint_t *endpoint) {
  esp_matter::endpoint::power_source::config_t config{};
  config.power_source.feature_flags = esp_matter::cluster::power_source::feature::battery::get_id();
  return check(esp_matter::endpoint::power_source::add(endpoint, &config), "battery");
}
#endif

static bool create_lock_endpoint(esp_matter::node_t *node) {
  auto *endpoint = create_endpoint(node, ENDPOINT_LOCK);
  esp_matter::endpoint::door_lock::config_t config{};
  // The main device type of an endpoint comes first
  if (endpoint == nullptr || !check(esp_matter::endpoint::door_lock::add(endpoint, &config), "lock"))
    return false;
#ifdef USE_MATTER_LOCK_LOW_BATTERY
  if (!add_battery(endpoint))
    return false;
#endif
#ifdef USE_MATTER_LOCK_DOOR
  auto *cluster = esp_matter::cluster::get(endpoint, chip::app::Clusters::DoorLock::Id);
  if (cluster == nullptr ||
      !check(esp_matter::cluster::door_lock::feature::door_position_sensor::add(cluster), "door state"))
    return false;
#endif
  return true;
}

#ifdef USE_MATTER_LOCK_CONTACT
static bool create_contact_endpoint(esp_matter::node_t *node) {
  auto *endpoint = create_endpoint(node, ENDPOINT_CONTACT);
  esp_matter::endpoint::contact_sensor::config_t config{};
  if (endpoint == nullptr || !check(esp_matter::endpoint::contact_sensor::add(endpoint, &config), "contact sensor"))
    return false;
#ifdef USE_MATTER_LOCK_CONTACT_BATTERY
  if (!add_battery(endpoint))
    return false;
#endif
  return true;
}
#endif

#ifdef USE_MATTER_LOCK_DOORBELL
static bool create_doorbell_endpoint(esp_matter::node_t *node) {
  auto *endpoint = create_endpoint(node, ENDPOINT_DOORBELL);
  esp_matter::endpoint::generic_switch::config_t config{};
  config.switch_cluster.feature_flags = esp_matter::cluster::switch_cluster::feature::momentary_switch::get_id();
  return endpoint != nullptr && check(esp_matter::endpoint::generic_switch::add(endpoint, &config), "doorbell");
}
#endif

#ifdef USE_MATTER_LOCK_OUTLET
static bool outlet_light = false;          // as set  // NOLINT
static bool outlet_created_light = false;  // as Matter has it  // NOLINT

void set_outlet_light(bool light) { outlet_light = light; }

uint16_t outlet_endpoint() { return outlet_created_light ? ENDPOINT_LIGHT : ENDPOINT_OUTLET; }

static bool create_outlet_endpoint(esp_matter::node_t *node) {
  outlet_created_light = outlet_light;
  auto *endpoint = create_endpoint(node, outlet_endpoint());
  if (outlet_created_light) {
    esp_matter::endpoint::on_off_light::config_t config{};
    return endpoint != nullptr && check(esp_matter::endpoint::on_off_light::add(endpoint, &config), "light");
  }
  esp_matter::endpoint::on_off_plug_in_unit::config_t config{};
  return endpoint != nullptr && check(esp_matter::endpoint::on_off_plug_in_unit::add(endpoint, &config), "outlet");
}
#endif

#ifdef USE_MATTER_LOCK_OUTLET_METER
static bool create_meter_endpoint(esp_matter::node_t *node) {
  auto *endpoint = create_endpoint(node, ENDPOINT_METER);
  return endpoint != nullptr && check(add_meters(endpoint), "electrical sensor");
}
#endif

static bool create_endpoints(esp_matter::node_t *node) {
  if (!create_lock_endpoint(node))
    return false;
#ifdef USE_MATTER_LOCK_CONTACT
  if (!create_contact_endpoint(node))
    return false;
#endif
#ifdef USE_MATTER_LOCK_DOORBELL
  if (!create_doorbell_endpoint(node))
    return false;
#endif
#ifdef USE_MATTER_LOCK_OUTLET
  if (!create_outlet_endpoint(node))
    return false;
#endif
#ifdef USE_MATTER_LOCK_OUTLET_METER
  if (!create_meter_endpoint(node))
    return false;
#endif
  return true;
}

// ---------- Node ----------

// Instead of the logging of CHIP for the ESP32: that one keeps its tag on the stack, but ESPHome only stores a pointer to
// the tag of a message from another thread.
static void log_chip(const char *module, uint8_t category, const char *format, va_list args) {
  char message[256];
  vsnprintf(message, sizeof(message), format, args);
  int level = ESPHOME_LOG_LEVEL_VERBOSE;
  if (category == chip::Logging::kLogCategory_Error) {
    level = ESPHOME_LOG_LEVEL_ERROR;
  } else if (category == chip::Logging::kLogCategory_Progress) {
    level = ESPHOME_LOG_LEVEL_DEBUG;
  }
  esp_log_printf_(level, TAG_CHIP, __LINE__, "[%s] %s", module, message);
}

// Called on the CHIP thread
static void on_event(const ChipDeviceEvent *event, intptr_t /* arg */) {
  using namespace chip::DeviceLayer;
  switch (event->Type) {
    case DeviceEventType::kServerReady:
      ESP_LOGI(TAG, "Matter is running");
      break;
    case DeviceEventType::kCommissioningSessionStarted:
      ESP_LOGI(TAG, "Pairing started");
      break;
    case DeviceEventType::kCommissioningComplete:
      ESP_LOGI(TAG, "Pairing complete");
      break;
    case DeviceEventType::kFailSafeTimerExpired:
      ESP_LOGW(TAG, "Pairing failed, the time has run out");
      break;
    case DeviceEventType::kCommissioningWindowOpened:
    case DeviceEventType::kCommissioningWindowClosed:
      global_node->on_window_change();
      break;
    case DeviceEventType::kFabricCommitted:
    case DeviceEventType::kFabricRemoved:
      global_node->on_fabric_change();
      break;
    default:
      break;
  }
}

// The caller holds the lock of the CHIP stack
static void log_fabrics() {
  const auto &fabrics = chip::Server::GetInstance().GetFabricTable();
  ESP_LOGCONFIG(TAG, "  Apps: %u", fabrics.FabricCount());
  for (const auto &fabric : fabrics) {
    const auto label = fabric.GetFabricLabel();
    ESP_LOGCONFIG(TAG, "    [%u] vendor 0x%04X %.*s", fabric.GetFabricIndex(),
                  static_cast<unsigned>(fabric.GetVendorId()), static_cast<int>(label.size()), label.data());
  }
}

void MatterNode::setup() {
  global_node = this;
  chip::Logging::SetLogRedirectCallback(log_chip);

  if (!setup_codes(this->qr_code_, this->pairing_code_)) {
    this->mark_failed();
    return;
  }
  store_device_name();

  esp_matter::node::config_t config;
  auto *node = esp_matter::node::create(&config, nullptr, nullptr);
  if (node == nullptr || !create_endpoints(node)) {
    ESP_LOGE(TAG, "Could not create the Matter device");
    this->mark_failed();
    return;
  }

#ifdef CONFIG_ENABLE_WIFI_STATION
  // ESPHome runs the Wi-Fi connection. Needs the patch of ConnectivityManagerImpl_WiFi.cpp in
  // sdk_platform/external_platform.cmake, otherwise the SDK takes the connection over when it starts.
  CHIP_ERROR wifi_err = chip::DeviceLayer::ConnectivityMgr().SetWiFiStationMode(
      chip::DeviceLayer::ConnectivityManager::kWiFiStationMode_ApplicationControlled);
  if (wifi_err != CHIP_NO_ERROR) {
    ESP_LOGE(TAG, "Could not leave Wi-Fi to ESPHome: %" CHIP_ERROR_FORMAT, wifi_err.Format());
    this->mark_failed();
    return;
  }
#endif

  esp_err_t err = esp_matter::start(on_event);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Could not start Matter: %s", esp_err_to_name(err));
    this->mark_failed();
    return;
  }

#ifdef USE_TEXT_SENSOR
  if (this->qr_code_sensor_ != nullptr)
    this->qr_code_sensor_->publish_state(this->qr_code_);
  if (this->pairing_code_sensor_ != nullptr)
    this->pairing_code_sensor_->publish_state(this->pairing_code_);
#endif
  this->publish_window_();
}

void MatterNode::publish_window_() {
#ifdef USE_BINARY_SENSOR
  if (this->window_sensor_ == nullptr)
    return;
  chip::DeviceLayer::PlatformMgr().LockChipStack();
  const bool open = chip::Server::GetInstance().GetCommissioningWindowManager().IsCommissioningWindowOpen();
  chip::DeviceLayer::PlatformMgr().UnlockChipStack();
  this->window_sensor_->publish_state(open);
#endif
}

void MatterNode::on_window_change() {
  this->defer([this]() { this->publish_window_(); });
}

void MatterNode::on_fabric_change() {
  // On the main loop, because the log buffer of other tasks is small
  this->defer([]() {
    chip::DeviceLayer::PlatformMgr().LockChipStack();
    log_fabrics();
    chip::DeviceLayer::PlatformMgr().UnlockChipStack();
  });
}

void MatterNode::open_commissioning_window() {
  if (!esp_matter::is_started()) {
    ESP_LOGW(TAG, "Pairing is not possible, Matter is not running");
    return;
  }
  esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
  auto &window = chip::Server::GetInstance().GetCommissioningWindowManager();
  // Opening it again would replace the temporary code of a window that an app has opened
  if (window.IsCommissioningWindowOpen()) {
    ESP_LOGW(TAG, "Pairing is already allowed");
    return;
  }
  // 15 minutes, or 48 hours as long as no app has the lock
  CHIP_ERROR err = window.OpenBasicCommissioningWindow(window.MaxCommissioningTimeout());
  if (err != CHIP_NO_ERROR)
    ESP_LOGE(TAG, "Could not allow pairing: %" CHIP_ERROR_FORMAT, err.Format());
}

void MatterNode::factory_reset() {
  ESP_LOGW(TAG, "Matter factory reset: forgetting all apps and restarting");
  if (!this->is_failed()) {
    chip::DeviceLayer::PlatformMgr().LockChipStack();
    chip::Server::GetInstance().GetFabricTable().DeleteAllFabrics();
    // The SDK restarts the ESP by itself, without these
    App.run_safe_shutdown_hooks();
    esp_matter::factory_reset();
    chip::DeviceLayer::PlatformMgr().UnlockChipStack();
    return;
  }
  // The SDK is not running: erase what it has stored, apart from the pairing codes
  for (const char *name : {"chip-config", "chip-counters", "CHIP_KVS", "esp_matter_kvs"}) {
    nvs_handle_t handle;
    if (nvs_open(name, NVS_READWRITE, &handle) == ESP_OK) {
      nvs_erase_all(handle);
      nvs_commit(handle);
      nvs_close(handle);
    }
  }
  App.safe_reboot();
}

void MatterNode::dump_config() {
  ESP_LOGCONFIG(TAG, "Matter device:");
  if (this->is_failed()) {
    ESP_LOGE(TAG, "  Setup failed");
    return;
  }
  ESP_LOGCONFIG(TAG,
                "  QR code: %s\n"
                "  Pairing code: %s",
                this->qr_code_.c_str(), this->pairing_code_.c_str());
  chip::DeviceLayer::PlatformMgr().LockChipStack();
  ESP_LOGCONFIG(TAG, "  Pairing allowed: %s",
                YESNO(chip::Server::GetInstance().GetCommissioningWindowManager().IsCommissioningWindowOpen()));
  log_fabrics();
  chip::DeviceLayer::PlatformMgr().UnlockChipStack();
}

}  // namespace esphome::matter_lock
