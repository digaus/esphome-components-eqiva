#include "outlet_meter.h"
#ifdef USE_MATTER_LOCK_OUTLET_METER

#include "esphome/core/log.h"
#include "matter_node.h"

#include <app/clusters/electrical-energy-measurement-server/ElectricalEnergyMeasurementDelegate.h>
#include <app/clusters/electrical-power-measurement-server/ElectricalPowerMeasurementCluster.h>
#include <app/clusters/power-topology-server/PowerTopologyDelegate.h>
#include <app/server-cluster/ServerClusterInterfaceRegistry.h>
#include <data_model_provider/clusters/electrical_energy_measurement/integration.h>
#include <esp_matter_data_model_provider.h>

#include <atomic>

namespace esphome::matter_lock {

static const char *const TAG = "matter_lock.meter";

namespace Energy = chip::app::Clusters::ElectricalEnergyMeasurement;
namespace Power = chip::app::Clusters::ElectricalPowerMeasurement;
namespace Topology = chip::app::Clusters::PowerTopology;
using Power::MeasurementTypeEnum;
using chip::app::DataModel::Nullable;
// The same types as those of the energy cluster
using Accuracy = Power::Structs::MeasurementAccuracyStruct::Type;
using AccuracyRange = Power::Structs::MeasurementAccuracyRangeStruct::Type;

static uint8_t enabled_meters = 0;  // bits; does not change any more when Matter starts  // NOLINT
// Written on the main loop, read on the CHIP thread
static std::atomic<int32_t> meters[outlet::METER_COUNT] = {  // NOLINT
    outlet::UNKNOWN, outlet::UNKNOWN, outlet::UNKNOWN, outlet::UNKNOWN};

void enable_meter(outlet::Meter meter) { enabled_meters |= 1U << meter; }

static bool is_enabled(outlet::Meter meter) { return (enabled_meters & (1U << meter)) != 0; }

bool set_meter(outlet::Meter meter, int32_t steps) {
  if (meters[meter].load() == steps)
    return false;
  meters[meter].store(steps);
  return true;
}

static Nullable<int64_t> get_meter(outlet::Meter meter) {
  const int32_t steps = meters[meter].load();
  return steps == outlet::UNKNOWN ? Nullable<int64_t>() : Nullable<int64_t>(outlet::to_matter(meter, steps));
}

// 5 %: what the measuring chips of plugs reach without being calibrated one by one.
// `range` has to live as long as the result, which only points to it.
static Accuracy make_accuracy(outlet::Meter meter, AccuracyRange &range) {
  const outlet::Unit &unit = outlet::UNITS[meter];
  range.rangeMin = outlet::to_matter(meter, unit.minimum);
  range.rangeMax = outlet::to_matter(meter, unit.maximum);
  range.percentMax = chip::MakeOptional(static_cast<chip::Percent100ths>(500));
  Accuracy accuracy;
  switch (meter) {
    case outlet::VOLTAGE:
      accuracy.measurementType = MeasurementTypeEnum::kRMSVoltage;
      break;
    case outlet::CURRENT:
      accuracy.measurementType = MeasurementTypeEnum::kRMSCurrent;
      break;
    case outlet::ENERGY:
      accuracy.measurementType = MeasurementTypeEnum::kElectricalEnergy;
      break;
    default:
      accuracy.measurementType = MeasurementTypeEnum::kActivePower;
      break;
  }
  accuracy.measured = true;
  accuracy.minMeasuredValue = range.rangeMin;
  accuracy.maxMeasuredValue = range.rangeMax;
  accuracy.accuracyRanges = chip::app::DataModel::List<const AccuracyRange>(&range, 1);
  return accuracy;
}

// The values belong to the endpoint of the outlet
class TopologyDelegate : public Topology::Delegate {
 public:
  CHIP_ERROR GetAvailableEndpointAtIndex(size_t index, chip::EndpointId &endpoint) override {
    if (index != 0)
      return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
    endpoint = outlet_endpoint();
    return CHIP_NO_ERROR;
  }
  CHIP_ERROR GetActiveEndpointAtIndex(size_t /* index */, chip::EndpointId & /* endpoint */) override {
    return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;  // only for a topology that changes
  }
};

class PowerDelegate : public Power::Delegate {
 public:
  Power::PowerModeEnum GetPowerMode() override { return Power::PowerModeEnum::kAc; }
  uint8_t GetNumberOfMeasurementTypes() override {
    return is_enabled(outlet::POWER) + is_enabled(outlet::VOLTAGE) + is_enabled(outlet::CURRENT);
  }

