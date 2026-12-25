/*
 * SPDX-FileCopyrightText: 2020 The Android Open Source Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "OemLock.h"

namespace aidl {
namespace android {
namespace hardware {
namespace oemlock {

// Methods from ::android::hardware::oemlock::IOemLock follow.

::ndk::ScopedAStatus OemLock::getName(std::string* out_name) {
    *out_name = "SomeCoolName";
    return ::ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus OemLock::setOemUnlockAllowedByCarrier(bool in_allowed,
                                                           const std::vector<uint8_t>& in_signature,
                                                           OemLockSecureStatus* _aidl_return) {
    // Default impl doesn't care about a valid vendor signature
    (void)in_signature;

    mAllowedByCarrier = in_allowed;
    *_aidl_return = OemLockSecureStatus::OK;
    return ::ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus OemLock::isOemUnlockAllowedByCarrier(bool* out_allowed) {
    *out_allowed = mAllowedByCarrier;
    return ::ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus OemLock::setOemUnlockAllowedByDevice(bool in_allowed) {
    mAllowedByDevice = in_allowed;
    return ::ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus OemLock::isOemUnlockAllowedByDevice(bool* out_allowed) {
    *out_allowed = mAllowedByDevice;
    return ::ndk::ScopedAStatus::ok();
}

}  // namespace oemlock
}  // namespace hardware
}  // namespace android
}  // namespace aidl
