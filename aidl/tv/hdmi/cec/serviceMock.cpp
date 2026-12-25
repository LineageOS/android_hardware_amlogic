/*
 * SPDX-FileCopyrightText: 2022 The Android Open Source Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.tv.hdmi.cec-service-shim"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <hidl/HidlTransportSupport.h>
#include <utils/Log.h>
#include "HdmiCecMock.h"

using android::hardware::tv::hdmi::cec::implementation::HdmiCecMock;

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(1);
    ABinderProcess_startThreadPool();

    std::shared_ptr<HdmiCecMock> hdmiCecAidl = ndk::SharedRefBase::make<HdmiCecMock>();
    const std::string instance = std::string() + HdmiCecMock::descriptor + "/default";
    binder_status_t status =
            AServiceManager_addService(hdmiCecAidl->asBinder().get(), instance.c_str());
    CHECK_EQ(status, STATUS_OK);

    ABinderProcess_joinThreadPool();
    return 0;
}
