/*
 * SPDX-FileCopyrightText: 2017 The Android Open Source Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "HalDeathHandler"
// #define LOG_NDEBUG 0

#include <utils/Log.h>

#include <media/audiohal/hidl/HalDeathHandler.h>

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
    // we need to run all the registered handlers and exit.
    std::lock_guard<std::mutex> guard(mHandlersLock);
    for (const auto& handler : mHandlers) {
        handler.second();
    }
    ALOGE("HAL server crashed, audio server is restarting");
    _exit(1);  // Avoid calling atexit handlers, as this code runs on a thread from RPC threadpool.
}

}  // namespace android