  CHIP_ERROR StartAccuracyRead() override { return CHIP_NO_ERROR; }
  CHIP_ERROR GetAccuracyByIndex(uint8_t index, Accuracy &accuracy) override {
    for (auto meter : {outlet::POWER, outlet::VOLTAGE, outlet::CURRENT}) {
      if (!is_enabled(meter))
        continue;
      if (index-- == 0) {
        accuracy = make_accuracy(meter, this->range_);
        return CHIP_NO_ERROR;
      }
    }
    return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
  }
  CHIP_ERROR EndAccuracyRead() override { return CHIP_NO_ERROR; }

  Nullable<int64_t> GetActivePower() override { return get_meter(outlet::POWER); }
  Nullable<int64_t> GetRMSVoltage() override { return get_meter(outlet::VOLTAGE); }
  Nullable<int64_t> GetRMSCurrent() override { return get_meter(outlet::CURRENT); }

  // Not measured
  CHIP_ERROR StartRangesRead() override { return CHIP_NO_ERROR; }
  CHIP_ERROR GetRangeByIndex(uint8_t, Power::Structs::MeasurementRangeStruct::Type &) override {
    return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
  }
  CHIP_ERROR EndRangesRead() override { return CHIP_NO_ERROR; }
  CHIP_ERROR StartHarmonicCurrentsRead() override { return CHIP_NO_ERROR; }
  CHIP_ERROR GetHarmonicCurrentsByIndex(uint8_t, Power::Structs::HarmonicMeasurementStruct::Type &) override {
    return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
  }
  CHIP_ERROR EndHarmonicCurrentsRead() override { return CHIP_NO_ERROR; }
  CHIP_ERROR StartHarmonicPhasesRead() override { return CHIP_NO_ERROR; }
  CHIP_ERROR GetHarmonicPhasesByIndex(uint8_t, Power::Structs::HarmonicMeasurementStruct::Type &) override {
    return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
  }
  CHIP_ERROR EndHarmonicPhasesRead() override { return CHIP_NO_ERROR; }
  Nullable<int64_t> GetVoltage() override { return {}; }
  Nullable<int64_t> GetActiveCurrent() override { return {}; }
  Nullable<int64_t> GetReactiveCurrent() override { return {}; }
  Nullable<int64_t> GetApparentCurrent() override { return {}; }
  Nullable<int64_t> GetReactivePower() override { return {}; }
  Nullable<int64_t> GetApparentPower() override { return {}; }
  Nullable<int64_t> GetRMSPower() override { return {}; }
  Nullable<int64_t> GetFrequency() override { return {}; }
  Nullable<int64_t> GetPowerFactor() override { return {}; }
  Nullable<int64_t> GetNeutralCurrent() override { return {}; }

