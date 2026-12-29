/*
 * SPDX-FileCopyrightText: 2018 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.media.c2@1.2-service"

#include <C2VendorComponentStore.h>
#include <android-base/logging.h>
#include <binder/ProcessState.h>
#include <codec2/hidl/1.2/ComponentStore.h>
#include <hidl/HidlTransportSupport.h>
#include <minijail.h>

#include <csignal>

using ::android::GetCodec2VendorComponentStore;
using ::android::OK;
using ::android::ProcessState;
using ::android::sp;
using ::android::hardware::configureRpcThreadpool;
using ::android::hardware::joinRpcThreadpool;
using ::android::hardware::media::c2::V1_2::IComponentStore;
using ::android::hardware::media::c2::V1_2::utils::ComponentStore;

static constexpr char kBaseSeccompPolicyPath[] =
        "/vendor/etc/seccomp_policy/android.hardware.amlogic.media.c2@1.2-seccomp-policy";
static constexpr char kExtSeccompPolicyPath[] =
        "/vendor/etc/seccomp_policy/android.hardware.amlogic.media.c2@1.2-extended-seccomp-policy";

// We want multiple threads to be running so that a blocking operation on one
// codec does not block the other codecs. Extra threads may be needed to handle
// a stacked IPC sequence that contains alternating binder and hwbinder calls.
static constexpr int kThreadCount = 8;

int main() {
    // Set up minijail to limit system calls.
    signal(SIGPIPE, SIG_IGN);
    android::SetUpMinijail(kBaseSeccompPolicyPath, kExtSeccompPolicyPath);

    // Enable vndbinder to allow vendor-to-vendor binder calls.
    ProcessState::initWithDriver("/dev/vndbinder");
    ProcessState::self()->startThreadPool();
    configureRpcThreadpool(kThreadCount, true /* callerWillJoin */);

    std::shared_ptr<C2ComponentStore> vendorStore = GetCodec2VendorComponentStore();
    if (vendorStore == nullptr) {
        LOG(ERROR) << "Cannot create the vendor component store";
        return EXIT_FAILURE;
    }

    sp<IComponentStore> store = new ComponentStore(vendorStore);
    if (store->registerAsService("default") != OK) {
        LOG(ERROR) << "Cannot register the IComponentStore service";
        return EXIT_FAILURE;
    }

    LOG(INFO) << "IComponentStore service registered";
    joinRpcThreadpool();
    return EXIT_FAILURE;  // joinRpcThreadpool should never return
}
