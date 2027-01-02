#include "matter_lock.h"
#include "esphome/core/log.h"
#include "outlet_meter.h"

#include <app-common/zap-generated/attributes/Accessors.h>
#ifdef USE_MATTER_LOCK_CONTACT
#include <app/clusters/boolean-state-server/CodegenIntegration.h>
#endif
#include <app/clusters/door-lock-server/door-lock-server.h>
#if defined(USE_MATTER_LOCK_LOW_BATTERY) || defined(USE_MATTER_LOCK_CONTACT_BATTERY)
#define MATTER_LOCK_BATTERY
#include <app/clusters/power-source-server/power-source-server.h>
#endif
#ifdef USE_MATTER_LOCK_DOORBELL
#include <app/clusters/switch-server/CodegenIntegration.h>
#endif
#include <esp_matter.h>
#include <esp_matter_data_model_provider.h>
#include <platform/CHIPDeviceLayer.h>

#include <cinttypes>

// Three things connectedhomeip expects from the application:
// 1. emberAfPluginDoorLockOnDoorLockCommand / ...Unlock...: weak in door-lock-server-callback.cpp (return false).
//    The strong definitions below forward the command to the ESPHome lock and return true.
// 2. emberAfDoorLockClusterInitCallback: referenced by esp_matter's legacy data model
//    (esp_matter_cluster.cpp door_lock::function_list) but not defined by this connectedhomeip revision,
//    so the link fails without it. Older connectedhomeip called DoorLockServer::InitServer here.
//    It is also the earliest place to hide the contact and the doorbell endpoint, see there.
// 3. AutoRelockTime (Apple Home: "Lock After Closing"). A controller only writes it, locking is the job of the lock:
//    this component calls lock() after that time. See auto_relock.h for when, and for the deviations from the spec.
//    The SDK would start a timer after every unlock and then only claim LockState = locked, without locking anything.
//    So that timer is cancelled wherever it can be started, see cancel_relock.

#ifdef USE_MATTER_LOCK_BATTERY_PERCENT
// Only declared in a private header of esp_matter: data_model/private/esp_matter_data_model_priv.h
namespace esp_matter::attribute {
esp_err_t destroy(cluster_t *cluster, attribute_t *attribute);
}  // namespace esp_matter::attribute
#endif

using namespace chip::app::Clusters::DoorLock;

