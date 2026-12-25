/*
 * SPDX-FileCopyrightText: 2022 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "Thermal.h"

#include <android-base/logging.h>
#include <algorithm>

namespace aidl {
namespace android {
namespace hardware {
namespace thermal {
namespace impl {
namespace amlogic {

using ndk::ScopedAStatus;

namespace {

bool interfacesEqual(const std::shared_ptr<::ndk::ICInterface>& left,
                     const std::shared_ptr<::ndk::ICInterface>& right) {
    if (left == nullptr || right == nullptr || !left->isRemote() || !right->isRemote()) {
        return left == right;
    }
    return left->asBinder() == right->asBinder();
}

}  // namespace

Thermal::Thermal()
    : thermal_helper_(
              std::bind(&Thermal::sendThermalChangedCallback, this, std::placeholders::_1)) {}

ScopedAStatus Thermal::getCoolingDevices(std::vector<CoolingDevice>* out_devices) {
    LOG(VERBOSE) << __func__;
    if (!thermal_helper_.isInitializedOk() ||
        !thermal_helper_.fillCurrentCoolingDevices(false, CoolingType::CPU, out_devices)) {
        return ScopedAStatus::fromExceptionCodeWithMessage(
                EX_ILLEGAL_STATE, "Failed to read thermal cooling devices");
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::getCoolingDevicesWithType(CoolingType in_type,
                                                 std::vector<CoolingDevice>* out_devices) {
    LOG(VERBOSE) << __func__ << " CoolingType: " << static_cast<int32_t>(in_type);
    if (!thermal_helper_.isInitializedOk() ||
        !thermal_helper_.fillCurrentCoolingDevices(true, in_type, out_devices)) {
        return ScopedAStatus::fromExceptionCodeWithMessage(
                EX_ILLEGAL_STATE, "Failed to read thermal cooling devices");
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::getTemperatures(std::vector<Temperature>* out_temperatures) {
    LOG(VERBOSE) << __func__;
    if (!thermal_helper_.isInitializedOk() ||
        !thermal_helper_.fillCurrentTemperatures(false, TemperatureType::CPU, out_temperatures)) {
        return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_STATE,
                                                           "Failed to read thermal sensors");
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::getTemperaturesWithType(TemperatureType in_type,
                                               std::vector<Temperature>* out_temperatures) {
    LOG(VERBOSE) << __func__ << " TemperatureType: " << static_cast<int32_t>(in_type);
    if (!thermal_helper_.isInitializedOk() ||
        !thermal_helper_.fillCurrentTemperatures(true, in_type, out_temperatures)) {
        return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_STATE,
                                                           "Failed to read thermal sensors");
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::getTemperatureThresholds(
        std::vector<TemperatureThreshold>* out_temperatureThresholds) {
    LOG(VERBOSE) << __func__;
    if (!thermal_helper_.isInitializedOk() ||
        !thermal_helper_.fillTemperatureThresholds(false, TemperatureType::CPU,
                                                   out_temperatureThresholds)) {
        return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_STATE,
                                                           "Failed to read thermal thresholds");
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::getTemperatureThresholdsWithType(
        TemperatureType in_type, std::vector<TemperatureThreshold>* out_temperatureThresholds) {
    LOG(VERBOSE) << __func__ << " TemperatureType: " << static_cast<int32_t>(in_type);
    if (!thermal_helper_.isInitializedOk() ||
        !thermal_helper_.fillTemperatureThresholds(true, in_type, out_temperatureThresholds)) {
        return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_STATE,
                                                           "Failed to read thermal thresholds");
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::addThermalChangedCallback(
        const std::shared_ptr<IThermalChangedCallback>& in_callback, bool is_filter_type,
        TemperatureType in_type) {
    if (in_callback == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Invalid nullptr callback");
    }
    {
        std::lock_guard<std::mutex> _lock(thermal_callback_mutex_);
        if (std::any_of(thermal_callbacks_.begin(), thermal_callbacks_.end(),
                        [&](const CallbackSetting& c) {
                            return interfacesEqual(c.callback, in_callback);
                        })) {
            return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                    "Callback already registered");
        }
        thermal_callbacks_.emplace_back(in_callback, is_filter_type, in_type);
        LOG(INFO) << "a callback has been registered to ThermalHAL, isFilter: " << is_filter_type
                  << " Type: " << toString(in_type);
    }

    // Send notification right away for the current throttling status
    std::vector<Temperature> temperatures;
    if (thermal_helper_.isInitializedOk() &&
        thermal_helper_.fillCurrentTemperatures(is_filter_type, in_type, &temperatures)) {
        for (const auto& t : temperatures) {
            if (t.throttlingStatus != ThrottlingSeverity::NONE &&
                thermal_helper_.GetSensorInfoMap().at(t.name).is_monitor) {
                in_callback->notifyThrottling(t);
            }
        }
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::registerThermalChangedCallback(
        const std::shared_ptr<IThermalChangedCallback>& in_callback) {
    LOG(VERBOSE) << __func__ << " IThermalChangedCallback: " << in_callback;
    return addThermalChangedCallback(in_callback, false, TemperatureType::UNKNOWN);
}

ScopedAStatus Thermal::registerThermalChangedCallbackWithType(
        const std::shared_ptr<IThermalChangedCallback>& in_callback, TemperatureType in_type) {
    LOG(VERBOSE) << __func__ << " IThermalChangedCallback: " << in_callback
                 << ", TemperatureType: " << static_cast<int32_t>(in_type);
    return addThermalChangedCallback(in_callback, true, in_type);
}

ScopedAStatus Thermal::unregisterThermalChangedCallback(
        const std::shared_ptr<IThermalChangedCallback>& in_callback) {
    LOG(VERBOSE) << __func__ << " IThermalChangedCallback: " << in_callback;
    if (in_callback == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Invalid nullptr callback");
    }
    {
        std::lock_guard<std::mutex> _lock(thermal_callback_mutex_);
        bool removed = false;
        thermal_callbacks_.erase(
                std::remove_if(thermal_callbacks_.begin(), thermal_callbacks_.end(),
                               [&](const CallbackSetting& c) {
                                   if (interfacesEqual(c.callback, in_callback)) {
                                       removed = true;
                                       return true;
                                   }
                                   return false;
                               }),
                thermal_callbacks_.end());
        if (!removed) {
            return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                    "Callback wasn't registered");
        }
        LOG(INFO) << "a callback has been unregistered from ThermalHAL";
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::registerCoolingDeviceChangedCallbackWithType(
        const std::shared_ptr<ICoolingDeviceChangedCallback>& in_callback, CoolingType in_type) {
    LOG(VERBOSE) << __func__ << " ICoolingDeviceChangedCallback: " << in_callback
                 << ", CoolingType: " << static_cast<int32_t>(in_type);
    if (in_callback == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Invalid nullptr callback");
    }
    {
        std::lock_guard<std::mutex> _lock(cdev_callback_mutex_);
        if (std::any_of(cdev_callbacks_.begin(), cdev_callbacks_.end(),
                        [&](const std::shared_ptr<ICoolingDeviceChangedCallback>& c) {
                            return interfacesEqual(c, in_callback);
                        })) {
            return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                    "Callback already registered");
        }
        cdev_callbacks_.push_back(in_callback);
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::unregisterCoolingDeviceChangedCallback(
        const std::shared_ptr<ICoolingDeviceChangedCallback>& in_callback) {
    LOG(VERBOSE) << __func__ << " ICoolingDeviceChangedCallback: " << in_callback;
    if (in_callback == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Invalid nullptr callback");
    }
    {
        std::lock_guard<std::mutex> _lock(cdev_callback_mutex_);
        bool removed = false;
        cdev_callbacks_.erase(
                std::remove_if(cdev_callbacks_.begin(), cdev_callbacks_.end(),
                               [&](const std::shared_ptr<ICoolingDeviceChangedCallback>& c) {
                                   if (interfacesEqual(c, in_callback)) {
                                       removed = true;
                                       return true;
                                   }
                                   return false;
                               }),
                cdev_callbacks_.end());
        if (!removed) {
            return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                    "Callback wasn't registered");
        }
    }
    return ScopedAStatus::ok();
}

ndk::ScopedAStatus Thermal::forecastSkinTemperature(int32_t, float*) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

void Thermal::sendThermalChangedCallback(const std::vector<Temperature>& temps) {
    std::lock_guard<std::mutex> _lock(thermal_callback_mutex_);
    for (const auto& t : temps) {
        LOG(INFO) << "Sending notification: "
                  << " Type: " << toString(t.type) << " Name: " << t.name
                  << " CurrentValue: " << t.value
                  << " ThrottlingStatus: " << toString(t.throttlingStatus);

        thermal_callbacks_.erase(
                std::remove_if(thermal_callbacks_.begin(), thermal_callbacks_.end(),
                               [&](const CallbackSetting& c) {
                                   if (c.is_filter_type && t.type != c.type) {
                                       return false;
                                   }
                                   if (!c.callback->notifyThrottling(t).isOk()) {
                                       LOG(ERROR) << "a Thermal callback is dead, removed from "
                                                     "callback list.";
                                       return true;
                                   }
                                   return false;
                               }),
                thermal_callbacks_.end());
    }
}

}  // namespace amlogic
}  // namespace impl
}  // namespace thermal
}  // namespace hardware
}  // namespace android
}  // namespace aidl
