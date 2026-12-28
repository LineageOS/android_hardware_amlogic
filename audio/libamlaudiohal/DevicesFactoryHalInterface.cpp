/*
 * SPDX-FileCopyrightText: 2017 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include <media/audiohal/DevicesFactoryHalInterface.h>

#include <android/hardware/audio/7.0/IDevicesFactory.h>

#include "DevicesFactoryHalHidl.h"

namespace android {

// static
__attribute__((visibility("default"))) sp<DevicesFactoryHalInterface>
DevicesFactoryHalInterface::create() {
    sp<IDevicesFactory> service = IDevicesFactory::getService();
    if (service == nullptr) return nullptr;
    return sp<CPP_VERSION::DevicesFactoryHalHidl>::make(service);
}

}  // namespace android
