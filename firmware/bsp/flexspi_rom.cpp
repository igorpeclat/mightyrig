#include "flexspi_rom.hpp"
#include "boot/mpu_cache.hpp"
#include "bsp/rt1176_regs.hpp"
#include "common/mr_freestanding.hpp"

namespace mr::bsp {

namespace {

// MIMXRT1176 Boot ROM API tree pointer at 0x0021001C (RT1170 RM Rev.5 Ch.10)
#if defined(__arm__) || defined(__ARM_ARCH)
struct FlexspiNorDriverApi {
    uint32_t version;
    int32_t (*init)(uint32_t instance, void* config);
    int32_t (*program)(uint32_t instance, void* config, uint32_t dst_addr, const uint32_t* src);
    int32_t (*erase_all)(uint32_t instance, void* config);
    int32_t (*erase)(uint32_t instance, void* config, uint32_t start, uint32_t length);
    int32_t (*read)(uint32_t instance, void* config, uint32_t* dst, uint32_t start, uint32_t bytes);
    void    (*clear_cache)(uint32_t instance);
    int32_t (*xfer)(uint32_t instance, void* xfer);
    int32_t (*update_lut)(uint32_t instance, uint32_t seq_index, const uint32_t* lut_base, uint32_t seq_num);
    int32_t (*get_config)(uint32_t instance, void* config, void* option);
};

struct RomBootloaderTree {
    void (*run_bootloader)(void* arg);
    uint32_t version;
    const char* copyright;
    uint32_t reserved0;
    const FlexspiNorDriverApi* flexspi_nor;
};

constexpr uint32_t kRomApiTreePtr = 0x0021001Cu;
constexpr uint32_t kFlexSpiInstance = 1u;  // FLEXSPI1

inline const FlexspiNorDriverApi* rom_nor_api() noexcept {
    const auto* tree = *reinterpret_cast<const RomBootloaderTree* const*>(kRomApiTreePtr);
    return tree ? tree->flexspi_nor : nullptr;
}

// Temporarily allow RW access to MPU Region 3 (NXP ROM RAM 0x20240000..0x2024FFFF) during ROM call
inline void set_rom_ram_accessible(bool allow) noexcept {
    constexpr uint32_t kMpuRnr  = 0xE000ED98u;
    constexpr uint32_t kMpuRbar = 0xE000ED9Cu;
    constexpr uint32_t kMpuRasr = 0xE000EDA0u;
    const uint32_t ap = allow ? 3u : 0u;  // AP=3 RW vs AP=0 No-Access
    const uint32_t rasr = (1u << 28) | (ap << 24) | (1u << 19) | (15u << 1) | 1u;
    __asm__ volatile("dsb" ::: "memory");
    hw::mmio32(kMpuRnr) = 3u;
    hw::mmio32(kMpuRbar) = 0x20240000u;
    hw::mmio32(kMpuRasr) = rasr;
    __asm__ volatile("dsb\nisb" ::: "memory");
}
#endif

static bool thunk_read(void* ctx, uint32_t addr, uint8_t* dst, uint32_t len) noexcept {
    return static_cast<FlexSpiRomDriver*>(ctx)->read(addr, dst, len);
}

static bool thunk_erase(void* ctx, uint32_t addr) noexcept {
    return static_cast<FlexSpiRomDriver*>(ctx)->erase_sector_4k(addr);
}

static bool thunk_prog(void* ctx, uint32_t addr, const uint8_t* src, uint32_t len) noexcept {
    return static_cast<FlexSpiRomDriver*>(ctx)->program_page_256(addr, src, len);
}

}  // namespace

bool FlexSpiRomDriver::is_safe_user_range(uint32_t flash_offset, uint32_t len) noexcept {
    if (len == 0u) return false;
    const uint32_t xip_start = kFlashBaseXip + flash_offset;
    const uint32_t xip_end = xip_start + len;
    if (xip_end < xip_start) return false;  // uint32 overflow guard
    // Hard safety wall: NEVER touch Bootloader (0x30000000..0x3003FFFF) or App (0x30040000..0x301FFFFF)
    return (xip_start >= kUserFlashStartXip) && (xip_end <= kUserFlashEndXip);
}

bool FlexSpiRomDriver::init() noexcept {
    ready_ = false;
    mr::mem::set(rom_nor_config_, 0, sizeof(rom_nor_config_));
#if defined(__arm__) || defined(__ARM_ARCH)
    const auto* api = rom_nor_api();
    if (!api || !api->get_config || !api->init) return false;

    uint32_t primask = 0;
    __asm__ volatile("mrs %0, primask\ncpsid i" : "=r"(primask) :: "memory");
    set_rom_ram_accessible(true);

    // Query SFDP automatically via ROM get_config (option0 = 0xC0000007 -> Quad SDR 133 MHz)
    uint32_t option[2] = {0xC0000007u, 0x00000000u};
    int32_t st = api->get_config(kFlexSpiInstance, rom_nor_config_, option);
    if (st == 0) {
        st = api->init(kFlexSpiInstance, rom_nor_config_);
    }

    set_rom_ram_accessible(false);
    __asm__ volatile("msr primask, %0" :: "r"(primask) : "memory");
    ready_ = (st == 0);
    return ready_;
#else
    return false;
#endif
}

bool FlexSpiRomDriver::read(uint32_t flash_offset, uint8_t* dst, uint32_t len) noexcept {
    if (!dst || !is_safe_user_range(flash_offset, len)) return false;
#if defined(__arm__) || defined(__ARM_ARCH)
    const auto* src = reinterpret_cast<const uint8_t*>(kFlashBaseXip + flash_offset);
    mr::boot::dcache_invalidate_range(const_cast<uint8_t*>(src), len);
    mr::mem::copy(dst, src, len);
    return true;
#else
    return false;
#endif
}

bool FlexSpiRomDriver::erase_sector_4k(uint32_t flash_offset) noexcept {
    if ((flash_offset & 0xFFFu) != 0u) return false;
    if (!is_safe_user_range(flash_offset, 4096u)) return false;
#if defined(__arm__) || defined(__ARM_ARCH)
    if (!ready_) return false;
    const auto* api = rom_nor_api();
    if (!api || !api->erase) return false;

    uint32_t primask = 0;
    __asm__ volatile("mrs %0, primask\ncpsid i" : "=r"(primask) :: "memory");
    set_rom_ram_accessible(true);
    const int32_t st = api->erase(kFlexSpiInstance, rom_nor_config_, flash_offset, 4096u);
    if (api->clear_cache) api->clear_cache(kFlexSpiInstance);
    set_rom_ram_accessible(false);
    __asm__ volatile("msr primask, %0" :: "r"(primask) : "memory");

    if (st != 0) return false;
    mr::boot::dcache_invalidate_range(reinterpret_cast<void*>(kFlashBaseXip + flash_offset), 4096u);
    return true;
#else
    return false;
#endif
}

bool FlexSpiRomDriver::program_page_256(uint32_t flash_offset, const uint8_t* src, uint32_t len) noexcept {
    if (!src || len == 0u || len > 256u) return false;
    if ((flash_offset & 0xFFu) != 0u) return false;
    if (!is_safe_user_range(flash_offset, 256u)) return false;
#if defined(__arm__) || defined(__ARM_ARCH)
    if (!ready_) return false;
    const auto* api = rom_nor_api();
    if (!api || !api->program) return false;

    // Pad partial page to 256 bytes (erased NOR value 0xFF) in aligned word buffer
    alignas(4) uint8_t page[256];
    mr::mem::set(page, 0xFF, sizeof(page));
    mr::mem::copy(page, src, len);

    uint32_t primask = 0;
    __asm__ volatile("mrs %0, primask\ncpsid i" : "=r"(primask) :: "memory");
    set_rom_ram_accessible(true);
    const int32_t st = api->program(kFlexSpiInstance, rom_nor_config_, flash_offset,
                                    reinterpret_cast<const uint32_t*>(page));
    if (api->clear_cache) api->clear_cache(kFlexSpiInstance);
    set_rom_ram_accessible(false);
    __asm__ volatile("msr primask, %0" :: "r"(primask) : "memory");
    if (st != 0) return false;

    // Mandatory post-program readback verification (catches any silent FIFO/cache defect!)
    uint8_t verify[256];
    if (!read(flash_offset, verify, len)) return false;
    return mr::mem::cmp(verify, src, len) == 0;
#else
    return false;
#endif
}

mr::storage::FlashIO FlexSpiRomDriver::as_flash_ops() noexcept {
    return {this, thunk_read, thunk_erase, thunk_prog};
}

}  // namespace mr::bsp
