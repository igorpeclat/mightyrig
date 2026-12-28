#pragma once
#include "preset_schema.hpp"
#include <stdint.h>

namespace mr::storage {

enum class BankResult : uint8_t {
    Ok = 0,
    Empty = 1,
    Invalid = 2,
    IoError = 3,
    VerifyError = 4,
    Exhausted = 5,
};

// Abstract FlexSPI NOR backend (on RT1176, strictly backed by NXP Boot ROM API).
struct FlashIO {
    void* ctx = nullptr;
    bool (*read)(void* ctx, uint32_t addr, uint8_t* out, uint32_t len) = nullptr;
    bool (*erase_4k)(void* ctx, uint32_t addr) = nullptr;
    bool (*program_page)(void* ctx, uint32_t addr, const uint8_t* data, uint32_t len) = nullptr;
};

// Atomic Dual-Copy A/B Preset Bank (32 presets x 2 copies x 16 KiB = 1 MiB).
// Protects against power loss at any erase/page/commit boundary and enforces
// mandatory byte-for-byte readback after every write.
class AtomicPresetBank {
public:
    AtomicPresetBank(uint32_t flash_base, FlashIO io) noexcept
        : base_(flash_base), io_(io) {}

    bool validate_record(const uint8_t* rec, uint32_t expected_slot) const noexcept;

    // Reads active valid copy of `slot` into `out`. Caller supplies two 16 KiB scratch buffers.
    BankResult load(uint32_t slot,
                    PresetPayload& out,
                    uint8_t* scratch_a,
                    uint8_t* scratch_b,
                    uint32_t* active_copy = nullptr,
                    uint32_t* generation = nullptr) const noexcept;

    // Atomically writes `payload` to the INACTIVE copy of `slot`, verifies full readback,
    // then writes the 4-byte commit marker and verifies readback again.
    BankResult save(uint32_t slot,
                    const PresetPayload& payload,
                    uint8_t* scratch_a,
                    uint8_t* scratch_b) noexcept;

private:
    uint32_t base_ = 0;
    FlashIO io_{};
};

}  // namespace mr::storage
