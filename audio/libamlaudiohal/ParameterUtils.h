/*
 * SPDX-FileCopyrightText: 2021 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

// clang-format off
#include PATH(android/hardware/audio/FILE_VERSION/types.h)
// clang-format on
#include <hidl/HidlSupport.h>

using ::android::hardware::hidl_string;
using ::android::hardware::hidl_vec;
using ::android::hardware::Return;
using ::android::hardware::audio::CPP_VERSION::ParameterValue;
using ::android::hardware::audio::CPP_VERSION::Result;

namespace android {
namespace CPP_VERSION {
namespace utils {

template <class T, class Callback>
Return<void> getParameters(T& object, hidl_vec<ParameterValue> context, hidl_vec<hidl_string> keys,
                           Callback callback) {
    return object->getParameters(context, keys, callback);
}

template <class T>
Return<Result> setParameters(T& object, hidl_vec<ParameterValue> context,
                             hidl_vec<ParameterValue> keys) {
    return object->setParameters(context, keys);
}

}  // namespace utils
}  // namespace CPP_VERSION
}  // namespace android
