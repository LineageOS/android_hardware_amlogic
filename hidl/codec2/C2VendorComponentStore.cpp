/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

// Link-time stub only; the prebuilt libvendor_c2componentstore is used at runtime.

#include <C2VendorComponentStore.h>

namespace android {

std::shared_ptr<C2ComponentStore> GetCodec2VendorComponentStore() {
    return nullptr;
}

}  // namespace android
