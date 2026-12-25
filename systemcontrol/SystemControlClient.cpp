/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

// Link-time stub only; the prebuilt libsystemcontrolservice is used at runtime.

#include <SystemControlClient.h>

namespace android {

SystemControlClient* SystemControlClient::getInstance() {
    return nullptr;
}

void SystemControlClient::getBootEnv(const std::string&, std::string&) {}

void SystemControlClient::setBootEnv(const std::string&, const std::string&) {}

}  // namespace android
