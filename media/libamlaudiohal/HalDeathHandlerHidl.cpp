/*
 * SPDX-FileCopyrightText: 2017 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "HalDeathHandler"
// #define LOG_NDEBUG 0

#include <utils/Log.h>

#include "HalDeathHandler.h"

namespace android {

ANDROID_SINGLETON_STATIC_INSTANCE(HalDeathHandler);

// static
sp<HalDeathHandler> HalDeathHandler::getInstance() {
    return &Singleton<HalDeathHandler>::getInstance();
}

HalDeathHandler::HalDeathHandler() : mSelf(this) {}

HalDeathHandler::~HalDeathHandler() {}

void HalDeathHandler::registerAtExitHandler(void* cookie, AtExitHandler handler) {
    std::lock_guard<std::mutex> guard(mHandlersLock);
    mHandlers.insert({cookie, handler});
}

void HalDeathHandler::unregisterAtExitHandler(void* cookie) {
    std::lock_guard<std::mutex> guard(mHandlersLock);
    mHandlers.erase(cookie);
}

void HalDeathHandler::serviceDied(uint64_t /*cookie*/, const wp<IBase>& /*who*/) {
    // No matter which of the service objects has died,
    // we need to run all the registered handlers. Unlike audioserver, do not exit,
    // as this library is loaded by other vendor processes.
    std::lock_guard<std::mutex> guard(mHandlersLock);
    for (const auto& handler : mHandlers) {
        handler.second();
    }
    ALOGE("HAL server crashed");
}

}  // namespace android
