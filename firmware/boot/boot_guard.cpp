#include "boot_guard.hpp"
#include "common/mr_freestanding.hpp"

namespace mr::boot {

#if defined(__arm__) || defined(__ARM_ARCH)
__attribute__((section(".noinit.guard"), aligned(32)))
static CrashJournal g_crash_journal;
#else
static CrashJournal g_crash_journal;
#endif

CrashJournal& global_crash_journal() noexcept {
    return g_crash_journal;
}

uint32_t BootGuard::compute_crc(const CrashJournal& j) noexcept {
    const auto* data = reinterpret_cast<const uint8_t*>(&j);
    const uint32_t len = sizeof(CrashJournal) - sizeof(uint32_t);
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ (0xEDB88320u & (-(crc & 1u)));
        }
    }
    return ~crc;
}

void BootGuard::seal() noexcept {
    journal_.magic = kBootGuardMagic;
    journal_.crc32 = compute_crc(journal_);
}

bool BootGuard::on_boot(bool preset_button_held) noexcept {
    const bool valid = (journal_.magic == kBootGuardMagic)
                    && (journal_.crc32 == compute_crc(journal_));
    if (!valid) {
        mr::mem::set(&journal_, 0, sizeof(journal_));
        journal_.magic = kBootGuardMagic;
    }

    journal_.total_boots += 1u;
    marked_healthy_ = false;

    if (preset_button_held) {
        safe_mode_ = true;
        journal_.safe_mode_reason = static_cast<uint32_t>(SafeModeReason::PresetButtonHeld);
        seal();
        return true;
    }

    if (journal_.boot_attempts >= kMaxBootAttemptsBeforeSafeMode) {
        safe_mode_ = true;
        journal_.safe_mode_reason = (journal_.fault_count > 0)
            ? static_cast<uint32_t>(SafeModeReason::HardFaultRecorded)
            : static_cast<uint32_t>(SafeModeReason::BootLoopDetected);
        seal();
        return true;
    }

    // Increment attempt counter BEFORE risky peripheral init; cleared only after 10s healthy!
    journal_.boot_attempts += 1u;
    safe_mode_ = false;
    journal_.safe_mode_reason = static_cast<uint32_t>(SafeModeReason::None);
    seal();
    return false;
}

void BootGuard::mark_healthy(uint32_t uptime_ms) noexcept {
    journal_.last_uptime_ms = uptime_ms;
    if (!safe_mode_ && !marked_healthy_ && uptime_ms >= kHealthyUptimeMs) {
        journal_.boot_attempts = 0u;
        marked_healthy_ = true;
    }
    seal();
}

void BootGuard::record_fault(uint32_t ipsr, uint32_t pc, uint32_t lr,
                             uint32_t cfsr, uint32_t hfsr) noexcept {
    if (journal_.magic != kBootGuardMagic) {
        mr::mem::set(&journal_, 0, sizeof(journal_));
    }
    journal_.fault_count += 1u;
    journal_.last_fault_ipsr = ipsr;
    journal_.last_fault_pc = pc;
    journal_.last_fault_lr = lr;
    journal_.last_fault_cfsr = cfsr;
    journal_.last_fault_hfsr = hfsr;
    seal();
}

void BootGuard::clear_faults_and_reset_counter() noexcept {
    journal_.boot_attempts = 0u;
    journal_.safe_mode_reason = static_cast<uint32_t>(SafeModeReason::None);
    journal_.fault_count = 0u;
    journal_.last_fault_ipsr = 0u;
    journal_.last_fault_pc = 0u;
    journal_.last_fault_lr = 0u;
    journal_.last_fault_cfsr = 0u;
    journal_.last_fault_hfsr = 0u;
    safe_mode_ = false;
    seal();
}

}  // namespace mr::boot

extern "C" void mr_boot_guard_record_fault(const uint32_t* stacked_frame, uint32_t ipsr) noexcept {
    // ARM Cortex-M exception frame: [0]=R0, [1]=R1, [2]=R2, [3]=R3, [4]=R12, [5]=LR, [6]=PC, [7]=xPSR
    uint32_t lr = 0, pc = 0, cfsr = 0, hfsr = 0;
    if (stacked_frame) {
        lr = stacked_frame[5];
        pc = stacked_frame[6];
    }
#if defined(__arm__) || defined(__ARM_ARCH)
    cfsr = *reinterpret_cast<const volatile uint32_t*>(0xE000ED28u);
    hfsr = *reinterpret_cast<const volatile uint32_t*>(0xE000ED2Cu);
#endif
    mr::boot::BootGuard guard(mr::boot::global_crash_journal());
    guard.record_fault(ipsr, pc, lr, cfsr, hfsr);
}
