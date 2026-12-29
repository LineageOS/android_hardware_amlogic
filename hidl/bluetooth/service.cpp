/*
 * SPDX-FileCopyrightText: 2019 The Android Open Source Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.bluetooth@1.1-service"

#include <android/hardware/bluetooth/1.1/IBluetoothHci.h>
#include <hidl/HidlTransportSupport.h>

#include "bluetooth_hci.h"

// Generated HIDL files
using android::hardware::bluetooth::V1_1::IBluetoothHci;
using android::hardware::bluetooth::V1_1::implementation::BluetoothHci;

using android::sp;
using android::status_t;

int main() {
    ::android::hardware::configureRpcThreadpool(1 /*threads*/, true /*willJoin*/);

    sp bluetoothHci = new BluetoothHci();
    const status_t status = bluetoothHci->registerAsService();
    if (status != ::android::OK) {
        ALOGE("Cannot register Bluetooth HAL service");
        return 1;  // or handle error
    }

    ::android::hardware::joinRpcThreadpool();
    return 1;  // joinRpcThreadpool should never return
}
