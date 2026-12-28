#include "gpio_ui.hpp"
#include "rt1176_regs.hpp"

namespace mr::bsp {

namespace {

volatile uint32_t g_ms_ticks = 0;

// Hardware pin bitmasks extracted & verified from MP3_OR_V3.0.5.bin (BOARD_InitPins 0x7748..0x78fc & LED 0x6088..0x614c):
// - IOMUXC clock gate: 0x40CC6620 = 1
// - POWER_HOLD_MAIN: GPIO8_IO29 (bit 29 = 0x20000000, mux 0x400E8104=0x0A, pad 0x400E8348=0x0E)
// - POWER_HOLD_RAIL: GPIO8_IO02 (bit  2 = 0x00000004, mux 0x400E8098=0x0A, pad 0x400E82DC=0x04)
// - AK4619 Reset:    GPIO8_IO00 (bit  0 = 0x00000001, active-low reset)
// - AK4619 Mute:     GPIO7 mask 0x8800 (bits 11 & 15)
// - PRESET button:   GPIO_EMC_B1_39 -> GPIO8_IO07 (bit 7)
// - POWER button:    GPIO_EMC_B2_03 -> GPIO8_IO13 (bit 13)
// - PRESET RGB LED:  GPIO8_IO25 (0x02000000), GPIO8_IO14 (0x00004000), GPIO8_IO22 (0x00400000) (active-high!)
constexpr uint32_t kCodecResetBit     = (1u << 0);
constexpr uint32_t kPowerHoldRailBit  = (1u << 2);
constexpr uint32_t kPowerHoldMainBit  = (1u << 29);
constexpr uint32_t kCodecMuteMask     = 0x8800u;
constexpr uint32_t kPresetBtnBit      = (1u << 7);   // GPIO8_IO07
constexpr uint32_t kPowerBtnBit       = (1u << 13);  // GPIO8_IO13
constexpr uint32_t kVolDownBtnBit     = (1u << 14);  // GPIO7_IO14 (verified V3.0.5 0x9df8/0xa148)
constexpr uint32_t kVolUpBtnBit       = (1u << 8);   // GPIO10_IO08 (verified V3.0.5 0x9e0c/0xa162)
constexpr uint32_t kLedRedBit         = (1u << 25);  // GPIO8_IO25 (mux 0x400E80F4)
constexpr uint32_t kLedGreenBit       = (1u << 14);  // GPIO8_IO14 (mux 0x400E80C8)
constexpr uint32_t kLedBlueBit        = (1u << 22);  // GPIO8_IO22 (mux 0x400E80E8)
constexpr uint32_t kLedAllMask        = kLedRedBit | kLedGreenBit | kLedBlueBit;

}  // namespace

void board_latch_power_hold() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    // 1. Enable IOMUXC (0x40CC6620) and GPIO1..13 (0x40CC6660) clock gates (V3.0.5 0x774c & 0x5f66)!
    hw::mmio32(0x40CC6620u) = 1u;
    hw::mmio32(0x40CC6660u) = 1u;
    __asm__ volatile("dsb\nisb" ::: "memory");

    // 2. Latch POWER_HOLD_MAIN (GPIO8_IO29), POWER_HOLD_RAIL (GPIO8_IO02), and GPIO10_IO27 HIGH!
    auto& g8 = hw::gpio(hw::kGpio8Base);
    g8.DR_SET = kPowerHoldMainBit;
    g8.GDIR |= (kPowerHoldMainBit | kPowerHoldRailBit | kLedAllMask);

    hw::mmio32(0x400E8104u) = 0x0Au;  // GPIO8_IO29 mux (ALT5+SION)
    hw::mmio32(0x400E8348u) = 0x0Eu;  // GPIO8_IO29 pad
    hw::mmio32(0x400E8098u) = 0x0Au;  // GPIO8_IO02 mux
    hw::mmio32(0x400E82DCu) = 0x04u;  // GPIO8_IO02 pad
    g8.DR_SET = kPowerHoldRailBit;

