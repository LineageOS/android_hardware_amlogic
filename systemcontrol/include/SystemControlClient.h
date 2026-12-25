/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <string>

namespace android {

// Subset of the client exported by the prebuilt libsystemcontrolservice,
// stubbed by ../SystemControlClient.cpp for linking.
class SystemControlClient {
  public:
    static SystemControlClient* getInstance();

    void getBootEnv(const std::string& key, std::string& value);
    void setBootEnv(const std::string& key, const std::string& value);

    SystemControlClient() = delete;
};

}  // namespace android
