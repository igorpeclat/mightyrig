#pragma once
#include <stdint.h>

namespace mr::boot {

constexpr uint32_t kBootGuardMagic = 0x4D524247u;  // "MRBG"
constexpr uint32_t kMaxBootAttemptsBeforeSafeMode = 3u;
constexpr uint32_t kHealthyUptimeMs = 10000u;

enum class SafeModeReason : uint32_t {
    None = 0,
    BootLoopDetected = 1,
    PresetButtonHeld = 2,
    HardFaultRecorded = 3,
    HostRequested = 4,
};

struct CrashJournal {
    uint32_t magic;
    uint32_t boot_attempts;
    uint32_t total_boots;
    uint32_t safe_mode_reason;
    uint32_t fault_count;
    uint32_t last_fault_ipsr;
    uint32_t last_fault_pc;
    uint32_t last_fault_lr;
    uint32_t last_fault_cfsr;
    uint32_t last_fault_hfsr;
    uint32_t last_uptime_ms;
    uint32_t crc32;
};

static_assert(sizeof(CrashJournal) == 48, "CrashJournal must stay 48 bytes");

class BootGuard {
public:
    explicit BootGuard(CrashJournal& backing) noexcept : journal_(backing) {}

    // Call once early in boot. Returns true if Safe Mode MUST be entered.
    bool on_boot(bool preset_button_held) noexcept;

    // Call once system has stayed healthy for >= kHealthyUptimeMs.
    void mark_healthy(uint32_t uptime_ms) noexcept;

    // Call from fault handler (or unit test) to persist crash context across warm reset.
    void record_fault(uint32_t ipsr, uint32_t pc, uint32_t lr,
                      uint32_t cfsr, uint32_t hfsr) noexcept;

    void clear_faults_and_reset_counter() noexcept;

    bool is_safe_mode() const noexcept { return safe_mode_; }
    SafeModeReason reason() const noexcept {
        return static_cast<SafeModeReason>(journal_.safe_mode_reason);
    }
    const CrashJournal& journal() const noexcept { return journal_; }

private:
    static uint32_t compute_crc(const CrashJournal& j) noexcept;
    void seal() noexcept;

    CrashJournal& journal_;
    bool safe_mode_ = false;
    bool marked_healthy_ = false;
};

// Global .noinit.guard instance accessor (placed at 0x20200000 on RT1176)
CrashJournal& global_crash_journal() noexcept;

}  // namespace mr::boot

extern "C" void mr_boot_guard_record_fault(const uint32_t* stacked_frame, uint32_t ipsr) noexcept;
