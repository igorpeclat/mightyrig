#pragma once
#include "storage/atomic_bank.hpp"
#include <stdint.h>

namespace mr::bsp {

// Dedicated MightyRig user storage partition in 16 MiB FlexSPI1 NOR:
//  - Bootloader (FORBIDDEN):  0x30000000 .. 0x3003FFFF
//  - Firmware app (RO):       0x30040000 .. 0x301FFFFF
//  - MightyRig Presets/NAM/IR: 0x30200000 .. 0x30EFFFFF (13 MiB safe partition!)
constexpr uint32_t kFlashBaseXip        = 0x30000000u;
constexpr uint32_t kUserFlashStartXip   = 0x30200000u;
constexpr uint32_t kUserFlashEndXip     = 0x30F00000u;
constexpr uint32_t kPresetBankOffset    = 0x00200000u;  // 0x30200000 XIP (32 slots * 32 KiB = 1 MiB)
constexpr uint32_t kNamModelBankOffset  = 0x00300000u;  // 0x30300000 XIP
constexpr uint32_t kCabIrBankOffset     = 0x00500000u;  // 0x30500000 XIP

// Safe MIMXRT1176 FlexSPI NOR Driver using NXP Boot ROM API ONLY!
// NEVER performs manual FlexSPI IP FIFO writes (eliminates NOR_PROGRAM_FIFO_DEFECT).
// Every write:
//  1. Enforces strict bounds inside [kUserFlashStartXip, kUserFlashEndXip).
//  2. Suspends interrupts & temporarily unlocks MPU region 3 (NXP ROM RAM 0x20240000).
//  3. Calls NXP ROM_FLEXSPI_NorFlash_* driver.
//  4. Invalidates D-Cache + resets FlexSPI AHB read buffers.
//  5. Performs mandatory byte-for-byte readback verification!
class FlexSpiRomDriver {
public:
    bool init() noexcept;
    bool is_ready() const noexcept { return ready_; }

    // Bounds check helper (unit-tested on host!)
    static bool is_safe_user_range(uint32_t flash_offset, uint32_t len) noexcept;

    bool read(uint32_t flash_offset, uint8_t* dst, uint32_t len) noexcept;
    bool erase_sector_4k(uint32_t flash_offset) noexcept;
    bool program_page_256(uint32_t flash_offset, const uint8_t* src, uint32_t len) noexcept;

    mr::storage::FlashIO as_flash_ops() noexcept;

private:
    bool ready_ = false;
    uint32_t rom_nor_config_[128]{};  // 512-byte flexspi_nor_config_t
};

}  // namespace mr::bsp
