#pragma once
#include <stdint.h>

namespace mr::boot {

// Configures Cortex-M7 MPU so OCRAM DMA/USB (0x20200000..0x2023FFFF) is strictly
// Normal Non-Cacheable, ROM RAM (0x20240000..0x2024FFFF) is protected, and Flash
// bootloader (0x30000000..0x3003FFFF) is never writable.
void configure_mpu_and_caches() noexcept;

void dcache_clean_range(const void* addr, uint32_t bytes) noexcept;
void dcache_invalidate_range(void* addr, uint32_t bytes) noexcept;

}  // namespace mr::boot