 protected:
  AccuracyRange range_;
};

class EnergyDelegate : public Energy::Delegate {
 public:
  Nullable<int64_t> GetCumulativeEnergyImported() override { return get_meter(outlet::ENERGY); }
  Nullable<int64_t> GetCumulativeEnergyExported() override { return {}; }
  Nullable<int64_t> GetPeriodicEnergyImported() override { return {}; }
  Nullable<int64_t> GetPeriodicEnergyExported() override { return {}; }
};

// The SDK creates this cluster by itself if it gets a delegate, but hides it. Without it nobody can raise its data
// version, and an app that subscribes again with the version it knows would keep the old values.
class PowerCluster : public Power::ElectricalPowerMeasurementCluster {
 public:
  using Power::ElectricalPowerMeasurementCluster::ElectricalPowerMeasurementCluster;
  using chip::app::DefaultServerCluster::NotifyAttributeChanged;
};

static TopologyDelegate topology_delegate;  // NOLINT
static PowerDelegate power_delegate;        // NOLINT
static EnergyDelegate energy_delegate;      // NOLINT
static chip::app::LazyRegisteredServerCluster<PowerCluster> power_cluster;  // NOLINT
static esp_matter::cluster::initialization_callback_t init_energy_of_sdk = nullptr;  // NOLINT

// The init functions run on the CHIP thread, inside esp_matter::start()
static void init_power(uint16_t endpoint) {
  if (!power_cluster.IsConstructed()) {
    PowerCluster::OptionalAttributesSet attributes;
    attributes.Set<Power::Attributes::RMSVoltage::Id>(is_enabled(outlet::VOLTAGE));
    attributes.Set<Power::Attributes::RMSCurrent::Id>(is_enabled(outlet::CURRENT));
    power_cluster.Create(PowerCluster::Config{
        .endpointId = endpoint,
        .delegate = power_delegate,
        .features = chip::BitMask<Power::Feature>(Power::Feature::kAlternatingCurrent),
        .optionalAttributes = attributes,
    });
  }
  CHIP_ERROR err = esp_matter::data_model::provider::get_instance().registry().Register(power_cluster.Registration());
  if (err != CHIP_NO_ERROR)
    ESP_LOGE(TAG, "Could not register the power cluster: %" CHIP_ERROR_FORMAT, err.Format());
}

static void init_energy(uint16_t endpoint) {
  init_energy_of_sdk(endpoint);
  AccuracyRange range;  // is copied
  CHIP_ERROR err = Energy::SetMeasurementAccuracy(endpoint, make_accuracy(outlet::ENERGY, range));
  if (err != CHIP_NO_ERROR)
    ESP_LOGE(TAG, "Could not set up the energy cluster: %" CHIP_ERROR_FORMAT, err.Format());
}

// Replaces the init function of a cluster and returns the one of the SDK
static esp_matter::cluster::initialization_callback_t set_init(esp_matter::endpoint_t *endpoint, uint32_t id,
                                                               esp_matter::cluster::initialization_callback_t init) {
  auto *cluster = esp_matter::cluster::get(endpoint, id);
  if (cluster == nullptr)
    return nullptr;
  auto previous = esp_matter::cluster::get_init_callback(cluster);
  esp_matter::cluster::set_init_and_shutdown_callbacks(cluster, init,
                                                       esp_matter::cluster::get_shutdown_callback(cluster));
  return previous;
}

esp_err_t add_meters(esp_matter::endpoint_t *endpoint) {
  esp_matter::endpoint::electrical_sensor::config_t config{};
  config.power_topology.feature_flags = esp_matter::cluster::power_topology::feature::set_topology::get_id();
  config.power_topology.delegate = &topology_delegate;
  const bool power = is_enabled(outlet::POWER), energy = is_enabled(outlet::ENERGY);
  if (power) {
    config.with_electrical_power_measurement().feature_flags =
        esp_matter::cluster::electrical_power_measurement::feature::alternating_current::get_id();
  }
  if (energy) {
    auto &cluster = config.with_electrical_energy_measurement();
    cluster.feature_flags = esp_matter::cluster::electrical_energy_measurement::feature::imported_energy::get_id() |
                            esp_matter::cluster::electrical_energy_measurement::feature::cumulative_energy::get_id();
    cluster.delegate = &energy_delegate;
  }
  esp_err_t err = esp_matter::endpoint::electrical_sensor::add(endpoint, &config);
  if (err != ESP_OK)
    return err;
  if (power && set_init(endpoint, Power::Id, init_power) == nullptr)
    return ESP_FAIL;
  if (energy && (init_energy_of_sdk = set_init(endpoint, Energy::Id, init_energy)) == nullptr)
    return ESP_FAIL;
  return ESP_OK;
}

void report_power(intptr_t context) {
  if (!power_cluster.IsConstructed())
    return;
  auto &cluster = power_cluster.Cluster();
  if ((context & (1 << outlet::POWER)) != 0)
    cluster.NotifyAttributeChanged(Power::Attributes::ActivePower::Id);
  if ((context & (1 << outlet::VOLTAGE)) != 0 && is_enabled(outlet::VOLTAGE))
    cluster.NotifyAttributeChanged(Power::Attributes::RMSVoltage::Id);
  if ((context & (1 << outlet::CURRENT)) != 0 && is_enabled(outlet::CURRENT))
    cluster.NotifyAttributeChanged(Power::Attributes::RMSCurrent::Id);
}

void report_energy(intptr_t context) {
  auto *cluster = Energy::GetClusterInstance(static_cast<chip::EndpointId>(context >> 8));
  if (cluster != nullptr && !get_meter(outlet::ENERGY).IsNull())
    cluster->GenerateSnapshots();
}

}  // namespace esphome::matter_lock
#endif