namespace esphome::matter_lock {

static const char *const TAG = "matter_lock";
static constexpr intptr_t STATE_NULL = 0xFF;
static constexpr intptr_t STATE_KEEP = 0xFE;

static MatterLock *global_matter_lock = nullptr;  // NOLINT
static intptr_t last_lock_state = STATE_NULL;   // last one written, CHIP thread only  // NOLINT

static intptr_t to_matter(lock::LockState state) {
  switch (state) {
    case lock::LOCK_STATE_LOCKED:
      return static_cast<intptr_t>(DlLockState::kLocked);
    case lock::LOCK_STATE_UNLOCKED:
    case lock::LOCK_STATE_OPEN:
      return static_cast<intptr_t>(DlLockState::kUnlocked);
    case lock::LOCK_STATE_JAMMED:
      return static_cast<intptr_t>(DlLockState::kNotFullyLocked);
    case lock::LOCK_STATE_NONE:
      return STATE_NULL;
    default:  // LOCKING / UNLOCKING / OPENING: Matter has no "moving" state, keep the last one
      return STATE_KEEP;
  }
}

static auto_relock::Lock to_relock(lock::LockState state) {
  switch (state) {
    case lock::LOCK_STATE_LOCKED:
      return auto_relock::Lock::LOCKED;
    case lock::LOCK_STATE_LOCKING:
      return auto_relock::Lock::LOCKING;
    case lock::LOCK_STATE_UNLOCKED:
    case lock::LOCK_STATE_OPEN:
      return auto_relock::Lock::UNLOCKED;
    case lock::LOCK_STATE_UNLOCKING:
    case lock::LOCK_STATE_OPENING:
      return auto_relock::Lock::UNLOCKING;
    case lock::LOCK_STATE_JAMMED:
      return auto_relock::Lock::JAMMED;
    default:
      return auto_relock::Lock::UNKNOWN;
  }
}

// Cancels the SDK's relock timer. CHIP thread only; a timer callback itself, because of handle_command.
static void cancel_relock(chip::System::Layer * /* layer */, void *endpoint) {
  chip::DeviceLayer::SystemLayer().CancelTimer(DoorLockServer::DoorLockOnAutoRelockCallback, endpoint);
}

static void *relock_context(chip::EndpointId endpoint) {
  return reinterpret_cast<void *>(static_cast<uintptr_t>(endpoint));  // as in DoorLockServer::ScheduleAutoRelock
}

// Runs on the CHIP thread (stack lock held). context = endpoint << 8 | state
// Logs the write result and the value read back, so the log shows what Matter actually holds.
// SOURCE: who has caused it, for the LockOperation event.
template<OperationSourceEnum SOURCE> static void write_lock_state(intptr_t context) {
  auto endpoint = static_cast<chip::EndpointId>(context >> 8);
  auto value = context & 0xFF;
  bool ok;
  if (value == STATE_NULL) {
    ok = Attributes::LockState::SetNull(endpoint) == chip::Protocols::InteractionModel::Status::Success;
  } else {
    ok = DoorLockServer::Instance().SetLockState(endpoint, static_cast<DlLockState>(value), SOURCE);
  }
  last_lock_state = value;
  // SetLockState(unlocked) has started the timer if AutoRelockTime is set. Timers do not run before this returns.
  cancel_relock(nullptr, relock_context(endpoint));
  chip::app::DataModel::Nullable<DlLockState> actual;
  auto read = Attributes::LockState::Get(endpoint, actual);
  int actual_value = -1;  // -1 = null
  if (read == chip::Protocols::InteractionModel::Status::Success && !actual.IsNull())
    actual_value = static_cast<int>(actual.Value());
  ESP_LOGI(TAG, "Matter LockState write %s (wanted %d, 255 = null%s), read back: %s %d (-1 = null)",
           ok ? "ok" : "FAILED", (int) value, SOURCE == OperationSourceEnum::kAuto ? ", automatic" : "",
           read == chip::Protocols::InteractionModel::Status::Success ? "ok" : "FAILED", actual_value);
}

// Runs on the CHIP thread. context = endpoint << 8
static void load_auto_relock_time(intptr_t context) {
  uint32_t seconds = 0;
  auto read = Attributes::AutoRelockTime::Get(static_cast<chip::EndpointId>(context >> 8), &seconds);
  ESP_LOGI(TAG, "Matter AutoRelockTime read %s: %" PRIu32 " s",
           read == chip::Protocols::InteractionModel::Status::Success ? "ok" : "FAILED", seconds);
  global_matter_lock->set_auto_relock_time(seconds);  // 0 = off if it could not be read
}

#ifdef USE_MATTER_LOCK_DOOR
// Same for DoorState. SEND_EVENT: SetDoorState also sends the DoorStateChange event, the plain Set does not.
template<bool SEND_EVENT> static void write_door_state(intptr_t context) {
  auto endpoint = static_cast<chip::EndpointId>(context >> 8);
  auto value = context & 0xFF;
  bool ok;
  if (value == STATE_NULL) {
    ok = Attributes::DoorState::SetNull(endpoint) == chip::Protocols::InteractionModel::Status::Success;
  } else if (SEND_EVENT) {
    ok = DoorLockServer::Instance().SetDoorState(endpoint, static_cast<DoorStateEnum>(value));
  } else {
    ok = Attributes::DoorState::Set(endpoint, static_cast<DoorStateEnum>(value)) ==
         chip::Protocols::InteractionModel::Status::Success;
  }
  chip::app::DataModel::Nullable<DoorStateEnum> actual;
  auto read = Attributes::DoorState::Get(endpoint, actual);
  int actual_value = -1;  // -1 = null
  if (read == chip::Protocols::InteractionModel::Status::Success && !actual.IsNull())
    actual_value = static_cast<int>(actual.Value());
  ESP_LOGI(TAG, "Matter DoorState write %s (wanted %d, 255 = null), read back: %s %d (-1 = null)", ok ? "ok" : "FAILED",
           (int) value, read == chip::Protocols::InteractionModel::Status::Success ? "ok" : "FAILED", actual_value);
}
#endif

#ifdef MATTER_LOCK_BATTERY
namespace PowerSource = chip::app::Clusters::PowerSource;

// Runs on the CHIP thread. context = endpoint << 8
// Everything about a battery that stays the same. The EndpointList must not be empty, that would mean that the battery
// powers the whole node (11.7.7.32). Repeated after enabling an endpoint, which does no harm: all of this survives
// disabling it in the legacy data model of esp_matter, which does not register the shutdown callback of the SDK that
// clears the EndpointList.
static void init_battery(intptr_t context) {
  using chip::Protocols::InteractionModel::Status;
  auto endpoint = static_cast<chip::EndpointId>(context >> 8);
  const char *description = endpoint == ENDPOINT_LOCK ? "Lock battery" : "Door sensor battery";
  chip::EndpointId powered[] = {endpoint};
  CHIP_ERROR err = chip::app::Clusters::PowerSourceServer::Instance().SetEndpointList(
      endpoint, chip::Span<chip::EndpointId>(powered));
  if (err != CHIP_NO_ERROR ||
      PowerSource::Attributes::Description::Set(endpoint, chip::CharSpan::fromCharString(description)) !=
          Status::Success ||
      PowerSource::Attributes::BatReplaceability::Set(
          endpoint, PowerSource::BatReplaceabilityEnum::kUserReplaceable) != Status::Success)
    ESP_LOGW(TAG, "Could not set up the battery of endpoint %u", endpoint);
}

// Runs on the CHIP thread. context = endpoint << 8 | battery, see battery.h
// BatChargeLevel and BatReplacementNeeded have no null. So an unknown battery is one with the Status Unspecified, and
// apart from that nothing is claimed about it: not low, percentage null.
static void write_battery(intptr_t context) {
  using chip::Protocols::InteractionModel::Status;
  auto endpoint = static_cast<chip::EndpointId>(context >> 8);
  const uint8_t value = context & 0xFF;
  const bool low = battery::is_low(value);
  // Each of them only reports a change
  bool ok = PowerSource::Attributes::Status::Set(
                endpoint, value == battery::UNKNOWN ? PowerSource::PowerSourceStatusEnum::kUnspecified
                                                    : PowerSource::PowerSourceStatusEnum::kActive) == Status::Success;
  ok &= PowerSource::Attributes::BatChargeLevel::Set(endpoint, low ? PowerSource::BatChargeLevelEnum::kWarning
                                                                   : PowerSource::BatChargeLevelEnum::kOk) ==
        Status::Success;
  ok &= PowerSource::Attributes::BatReplacementNeeded::Set(endpoint, low) == Status::Success;
  // Optional: only a battery with a percentage has the attribute, see create_battery_percent
  chip::app::DataModel::Nullable<uint8_t> percent;
  if (esp_matter::attribute::get(endpoint, PowerSource::Id, PowerSource::Attributes::BatPercentRemaining::Id)) {
    if (battery::has_percent(value))
      percent.SetNonNull(value);
    ok &= PowerSource::Attributes::BatPercentRemaining::Set(endpoint, percent) == Status::Success;
  }
  ESP_LOGI(TAG, "Matter battery of endpoint %u write %s: %s%s, BatPercentRemaining %d (-1 = null or none)", endpoint,
           ok ? "ok" : "FAILED", value == battery::UNKNOWN ? "unknown" : "known", low ? ", low" : "",
           percent.IsNull() ? -1 : percent.Value());
}
#endif

#if defined(USE_MATTER_LOCK_CONTACT_BATTERY) || defined(USE_MATTER_LOCK_BATTERY_PERCENT)
// CHIP thread only. Starts with null.
static void create_battery_percent(uint16_t endpoint) {
  auto *cluster = esp_matter::cluster::get(endpoint, PowerSource::Id);
  if (cluster == nullptr || esp_matter::cluster::power_source::attribute::create_bat_percent_remaining(
                                cluster, nullable<uint8_t>(), nullable<uint8_t>(0),
                                nullable<uint8_t>(battery::FULL)) == nullptr)
    ESP_LOGW(TAG, "Could not create BatPercentRemaining");
}
#endif

#ifdef USE_MATTER_LOCK_BATTERY_PERCENT
// CHIP thread only.
// Apps may treat a percentage that is null as 0 %, so a battery without one does not have the attribute at all. Adding
// and removing it while apps are connected is safe here: everything that reads the attributes of a cluster runs on this
// thread and looks them up each time, a report works with a list of ids made for it.
static void set_battery_percent_enabled(chip::EndpointId endpoint, bool enabled) {
  using PowerSource::Attributes::BatPercentRemaining::Id;
  auto *attribute = esp_matter::attribute::get(endpoint, PowerSource::Id, Id);
  if ((attribute != nullptr) == enabled)
    return;
  // Only marks both as changed, the report is built later. Before the change, so that a report that is just being sent
  // in several parts still finds its place and starts with this cluster again.
  auto &provider = esp_matter::data_model::provider::get_instance();
  provider.ReportAttributeChanged({endpoint, PowerSource::Id, PowerSource::Attributes::AttributeList::Id});
  provider.ReportAttributeChanged({endpoint, PowerSource::Id, Id});
  if (enabled) {
    create_battery_percent(endpoint);
  } else {
    esp_matter::attribute::destroy(esp_matter::cluster::get(endpoint, PowerSource::Id), attribute);
  }
  ESP_LOGI(TAG, "Matter battery of endpoint %u: BatPercentRemaining %s", endpoint, enabled ? "added" : "removed");
}

// Runs on the CHIP thread. context = endpoint << 8 | battery. PERCENT: whether the battery has a percentage.
// Both in one work item: a percentage just added never stays without its value, even if the queue is full in between.
template<bool PERCENT> static void write_low_battery(intptr_t context) {
  set_battery_percent_enabled(static_cast<chip::EndpointId>(context >> 8), PERCENT);
  write_battery(context);
}
#endif

#ifdef USE_MATTER_LOCK_CONTACT_BATTERY
static uint8_t contact_battery = battery::UNKNOWN;  // last value, as contact_closed below  // NOLINT

// Runs on the CHIP thread. context = endpoint << 8 | battery
static void write_contact_battery(intptr_t context) {
  contact_battery = context & 0xFF;
  auto *endpoint = esp_matter::endpoint::get(static_cast<uint16_t>(context >> 8));
  if (endpoint != nullptr && esp_matter::endpoint::is_enabled(endpoint))
    write_battery(context);  // otherwise write_contact_enabled does it later
}
#endif

#if defined(USE_MATTER_LOCK_CONTACT) || defined(USE_MATTER_LOCK_DOORBELL)
// CHIP thread only. context = endpoint << 8 | enabled. Returns whether the endpoint has just been enabled.
// enable() and disable() (un)register the clusters of the endpoint and report the PartsList of the root node as
// changed. They do not check whether there is anything to do.
static bool set_endpoint_enabled(intptr_t context, const char *what) {
  auto endpoint_id = static_cast<uint16_t>(context >> 8);
  bool enabled = (context & 0xFF) != 0;
  auto *endpoint = esp_matter::endpoint::get(endpoint_id);
  if (endpoint == nullptr) {
    ESP_LOGW(TAG, "The %s endpoint %u does not exist", what, endpoint_id);
    return false;
  }
  if (esp_matter::endpoint::is_enabled(endpoint) == enabled)
    return false;
  esp_err_t err = enabled ? esp_matter::endpoint::enable(endpoint) : esp_matter::endpoint::disable(endpoint);
  ESP_LOGI(TAG, "Matter %s endpoint %u %s: %s", what, endpoint_id, enabled ? "enabled" : "disabled",
           esp_err_to_name(err));
  return enabled;
}
#endif

#ifdef USE_MATTER_LOCK_CONTACT
// Last value of the contact sensor, also while its endpoint is disabled. CHIP thread only. The cluster object survives
// that with its old value, enabling the endpoint only registers it again.
static bool contact_closed = false;

// Runs on the CHIP thread. context = endpoint << 8 | closed
static void write_contact_state(intptr_t context) {
  contact_closed = (context & 0xFF) != 0;
  auto *endpoint = esp_matter::endpoint::get(static_cast<uint16_t>(context >> 8));
  if (endpoint == nullptr || !esp_matter::endpoint::is_enabled(endpoint))
    return;  // write_contact_enabled sets it later
  auto *cluster =
      chip::app::Clusters::BooleanState::FindClusterOnEndpoint(static_cast<chip::EndpointId>(context >> 8));
  if (cluster == nullptr) {
    ESP_LOGW(TAG, "No contact_sensor on endpoint %d", (int) (context >> 8));
    return;
  }
  cluster->SetStateValue(contact_closed);
  ESP_LOGI(TAG, "Matter contact sensor: %s", cluster->GetStateValue() ? "closed" : "open");
}

// Runs on the CHIP thread. context = endpoint << 8 | enabled
static void write_contact_enabled(intptr_t context) {
  if (!set_endpoint_enabled(context, "contact"))
    return;
  const intptr_t endpoint_context = context & ~static_cast<intptr_t>(0xFF);
  write_contact_state(endpoint_context | contact_closed);
#ifdef USE_MATTER_LOCK_CONTACT_BATTERY
  init_battery(endpoint_context);
  write_battery(endpoint_context | contact_battery);
#endif
}
#endif

#ifdef USE_MATTER_LOCK_DOORBELL
static uint8_t doorbell_position = 0;  // last one, also while the endpoint is disabled. CHIP thread only  // NOLINT

// CHIP thread only. nullptr without a generic_switch on the endpoint
static chip::app::Clusters::SwitchCluster *write_doorbell_position(chip::EndpointId endpoint, uint8_t position) {
  auto *cluster = chip::app::Clusters::Switch::FindClusterOnEndpoint(endpoint);
  if (cluster == nullptr || cluster->SetCurrentPosition(position) != CHIP_NO_ERROR)
    ESP_LOGW(TAG, "Could not set the doorbell position on endpoint %u", endpoint);
  return cluster;
}

// Runs on the CHIP thread. context = endpoint << 8 | doorbell::DOWN | doorbell::RING
static void write_doorbell(intptr_t context) {
  auto endpoint_id = static_cast<chip::EndpointId>(context >> 8);
  const bool ring = (context & doorbell::RING) != 0;
  doorbell_position = context & doorbell::DOWN;
  auto *endpoint = esp_matter::endpoint::get(endpoint_id);
  if (endpoint == nullptr || !esp_matter::endpoint::is_enabled(endpoint))
    return;  // write_doorbell_enabled sets the position later
  auto *cluster = write_doorbell_position(endpoint_id, ring ? doorbell::DOWN : doorbell_position);
  if (!ring || cluster == nullptr)
    return;
  const bool ok = cluster->OnInitialPress(doorbell::DOWN).has_value();
  ESP_LOGI(TAG, "Matter doorbell: InitialPress %s", ok ? "ok" : "FAILED");
  if (doorbell_position != doorbell::DOWN)  // already released, only after a retry
    write_doorbell_position(endpoint_id, doorbell_position);
}

// Runs on the CHIP thread. context = endpoint << 8 | enabled
static void write_doorbell_enabled(intptr_t context) {
  if (set_endpoint_enabled(context, "doorbell"))
    write_doorbell_position(static_cast<chip::EndpointId>(context >> 8), doorbell_position);  // no event
}
#endif

#ifdef USE_MATTER_LOCK_OUTLET
namespace OnOff = chip::app::Clusters::OnOff;

// Whether OnOff holds the real state. Before, the SDK sets it by itself: to the one before the restart or to what a
// controller has stored as StartUpOnOff. Neither may switch the outlet, which has its own restore_mode. CHIP thread only.
static bool outlet_reported = false;  // NOLINT

static void write_outlet(intptr_t context) {
  esp_matter_attr_val_t value = esp_matter_bool((context & 0xFF) != 0);
  // report() and not update(), which would call on_attribute_update
  esp_err_t err = esp_matter::attribute::report(static_cast<uint16_t>(context >> 8), OnOff::Id,
                                                OnOff::Attributes::OnOff::Id, &value);
  outlet_reported = true;
  if (err != ESP_OK)
    ESP_LOGW(TAG, "Could not report the outlet: %s", esp_err_to_name(err));
}

// Commands, scenes and timers of the SDK all end in a new value of OnOff
static esp_err_t on_attribute_update(esp_matter::attribute::callback_type_t type, uint16_t endpoint, uint32_t cluster,
                                     uint32_t attribute, esp_matter_attr_val_t *value, void * /* priv_data */) {
  if (type == esp_matter::attribute::POST_UPDATE && endpoint == outlet_endpoint() && cluster == OnOff::Id &&
      attribute == OnOff::Attributes::OnOff::Id && outlet_reported)
    global_matter_lock->handle_outlet(value->val.b);
  return ESP_OK;
}
#endif

static bool schedule(chip::DeviceLayer::AsyncWorkFunct work, uint16_t endpoint, intptr_t value, const char *what) {
  CHIP_ERROR err = chip::DeviceLayer::PlatformMgr().ScheduleWork(work, (static_cast<intptr_t>(endpoint) << 8) | value);
  if (err != CHIP_NO_ERROR)
    ESP_LOGW(TAG, "Could not schedule the %s update", what);
  return err == CHIP_NO_ERROR;
}

void MatterLock::setup() {
  global_matter_lock = this;
  this->lock_->add_on_state_callback([this](lock::LockState state) {
    this->update_relock_();  // first: report_ asks whether this was the automatic locking
    this->report_(state);
  });
#ifdef USE_MATTER_LOCK_DOOR
  // The full state callback also reports when the state becomes unknown (invalidate_state).
  this->door_sensor_->add_full_state_callback([this](optional<bool> /* previous */, optional<bool> current) {
    this->update_relock_();
    this->report_door_(current, true);
  });
#endif
#ifdef USE_MATTER_LOCK_DOOR_SHELLY
  // The state may be the same as before the pause of the scan, then the callback above is not called.
  this->door_shelly_->add_on_door_current_callback([this]() { this->update_relock_(); });
#endif
#ifdef USE_MATTER_LOCK_LOW_BATTERY
  this->low_battery_->add_on_state_callback(
      [this](const std::string & /* state */) { this->update_(pending::Item::LOW_BATTERY); });
#endif
#ifdef USE_MATTER_LOCK_CONTACT_BATTERY
  this->contact_battery_->add_on_state_callback(
      [this](float /* state */) { this->update_(pending::Item::CONTACT_BATTERY); });
#endif
#ifdef USE_MATTER_LOCK_DOORBELL
  this->doorbell_->add_full_state_callback(
      [this](optional<bool> /* previous */, optional<bool> /* current */) { this->report_doorbell_(); });
#endif
#ifdef USE_MATTER_LOCK_OUTLET
  this->outlet_->add_on_state_callback([this](bool /* state */) { this->update_(pending::Item::OUTLET_STATE); });
#endif
#ifdef USE_MATTER_LOCK_OUTLET_METER
  for (uint8_t i = 0; i < outlet::METER_COUNT; i++) {
    if (this->outlet_meters_[i] == nullptr)
      continue;
    const auto meter = static_cast<outlet::Meter>(i);
    enable_meter(meter);
    this->outlet_meters_[i]->add_on_state_callback([this, meter](float /* state */) { this->report_meter_(meter); });
    this->report_meter_(meter);
  }
#endif
}

void MatterLock::loop() {
  if (this->started_) {
    // Only enabled during a countdown and while updates are pending
    if (this->relock_.running())
      this->loop_relock_();
    this->pending_.retry(millis(), [this](pending::Item item) { return this->hand_over_(item); });
    if (!this->relock_.running() && !this->pending_.any())
      this->disable_loop();
    return;
  }
  // Push the current state once Matter runs. is_started() becomes true only after esp_matter::start() has
  // finished Server::Init, which runs the cluster init callbacks (InitServer sets LockState to null) synchronously.
  if (!esp_matter::is_started())
    return;
  this->started_ = true;
  this->report_(this->lock_->state);
  this->update_(pending::Item::AUTO_RELOCK_TIME);
#ifdef USE_MATTER_LOCK_CONTACT
  this->update_(pending::Item::CONTACT_ENABLED);  // normally done already, see emberAfDoorLockClusterInitCallback
#endif
#ifdef USE_MATTER_LOCK_DOORBELL
  this->update_(pending::Item::DOORBELL_ENABLED);  // as above
  // The first state never rings, see doorbell.h
  if (this->doorbell_->has_state())
    this->report_doorbell_();
#endif
#ifdef USE_MATTER_LOCK_DOOR
  // Also needed while unknown: esp_matter creates DoorState with 0 = open. No event, the door has not moved.
  this->report_door_(this->door_sensor_->has_state() ? optional<bool>(this->door_sensor_->state) : optional<bool>(),
                     false);
#endif
#ifdef USE_MATTER_LOCK_LOW_BATTERY
  this->update_(pending::Item::LOW_BATTERY);
#endif
#ifdef USE_MATTER_LOCK_CONTACT_BATTERY
  this->update_(pending::Item::CONTACT_BATTERY);
#endif
#ifdef USE_MATTER_LOCK_OUTLET
  this->update_(pending::Item::OUTLET_STATE);
#endif
#ifdef USE_MATTER_LOCK_OUTLET_METER
  this->update_(pending::Item::OUTLET_POWER);
  this->update_(pending::Item::OUTLET_ENERGY);
#endif
  // The countdown may be running already, if AutoRelockTime has been written since the start
  if (!this->relock_.running() && !this->pending_.any())
    this->disable_loop();
}

void MatterLock::update_(pending::Item item) {
  if (!this->started_)
    return;  // loop() does all of them after the start
  this->pending_.update(item, millis(), [this](pending::Item next) { return this->hand_over_(next); });
  if (this->pending_.any())
    this->enable_loop();
}

bool MatterLock::hand_over_(pending::Item item) {
  switch (item) {
    case pending::Item::LOCK_STATE:
      return schedule(this->lock_automatic_ ? write_lock_state<OperationSourceEnum::kAuto>
                                            : write_lock_state<OperationSourceEnum::kUnspecified>,
                      ENDPOINT_LOCK, this->lock_state_, "LockState");
    case pending::Item::AUTO_RELOCK_TIME:
      return schedule(load_auto_relock_time, ENDPOINT_LOCK, 0, "AutoRelockTime");
#ifdef USE_MATTER_LOCK_DOOR
    case pending::Item::DOOR_STATE: {
      intptr_t value = STATE_NULL;
      if (this->door_sensor_->has_state())
        value = static_cast<intptr_t>(this->door_sensor_->state ? DoorStateEnum::kDoorOpen
                                                                : DoorStateEnum::kDoorClosed);
      if (!schedule(this->door_event_ ? write_door_state<true> : write_door_state<false>, ENDPOINT_LOCK, value,
                    "DoorState"))
        return false;
      this->door_event_ = false;
      return true;
    }
#endif
#ifdef USE_MATTER_LOCK_CONTACT
    case pending::Item::CONTACT_STATE:
      // BooleanState has no null: true = closed, false = open and also unknown
      return schedule(write_contact_state, ENDPOINT_CONTACT,
                      this->door_sensor_->has_state() && !this->door_sensor_->state, "contact state");
    case pending::Item::CONTACT_ENABLED:
      if (!this->apply_contact_enabled())
        return false;
#ifdef USE_MATTER_LOCK_CONTACT_BATTERY
      // Enabling the endpoint also reports its battery
      if (this->contact_enabled_ && !this->contact_applied_)
        this->contact_battery_time_ = millis();
      this->contact_applied_ = this->contact_enabled_;
#endif
      return true;
#endif
#ifdef USE_MATTER_LOCK_LOW_BATTERY
    case pending::Item::LOW_BATTERY_INIT:
      return schedule(init_battery, ENDPOINT_LOCK, 0, "lock battery");
    case pending::Item::LOW_BATTERY: {
#ifdef USE_MATTER_LOCK_BATTERY_PERCENT
      const bool percent = this->battery_percent_;
      const uint8_t value = battery::estimate_percent(battery::from_text(this->low_battery_->state), percent);
      if (value == this->low_battery_reported_ && this->battery_percent_reported_ == percent)
        return true;
      const uint32_t now = millis();
      const uint32_t delay = battery::report_delay(this->low_battery_reported_, value, now - this->low_battery_time_);
      if (delay != 0) {  // as for CONTACT_BATTERY
        this->set_timeout("low_battery", delay, [this]() { this->update_(pending::Item::LOW_BATTERY); });
        return true;
      }
      if (!schedule(percent ? write_low_battery<true> : write_low_battery<false>, ENDPOINT_LOCK, value, "lock battery"))
        return false;
      this->battery_percent_reported_ = percent;
      this->low_battery_time_ = now;
#else
      const uint8_t value = battery::from_text(this->low_battery_->state);
      if (value == this->low_battery_reported_)
        return true;
      if (!schedule(write_battery, ENDPOINT_LOCK, value, "lock battery"))
        return false;
#endif
      this->low_battery_reported_ = value;
      return true;
    }
#endif
#ifdef USE_MATTER_LOCK_CONTACT_BATTERY
    case pending::Item::CONTACT_BATTERY_INIT:
      return schedule(init_battery, ENDPOINT_CONTACT, 0, "door sensor battery");
    case pending::Item::CONTACT_BATTERY: {
      const uint8_t value = battery::from_percent(this->contact_battery_->state);
      if (value == this->contact_battery_reported_)
        return true;
      const uint32_t now = millis();
      const uint32_t delay =
          battery::report_delay(this->contact_battery_reported_, value, now - this->contact_battery_time_);
      if (delay != 0) {
        // With the value of that moment, which may be the reported one again
        this->set_timeout("contact_battery", delay, [this]() { this->update_(pending::Item::CONTACT_BATTERY); });
        return true;
      }
      if (!schedule(write_contact_battery, ENDPOINT_CONTACT, value, "door sensor battery"))
        return false;
      this->contact_battery_reported_ = value;
      this->contact_battery_time_ = now;
      return true;
    }
#endif
#ifdef USE_MATTER_LOCK_DOORBELL
    case pending::Item::DOORBELL_ENABLED:
      return this->apply_doorbell_enabled();
    case pending::Item::DOORBELL: {
      const uint8_t value = this->doorbell_button_.value(millis());
      if (!schedule(write_doorbell, ENDPOINT_DOORBELL, value, "doorbell"))
        return false;
      if (this->doorbell_button_.handed_over(value))
        ESP_LOGW(TAG, "Dropped a doorbell press, it would have rung too late");
      return true;
    }
#endif
#ifdef USE_MATTER_LOCK_OUTLET
    case pending::Item::OUTLET_STATE:
      return schedule(write_outlet, outlet_endpoint(), this->outlet_->state, "outlet");
#endif
#ifdef USE_MATTER_LOCK_OUTLET_METER
    case pending::Item::OUTLET_POWER: {
      static constexpr uint8_t ENERGY_BIT = 1U << outlet::ENERGY;
      const uint8_t changed = this->outlet_changed_ & ~ENERGY_BIT;
      if (changed != 0 && !schedule(report_power, ENDPOINT_METER, changed, "outlet power"))
        return false;
      this->outlet_changed_ &= ENERGY_BIT;
      return true;
    }
    case pending::Item::OUTLET_ENERGY:
      if ((this->outlet_changed_ & (1U << outlet::ENERGY)) != 0 &&
          !schedule(report_energy, ENDPOINT_METER, 0, "outlet energy"))
        return false;
      this->outlet_changed_ &= ~(1U << outlet::ENERGY);
      return true;
#endif
    default:
      return true;
  }
}

void MatterLock::report_(lock::LockState state) {
  intptr_t value = to_matter(state);
  ESP_LOGD(TAG, "Lock state %s -> LockState %d", LOG_STR_ARG(lock::lock_state_to_string(state)), (int) value);
  const bool automatic = this->relock_.take_automatic();
  if (value == STATE_KEEP)
    return;
  this->lock_state_ = value;
  this->lock_automatic_ = automatic;
  this->update_(pending::Item::LOCK_STATE);
}

void MatterLock::set_auto_relock_time(uint32_t seconds) {
  // Hand over to the ESPHome main loop, as in handle_command
  this->defer([this, seconds]() {
    this->auto_relock_time_ = seconds;
    this->update_relock_();
  });
}

void MatterLock::update_relock_() {
  auto door = auto_relock::Door::NO_SENSOR;
#ifdef USE_MATTER_LOCK_DOOR
  if (!this->door_sensor_->has_state()) {
    door = auto_relock::Door::UNKNOWN;
  } else if (this->door_sensor_->state) {
    door = auto_relock::Door::OPEN;
#ifdef USE_MATTER_LOCK_DOOR_SHELLY
  } else if (!this->door_shelly_->door_current()) {
    door = auto_relock::Door::OUTDATED;
#endif
  } else {
    door = auto_relock::Door::CLOSED;
  }
#endif
  this->handle_relock_(
      this->relock_.update(millis_64(), this->auto_relock_time_, to_relock(this->lock_->state), door));
}

// Not in the callbacks: lock() must not run inside a state callback of the lock.
void MatterLock::loop_relock_() {
  this->update_relock_();
  const uint64_t now = millis_64();
  if (!this->relock_.due(now))
    return;
  if (this->auto_relock_condition_ == nullptr || this->auto_relock_condition_()) {
    ESP_LOGI(TAG, "Automatic locking: locking now");
    this->relock_.attempt(now);
    this->lock_->lock();
  } else if (!this->auto_relock_waiting_) {
    ESP_LOGI(TAG, "Automatic locking is due, waiting for auto_relock_condition");
    this->auto_relock_waiting_ = true;
  }
}

void MatterLock::unlock_requested() { this->handle_relock_(this->relock_.unlock_command(millis_64())); }

void MatterLock::handle_relock_(auto_relock::Change change) {
  switch (change) {
    case auto_relock::Change::STARTED:
      ESP_LOGI(TAG, "Automatic locking in %" PRIu32 " s", this->relock_.delay_s());
      this->auto_relock_waiting_ = false;
      this->enable_loop();
      break;
    case auto_relock::Change::CANCELLED:
      ESP_LOGI(TAG, "Automatic locking cancelled: %s", this->relock_.blocker());
      break;
    case auto_relock::Change::GAVE_UP:
      ESP_LOGW(TAG, "Automatic locking has failed %u times, giving up. The door is NOT locked",
               auto_relock::MAX_ATTEMPTS);
      break;
    case auto_relock::Change::NONE:
      break;
  }
}

#ifdef USE_MATTER_LOCK_DOOR
void MatterLock::report_door_(optional<bool> open, bool send_event) {
  ESP_LOGD(TAG, "Door sensor %s", ONOFFMAYBE(open));
  if (!this->started_)
    return;
  this->door_event_ |= send_event;
  this->update_(pending::Item::DOOR_STATE);
#ifdef USE_MATTER_LOCK_CONTACT
  this->update_(pending::Item::CONTACT_STATE);
#endif
}
#endif

#ifdef USE_MATTER_LOCK_DOORBELL
void MatterLock::report_doorbell_() {
  if (!this->started_)
    return;
  auto state = doorbell::State::UNKNOWN;
  if (this->doorbell_->has_state())
    state = this->doorbell_->state ? doorbell::State::PRESSED : doorbell::State::RELEASED;
  this->doorbell_button_.update(state, this->doorbell_enabled_, millis());
  this->update_(pending::Item::DOORBELL);
}

void MatterLock::set_doorbell_enabled(bool enabled) {
  this->doorbell_enabled_ = enabled;
  this->update_(pending::Item::DOORBELL_ENABLED);
}

bool MatterLock::apply_doorbell_enabled() {
  return schedule(write_doorbell_enabled, ENDPOINT_DOORBELL, this->doorbell_enabled_, "doorbell endpoint");
}
#endif

#ifdef USE_MATTER_LOCK_OUTLET
void MatterLock::handle_outlet(bool on) {
  ESP_LOGI(TAG, "Matter switches the outlet %s", ONOFF(on));
  // Hand over to the ESPHome main loop, as in handle_command
  this->defer([this, on]() {
    this->outlet_->control(on);
    // If the switch has not followed, Matter goes back to the real state
    this->set_timeout("outlet", 1000, [this]() { this->update_(pending::Item::OUTLET_STATE); });
  });
}
#endif

#ifdef USE_MATTER_LOCK_OUTLET_METER
void MatterLock::report_meter_(outlet::Meter meter) {
  const sensor::Sensor *sensor = this->outlet_meters_[meter];
  float value = sensor->state;
  if (meter == outlet::ENERGY && sensor->get_unit_of_measurement_ref() == "kWh")
    value *= 1000.0f;
  if (!set_meter(meter, outlet::to_steps(meter, value)))
    return;
  // The values change all the time: Matter hears of them together, after a while. Bits are set as long as a report is
  // on its way.
  static constexpr uint8_t ENERGY_BIT = 1U << outlet::ENERGY;
  const uint8_t bit = 1U << meter;
  const uint8_t waiting = this->outlet_changed_ & (meter == outlet::ENERGY ? ENERGY_BIT : ~ENERGY_BIT);
  this->outlet_changed_ |= bit;
  if (waiting != 0)
    return;
  if (meter == outlet::ENERGY) {
    this->set_timeout("outlet_energy", outlet::ENERGY_INTERVAL_MS,
                      [this]() { this->update_(pending::Item::OUTLET_ENERGY); });
  } else {
    this->set_timeout("outlet_power", outlet::POWER_INTERVAL_MS,
                      [this]() { this->update_(pending::Item::OUTLET_POWER); });
  }
}
#endif

void MatterLock::create_batteries() {
  // The values follow in work of its own, when all endpoints are enabled. So this has to be scheduled before
  // apply_contact_enabled.
#ifdef MATTER_LOCK_BATTERY
  auto init = [this](pending::Item item) {
    if (this->hand_over_(item))
      return;
    this->defer([this, item]() {  // pending_ belongs to the main loop
      this->pending_.add(item, millis());
      this->enable_loop();
    });
  };
#endif
#ifdef USE_MATTER_LOCK_LOW_BATTERY
  init(pending::Item::LOW_BATTERY_INIT);
#endif
#ifdef USE_MATTER_LOCK_BATTERY_PERCENT
  if (this->battery_percent_)  // here already, before any controller can read the AttributeList
    create_battery_percent(ENDPOINT_LOCK);
#endif
#ifdef USE_MATTER_LOCK_CONTACT_BATTERY
  create_battery_percent(ENDPOINT_CONTACT);
  init(pending::Item::CONTACT_BATTERY_INIT);
#endif
}

#ifdef USE_MATTER_LOCK_BATTERY_PERCENT
void MatterLock::set_battery_percent(bool enabled) {
  this->battery_percent_ = enabled;
  this->update_(pending::Item::LOW_BATTERY);
}
#endif

#ifdef USE_MATTER_LOCK_CONTACT
void MatterLock::set_contact_enabled(bool enabled) {
  this->contact_enabled_ = enabled;
  this->update_(pending::Item::CONTACT_ENABLED);
}

bool MatterLock::apply_contact_enabled() {
  return schedule(write_contact_enabled, ENDPOINT_CONTACT, this->contact_enabled_, "contact endpoint");
}
#endif

bool MatterLock::handle_command(uint16_t endpoint, bool lock) {
  if (endpoint != ENDPOINT_LOCK)
    return false;
  ESP_LOGI(TAG, "Matter %s command on endpoint %u", lock ? "LockDoor" : "UnlockDoor", endpoint);
  // After this returns the SDK starts its relock timer of at least 1 s (UnlockDoor with AutoRelockTime,
  // UnlockWithTimeout). Timers run in the order of their due time, so this one, due now, always comes first and
  // cancels it, no matter how long the CHIP thread is busy in between.
  CHIP_ERROR timer_err = chip::DeviceLayer::SystemLayer().StartTimer(chip::System::Clock::kZero, cancel_relock,
                                                                     relock_context(ENDPOINT_LOCK));
  if (timer_err != CHIP_NO_ERROR)
    ESP_LOGW(TAG, "Could not schedule cancelling the relock timer");
  // Called on the CHIP thread: hand over to the ESPHome main loop (defer is thread safe)
  this->defer([this, lock]() {
    if (lock) {
      this->relock_.forget_automatic();
      this->lock_->lock();
      return;
    }
    this->unlock_requested();
    if (this->pull_latch_ && this->lock_->traits.get_supports_open()) {
      this->lock_->open();
    } else {
      // open() of a lock without support for it only logs, so the command would do nothing
      if (this->pull_latch_)
        ESP_LOGW(TAG, "The lock does not support open, unlocking only");
      this->lock_->unlock();
    }
  });
  return true;
}

void MatterLock::dump_config() {
  ESP_LOGCONFIG(TAG, "Matter lock:");
#ifdef USE_MATTER_LOCK_DOOR
  LOG_BINARY_SENSOR("  ", "Door sensor", this->door_sensor_);
#endif
#ifdef USE_MATTER_LOCK_CONTACT
  ESP_LOGCONFIG(TAG, "  Contact sensor: %s", ONOFF(this->contact_enabled_));
#endif
#ifdef USE_MATTER_LOCK_LOW_BATTERY
  LOG_TEXT_SENSOR("  ", "Lock battery", this->low_battery_);
#endif
#ifdef USE_MATTER_LOCK_BATTERY_PERCENT
  ESP_LOGCONFIG(TAG, "  Estimated percentage of the lock battery: %s", ONOFF(this->battery_percent_));
#endif
#ifdef USE_MATTER_LOCK_CONTACT_BATTERY
  LOG_SENSOR("  ", "Door sensor battery", this->contact_battery_);
#endif
#ifdef USE_MATTER_LOCK_DOORBELL
  LOG_BINARY_SENSOR("  ", "Doorbell", this->doorbell_);
#endif
#ifdef USE_MATTER_LOCK_OUTLET
  LOG_SWITCH("  ", "Outlet", this->outlet_);
#endif
#ifdef USE_MATTER_LOCK_OUTLET_METER
  LOG_SENSOR("  ", "Outlet power", this->outlet_meters_[outlet::POWER]);
  LOG_SENSOR("  ", "Outlet energy", this->outlet_meters_[outlet::ENERGY]);
  LOG_SENSOR("  ", "Outlet voltage", this->outlet_meters_[outlet::VOLTAGE]);
  LOG_SENSOR("  ", "Outlet current", this->outlet_meters_[outlet::CURRENT]);
#endif
}

#ifdef USE_MATTER_LOCK_SWITCH
void MatterLockSwitch::dump_config() { LOG_SWITCH("", "Matter lock switch", this); }
#endif

// emberAfWriteAttribute of esp_matter 1.6.1 (data_model_provider/esp_matter_ember_stubs.cpp) reports a changed value,
// but does not raise the data version of its cluster, so an app that subscribes again with the version it knows would
// not get the new value. This raises it with every reported change and can go once the SDK does so itself. Writes that
// raise it already, e.g. those of an app, then raise it twice, which does no harm.
// Only for clusters whose version esp_matter keeps. Known gap of the SDK: the Descriptor has its own and does not raise
// it for the PartsList when the contact or doorbell endpoint is switched on or off. No clean way to do that from here.
class DataVersionListener : public chip::app::DataModel::AttributeChangeListener {
 public:
  void OnAttributeChanged(const chip::app::ConcreteAttributePath &path,
                          chip::app::DataModel::AttributeChangeType /* type */) override {
    // Soon enough: the report is not built here, but in later work of the CHIP thread
    auto *cluster = esp_matter::cluster::get(path.mEndpointId, path.mClusterId);
    if (cluster != nullptr)
      esp_matter::cluster::increase_data_version(cluster);
  }
};
static DataVersionListener data_version_listener;  // NOLINT

// Called on the CHIP thread, inside esp_matter::start()
void on_cluster_init(chip::EndpointId endpoint) {
  if (global_matter_lock == nullptr || endpoint != ENDPOINT_LOCK)
    return;
  auto &provider = esp_matter::data_model::provider::get_instance();
  provider.UnregisterAttributeChangeListener(data_version_listener);  // twice in the list would be an endless loop
  provider.RegisterAttributeChangeListener(data_version_listener);
  // Not via door_lock::attribute::create_auto_relock_time: that one does not survive a restart. A stored value is
  // loaded here. esp_matter builds the AttributeList from the attributes of the cluster whenever it is read.
  auto *cluster = esp_matter::cluster::get(endpoint, chip::app::Clusters::DoorLock::Id);
  if (cluster == nullptr ||
      esp_matter::attribute::create(cluster, Attributes::AutoRelockTime::Id,
                                    esp_matter::ATTRIBUTE_FLAG_WRITABLE | esp_matter::ATTRIBUTE_FLAG_NONVOLATILE,
                                    esp_matter_uint32(0)) == nullptr)
    ESP_LOGW(TAG, "Could not create AutoRelockTime");
#ifdef USE_MATTER_LOCK_OUTLET
  esp_matter::attribute::set_callback(on_attribute_update);
#endif
  global_matter_lock->create_batteries();
#ifdef USE_MATTER_LOCK_CONTACT
  global_matter_lock->apply_contact_enabled();
#endif
#ifdef USE_MATTER_LOCK_DOORBELL
  global_matter_lock->apply_doorbell_enabled();
#endif
}

// Called on the CHIP thread when a controller writes it
void on_auto_relock_time(chip::EndpointId endpoint, uint32_t seconds) {
  ESP_LOGI(TAG, "Matter AutoRelockTime set to %" PRIu32 " s", seconds);
  if (global_matter_lock != nullptr && endpoint == ENDPOINT_LOCK)
    global_matter_lock->set_auto_relock_time(seconds);
}

// Should never run. The SDK has just set LockState to locked although nothing was locked. Written back in the same
// timer callback, that is before the next report to the controllers (only the LockOperation event is already logged).
void on_auto_relock(chip::EndpointId endpoint) {
  ESP_LOGW(TAG, "SDK relock timer has run without locking the door, restoring the real LockState");
  write_lock_state<OperationSourceEnum::kUnspecified>((static_cast<intptr_t>(endpoint) << 8) | last_lock_state);
}

bool forward_command(uint16_t endpoint, bool lock, OperationErrorEnum &err) {
  if (global_matter_lock != nullptr && global_matter_lock->handle_command(endpoint, lock))
    return true;
  err = OperationErrorEnum::kUnspecified;
  return false;
}

}  // namespace esphome::matter_lock