    auto& g10 = hw::gpio(hw::kGpio10Base);
    g10.DR_SET = (1u << 27);
    g10.GDIR |= (1u << 27);
    hw::mmio32(0x400E81FCu) = 0x0Au;  // GPIO10_IO27 mux
    hw::mmio32(0x400E8440u) = 0x04u;  // GPIO10_IO27 pad

    // 3. Configure RGB LED muxes (GPIO8_IO14 Green, GPIO8_IO22 Blue, GPIO8_IO25 Red)
    hw::mmio32(0x400E80C8u) = 0x0Au;
    hw::mmio32(0x400E830Cu) = 0x0Eu;
    hw::mmio32(0x400E80E8u) = 0x0Au;
    hw::mmio32(0x400E832Cu) = 0x0Eu;
    hw::mmio32(0x400E80F4u) = 0x0Au;
    hw::mmio32(0x400E8338u) = 0x0Eu;

    // 4. Configure PRESET (GPIO8_IO07), POWER (GPIO8_IO13), VOL- (GPIO7_IO14), VOL+ (GPIO10_IO08) inputs
    hw::mmio32(0x400E80ACu) = 0x0Au;
    hw::mmio32(0x400E82F0u) = 0x0Eu;
    hw::mmio32(0x400E80C4u) = 0x0Au;
    hw::mmio32(0x400E8308u) = 0x0Eu;
    hw::mmio32(0x400E8048u) = 0x0Au;  // GPIO7_IO14 (VOL-)
    hw::mmio32(0x400E828Cu) = 0x0Eu;
    hw::mmio32(0x400E81B0u) = 0x0Au;  // GPIO10_IO08 (VOL+)
    hw::mmio32(0x400E83F4u) = 0x0Eu;
    g8.GDIR &= ~(kPresetBtnBit | kPowerBtnBit);
    hw::gpio(hw::kGpio7Base).GDIR &= ~kVolDownBtnBit;
    g10.GDIR &= ~kVolUpBtnBit;
    __asm__ volatile("dsb\nisb" ::: "memory");
#endif
}

[[noreturn]] void board_power_off() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    __asm__ volatile("cpsid i" ::: "memory");
    auto& g8 = hw::gpio(hw::kGpio8Base);
    // Exact V3.0.5 power-off sequence (0x5cde..0x5d04):
    // 1. Mute headphone amp (GPIO8_IO05 = 0) and settle ~20 ms
    g8.DR_CLEAR = (1u << 5);
    for (uint32_t i = 0; i < 4000000u; ++i) { __asm__ volatile("nop"); }
    // 2. Disable analog rail (GPIO8_IO02 = 0), codec reset (GPIO8_IO00 = 0), and LEDs
    g8.DR_CLEAR = kPowerHoldRailBit | kCodecResetBit | kLedAllMask;
    // 3. Release main POWER_HOLD latch (GPIO8_IO29 = 0)
    g8.DR_CLEAR = kPowerHoldMainBit;
#endif
    for (;;) {
#if defined(__arm__) || defined(__ARM_ARCH)
        __asm__ volatile("wfi");
#endif
    }
}

void audio_codec_hold_silent() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    // Hold AK4619 in reset (GPIO8[0] = 0) and force analog mute outputs (GPIO7 0x8800 = 0)
    auto& g8 = hw::gpio(hw::kGpio8Base);
    auto& g7 = hw::gpio(hw::kGpio7Base);
    g8.GDIR |= kCodecResetBit;
    g8.DR_CLEAR = kCodecResetBit;
    g7.GDIR |= kCodecMuteMask;
    g7.DR_CLEAR = kCodecMuteMask;
#endif
}

bool is_preset_button_pressed() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    return (hw::gpio(hw::kGpio8Base).PSR & kPresetBtnBit) == 0u;
#else
    return false;
#endif
}

bool is_power_button_pressed() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    return (hw::gpio(hw::kGpio8Base).PSR & kPowerBtnBit) == 0u;
#else
    return false;
#endif
}

bool is_vol_up_pressed() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    return (hw::gpio(hw::kGpio10Base).PSR & kVolUpBtnBit) == 0u;
#else
    return false;
#endif
}

