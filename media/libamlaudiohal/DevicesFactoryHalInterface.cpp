/*
 * SPDX-FileCopyrightText: 2017 The Android Open Source Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include <media/audiohal/DevicesFactoryHalInterface.h>
#include <media/audiohal/FactoryHalHidl.h>

namespace android {

// static
sp<DevicesFactoryHalInterface> DevicesFactoryHalInterface::create() {
    return createPreferredImpl<DevicesFactoryHalInterface>("android.hardware.audio",
                                                           "IDevicesFactory");
}

}  // namespace android
