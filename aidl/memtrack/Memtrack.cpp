/*
 * SPDX-FileCopyrightText: 2020 The Android Open Source Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "Memtrack.h"

namespace aidl {
namespace android {
namespace hardware {
namespace memtrack {

namespace {

// LINT.IfChange
constexpr char kMemtrackDefaultMsg[] = "memtrack default implementation";
// LINT.ThenChange(/frameworks/native/services/memtrackproxy/MemtrackProxy.cpp)

}  // namespace

ndk::ScopedAStatus Memtrack::getMemory([[maybe_unused]] int pid, [[maybe_unused]] MemtrackType type,
                                       [[maybe_unused]] std::vector<MemtrackRecord>* _aidl_return) {
    return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_UNSUPPORTED_OPERATION,
                                                            kMemtrackDefaultMsg);
}

ndk::ScopedAStatus Memtrack::getGpuDeviceInfo(std::vector<DeviceInfo>* _aidl_return) {
    _aidl_return->clear();
    DeviceInfo dev_info = {.id = 0, .name = "virtio_gpu"};
    _aidl_return->emplace_back(dev_info);
    return ndk::ScopedAStatus::ok();
}

}  // namespace memtrack
}  // namespace hardware
}  // namespace android
}  // namespace aidl
