/*
 * SPDX-FileCopyrightText: 2022 The Android Open Source Project
 * SPDX-License-Identifier: Apache-2.0
 */
#include <HdmiCecMock.h>
#include <fuzzbinder/libbinder_ndk_driver.h>
#include <fuzzer/FuzzedDataProvider.h>

using android::fuzzService;
using android::hardware::tv::hdmi::cec::implementation::HdmiCecMock;
using ndk::SharedRefBase;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    auto hdmiCecAidl = SharedRefBase::make<HdmiCecMock>();

    fuzzService(hdmiCecAidl->asBinder().get(), FuzzedDataProvider(data, size));

    return 0;
}
