#include "mpu_cache.hpp"

namespace mr::boot {

#if defined(__arm__) || defined(__ARM_ARCH)
namespace {

constexpr uint32_t kMpuCtrl = 0xE000ED94u;
constexpr uint32_t kMpuRnr  = 0xE000ED98u;
constexpr uint32_t kMpuRbar = 0xE000ED9Cu;
constexpr uint32_t kMpuRasr = 0xE000EDA0u;

constexpr uint32_t kScbCcr     = 0xE000ED14u;
constexpr uint32_t kScbIciallu = 0xE000EF50u;
constexpr uint32_t kScbDcimvac = 0xE000EF5Cu;
constexpr uint32_t kScbDccmvac = 0xE000EF68u;

inline volatile uint32_t& reg32(uint32_t addr) noexcept {
    return *reinterpret_cast<volatile uint32_t*>(addr);
}

inline void dsb() noexcept { __asm__ volatile("dsb" ::: "memory"); }
inline void isb() noexcept { __asm__ volatile("isb" ::: "memory"); }

inline void set_region(uint32_t idx, uint32_t base, uint32_t rasr) noexcept {
    reg32(kMpuRnr) = idx;
    reg32(kMpuRbar) = base;
    reg32(kMpuRasr) = rasr;
}

// RASR helper: XN (bit 28), AP (bits 26:24), TEX (21:19), S(18), C(17), B(16), SIZE(5:1), EN(0)
constexpr uint32_t make_rasr(bool xn, uint32_t ap, uint32_t tex, bool s, bool c, bool b, uint32_t size_enc) {
    return (xn ? (1u << 28) : 0u) | (ap << 24) | (tex << 19)
         | (s ? (1u << 18) : 0u) | (c ? (1u << 17) : 0u) | (b ? (1u << 16) : 0u)
         | (size_enc << 1) | 1u;
}

}  // namespace

void configure_mpu_and_caches() noexcept {
    // Disable I-Cache if already active before reconfiguring MPU (matches V3.0.5 0x73e8)
    dsb();
    isb();
    if (reg32(kScbCcr) & (1u << 17)) {
        reg32(kScbCcr) &= ~(1u << 17);
        reg32(kScbIciallu) = 0u;
        dsb();
        isb();
    }
    // Disable MPU during reconfiguration
    reg32(kMpuCtrl) = 0u;

    // Region 0: Background 4 GiB, Device/No-access default via PRIVDEFENA=1 or explicit rules
    // Size encoding = log2(bytes) - 1: 4GB=31, 512MB=28, 16MB=23, 256KB=17, 64KB=15
    // Region 0: ITCM 0x00000000 (256 KiB), Normal Non-Cacheable, RO+Exec (AP=6)
    set_region(0, 0x00000000u, make_rasr(false, 6u, 1u, false, false, false, 17u));
    // Region 1: DTCM 0x20000000 (256 KiB), Normal Non-Cacheable, RW, XN (AP=3)
    set_region(1, 0x20000000u, make_rasr(true, 3u, 1u, false, false, false, 17u));
    // Region 2: Full OCRAM window 0x20200000 (2 MiB, size_enc=20), Normal WBWA Cacheable, RW, XN
    set_region(2, 0x20200000u, make_rasr(true, 3u, 1u, false, true, true, 20u));
    // Region 3: NXP Boot ROM RAM 0x20240000 (64 KiB, size_enc=15), No-Access (AP=0) — overrides Region 2
    set_region(3, 0x20240000u, make_rasr(true, 0u, 1u, false, false, false, 15u));
    // Region 4: OCRAM1 DMA/USB/Guard 0x20250000 (64 KiB, size_enc=15), Normal Non-Cacheable, RW, XN — overrides Region 2!
    set_region(4, 0x20250000u, make_rasr(true, 3u, 1u, false, false, false, 15u));
    // Region 5: FlexSPI1 NOR 0x30000000 (16 MiB), Normal Write-Through, Read-Only (AP=6), XN
    set_region(5, 0x30000000u, make_rasr(true, 6u, 0u, false, true, false, 23u));
    // Region 6: Peripherals 0x40000000 (512 MiB), Device Shareable, RW, XN
    set_region(6, 0x40000000u, make_rasr(true, 3u, 0u, true, false, true, 28u));

    // Enable MPU with PRIVDEFENA=1 (privileged default map for PPB 0xE0000000+)
    reg32(kMpuCtrl) = (1u << 2) | (1u << 0);
    dsb();
    isb();

    // Invalidate and enable I-Cache (leave D-Cache off in Silent Bring-Up or enable safely later)
    reg32(kScbIciallu) = 0u;
    dsb();
    isb();
    reg32(kScbCcr) |= (1u << 17);  // SCB_CCR_IC_Msk
    dsb();
    isb();
}

void dcache_clean_range(const void* addr, uint32_t bytes) noexcept {
    uint32_t p = reinterpret_cast<uint32_t>(addr) & ~31u;
    const uint32_t end = reinterpret_cast<uint32_t>(addr) + bytes;
    dsb();
    while (p < end) {
        reg32(kScbDccmvac) = p;
        p += 32u;
    }
    dsb();
}

void dcache_invalidate_range(void* addr, uint32_t bytes) noexcept {
    uint32_t p = reinterpret_cast<uint32_t>(addr) & ~31u;
    const uint32_t end = reinterpret_cast<uint32_t>(addr) + bytes;
    dsb();
    while (p < end) {
        reg32(kScbDcimvac) = p;
        p += 32u;
    }
    dsb();
    isb();
}

#else
void configure_mpu_and_caches() noexcept {}
void dcache_clean_range(const void*, uint32_t) noexcept {}
void dcache_invalidate_range(void*, uint32_t) noexcept {}
#endif

}  // namespace mr::boot
