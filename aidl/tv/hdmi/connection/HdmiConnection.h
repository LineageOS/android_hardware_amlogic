/*
 * SPDX-FileCopyrightText: 2022 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/tv/hdmi/connection/BnHdmiConnection.h>
#include <aidl/android/hardware/tv/hdmi/connection/Result.h>
#include <android-base/unique_fd.h>

#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace android {
namespace hardware {
namespace tv {
namespace hdmi {
namespace connection {
namespace implementation {

using ::aidl::android::hardware::tv::hdmi::connection::BnHdmiConnection;
using ::aidl::android::hardware::tv::hdmi::connection::HdmiPortInfo;
using ::aidl::android::hardware::tv::hdmi::connection::HdmiPortType;
using ::aidl::android::hardware::tv::hdmi::connection::HpdSignal;
using ::aidl::android::hardware::tv::hdmi::connection::IHdmiConnection;
using ::aidl::android::hardware::tv::hdmi::connection::IHdmiConnectionCallback;
using ::aidl::android::hardware::tv::hdmi::connection::Result;

struct HdmiConnection : public BnHdmiConnection {
    HdmiConnection();
    ::ndk::ScopedAStatus getPortInfo(std::vector<HdmiPortInfo>* _aidl_return) override;
    ::ndk::ScopedAStatus isConnected(int32_t portId, bool* _aidl_return) override;
    ::ndk::ScopedAStatus setCallback(
            const std::shared_ptr<IHdmiConnectionCallback>& callback) override;
    ::ndk::ScopedAStatus setHpdSignal(HpdSignal signal, int32_t portId) override;
    ::ndk::ScopedAStatus getHpdSignal(int32_t portId, HpdSignal* _aidl_return) override;

  private:
    void threadLoop();
    std::vector<HdmiPortInfo> readPortInfo();
    bool readConnectStatus(int32_t portId);
    void handleHotplugEvent();
    bool isOutputPort(int32_t portId);
    static void serviceDied(void* cookie);

    android::base::unique_fd mFd;
    android::base::unique_fd mUeventFd;
    std::thread mThread;

    std::mutex mLock;
    std::shared_ptr<IHdmiConnectionCallback> mCallback;
    ::ndk::ScopedAIBinder_DeathRecipient mDeathRecipient;
    std::vector<HdmiPortInfo> mPortInfos;
    std::map<int32_t, bool> mPortConnectionStatus;
    bool mHotplugOutAwake = false;
    std::map<int32_t, HpdSignal> mHpdSignal;
};

}  // namespace implementation
}  // namespace connection
}  // namespace hdmi
}  // namespace tv
}  // namespace hardware
}  // namespace android
