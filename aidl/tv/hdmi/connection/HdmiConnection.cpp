/*
 * SPDX-FileCopyrightText: 2022 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.tv.hdmi.connection-service.amlogic"

#include "HdmiConnection.h"

#include <android-base/logging.h>
#include <android-base/properties.h>
#include <cutils/uevent.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cstring>

using ndk::ScopedAStatus;

namespace android {
namespace hardware {
namespace tv {
namespace hdmi {
namespace connection {
namespace implementation {

namespace {

// Amlogic AO CEC driver interface (common_drivers/drivers/media/cec/hdmi_ao_cec.h)
constexpr char kCecDevice[] = "/dev/cec";
constexpr int kMaxPorts = 32;

#define CEC_IOC_MAGIC 'C'
#define CEC_IOC_GET_PORT_INFO _IOR(CEC_IOC_MAGIC, 0x03, int)
#define CEC_IOC_GET_PORT_NUM _IOR(CEC_IOC_MAGIC, 0x04, int)
#define CEC_IOC_GET_CONNECT_STATUS _IOR(CEC_IOC_MAGIC, 0x0A, uint32_t)

struct hdmi_port_info {
    int type;  // 0: input, 1: output
    int port_id;
    int cec_supported;
    int arc_supported;
    uint16_t physical_address;
};

// The driver reports HDMI plug changes as a uevent with this variable.
constexpr char kHotplugUevent[] = "hdmi_conn=";

// Set by the CEC HAL, false while the system is asleep.
constexpr char kCecPowerStateProp[] = "persist.vendor.sys.cec.power_state";

}  // namespace

void HdmiConnection::serviceDied(void* cookie) {
    LOG(ERROR) << "HdmiConnection callback died";
    auto hdmi = static_cast<HdmiConnection*>(cookie);
    std::lock_guard<std::mutex> lock(hdmi->mLock);
    hdmi->mCallback = nullptr;
}

std::vector<HdmiPortInfo> HdmiConnection::readPortInfo() {
    std::vector<HdmiPortInfo> portInfos;

    int portNum = 0;
    if (ioctl(mFd.get(), CEC_IOC_GET_PORT_NUM, &portNum) < 0) {
        PLOG(ERROR) << "Failed to get port number";
        return portInfos;
    }
    portNum = std::clamp(portNum, 0, kMaxPorts);

    std::vector<hdmi_port_info> ports(portNum);
    if (portNum == 0 || ioctl(mFd.get(), CEC_IOC_GET_PORT_INFO, ports.data()) < 0) {
        PLOG(ERROR) << "Failed to get port info";
        return portInfos;
    }

    for (const auto& port : ports) {
        portInfos.push_back({
                .type = port.type ? HdmiPortType::OUTPUT : HdmiPortType::INPUT,
                .portId = port.port_id,
                .cecSupported = port.cec_supported != 0,
                .arcSupported = port.arc_supported != 0,
                .eArcSupported = false,
                .physicalAddress = port.physical_address,
        });
    }
    return portInfos;
}

bool HdmiConnection::readConnectStatus(int32_t portId) {
    uint32_t status = portId;
    if (ioctl(mFd.get(), CEC_IOC_GET_CONNECT_STATUS, &status) < 0) {
        PLOG(ERROR) << "Failed to get connect status of port " << portId;
        return false;
    }
    return status != 0;
}

ScopedAStatus HdmiConnection::getPortInfo(std::vector<HdmiPortInfo>* _aidl_return) {
    auto portInfos = readPortInfo();
    std::lock_guard<std::mutex> lock(mLock);
    if (!portInfos.empty()) {
        mPortInfos = portInfos;
    }
    *_aidl_return = mPortInfos;
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiConnection::isConnected(int32_t portId, bool* _aidl_return) {
    *_aidl_return = readConnectStatus(portId);
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiConnection::setCallback(
        const std::shared_ptr<IHdmiConnectionCallback>& callback) {
    std::lock_guard<std::mutex> lock(mLock);
    if (mCallback != nullptr) {
        AIBinder_unlinkToDeath(mCallback->asBinder().get(), mDeathRecipient.get(), this);
        mCallback = nullptr;
    }
    if (callback != nullptr) {
        mCallback = callback;
        AIBinder_linkToDeath(callback->asBinder().get(), mDeathRecipient.get(), this /* cookie */);
    }
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiConnection::setHpdSignal(HpdSignal signal, int32_t portId) {
    std::lock_guard<std::mutex> lock(mLock);
    auto it = mHpdSignal.find(portId);
    if (it == mHpdSignal.end()) {
        return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    it->second = signal;
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiConnection::getHpdSignal(int32_t portId, HpdSignal* _aidl_return) {
    std::lock_guard<std::mutex> lock(mLock);
    auto it = mHpdSignal.find(portId);
    if (it == mHpdSignal.end()) {
        return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    *_aidl_return = it->second;
    return ScopedAStatus::ok();
}

bool HdmiConnection::isOutputPort(int32_t portId) {
    for (const auto& port : mPortInfos) {
        if (port.portId == portId) {
            return port.type == HdmiPortType::OUTPUT;
        }
    }
    return false;
}

void HdmiConnection::handleHotplugEvent() {
    std::lock_guard<std::mutex> lock(mLock);
    for (auto& [portId, connected] : mPortConnectionStatus) {
        bool now = readConnectStatus(portId);
        if (now == connected) {
            continue;
        }
        connected = now;

        bool awake = android::base::GetBoolProperty(kCecPowerStateProp, true);
        if (isOutputPort(portId)) {
            // Some TVs toggle HPD when they enter standby. Hide that from the framework while
            // the playback device is asleep, unless it was unplugged while awake.
            if (!now) {
                mHotplugOutAwake = awake;
            } else if (!awake && mHotplugOutAwake) {
                awake = true;
            }
        }
        LOG(INFO) << "Hotplug event port " << portId << " connected " << now << " awake " << awake;
        if (awake && mCallback != nullptr) {
            mCallback->onHotplugEvent(now, portId);
        }
    }
}

void HdmiConnection::threadLoop() {
    char msg[1024];

    while (true) {
        ssize_t n = uevent_kernel_multicast_recv(mUeventFd.get(), msg, sizeof(msg) - 1);
        if (n <= 0) {
            continue;
        }
        msg[n] = '\0';

        // The message is a sequence of NUL-separated "key=value" strings.
        for (const char* cp = msg; cp < msg + n; cp += strlen(cp) + 1) {
            if (!strncmp(cp, kHotplugUevent, strlen(kHotplugUevent))) {
                handleHotplugEvent();
                break;
            }
        }
    }
}

HdmiConnection::HdmiConnection() {
    mDeathRecipient = ndk::ScopedAIBinder_DeathRecipient(AIBinder_DeathRecipient_new(serviceDied));
    // The service object outlives every link, so the cookie needs no cleanup.
    AIBinder_DeathRecipient_setOnUnlinked(mDeathRecipient.get(), [](void*) {});

    mFd.reset(open(kCecDevice, O_RDWR | O_CLOEXEC));
    if (mFd < 0) {
        PLOG(ERROR) << "Failed to open " << kCecDevice;
        return;
    }

    mPortInfos = readPortInfo();
    for (const auto& port : mPortInfos) {
        mPortConnectionStatus[port.portId] = readConnectStatus(port.portId);
        mHpdSignal[port.portId] = HpdSignal::HDMI_HPD_PHYSICAL;
    }

    mUeventFd.reset(uevent_open_socket(64 * 1024, true));
    if (mUeventFd < 0) {
        PLOG(ERROR) << "Failed to open uevent socket";
        return;
    }

    mThread = std::thread(&HdmiConnection::threadLoop, this);
    pthread_setname_np(mThread.native_handle(), "hdmi_loop");
    mThread.detach();
}

}  // namespace implementation
}  // namespace connection
}  // namespace hdmi
}  // namespace tv
}  // namespace hardware
}  // namespace android
