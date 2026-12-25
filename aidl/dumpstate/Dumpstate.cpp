/*
 * SPDX-FileCopyrightText: 2021 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include <android-base/properties.h>
#include <log/log.h>
#include <unistd.h>
#include "DumpstateUtil.h"

#include "Dumpstate.h"

using android::os::dumpstate::DumpFileToFd;

namespace {

struct DumpFile {
    const char* title;
    const char* path;
};

constexpr DumpFile kSystemFiles[] = {
        {"wifi_fw_trace log", "/data/vendor/fw_trace.log"},
        {"bluetooth_fw_trace log", "/data/vendor/fw_log.txt"},
        {"LITTLE cluster time-in-state",
         "/sys/devices/system/cpu/cpu0/cpufreq/stats/time_in_state"},
        {"clkmsr", "/sys/kernel/debug/aml_clkmsr/clkmsr"},
        {"INTERRUPTS", "/proc/interrupts"},
        {"pagetrace", "/proc/pagetrace"},
        {"rdma_mgr", "/sys/module/rdma_mgr/parameters/reset_count"},
        {"codec_mm config", "/sys/class/codec_mm/config"},
        {"codec_mm dump", "/sys/class/codec_mm/codec_mm_dump"},
        {"codec_mm keeper", "/sys/class/codec_mm/codec_mm_keeper_dump"},
        {"codec_mm scatter", "/sys/class/codec_mm/codec_mm_scatter_dump"},
        {"codec_mm fastplay enable", "/sys/class/codec_mm/fastplay_enable"},
        {"codec_mm tvp enable", "/sys/class/codec_mm/tvp_enable"},
        {"codec_mm tvp_region", "/sys/class/codec_mm/tvp_region"},
        {"dmabuf_manage_config", "/sys/class/dmabuf_manage/dmabuf_manage_config"},
        {"dmabuf_manage_dump", "/sys/class/dmabuf_manage/dmabuf_manage_dump"},
        {"resource_mgr ver", "/sys/class/resource_mgr/ver"},
        {"resource_mgr config", "/sys/class/resource_mgr/config"},
        {"resource_mgr res", "/sys/class/resource_mgr/res"},
        {"resource_mgr usage", "/sys/class/resource_mgr/usage"},
        {"ao cpu wakeup source", "/sys/class/meson_pm/suspend_reason"},
};

constexpr DumpFile kAudioFiles[] = {
        {"Efuse dolby_enable", "/sys/class/amaudio/dolby_enable"},
        {"Efuse dts_enable", "/sys/class/amaudio/dts_enable"},
};

constexpr DumpFile kDisplayFiles[] = {
        // HDMI TX
        {"hdmitx_reg", "/sys/class/amhdmitx/amhdmitx0/dump_debug_reg"},
        {"hdmitx_config", "/sys/class/amhdmitx/amhdmitx0/hdmitx_basic_config"},
        {"hdmitx_pkt", "/sys/class/amhdmitx/amhdmitx0/hdmitx_pkt_dump"},
        {"hdmitx_cur_status", "/sys/class/amhdmitx/amhdmitx0/hdmitx_cur_status"},
        {"hdmirx_info", "/sys/class/amhdmitx/amhdmitx0/hdmirx_info"},
        {"clkmsr", "/sys/class/amhdmitx/amhdmitx0/clkmsr"},
        {"frac_rate_policy", "/sys/class/amhdmitx/amhdmitx0/frac_rate_policy"},
        {"phy", "/sys/class/amhdmitx/amhdmitx0/phy"},
        {"avmute", "/sys/class/amhdmitx/amhdmitx0/avmute"},
        {"vid_mute", "/sys/class/amhdmitx/amhdmitx0/vid_mute"},
        {"hdmitx21_reg", "/proc/amhdmitx/hdmi_reg"},
        {"hdmitx21_bus_reg", "/proc/amhdmitx/bus_reg"},
        {"hdmitx21_vpfdet", "/proc/amhdmitx/hdmi_vpfdet"},
        {"hdmitx21_frl_status", "/proc/amhdmitx/frl_status"},
        // DV/HDR
        {"dv_cap", "/sys/class/amhdmitx/amhdmitx0/dv_cap"},
        {"hdr_cap", "/sys/class/amhdmitx/amhdmitx0/hdr_cap"},
        {"attr", "/sys/class/amhdmitx/amhdmitx0/attr"},
        {"hdmi_hdr_status", "/sys/class/amhdmitx/amhdmitx0/hdmi_hdr_status"},
        {"dv_mode", "/sys/class/amdolby_vision/dv_mode"},
        {"src_format", "/sys/class/amdolby_vision/src_format"},
        {"hdr_dbg", "/sys/class/amvecm/hdr_dbg"},
        {"hdr_policy", "/sys/module/aml_media/parameters/hdr_policy"},
        {"force_output", "/sys/module/aml_media/parameters/force_output"},
        {"dolby_vision_policy", "/sys/module/aml_media/parameters/dolby_vision_policy"},
        {"dolby_vision_ll_policy", "/sys/module/aml_media/parameters/dolby_vision_ll_policy"},
        {"dolby_vision_enable", "/sys/module/aml_media/parameters/dolby_vision_enable"},
        // VPP and video pipeline
        {"vfm map", "/sys/class/vfm/map"},
        {"frame_width", "/sys/class/video/frame_width"},
        {"frame_height", "/sys/class/video/frame_height"},
        {"axis", "/sys/class/video/axis"},
        {"crop", "/sys/class/video/crop"},
        {"video_state", "/sys/class/video/video_state"},
        {"video_global_output", "/sys/class/video/video_global_output"},
        {"disable_video", "/sys/class/video/disable_video"},
        {"hold_video", "/sys/class/video/hold_video"},
        {"path_select", "/sys/class/video/path_select"},
        {"video_mute_on", "/sys/module/aml_media/parameters/video_mute_on"},
        {"new_frame_count", "/sys/module/aml_media/parameters/new_frame_count"},
        {"vdec dump_decoder_state", "/sys/class/vdec/dump_decoder_state"},
        // Video tunnel, DRM and GPU
        {"vt_instance", "/sys/class/videotunnel/instance"},
        {"vt_state", "/sys/class/videotunnel/state"},
        {"state", "/sys/class/drm/card0/state"},
        {"reg_dump", "/sys/class/drm/card0/reg_dump"},
        {"gpu_kmd_version", "/sys/module/mali_kbase/version"},
        {"gpu_used_pages", "/sys/class/misc/mali0/device/gpu_memory"},
        {"gpu_device_cached_pages", "/sys/class/misc/mali0/device/mem_pool_size"},
        {"gpu_ctx_cached_pages", "/sys/class/misc/mali0/device/ctx_mem_pool_size"},
};

constexpr DumpFile kMediaFiles[] = {
        {"Dump Decoder Status", "/sys/class/dec_report/status"},
        {"Notify Media Service Event", "/sys/class/resource_mgr/res_report"},
};

template <size_t N>
void dumpFiles(int fd, const DumpFile (&files)[N]) {
    for (const auto& file : files) {
        if (access(file.path, R_OK) == 0) {
            DumpFileToFd(fd, file.title, file.path);
        }
    }
}

}  // namespace

namespace aidl {
namespace android {
namespace hardware {
namespace dumpstate {

const char kVerboseLoggingProperty[] = "persist.dumpstate.verbose_logging.enabled";

ndk::ScopedAStatus Dumpstate::dumpstateBoard(const std::vector<::ndk::ScopedFileDescriptor>& in_fds,
                                             IDumpstateDevice::DumpstateMode in_mode,
                                             int64_t in_timeoutMillis) {
    (void)in_timeoutMillis;

    if (in_fds.size() < 1) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "No file descriptor");
    }

    int fd = in_fds[0].get();
    if (fd < 0) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Invalid file descriptor");
    }

    switch (in_mode) {
        case IDumpstateDevice::DumpstateMode::FULL:
            return dumpstateBoardImpl(fd, true);

        case IDumpstateDevice::DumpstateMode::DEFAULT:
            return dumpstateBoardImpl(fd, false);

        case IDumpstateDevice::DumpstateMode::INTERACTIVE:
        case IDumpstateDevice::DumpstateMode::REMOTE:
        case IDumpstateDevice::DumpstateMode::WEAR:
        case IDumpstateDevice::DumpstateMode::CONNECTIVITY:
        case IDumpstateDevice::DumpstateMode::WIFI:
        case IDumpstateDevice::DumpstateMode::PROTO:
            return ndk::ScopedAStatus::fromServiceSpecificErrorWithMessage(ERROR_UNSUPPORTED_MODE,
                                                                           "Unsupported mode");

        default:
            return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                    "Invalid mode");
    }

    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Dumpstate::getVerboseLoggingEnabled(bool* _aidl_return) {
    *_aidl_return = getVerboseLoggingEnabledImpl();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Dumpstate::setVerboseLoggingEnabled(bool in_enable) {
    ::android::base::SetProperty(kVerboseLoggingProperty, in_enable ? "true" : "false");
    return ndk::ScopedAStatus::ok();
}

bool Dumpstate::getVerboseLoggingEnabledImpl() {
    return ::android::base::GetBoolProperty(kVerboseLoggingProperty, false);
}

ndk::ScopedAStatus Dumpstate::dumpstateBoardImpl(const int fd, const bool full) {
    ALOGD("DumpstateDevice::dumpstateBoard() FD: %d\n", fd);

    dprintf(fd, "verbose logging: %s\n", getVerboseLoggingEnabledImpl() ? "enabled" : "disabled");
    (void)full;

    dumpFiles(fd, kSystemFiles);
    dumpFiles(fd, kAudioFiles);
    dumpFiles(fd, kDisplayFiles);
    dumpFiles(fd, kMediaFiles);

    return ndk::ScopedAStatus::ok();
}

}  // namespace dumpstate
}  // namespace hardware
}  // namespace android
}  // namespace aidl
