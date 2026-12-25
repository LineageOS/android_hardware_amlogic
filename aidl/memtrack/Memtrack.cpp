/*
 * SPDX-FileCopyrightText: 2020 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "Memtrack.h"

#include <stdlib.h>
#include <unistd.h>

#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#include <android-base/logging.h>
#include <android-base/strings.h>

namespace aidl {
namespace android {
namespace hardware {
namespace memtrack {

namespace {

constexpr char kMaliDevicePath[] = "/sys/class/misc/mali0/device";
// Per-context GPU pages: "<kctx> <pid> <used_pages>", after a
// "<device> total used_pages <pages>" header.
constexpr char kGpuMemoryNode[] = "gpu_memory";
// Per-context pool pages: "<kctx> <pid> <cached_pages>".
constexpr char kCtxMemPoolSizeNode[] = "ctx_mem_pool_size";

const uint64_t kPageSize = getpagesize();

std::string nodePath(const char* node) {
    return std::string(kMaliDevicePath) + "/" + node;
}

// Sum the pages of all contexts that belong to pid in a per-context table.
uint64_t readContextPages(const char* node, int pid) {
    std::ifstream file(nodePath(node));
    if (!file.is_open()) {
        PLOG(ERROR) << "Failed to open " << nodePath(node);
        return 0;
    }

    uint64_t pages = 0;
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream ss(line);
        std::string kctx;
        int ctx_pid;
        uint64_t ctx_pages;
        if (ss >> kctx >> ctx_pid >> ctx_pages && ctx_pid == pid) {
            pages += ctx_pages;
        }
    }
    return pages;
}

uint64_t readTotalGpuPages() {
    std::ifstream file(nodePath(kGpuMemoryNode));
    std::string device, total, used_pages;
    uint64_t pages = 0;
    if (!(file >> device >> total >> used_pages >> pages) || total != "total") {
        LOG(ERROR) << "Failed to parse " << nodePath(kGpuMemoryNode);
        return 0;
    }
    return pages;
}

uint64_t getGpuMemory(int pid) {
    uint64_t pages;
    if (pid == 0) {
        // Must not exceed the GPU total from the gpu_mem tracepoint, which
        // only counts used pages, or the framework reports negative dmabuf.
        pages = readTotalGpuPages();
    } else {
        pages = readContextPages(kGpuMemoryNode, pid) + readContextPages(kCtxMemPoolSizeNode, pid);
    }
    return pages * kPageSize;
}

}  // namespace

ndk::ScopedAStatus Memtrack::getMemory(int pid, MemtrackType type,
                                       std::vector<MemtrackRecord>* _aidl_return) {
    if (pid < 0) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }

    if (type != MemtrackType::OTHER && type != MemtrackType::GL && type != MemtrackType::GRAPHICS &&
        type != MemtrackType::MULTIMEDIA && type != MemtrackType::CAMERA) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

    _aidl_return->clear();

    // Only GPU private memory can be read from the Mali driver. pid 0 reports
    // the total for the device.
    if (type != MemtrackType::GL) {
        return ndk::ScopedAStatus::ok();
    }

    MemtrackRecord record = {
            .flags = MemtrackRecord::FLAG_SMAPS_UNACCOUNTED,
            .sizeInBytes = static_cast<int64_t>(getGpuMemory(pid)),
    };
    _aidl_return->emplace_back(record);

    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Memtrack::getGpuDeviceInfo(std::vector<DeviceInfo>* _aidl_return) {
    std::string name = "default-gpu";
    std::unique_ptr<char, decltype(&free)> path(realpath(kMaliDevicePath, nullptr), &free);
    if (path) {
        name = ::android::base::Split(path.get(), "/").back();
    }

    _aidl_return->clear();
    DeviceInfo dev_info = {.id = 0, .name = name};
    _aidl_return->emplace_back(dev_info);
    return ndk::ScopedAStatus::ok();
}

}  // namespace memtrack
}  // namespace hardware
}  // namespace android
}  // namespace aidl
