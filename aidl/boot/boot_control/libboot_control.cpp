/*
 * SPDX-FileCopyrightText: 2015 The Android Open Source Project
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include <libboot_control/libboot_control.h>

#include <endian.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <string.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <iterator>
#include <string>
#include <vector>

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/properties.h>
#include <android-base/stringprintf.h>
#include <android-base/unique_fd.h>
#include <bootloader_message/bootloader_message.h>
#include <cutils/android_reboot.h>
#include <libboot_control/boot_env.h>

#include "private/boot_control_definition.h"

namespace android {
namespace bootable {

using ::android::hardware::boot::V1_1::MergeStatus;

// The number of boot attempts that should be made from a new slot before
// rolling back to the previous slot.
constexpr unsigned int kDefaultBootAttempts = 7;
static_assert(kDefaultBootAttempts < 8, "tries_remaining field only has 3 bits");

constexpr unsigned int kMaxNumSlots =
        sizeof(bootloader_control::slot_info) / sizeof(bootloader_control::slot_info[0]);
constexpr const char* kSlotSuffixes[kMaxNumSlots] = {"_a", "_b", "_c", "_d"};
constexpr off_t kBootloaderControlOffset = offsetof(bootloader_message_ab, slot_suffix);

static uint32_t CRC32(const uint8_t* buf, size_t size) {
    static uint32_t crc_table[256];

    // Compute the CRC-32 table only once.
    if (!crc_table[1]) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t crc = i;
            for (uint32_t j = 0; j < 8; ++j) {
                uint32_t mask = -(crc & 1);
                crc = (crc >> 1) ^ (0xEDB88320 & mask);
            }
            crc_table[i] = crc;
        }
    }

    uint32_t ret = -1;
    for (size_t i = 0; i < size; ++i) {
        ret = (ret >> 8) ^ crc_table[(ret ^ buf[i]) & 0xFF];
    }

    return ~ret;
}

namespace {

// The first sectors of the eMMC user area, holding the GPT header when the
// device uses one instead of the Amlogic partition table in the device tree.
constexpr char kEmmcDevice[] = "/dev/block/by-name/mmcblk0";
constexpr char kGptSignature[] = "EFI PART";
constexpr off_t kGptHeaderOffset = 512;

// Written once the TEE may commit the anti-rollback versions of the slot.
constexpr char kSysBootComplete[] = "/sys/class/tee_info/sys_boot_complete";

constexpr char kUpdateEngineNextOperation[] =
        "/data/misc/update_engine/prefs/update-state-next-operation";

// The first boot of an update is rolled back when /data is nearly full.
constexpr char kDataPath[] = "/data";
constexpr uint64_t kMinDataFreeBytes = 200 * 1024 * 1024;

// Without GPT, the bootloader slots are the eMMC boot areas, and the update
// has to be copied to the bootloader partition, past its signed header.
constexpr size_t kBootloaderMaxSize = 4 * 1024 * 1024;
constexpr off_t kBootloaderOffset = 512;
constexpr off_t kBootloaderImageGptOffset = 0x3dfe00;
constexpr const char* kBootloaderSlots[] = {"/dev/block/bootloader0", "/dev/block/bootloader1"};
constexpr char kBootloaderDevice[] = "/dev/block/by-name/bootloader";

bool HasGptSignature(const char* sector) {
    return memcmp(sector, kGptSignature, strlen(kGptSignature)) == 0;
}

// Returns 1 for GPT, 0 for the device tree partition table and -1 on error.
int GetGptMode() {
    char buffer[kGptHeaderOffset * 2];
    android::base::unique_fd fd(open(kEmmcDevice, O_RDONLY | O_CLOEXEC));
    if (fd < 0 || !android::base::ReadFully(fd, buffer, sizeof(buffer))) {
        PLOG(ERROR) << "Failed to read " << kEmmcDevice;
        return -1;
    }
    bool gpt = HasGptSignature(buffer + kGptHeaderOffset);
    LOG(INFO) << "Device uses " << (gpt ? "GPT" : "the device tree partition table");
    return gpt ? 1 : 0;
}

bool IsSysBootComplete() {
    std::string value;
    return android::base::ReadFileToString(kSysBootComplete, &value) && value.starts_with("1");
}

void SetSysBootComplete() {
    // The node expects the terminating NUL as well.
    android::base::unique_fd fd(open(kSysBootComplete, O_WRONLY | O_CLOEXEC));
    if (fd < 0 || !android::base::WriteFully(fd, "1", 2)) {
        PLOG(ERROR) << "Failed to write " << kSysBootComplete;
    }
}

// Returns the free space of |path| in bytes, or -1 on error.
int64_t GetFreeBytes(const char* path) {
    struct statvfs stats;
    if (statvfs(path, &stats) != 0) {
        PLOG(ERROR) << "Failed to statvfs " << path;
        return -1;
    }
    if (stats.f_bsize == 0) {
        LOG(ERROR) << "Invalid block size for " << path;
        return -1;
    }
    return static_cast<int64_t>(stats.f_bfree) * stats.f_bsize;
}

void TriggerPanic() {
    android::base::unique_fd fd(open("/proc/sysrq-trigger", O_WRONLY | O_CLOEXEC));
    if (fd < 0 || !android::base::WriteFully(fd, "c", 1)) {
        PLOG(ERROR) << "Failed to trigger a panic";
    }
}

void* RebootThread(void*) {
    // Give the boot up to 3 seconds to complete before rebooting.
    for (int i = 0; i < 3; i++) {
        if (android::base::GetProperty("sys.boot_completed", "") == "1") break;
        sleep(1);
    }
    if (android_reboot(ANDROID_RB_RESTART2, 0, nullptr) != 0) {
        PLOG(ERROR) << "Failed to reboot";
    }
    return nullptr;
}

// Reboots asynchronously, so that the calling HAL method can still return.
void RebootForAntiRollback() {
    LOG(INFO) << "Rebooting to commit the anti-rollback versions";
    pthread_t thread;
    if (pthread_create(&thread, nullptr, RebootThread, nullptr) != 0) {
        LOG(ERROR) << "Failed to create the reboot thread";
        return;
    }
    pthread_detach(thread);
}

// Copies the bootloader update_engine wrote to the eMMC boot area of |slot|
// to the bootloader partition, which is always booted first, and asks U-Boot
// to verify it on the next boot.
bool WriteBootloaderForDtsMode(unsigned int slot) {
    if (slot >= std::size(kBootloaderSlots)) return false;

    const size_t size = kBootloaderMaxSize - kBootloaderOffset;
    std::vector<char> image(size);
    android::base::unique_fd src(open(kBootloaderSlots[slot], O_RDONLY | O_CLOEXEC));
    if (src < 0 || !android::base::ReadFully(src, image.data(), size)) {
        PLOG(ERROR) << "Failed to read " << kBootloaderSlots[slot];
        return false;
    }

    // A bootloader carrying a GPT can't be used without GPT.
    if (HasGptSignature(image.data() + kBootloaderImageGptOffset + kGptHeaderOffset)) {
        LOG(ERROR) << "Bootloader has a GPT, not updating it";
        return true;
    }

    android::base::unique_fd dst(open(kBootloaderDevice, O_WRONLY | O_CLOEXEC));
    if (dst < 0 || lseek(dst, kBootloaderOffset, SEEK_SET) != kBootloaderOffset ||
        !android::base::WriteFully(dst, image.data(), size) || fsync(dst) != 0) {
        PLOG(ERROR) << "Failed to write " << kBootloaderDevice;
        return false;
    }

    android::bootable::SetBootEnv("reboot_status", "reboot_next");
    android::bootable::SetBootEnv("expect_index", "0");
    android::bootable::SetBootEnv("update_env", "1");
    return true;
}

// Whether the slot switch comes from a real update rather than from fastbootd
// or a generic system image, in which case the bootloader is left alone.
bool IsBootloaderUpdate() {
    return android::base::GetProperty("ro.product.device", "") != "generic" &&
           android::base::GetProperty("init.svc.fastbootd", "") != "running" &&
           android::base::GetProperty("sys.usb.config", "") != "fastboot";
}

}  // namespace

// Return the little-endian representation of the CRC-32 of the first fields
// in |boot_ctrl| up to the crc32_le field.
uint32_t BootloaderControlLECRC(const bootloader_control* boot_ctrl) {
    return htole32(CRC32(reinterpret_cast<const uint8_t*>(boot_ctrl),
                         offsetof(bootloader_control, crc32_le)));
}

bool LoadBootloaderControl(const std::string& misc_device, bootloader_control* buffer) {
    android::base::unique_fd fd(open(misc_device.c_str(), O_RDONLY));
    if (fd.get() == -1) {
        PLOG(ERROR) << "failed to open " << misc_device;
        return false;
    }
    if (lseek(fd, kBootloaderControlOffset, SEEK_SET) != kBootloaderControlOffset) {
        PLOG(ERROR) << "failed to lseek " << misc_device;
        return false;
    }
    if (!android::base::ReadFully(fd.get(), buffer, sizeof(bootloader_control))) {
        PLOG(ERROR) << "failed to read " << misc_device;
        return false;
    }
    return true;
}

bool UpdateAndSaveBootloaderControl(const std::string& misc_device, bootloader_control* buffer) {
    buffer->crc32_le = BootloaderControlLECRC(buffer);
    android::base::unique_fd fd(open(misc_device.c_str(), O_WRONLY | O_SYNC));
    if (fd.get() == -1) {
        PLOG(ERROR) << "failed to open " << misc_device;
        return false;
    }
    if (lseek(fd.get(), kBootloaderControlOffset, SEEK_SET) != kBootloaderControlOffset) {
        PLOG(ERROR) << "failed to lseek " << misc_device;
        return false;
    }
    if (!android::base::WriteFully(fd.get(), buffer, sizeof(bootloader_control))) {
        PLOG(ERROR) << "failed to write " << misc_device;
        return false;
    }
    return true;
}

void InitDefaultBootloaderControl(BootControl* control, bootloader_control* boot_ctrl) {
    memset(boot_ctrl, 0, sizeof(*boot_ctrl));

    unsigned int current_slot = control->GetCurrentSlot();
    if (current_slot < kMaxNumSlots) {
        strlcpy(boot_ctrl->slot_suffix, kSlotSuffixes[current_slot],
                sizeof(boot_ctrl->slot_suffix));
    }
    boot_ctrl->magic = BOOT_CTRL_MAGIC;
    boot_ctrl->version = BOOT_CTRL_VERSION;

    // Figure out the number of slots by checking if the partitions exist,
    // otherwise assume the maximum supported by the header.
    boot_ctrl->nb_slot = kMaxNumSlots;
    std::string base_path = control->misc_device();
    size_t last_path_sep = base_path.rfind('/');
    if (last_path_sep != std::string::npos) {
        // We test the existence of the "boot" partition on each possible slot,
        // which is a partition required by Android Bootloader Requirements.
        base_path = base_path.substr(0, last_path_sep + 1) + "boot";
        int last_existing_slot = -1;
        int first_missing_slot = -1;
        for (unsigned int slot = 0; slot < kMaxNumSlots; ++slot) {
            std::string partition_path = base_path + kSlotSuffixes[slot];
            struct stat part_stat;
            int err = stat(partition_path.c_str(), &part_stat);
            if (!err) {
                last_existing_slot = slot;
                LOG(INFO) << "Found slot: " << kSlotSuffixes[slot];
            } else if (err < 0 && errno == ENOENT && first_missing_slot == -1) {
                first_missing_slot = slot;
            }
        }
        // We only declare that we found the actual number of slots if we found all
        // the boot partitions up to the number of slots, and no boot partition
        // after that. Not finding any of the boot partitions implies a problem so
        // we just leave the number of slots in the maximum value.
        if ((last_existing_slot != -1 && last_existing_slot + 1 == first_missing_slot) ||
            (first_missing_slot == -1 && last_existing_slot + 1 == kMaxNumSlots)) {
            boot_ctrl->nb_slot = last_existing_slot + 1;
            LOG(INFO) << "Found a system with " << last_existing_slot + 1 << " slots.";
        }
    }

    for (unsigned int slot = 0; slot < kMaxNumSlots; ++slot) {
        slot_metadata entry = {};

        if (slot < boot_ctrl->nb_slot) {
            entry.priority = 7;
            entry.tries_remaining = kDefaultBootAttempts;
            entry.successful_boot = 0;
        } else {
            entry.priority = 0;  // Unbootable
        }

        // When the boot_control stored on disk is invalid, we assume that the
        // current slot is successful. The bootloader should repair this situation
        // before booting and write a valid boot_control slot, so if we reach this
        // stage it means that the misc partition was corrupted since boot.
        if (current_slot == slot) {
            entry.successful_boot = 1;
        }

        boot_ctrl->slot_info[slot] = entry;
    }
    boot_ctrl->recovery_tries_remaining = 0;
    boot_ctrl->merge_flag = 0xff;

    boot_ctrl->crc32_le = BootloaderControlLECRC(boot_ctrl);
}

// Return the index of the slot suffix passed or -1 if not a valid slot suffix.
int SlotSuffixToIndex(const char* suffix) {
    for (unsigned int slot = 0; slot < kMaxNumSlots; ++slot) {
        if (!strcmp(kSlotSuffixes[slot], suffix)) return slot;
    }
    return -1;
}

// Initialize the boot_control_private struct with the information from
// the bootloader_message buffer stored in |boot_ctrl|. Returns whether the
// initialization succeeded.
bool BootControl::Init() {
    if (initialized_) return true;

    // Initialize the current_slot from the read-only property. If the property
    // was not set (from either the command line or the device tree), we can later
    // initialize it from the bootloader_control struct.
    std::string suffix_prop = android::base::GetProperty("ro.boot.slot_suffix", "");
    if (suffix_prop.empty()) {
        LOG(ERROR) << "Slot suffix property is not set";
        return false;
    }
    int current_slot = SlotSuffixToIndex(suffix_prop.c_str());
    if (current_slot < 0) {
        LOG(ERROR) << "Invalid slot suffix " << suffix_prop;
        return false;
    }
    current_slot_ = current_slot;

    std::string err;
    std::string device = get_bootloader_message_blk_device(&err);
    if (device.empty()) {
        LOG(ERROR) << "Could not find bootloader message block device: " << err;
        return false;
    }

    bootloader_control boot_ctrl;
    if (!LoadBootloaderControl(device.c_str(), &boot_ctrl)) {
        LOG(ERROR) << "Failed to load bootloader control block";
        return false;
    }

    // Note that since there isn't a module unload function this memory is leaked.
    // We use `device` below sometimes, so it's not moved out of here.
    misc_device_ = device;
    initialized_ = true;

    // Validate the loaded data, otherwise we will destroy it and re-initialize it
    // with the current information.
    uint32_t computed_crc32 = BootloaderControlLECRC(&boot_ctrl);
    if (boot_ctrl.crc32_le != computed_crc32) {
        LOG(WARNING) << "Invalid boot control found, expected CRC-32 0x" << std::hex
                     << computed_crc32 << " but found 0x" << std::hex << boot_ctrl.crc32_le
                     << ". Re-initializing.";
        InitDefaultBootloaderControl(this, &boot_ctrl);
        UpdateAndSaveBootloaderControl(device.c_str(), &boot_ctrl);
    }

    if (!InitMiscVirtualAbMessageIfNeeded()) {
        return false;
    }

    // After the bootloader rolled back an update, make update_engine start over.
    if (boot_ctrl.roll_flag == 1) {
        LOG(INFO) << "Bootloader rolled back, resetting the update_engine progress";
        if (unlink(kUpdateEngineNextOperation) != 0 && errno != ENOENT) {
            PLOG(ERROR) << "Failed to remove " << kUpdateEngineNextOperation;
        }
        boot_ctrl.roll_flag = 0;
        UpdateAndSaveBootloaderControl(device.c_str(), &boot_ctrl);
    }

    num_slots_ = boot_ctrl.nb_slot;
    return true;
}

unsigned int BootControl::GetNumberSlots() {
    return num_slots_;
}

unsigned int BootControl::GetCurrentSlot() {
    return current_slot_;
}

bool BootControl::MarkBootSuccessful() {
    bootloader_control bootctrl;
    if (!LoadBootloaderControl(misc_device_, &bootctrl)) return false;

    bootctrl.merge_flag = 0;
    bootctrl.firstboot = 0;

    bool reboot = false;
    if (!bootctrl.slot_info[current_slot_].successful_boot) {
        // Let the TEE commit the anti-rollback versions of the new slot, which
        // takes effect on the next boot.
        if (!IsSysBootComplete()) {
            SetSysBootComplete();
            reboot = true;
        }

        // Roll back an update that left too little space on /data.
        int64_t free_bytes = GetFreeBytes(kDataPath);
        if (free_bytes < 0) return false;
        if (static_cast<uint64_t>(free_bytes) < kMinDataFreeBytes) {
            LOG(ERROR) << "Only " << free_bytes << " bytes free on " << kDataPath
                       << ", rolling back";
            TriggerPanic();
            return false;
        }
    }

    bootctrl.slot_info[current_slot_].successful_boot = 1;
    bootctrl.slot_info[current_slot_].amlogic_successful = 1;
    // tries_remaining == 0 means that the slot is not bootable anymore, make
    // sure we mark the current slot as bootable if it succeeds in the last
    // attempt.
    bootctrl.slot_info[current_slot_].tries_remaining = 1;
    bool ret = UpdateAndSaveBootloaderControl(misc_device_, &bootctrl);

    if (reboot) RebootForAntiRollback();
    return ret;
}

unsigned int BootControl::GetActiveBootSlot() {
    bootloader_control bootctrl;
    if (!LoadBootloaderControl(misc_device_, &bootctrl)) return false;

    // Use the current slot by default.
    unsigned int active_boot_slot = current_slot_;
    unsigned int max_priority = bootctrl.slot_info[current_slot_].priority;
    // Find the slot with the highest priority.
    for (unsigned int i = 0; i < num_slots_; ++i) {
        if (bootctrl.slot_info[i].priority > max_priority) {
            max_priority = bootctrl.slot_info[i].priority;
            active_boot_slot = i;
        }
    }

    return active_boot_slot;
}

bool BootControl::SetActiveBootSlot(unsigned int slot) {
    if (slot >= kMaxNumSlots || slot >= num_slots_) {
        // Invalid slot number.
        return false;
    }

    bootloader_control bootctrl;
    if (!LoadBootloaderControl(misc_device_, &bootctrl)) return false;

    int gpt_mode = GetGptMode();
    if (gpt_mode < 0) return false;

    // Set every other slot with a lower priority than the new "active" slot.
    const unsigned int kActivePriority = 15;
    const unsigned int kActiveTries = 6;
    for (unsigned int i = 0; i < num_slots_; ++i) {
        if (i != slot) {
            if (bootctrl.slot_info[i].priority >= kActivePriority)
                bootctrl.slot_info[i].priority = kActivePriority - 1;
        }
    }

    // Note that setting a slot as active doesn't change the successful bit.
    // The successful bit will only be changed by setSlotAsUnbootable().
    bootctrl.slot_info[slot].priority = kActivePriority;
    bootctrl.slot_info[slot].tries_remaining = kActiveTries;

    // Setting the current slot as active is a way to revert the operation that
    // set *another* slot as active at the end of an updater. This is commonly
    // used to cancel the pending update. We should only reset the verity_corrpted
    // bit when attempting a new slot, otherwise the verity bit on the current
    // slot would be flip.
    if (slot != current_slot_) bootctrl.slot_info[slot].verity_corrupted = 0;

    if (!UpdateAndSaveBootloaderControl(misc_device_, &bootctrl)) return false;

    if (!IsBootloaderUpdate()) return true;

    if (gpt_mode) {
        // Ask U-Boot to sync the bootloader slots on the next boot.
        std::string write_boot;
        if (GetBootEnv("write_boot", &write_boot) && write_boot == "0") {
            SetBootEnv("write_boot", "1");
        }
        return true;
    }

    bool ret = WriteBootloaderForDtsMode(slot);
    // Without GPT, U-Boot updates the device tree from the new slot.
    SetBootEnv("update_dt", "1");
    return ret;
}

bool BootControl::SetSlotAsUnbootable(unsigned int slot) {
    if (slot >= kMaxNumSlots || slot >= num_slots_) {
        // Invalid slot number.
        return false;
    }

    bootloader_control bootctrl;
    if (!LoadBootloaderControl(misc_device_, &bootctrl)) return false;

    // The only way to mark a slot as unbootable, regardless of the priority is to
    // set the tries_remaining to 0.
    bootctrl.slot_info[slot].successful_boot = 0;
    bootctrl.slot_info[slot].tries_remaining = 0;
    return UpdateAndSaveBootloaderControl(misc_device_, &bootctrl);
}

bool BootControl::IsSlotBootable(unsigned int slot) {
    if (slot >= kMaxNumSlots || slot >= num_slots_) {
        // Invalid slot number.
        return false;
    }

    bootloader_control bootctrl;
    if (!LoadBootloaderControl(misc_device_, &bootctrl)) return false;

    return bootctrl.slot_info[slot].tries_remaining != 0;
}

bool BootControl::IsSlotMarkedSuccessful(unsigned int slot) {
    if (slot >= kMaxNumSlots || slot >= num_slots_) {
        // Invalid slot number.
        return false;
    }

    bootloader_control bootctrl;
    if (!LoadBootloaderControl(misc_device_, &bootctrl)) return false;

    if (bootctrl.firstboot == 1 && android::base::GetProperty("sys.boot_completed", "") == "1") {
        bootctrl.firstboot = 0;
        UpdateAndSaveBootloaderControl(misc_device_, &bootctrl);

        if (bootctrl.slot_info[slot].successful_boot && !IsSysBootComplete()) {
            SetSysBootComplete();
            RebootForAntiRollback();
        }
    }

    return bootctrl.slot_info[slot].successful_boot && bootctrl.slot_info[slot].tries_remaining;
}

bool BootControl::IsValidSlot(unsigned int slot) {
    return slot < kMaxNumSlots && slot < num_slots_;
}

bool BootControl::SetSnapshotMergeStatus(MergeStatus status) {
    // The Amlogic bootloader reads its own copy of the merge status.
    bootloader_control bootctrl;
    if (LoadBootloaderControl(misc_device_, &bootctrl)) {
        bootctrl.merge_flag = static_cast<uint8_t>(status);
        UpdateAndSaveBootloaderControl(misc_device_, &bootctrl);
    }
    return SetMiscVirtualAbMergeStatus(current_slot_, status);
}

MergeStatus BootControl::GetSnapshotMergeStatus() {
    MergeStatus status;
    if (!GetMiscVirtualAbMergeStatus(current_slot_, &status)) {
        return MergeStatus::UNKNOWN;
    }
    return status;
}

const char* BootControl::GetSuffix(unsigned int slot) {
    if (slot >= kMaxNumSlots || slot >= num_slots_) {
        return nullptr;
    }
    return kSlotSuffixes[slot];
}

bool InitMiscVirtualAbMessageIfNeeded() {
    std::string err;
    misc_virtual_ab_message message;
    if (!ReadMiscVirtualAbMessage(&message, &err)) {
        LOG(ERROR) << "Could not read merge status: " << err;
        return false;
    }

    if (message.version == MISC_VIRTUAL_AB_MESSAGE_VERSION &&
        message.magic == MISC_VIRTUAL_AB_MAGIC_HEADER) {
        // Already initialized.
        return true;
    }

    message = {};
    message.version = MISC_VIRTUAL_AB_MESSAGE_VERSION;
    message.magic = MISC_VIRTUAL_AB_MAGIC_HEADER;
    if (!WriteMiscVirtualAbMessage(message, &err)) {
        LOG(ERROR) << "Could not write merge status: " << err;
        return false;
    }
    return true;
}

bool SetMiscVirtualAbMergeStatus(unsigned int current_slot,
                                 android::hardware::boot::V1_1::MergeStatus status) {
    std::string err;
    misc_virtual_ab_message message;

    if (!ReadMiscVirtualAbMessage(&message, &err)) {
        LOG(ERROR) << "Could not read merge status: " << err;
        return false;
    }

    message.merge_status = static_cast<uint8_t>(status);
    message.source_slot = current_slot;
    if (!WriteMiscVirtualAbMessage(message, &err)) {
        LOG(ERROR) << "Could not write merge status: " << err;
        return false;
    }
    return true;
}

bool GetMiscVirtualAbMergeStatus(unsigned int current_slot,
                                 android::hardware::boot::V1_1::MergeStatus* status) {
    std::string err;
    misc_virtual_ab_message message;

    if (!ReadMiscVirtualAbMessage(&message, &err)) {
        LOG(ERROR) << "Could not read merge status: " << err;
        return false;
    }

    // If the slot reverted after having created a snapshot, then the snapshot will
    // be thrown away at boot. Thus we don't count this as being in a snapshotted
    // state.
    *status = static_cast<MergeStatus>(message.merge_status);
    if (*status == MergeStatus::SNAPSHOTTED && current_slot == message.source_slot) {
        *status = MergeStatus::NONE;
    }
    return true;
}

}  // namespace bootable
}  // namespace android
