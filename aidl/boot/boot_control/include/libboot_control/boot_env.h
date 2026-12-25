/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <string>

namespace android {
namespace bootable {

// Access to U-Boot environment variables. Android goes through systemcontrol,
// which caches the environment and would otherwise overwrite the changes,
// whereas recovery accesses the env partition directly.
bool GetBootEnv(const std::string& name, std::string* value);
bool SetBootEnv(const std::string& name, const std::string& value);

}  // namespace bootable
}  // namespace android