bool emberAfPluginDoorLockOnDoorLockCommand(chip::EndpointId endpointId, const Nullable<chip::FabricIndex> &fabricIdx,
                                            const Nullable<chip::NodeId> &nodeId,
                                            const Optional<chip::ByteSpan> &pinCode, OperationErrorEnum &err) {
  return esphome::matter_lock::forward_command(endpointId, true, err);
}

bool emberAfPluginDoorLockOnDoorUnlockCommand(chip::EndpointId endpointId, const Nullable<chip::FabricIndex> &fabricIdx,
                                              const Nullable<chip::NodeId> &nodeId,
                                              const Optional<chip::ByteSpan> &pinCode, OperationErrorEnum &err) {
  return esphome::matter_lock::forward_command(endpointId, false, err);
}

void emberAfDoorLockClusterInitCallback(chip::EndpointId endpoint) {
  DoorLockServer::Instance().InitServer(endpoint);
  // esp_matter::start() runs Server::Init (which calls this) and then enables all endpoints, in one work item of the
  // CHIP thread. Work scheduled here therefore runs right after that, before any controller can read the PartsList.
  esphome::matter_lock::on_cluster_init(endpoint);
}

chip::Protocols::InteractionModel::Status emberAfPluginDoorLockOnAutoRelockTimeChange(chip::EndpointId endpointId,
                                                                                      uint32_t newTime) {
  esphome::matter_lock::on_auto_relock_time(endpointId, newTime);
  return chip::Protocols::InteractionModel::Status::Success;
}

void emberAfPluginDoorLockOnAutoRelock(chip::EndpointId endpointId) {
  esphome::matter_lock::on_auto_relock(endpointId);
}
