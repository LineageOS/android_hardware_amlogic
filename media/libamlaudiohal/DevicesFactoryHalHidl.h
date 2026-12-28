/*
 * SPDX-FileCopyrightText: 2016 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <mutex>
#include <vector>

#include <android/hardware/audio/7.0/IDevicesFactory.h>
#include <media/audiohal/DevicesFactoryHalInterface.h>
#include <utils/Errors.h>
#include <utils/RefBase.h>

#include "DeviceHalHidl.h"

using ::android::hardware::audio::CPP_VERSION::IDevicesFactory;

namespace android {
namespace CPP_VERSION {

class DevicesFactoryHalHidl : public DevicesFactoryHalInterface {
  public:
    explicit DevicesFactoryHalHidl(sp<IDevicesFactory> devicesFactory);
    void onFirstRef() override;

    // Opens a device with the specified name. To close the device, it is
    // necessary to release references to the returned object.
    status_t openDevice(const char* name, sp<DeviceHalInterface>* device) override;

    status_t getHalPids(std::vector<pid_t>* pids) override;

    status_t registerAtExitHandler(void* cookie, std::function<void()> handler) override;

    status_t setCallbackOnce(sp<DevicesFactoryHalCallback> callback) override;

  private:
    friend class ServiceNotificationListener;
    void addDeviceFactory(sp<IDevicesFactory> factory, bool needToNotify);
    std::vector<sp<IDevicesFactory>> copyDeviceFactories();

    std::mutex mLock;
    std::vector<sp<IDevicesFactory>> mDeviceFactories;  // GUARDED_BY(mLock)
    wp<DevicesFactoryHalCallback> mCallback;            // GUARDED_BY(mLock)
    bool mHaveUndeliveredNotifications = false;         // GUARDED_BY(mLock)

    virtual ~DevicesFactoryHalHidl() = default;
};

}  // namespace CPP_VERSION
}  // namespace android
