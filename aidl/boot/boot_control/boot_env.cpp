/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include <libboot_control/boot_env.h>

#include <android-base/logging.h>

#ifdef __ANDROID_RECOVERY__
#include <endian.h>
#include <fcntl.h>
#include <unistd.h>
#include <zlib.h>

#include <vector>

#include <android-base/file.h>
#include <android-base/unique_fd.h>
#else
#include <SystemControlClient.h>
#endif

namespace android {
namespace bootable {

#ifdef __ANDROID_RECOVERY__

namespace {

constexpr const char* kEnvDevices[] = {
        "/dev/block/env",
        "/dev/block/by-name/env",
        "/dev/block/by-name/ubootenv",
};
constexpr size_t kEnvSize = 0x10000;
constexpr size_t kEnvDataOffset = sizeof(uint32_t);

// The environment is a CRC32 followed by NUL separated name=value pairs,
// terminated by an empty string.
class BootEnv {
  public:
    bool Load() {
        for (const char* device : kEnvDevices) {
            if (access(device, F_OK) == 0) {
                device_ = device;
                break;
            }
        }
        if (device_.empty()) {
            LOG(ERROR) << "Failed to find the env partition";
            return false;
        }

        std::vector<uint8_t> buffer(kEnvSize);
        base::unique_fd fd(open(device_.c_str(), O_RDONLY | O_CLOEXEC));
        if (fd < 0 || !base::ReadFully(fd, buffer.data(), buffer.size())) {
            PLOG(ERROR) << "Failed to read " << device_;
            return false;
        }

        uint32_t crc;
        memcpy(&crc, buffer.data(), sizeof(crc));
        if (le32toh(crc) != Crc(buffer.data() + kEnvDataOffset)) {
            LOG(ERROR) << "Invalid CRC in " << device_;
            return false;
        }

        const char* data = reinterpret_cast<const char*>(buffer.data() + kEnvDataOffset);
        const char* end = data + kEnvSize - kEnvDataOffset;
        while (data < end && *data != '\0') {
            std::string entry(data, strnlen(data, end - data));
            data += entry.size() + 1;
            size_t separator = entry.find('=');
            if (separator == std::string::npos) continue;
            vars_.emplace_back(entry.substr(0, separator), entry.substr(separator + 1));
        }
        return true;
    }

    bool Get(const std::string& name, std::string* value) const {
        for (const auto& [key, val] : vars_) {
            if (key == name) {
                *value = val;
                return true;
            }
        }
        return false;
    }

    void Set(const std::string& name, const std::string& value) {
        for (auto& [key, val] : vars_) {
            if (key == name) {
                val = value;
                return;
            }
        }
        vars_.emplace_back(name, value);
    }

    bool Save() const {
        std::vector<uint8_t> buffer(kEnvSize, 0);
        size_t offset = kEnvDataOffset;
        for (const auto& [key, val] : vars_) {
            std::string entry = key + "=" + val;
            // Keep room for the entry terminator and the final empty string.
            if (offset + entry.size() + 2 > kEnvSize) {
                LOG(ERROR) << "Environment does not fit in " << device_;
                return false;
            }
            memcpy(buffer.data() + offset, entry.c_str(), entry.size() + 1);
            offset += entry.size() + 1;
        }

        uint32_t crc = htole32(Crc(buffer.data() + kEnvDataOffset));
        memcpy(buffer.data(), &crc, sizeof(crc));

        base::unique_fd fd(open(device_.c_str(), O_WRONLY | O_SYNC | O_CLOEXEC));
        if (fd < 0 || !base::WriteFully(fd, buffer.data(), buffer.size())) {
            PLOG(ERROR) << "Failed to write " << device_;
            return false;
        }
        return true;
    }

  private:
    static uint32_t Crc(const uint8_t* data) { return crc32(0, data, kEnvSize - kEnvDataOffset); }

    std::string device_;
    std::vector<std::pair<std::string, std::string>> vars_;
};

}  // namespace

bool GetBootEnv(const std::string& name, std::string* value) {
    BootEnv env;
    return env.Load() && env.Get(name, value);
}

bool SetBootEnv(const std::string& name, const std::string& value) {
    BootEnv env;
    if (!env.Load()) return false;
    env.Set(name, value);
    return env.Save();
}

#else

namespace {

constexpr char kPrefix[] = "ubootenv.var.";

SystemControlClient* GetSystemControl() {
    SystemControlClient* client = SystemControlClient::getInstance();
    if (client == nullptr) {
        LOG(ERROR) << "Failed to get the systemcontrol service";
    }
    return client;
}

}  // namespace

bool GetBootEnv(const std::string& name, std::string* value) {
    SystemControlClient* client = GetSystemControl();
    if (client == nullptr) return false;
    client->getBootEnv(kPrefix + name, *value);
    return !value->empty();
}

bool SetBootEnv(const std::string& name, const std::string& value) {
    SystemControlClient* client = GetSystemControl();
    if (client == nullptr) return false;
    client->setBootEnv(kPrefix + name, value);
    return true;
}

#endif

}  // namespace bootable
}  // namespace android
