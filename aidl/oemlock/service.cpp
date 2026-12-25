/*
 * SPDX-FileCopyrightText: 2020 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include "OemLock.h"

using ::aidl::android::hardware::oemlock::OemLock;

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    std::shared_ptr<OemLock> oemlock = ndk::SharedRefBase::make<OemLock>();

    const std::string instance = std::string() + OemLock::descriptor + "/default";
    binder_status_t status =
            AServiceManager_addService(oemlock->asBinder().get(), instance.c_str());
    CHECK_EQ(status, STATUS_OK);

    ABinderProcess_joinThreadPool();
    return -1;  // Should never be reached
}
