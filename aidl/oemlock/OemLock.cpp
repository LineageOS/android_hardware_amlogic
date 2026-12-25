/*
 * SPDX-FileCopyrightText: 2020 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "OemLock.h"

#include <android-base/logging.h>

#include <SystemControlClient.h>

namespace aidl {
namespace android {
namespace hardware {
namespace oemlock {

namespace {

// U-Boot keeps its lock state as a string of digits, the third of which tells
// whether the bootloader may be unlocked.
constexpr char kLockEnv[] = "ubootenv.var.lock";
constexpr size_t kLockLength = 8;
constexpr size_t kUnlockAllowedIndex = 2;

std::string getLockState() {
    std::string state;
    ::android::SystemControlClient::getInstance()->getBootEnv(kLockEnv, state);
    return state;
}

}  // namespace

// Methods from ::android::hardware::oemlock::IOemLock follow.

::ndk::ScopedAStatus OemLock::getName(std::string* out_name) {
    *out_name = "amlogic";
    return ::ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus OemLock::setOemUnlockAllowedByCarrier(bool in_allowed,
                                                           const std::vector<uint8_t>& in_signature,
                                                           OemLockSecureStatus* _aidl_return) {
    // There is no carrier lock on these devices.
    (void)in_allowed;
    (void)in_signature;

    *_aidl_return = OemLockSecureStatus::OK;
    return ::ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus OemLock::isOemUnlockAllowedByCarrier(bool* out_allowed) {
    *out_allowed = true;
    return ::ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus OemLock::setOemUnlockAllowedByDevice(bool in_allowed) {
    std::lock_guard<std::mutex> lock(mLock);

    std::string state = getLockState();
    if (state.size() != kLockLength) {
        LOG(ERROR) << "Unexpected " << kLockEnv << " value: \"" << state << "\"";
        return ::ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }
    state[kUnlockAllowedIndex] = in_allowed ? '1' : '0';

    LOG(INFO) << "Setting " << kLockEnv << " to " << state;
    ::android::SystemControlClient::getInstance()->setBootEnv(kLockEnv, state);
    return ::ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus OemLock::isOemUnlockAllowedByDevice(bool* out_allowed) {
    std::lock_guard<std::mutex> lock(mLock);

    std::string state = getLockState();
    *out_allowed = state.size() == kLockLength && state[kUnlockAllowedIndex] == '1';
    return ::ndk::ScopedAStatus::ok();
}

}  // namespace oemlock
}  // namespace hardware
}  // namespace android
}  // namespace aidl