bool is_vol_down_pressed() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    return (hw::gpio(hw::kGpio7Base).PSR & kVolDownBtnBit) == 0u;
#else
    return false;
#endif
}

void set_status_led(LedColor color) noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    auto& g8 = hw::gpio(hw::kGpio8Base);
    g8.GDIR |= kLedAllMask;
    g8.DR_CLEAR = kLedAllMask;
    switch (color) {
        case LedColor::Green:  g8.DR_SET = kLedGreenBit; break;
        case LedColor::Orange: g8.DR_SET = kLedRedBit | kLedGreenBit; break;
        case LedColor::Blue:   g8.DR_SET = kLedBlueBit; break;
        case LedColor::Red:    g8.DR_SET = kLedRedBit; break;
        case LedColor::Off:
        default: break;
    }
#else
    (void)color;
#endif
}

void init_timers_and_dwt() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    // Enable DWT cycle counter for accurate DSP profiling
    hw::mmio32(hw::kDemcrAddr) |= (1u << 24);  // TRCENA
    hw::mmio32(hw::kDwtLarAddr) = 0xC5ACCE55u;
    hw::mmio32(hw::kDwtCyccntAddr) = 0u;
    hw::mmio32(hw::kDwtCtrlAddr) |= 1u;

    // Configure Cortex-M7 internal SysTick for 1 ms tick (zero external clock-gate dependency!)
    const ClockAudit clk = audit_arm_clock_hz();
    const uint32_t hz = (clk.derived_ok && clk.arm_hz >= 24000000u) ? clk.arm_hz : 600000000u;
    const uint32_t reload = (hz / 1000u) - 1u;
    hw::mmio32(0xE000E010u) = 0u;               // SYST_CSR = 0
    hw::mmio32(0xE000E014u) = reload & 0x00FFFFFFu;  // SYST_RVR
    hw::mmio32(0xE000E018u) = 0u;               // SYST_CVR
    hw::mmio32(0xE000E010u) = 0x07u;            // CLKSOURCE=CPU | TICKINT | ENABLE
#endif
}

uint32_t millis() noexcept {
    return g_ms_ticks;
}

uint32_t dwt_cycles() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    return hw::mmio32(hw::kDwtCyccntAddr);
#else
    return 0u;
#endif
}

ClockAudit audit_arm_clock_hz() noexcept {
    ClockAudit out{};
#if defined(__arm__) || defined(__ARM_ARCH)
    const uint32_t a0 = hw::mmio32(hw::kCcmBase + 0x00u);
    const uint32_t a1 = hw::mmio32(hw::kCcmBase + 0x20u);
    const uint32_t a3 = hw::mmio32(hw::kAnadigPllBase + 0x200u);
    out.root_control = a0;
    out.root_status0 = a1;
    out.arm_pll = a3;

    // Verify ARM PLL is active and locked on 24 MHz nominal crystal
    if (((a1 >> 8) & 7u) == 4u && ((a3 & 0x20006000u) == 0x20006000u)) {
        const uint32_t fb = a3 & 255u;
        const uint32_t post = (a3 >> 15) & 3u;
        const uint32_t div = 2u * (post == 3u ? 1u : (2u << post)) * ((a1 & 255u) + 1u);
        if (fb >= 104u && fb <= 208u && div > 0u) {
            out.arm_hz = (12000000u * fb) / (div / 2u);
            out.derived_ok = true;
        }
    }
#endif
    return out;
}

void ButtonDebouncer::update(bool raw_pressed) noexcept {
    prev_pressed = stable_pressed;
    if (raw_pressed) {
        if (hold_ms < 60000u) ++hold_ms;
        if (hold_ms >= 20u) stable_pressed = true;
    } else {
        hold_ms = 0u;
        stable_pressed = false;
    }
}

}  // namespace mr::bsp

extern "C" void mr_systick_handler() {
    mr::bsp::g_ms_ticks += 1u;
}

extern "C" void mr_gpt1_irq_handler() {
#if defined(__arm__) || defined(__ARM_ARCH)
    mr::hw::gpt1().SR = 1u;  // Clear OF1
#endif
}
