/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <utils/RefBase.h>

namespace android {

// The methods using these types are only kept to preserve the vtable layout
// expected by the prebuilt users of this library.
class EffectHalInterface : public RefBase {};

namespace media {
class MicrophoneInfoFw;
}  // namespace media

}  // namespace android
