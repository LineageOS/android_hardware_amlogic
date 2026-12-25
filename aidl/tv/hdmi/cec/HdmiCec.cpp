/*
 * SPDX-FileCopyrightText: 2022 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.tv.hdmi.cec-service.amlogic"

#include "HdmiCec.h"

#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/properties.h>
#include <android-base/strings.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

using android::base::GetBoolProperty;
using android::base::GetProperty;
using android::base::ParseUint;
using android::base::SetProperty;
using android::base::Split;
using ndk::ScopedAStatus;

namespace android {
namespace hardware {
namespace tv {
namespace hdmi {
namespace cec {
namespace implementation {

namespace {

// Amlogic AO CEC driver interface (common_drivers/drivers/media/cec/hdmi_ao_cec.h)
constexpr char kCecDevice[] = "/dev/cec";
constexpr int kCecMaxFrameSize = 16;

#define CEC_IOC_MAGIC 'C'
#define CEC_IOC_GET_PHYSICAL_ADDR _IOR(CEC_IOC_MAGIC, 0x00, uint16_t)
#define CEC_IOC_GET_VERSION _IOR(CEC_IOC_MAGIC, 0x01, int)
#define CEC_IOC_SET_OPTION_WAKEUP _IOW(CEC_IOC_MAGIC, 0x06, uint32_t)
#define CEC_IOC_SET_OPTION_ENALBE_CEC _IOW(CEC_IOC_MAGIC, 0x07, uint32_t)
#define CEC_IOC_SET_OPTION_SYS_CTRL _IOW(CEC_IOC_MAGIC, 0x08, uint32_t)
#define CEC_IOC_SET_OPTION_SET_LANG _IOW(CEC_IOC_MAGIC, 0x09, uint32_t)
#define CEC_IOC_ADD_LOGICAL_ADDR _IOW(CEC_IOC_MAGIC, 0x0B, uint32_t)
#define CEC_IOC_CLR_LOGICAL_ADDR _IOW(CEC_IOC_MAGIC, 0x0C, uint32_t)
#define CEC_IOC_SET_DEV_TYPE _IOW(CEC_IOC_MAGIC, 0x0D, uint32_t)
#define CEC_IOC_SET_ARC_ENABLE _IOW(CEC_IOC_MAGIC, 0x0E, uint32_t)
#define CEC_IOC_SET_DEBUG_EN _IOW(CEC_IOC_MAGIC, 0x14, uint32_t)

// Transmit results returned by write(), matching SendMessageResult
enum {
    CEC_FAIL_NONE = 0,
    CEC_FAIL_NACK = 1,
    CEC_FAIL_BUSY = 2,
    CEC_FAIL_OTHER = 3,
};

constexpr char kCecEnabledProp[] = "persist.vendor.sys.cec.cec_enabled";
constexpr char kCecPowerStateProp[] = "persist.vendor.sys.cec.power_state";
constexpr char kCecDebugProp[] = "persist.vendor.sys.cec_debug";
constexpr char kDeviceTypeProp[] = "ro.hdmi.device_type";
constexpr char kVendorIdProp[] = "ro.vendor.platform.hdmi.vendor_id";
constexpr uint32_t kDeviceTypePlayback = 4;

// One Touch Play opcodes
constexpr uint8_t kOpImageViewOn = 0x04;
constexpr uint8_t kOpTextViewOn = 0x0d;
constexpr uint8_t kOpActiveSource = 0x82;

constexpr uint32_t kDefaultVendorId = 1877008;  // 0x1ca410

}  // namespace

void HdmiCec::serviceDied(void* cookie) {
    LOG(ERROR) << "HdmiCec callback died";
    auto hdmiCec = static_cast<HdmiCec*>(cookie);
    std::lock_guard<std::mutex> lock(hdmiCec->mCallbackLock);
    hdmiCec->mCallback = nullptr;
}

int HdmiCec::setOption(unsigned long request, uint32_t value) {
    int ret = ioctl(mFd.get(), request, value);
    if (ret < 0) {
        PLOG(ERROR) << "ioctl " << std::hex << request << " failed";
    }
    return ret;
}

ScopedAStatus HdmiCec::addLogicalAddress(CecLogicalAddress addr, Result* _aidl_return) {
    if (setOption(CEC_IOC_ADD_LOGICAL_ADDR, static_cast<uint32_t>(addr)) < 0) {
        *_aidl_return = Result::FAILURE_UNKNOWN;
    } else {
        *_aidl_return = Result::SUCCESS;
    }
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiCec::clearLogicalAddress() {
    setOption(CEC_IOC_CLR_LOGICAL_ADDR, 0);
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiCec::enableAudioReturnChannel(int32_t portId __unused, bool enable) {
    setOption(CEC_IOC_SET_ARC_ENABLE, enable);
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiCec::getCecVersion(int32_t* _aidl_return) {
    int version = 0;
    if (ioctl(mFd.get(), CEC_IOC_GET_VERSION, &version) < 0) {
        PLOG(ERROR) << "Failed to get CEC version";
    }
    *_aidl_return = version;
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiCec::getPhysicalAddress(int32_t* _aidl_return) {
    uint16_t addr = 0xffff;
    if (ioctl(mFd.get(), CEC_IOC_GET_PHYSICAL_ADDR, &addr) < 0) {
        PLOG(ERROR) << "Failed to get physical address";
        addr = 0xffff;
    }
    *_aidl_return = addr;
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiCec::getVendorId(int32_t* _aidl_return) {
    uint32_t vendorId;
    if (!ParseUint(GetProperty(kVendorIdProp, ""), &vendorId)) {
        vendorId = kDefaultVendorId;
    }
    *_aidl_return = vendorId;
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiCec::sendMessage(const CecMessage& message, SendMessageResult* _aidl_return) {
    if (!mCecEnabled) {
        *_aidl_return = SendMessageResult::FAIL;
        return ScopedAStatus::ok();
    }

    // The framework may still try One Touch Play right after a playback device went to sleep,
    // which would wake the TV up again. Drop it while the system is not in control.
    if (mIsPlayback && !mSystemCecControl && !message.body.empty()) {
        switch (message.body[0]) {
            case kOpImageViewOn:
            case kOpTextViewOn:
            case kOpActiveSource:
                LOG(INFO) << "Dropping One Touch Play message while asleep";
                *_aidl_return = SendMessageResult::SUCCESS;
                return ScopedAStatus::ok();
        }
    }

    unsigned char msgBuf[kCecMaxFrameSize] = {0};
    size_t length = std::min(message.body.size(), sizeof(msgBuf) - 1);
    msgBuf[0] = ((static_cast<uint8_t>(message.initiator) & 0xf) << 4) |
                (static_cast<uint8_t>(message.destination) & 0xf);
    for (size_t i = 0; i < length; ++i) {
        msgBuf[i + 1] = static_cast<unsigned char>(message.body[i]);
    }

    // Retry once on bus arbitration loss or other failures, as stock does.
    int ret = write(mFd.get(), msgBuf, length + 1);
    if ((ret == CEC_FAIL_BUSY || ret == CEC_FAIL_OTHER) && length > 0) {
        ret = write(mFd.get(), msgBuf, length + 1);
    }

    switch (ret) {
        case CEC_FAIL_NONE:
            *_aidl_return = SendMessageResult::SUCCESS;
            break;
        case CEC_FAIL_NACK:
            *_aidl_return = SendMessageResult::NACK;
            break;
        case CEC_FAIL_BUSY:
            *_aidl_return = SendMessageResult::BUSY;
            break;
        default:
            *_aidl_return = SendMessageResult::FAIL;
            break;
    }
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiCec::setCallback(const std::shared_ptr<IHdmiCecCallback>& callback) {
    std::lock_guard<std::mutex> lock(mCallbackLock);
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

ScopedAStatus HdmiCec::setLanguage(const std::string& language) {
    if (language.size() != 3) {
        LOG(ERROR) << "Wrong language code: expected 3 letters, but it was " << language.size();
        return ScopedAStatus::ok();
    }
    const char* languageStr = language.c_str();
    uint32_t convertedLanguage = ((languageStr[0] & 0xFF) << 16) | ((languageStr[1] & 0xFF) << 8) |
                                 (languageStr[2] & 0xFF);
    setOption(CEC_IOC_SET_OPTION_SET_LANG, convertedLanguage);
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiCec::enableWakeupByOtp(bool value) {
    setOption(CEC_IOC_SET_OPTION_WAKEUP, value);
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiCec::enableCec(bool value) {
    mCecEnabled = value;
    SetProperty(kCecEnabledProp, value ? "true" : "false");
    setOption(CEC_IOC_SET_OPTION_ENALBE_CEC, value);
    return ScopedAStatus::ok();
}

ScopedAStatus HdmiCec::enableSystemCecControl(bool value) {
    // The driver handles messages on its own (e.g. wakeup) when the system is not in control,
    // and pushes any message it stored meanwhile once control is handed back.
    mSystemCecControl = value;
    SetProperty(kCecPowerStateProp, value ? "1" : "0");
    setOption(CEC_IOC_SET_OPTION_SYS_CTRL, value);
    return ScopedAStatus::ok();
}

void HdmiCec::handleCecMessage(const unsigned char* msgBuf, int msgSize) {
    CecMessage message;
    message.initiator = static_cast<CecLogicalAddress>((msgBuf[0] >> 4) & 0xf);
    message.destination = static_cast<CecLogicalAddress>(msgBuf[0] & 0xf);
    message.body.assign(msgBuf + 1, msgBuf + msgSize);

    std::lock_guard<std::mutex> lock(mCallbackLock);
    if (mCallback != nullptr) {
        mCallback->onCecMessage(message);
    }
}

void HdmiCec::threadLoop() {
    unsigned char msgBuf[kCecMaxFrameSize];

    while (mThreadRun) {
        // Blocks in the driver until a message arrives or a frame delay passes.
        int r = read(mFd.get(), msgBuf, sizeof(msgBuf));
        if (r < 0) {
            PLOG(ERROR) << "Failed to read " << kCecDevice;
            usleep(100 * 1000);
            continue;
        }
        // Ignore timeouts and polling messages.
        if (r < 2 || !mCecEnabled) {
            continue;
        }
        handleCecMessage(msgBuf, r);
    }
}

HdmiCec::HdmiCec() {
    mDeathRecipient = ndk::ScopedAIBinder_DeathRecipient(AIBinder_DeathRecipient_new(serviceDied));
    // The service object outlives every link, so the cookie needs no cleanup.
    AIBinder_DeathRecipient_setOnUnlinked(mDeathRecipient.get(), [](void*) {});
    mCecEnabled = GetBoolProperty(kCecEnabledProp, true);

    mFd.reset(open(kCecDevice, O_RDWR | O_CLOEXEC));
    if (mFd < 0) {
        PLOG(ERROR) << "Failed to open " << kCecDevice;
        return;
    }

    if (GetBoolProperty(kCecDebugProp, false)) {
        setOption(CEC_IOC_SET_DEBUG_EN, 2);
    }

    for (const auto& type : Split(GetProperty(kDeviceTypeProp, ""), ",")) {
        uint32_t deviceType;
        if (ParseUint(type, &deviceType)) {
            mIsPlayback |= deviceType == kDeviceTypePlayback;
            setOption(CEC_IOC_SET_DEV_TYPE, deviceType);
        }
    }

    setOption(CEC_IOC_SET_OPTION_ENALBE_CEC, mCecEnabled);

    mThread = std::thread(&HdmiCec::threadLoop, this);
    pthread_setname_np(mThread.native_handle(), "hdmi_cec_loop");
}

HdmiCec::~HdmiCec() {
    mThreadRun = false;
    if (mThread.joinable()) {
        mThread.join();
    }
}

}  // namespace implementation
}  // namespace cec
}  // namespace hdmi
}  // namespace tv
}  // namespace hardware
}  // namespace android
