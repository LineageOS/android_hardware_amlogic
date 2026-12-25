/*
 * SPDX-FileCopyrightText: 2022 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "Fastboot.h"

#include <fcntl.h>
#include <unistd.h>

#include <android-base/logging.h>
#include <android-base/properties.h>
#include <ext4_utils/wipe.h>
#include <fs_mgr.h>
#include <fs_mgr/roots.h>

using ndk::ScopedAStatus;

namespace aidl {
namespace android {
namespace hardware {
namespace fastboot {

namespace {

enum WipeVolumeStatus {
    WIPE_OK = 0,
    VOL_FSTAB,
    VOL_UNKNOWN,
    VOL_MOUNTED,
    VOL_BLK_DEV_OPEN,
};

WipeVolumeStatus wipe_volume(const std::string& volume) {
    ::android::fs_mgr::Fstab fstab;
    if (!::android::fs_mgr::ReadDefaultFstab(&fstab)) {
        return VOL_FSTAB;
    }
    const ::android::fs_mgr::FstabEntry* v = ::android::fs_mgr::GetEntryForPath(&fstab, volume);
    if (v == nullptr) {
        return VOL_UNKNOWN;
    }
    if (!::android::fs_mgr::EnsurePathUnmounted(&fstab, volume)) {
        return VOL_MOUNTED;
    }

    int fd = open(v->blk_device.c_str(), O_WRONLY | O_CREAT, 0644);
    if (fd == -1) {
        return VOL_BLK_DEV_OPEN;
    }
    wipe_block_device(fd, get_block_device_size(fd));
    close(fd);

    return WIPE_OK;
}

}  // namespace

ScopedAStatus Fastboot::getPartitionType(const std::string& in_partitionName,
                                         FileSystemType* _aidl_return) {
    LOG(INFO) << "fastboot hal in_partitionName: " << in_partitionName;
    if (in_partitionName.empty()) {
        return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                           "Invalid partition name");
    }

    *_aidl_return = FileSystemType::RAW;

    ::android::fs_mgr::Fstab fstab;
    if (!::android::fs_mgr::ReadDefaultFstab(&fstab)) {
        LOG(ERROR) << "failed to find fstab";
        return ScopedAStatus::ok();
    }

    // userdata is mounted on /data
    std::string name = in_partitionName == "userdata" ? "data" : in_partitionName;
    const ::android::fs_mgr::FstabEntry* entry =
            ::android::fs_mgr::GetEntryForMountPoint(&fstab, "/" + name);
    if (entry == nullptr) {
        LOG(ERROR) << "failed to find " << in_partitionName << " partition";
        return ScopedAStatus::ok();
    }

    if (entry->fs_type == "f2fs") {
        *_aidl_return = FileSystemType::F2FS;
    } else if (entry->fs_type == "ext4") {
        *_aidl_return = FileSystemType::EXT4;
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Fastboot::doOemCommand(const std::string& in_oemCmd, std::string* _aidl_return) {
    *_aidl_return = "";
    if (in_oemCmd.empty()) {
        return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT, "Invalid command");
    }
    return ScopedAStatus::fromExceptionCodeWithMessage(
            EX_UNSUPPORTED_OPERATION, "Command not supported in default implementation");
}

ScopedAStatus Fastboot::getVariant(std::string* _aidl_return) {
    *_aidl_return = ::android::base::GetProperty("ro.product.device", "");
    return ScopedAStatus::ok();
}

ScopedAStatus Fastboot::getOffModeChargeState(bool* _aidl_return) {
    *_aidl_return = false;
    return ScopedAStatus::ok();
}

ScopedAStatus Fastboot::getBatteryVoltageFlashingThreshold(int32_t* _aidl_return) {
    *_aidl_return = 0;
    return ScopedAStatus::ok();
}

ScopedAStatus Fastboot::doOemSpecificErase() {
    // Erase the metadata partition along with userdata, so that the
    // metadata encryption key doesn't outlive the data it protects.
    if (wipe_volume("/metadata") != WIPE_OK) {
        return ScopedAStatus::fromServiceSpecificErrorWithMessage(
                BnFastboot::FAILURE_UNKNOWN, "Fail on wiping metadata and userdata");
    }
    LOG(INFO) << "wipe metadata/userdata ok!";
    return ScopedAStatus::ok();
}

}  // namespace fastboot
}  // namespace hardware
}  // namespace android
}  // namespace aidl
