/*
 * SPDX-FileCopyrightText: 2022 The Android Open Source Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "aidl/android/hardware/fastboot/BnFastboot.h"

namespace aidl {
namespace android {
namespace hardware {
namespace fastboot {
class Fastboot : public BnFastboot {
    ::ndk::ScopedAStatus doOemCommand(const std::string& in_oemCmd,
                                      std::string* _aidl_return) override;
    ::ndk::ScopedAStatus doOemSpecificErase() override;
    ::ndk::ScopedAStatus getBatteryVoltageFlashingThreshold(int32_t* _aidl_return) override;
    ::ndk::ScopedAStatus getOffModeChargeState(bool* _aidl_return) override;
    ::ndk::ScopedAStatus getPartitionType(
            const std::string& in_partitionName,
            ::aidl::android::hardware::fastboot::FileSystemType* _aidl_return) override;
    ::ndk::ScopedAStatus getVariant(std::string* _aidl_return) override;
};

}  // namespace fastboot
}  // namespace hardware
}  // namespace android
}  // namespace aidl
