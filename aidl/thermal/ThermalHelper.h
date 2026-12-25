/*
 * SPDX-FileCopyrightText: 2018 The Linux Foundation
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: BSD-3-Clause
 */

#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <set>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <aidl/android/hardware/thermal/CoolingDevice.h>
#include <aidl/android/hardware/thermal/Temperature.h>
#include <aidl/android/hardware/thermal/TemperatureThreshold.h>

#include "utils/config_parser.h"
#include "utils/thermal_files.h"
#include "utils/thermal_watcher.h"

namespace aidl {
namespace android {
namespace hardware {
namespace thermal {
namespace impl {
namespace amlogic {

using NotificationCallback = std::function<void(const std::vector<Temperature>& temps)>;

struct SensorStatus {
    ThrottlingSeverity severity;
    ThrottlingSeverity prev_hot_severity;
    ThrottlingSeverity prev_cold_severity;
};

class ThermalHelper {
  public:
    explicit ThermalHelper(const NotificationCallback& cb);
    ~ThermalHelper() = default;

    bool fillCurrentTemperatures(bool filterType, TemperatureType type,
                                 std::vector<Temperature>* temperatures) const;
    bool fillTemperatureThresholds(bool filterType, TemperatureType type,
                                   std::vector<TemperatureThreshold>* thresholds) const;
    bool fillCurrentCoolingDevices(bool filterType, CoolingType type,
                                   std::vector<CoolingDevice>* coolingdevices) const;

    // Disallow copy and assign.
    ThermalHelper(const ThermalHelper&) = delete;
    void operator=(const ThermalHelper&) = delete;

    bool isInitializedOk() const { return is_initialized_; }

    // Read the temperature of a single sensor.
    bool readTemperature(
            std::string_view sensor_name, Temperature* out,
            std::pair<ThrottlingSeverity, ThrottlingSeverity>* throttling_status = nullptr) const;
    bool readTemperatureThreshold(std::string_view sensor_name, TemperatureThreshold* out) const;
    // Read the value of a single cooling device.
    bool readCoolingDevice(std::string_view cooling_device, CoolingDevice* out) const;
    // Get SensorInfo Map
    const std::map<std::string, SensorInfo>& GetSensorInfoMap() const { return sensor_info_map_; }

  private:
    bool initializeSensorMap(const std::map<std::string, std::string>& path_map);
    bool initializeCoolingDevices(const std::map<std::string, std::string>& path_map);
    bool initializeTrip(const std::map<std::string, std::string>& path_map);

    // For thermal_watcher_'s polling thread
    bool thermalWatcherCallbackFunc(const std::set<std::string>& uevent_sensors);
    // Return hot and cold severity status as std::pair
    std::pair<ThrottlingSeverity, ThrottlingSeverity> getSeverityFromThresholds(
            const ThrottlingArray& hot_thresholds, const ThrottlingArray& cold_thresholds,
            const ThrottlingArray& hot_hysteresis, const ThrottlingArray& cold_hysteresis,
            ThrottlingSeverity prev_hot_severity, ThrottlingSeverity prev_cold_severity,
            float value) const;

    ::android::sp<ThermalWatcher> thermal_watcher_;
    ThermalFiles thermal_sensors_;
    ThermalFiles cooling_devices_;
    bool is_initialized_;
    const NotificationCallback cb_;
    const std::map<std::string, CoolingType> cooling_device_info_map_;
    const std::map<std::string, SensorInfo> sensor_info_map_;

    mutable std::shared_mutex sensor_status_map_mutex_;
    std::map<std::string, SensorStatus> sensor_status_map_;
};

}  // namespace amlogic
}  // namespace impl
}  // namespace thermal
}  // namespace hardware
}  // namespace android
}  // namespace aidl
