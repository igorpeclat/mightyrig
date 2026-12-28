#include "ak4619.hpp"
#include "gpio_ui.hpp"
#include "rt1176_regs.hpp"

namespace mr::bsp {

namespace {

constexpr uint32_t kSclBit        = (1u << 13);  // GPIO11[13]
constexpr uint32_t kSdaBit        = (1u << 14);  // GPIO11[14]
constexpr uint32_t kResetBit      = (1u << 0);   // GPIO8[0]
constexpr uint32_t kHpAmpEnable   = (1u << 5);   // GPIO8[5] (verified from V3.0.5 0x5cde/0x5dae)
constexpr uint32_t kAnalogMuteMsk = 0x8800u;     // GPIO7 bits 11 & 15

// Verified 21-byte stock register table from MP3_OR_V3.0.5 / mighty-nam (MIT)
constexpr uint8_t kStockAk4619Regs[21] = {
    0x37, 0xac, 0x1c, 0x03, 0x22, 0x82, 0x30,
    0x30, 0x30, 0x30, 0x00, 0x55, 0x00, 0x00,
    0x18, 0x18, 0x18, 0x18, 0x04, 0x05, 0x0a
};

inline void busy_wait_us(uint32_t us) noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    // Use hardware 996 MHz DWT cycle counter for accurate microsecond delays (no -O3 speed-up!)
    const uint32_t cycles_per_us = 1000u;
    const uint32_t start = dwt_cycles();
    const uint32_t target = us * cycles_per_us;
    while ((dwt_cycles() - start) < target) {
        __asm__ volatile("nop");
    }
#else
    (void)us;
#endif
}

}  // namespace

void Ak4619Codec::i2c_delay() noexcept {
    busy_wait_us(10u);  // ~25 kHz Standard-mode I2C (matches V3.0.5 conservative bit-bang timing)
}

void Ak4619Codec::i2c_start() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    auto& g11 = hw::gpio(hw::kGpio11Base);
    g11.GDIR |= (kSclBit | kSdaBit);
    g11.DR_SET = (kSclBit | kSdaBit);
    i2c_delay();
    g11.DR_CLEAR = kSdaBit;
    i2c_delay();
    g11.DR_CLEAR = kSclBit;
    i2c_delay();
#endif
}

void Ak4619Codec::i2c_stop() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    auto& g11 = hw::gpio(hw::kGpio11Base);
    g11.GDIR |= (kSclBit | kSdaBit);
    g11.DR_CLEAR = kSdaBit;
    i2c_delay();
    g11.DR_SET = kSclBit;
    i2c_delay();
    g11.DR_SET = kSdaBit;
    i2c_delay();
#endif
}

bool Ak4619Codec::i2c_write_byte(uint8_t byte) noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    auto& g11 = hw::gpio(hw::kGpio11Base);
    g11.GDIR |= (kSclBit | kSdaBit);
    for (int bit = 7; bit >= 0; --bit) {
        if (byte & (1u << bit)) g11.DR_SET = kSdaBit;
        else g11.DR_CLEAR = kSdaBit;
        i2c_delay();
        g11.DR_SET = kSclBit;
        i2c_delay();
        g11.DR_CLEAR = kSclBit;
        i2c_delay();
    }
    // Release SDA for ACK bit (matches V3.0.5 0x8864..0x88ba Wait-ACK sequence)
    g11.DR_SET = kSdaBit;
    g11.GDIR &= ~kSdaBit;
    i2c_delay();
    g11.DR_SET = kSclBit;
    i2c_delay();
    bool ack = false;
    for (uint32_t t = 0; t < 20u; ++t) {
        if ((g11.DR & kSdaBit) == 0u) {
            ack = true;
            break;
        }
        busy_wait_us(5u);
    }
    g11.DR_CLEAR = kSclBit;
    i2c_delay();
    g11.GDIR |= kSdaBit;
    return ack;
#else
    (void)byte;
    return true;
#endif
}

bool Ak4619Codec::write_register(uint8_t reg, uint8_t value) noexcept {
    if (reg >= kNumStockRegs) return false;
    i2c_start();
    const bool ok = i2c_write_byte(static_cast<uint8_t>(kI2cAddr7 << 1))
                 && i2c_write_byte(reg)
                 && i2c_write_byte(value);
    i2c_stop();
    return ok;
}

void Ak4619Codec::set_analog_mute(bool muted) noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    // Verified from V3.0.5 (0x5cc0..0x5ce2 & 0x8c6e):
    // - GPIO7 bits 11 & 15 (0x8800) MUST stay LOW (0) for normal output (HIGH mutes/shunts analog out!)
    // - GPIO8 bit 5 (0x20) is Headphone Amp Enable: LOW = muted/off, HIGH = unmuted/on!
    auto& g7 = hw::gpio(hw::kGpio7Base);
    auto& g8 = hw::gpio(hw::kGpio8Base);
    g7.GDIR |= kAnalogMuteMsk;
    g8.GDIR |= kHpAmpEnable;
    g7.DR_CLEAR = kAnalogMuteMsk;
    if (muted) {
        g8.DR_CLEAR = kHpAmpEnable;
    } else {
        g8.DR_SET = kHpAmpEnable;
    }
#else
    (void)muted;
#endif
}

bool Ak4619Codec::set_digital_mute(bool muted) noexcept {
    // Reg 0x10..0x13 hold DAC digital attenuation/mute settings
    const uint8_t val = muted ? 0xFFu : 0x18u;
    return write_register(0x0Eu, val) && write_register(0x0Fu, val)
        && write_register(0x10u, val) && write_register(0x11u, val);
}

bool Ak4619Codec::init_muted() noexcept {
    initialized_ = false;
    acked_count_ = 0;
    // 1. Keep analog mute engaged throughout reset and I2C bring-up
    set_analog_mute(true);

#if defined(__arm__) || defined(__ARM_ARCH)
    // Configure AK4619 Reset (GPIO8_IO00), Analog Mute (GPIO7_IO11/15), and HP Amp Enable (GPIO8_IO05)
    hw::mmio32(0x400E8090u) = 0x0Au;  // GPIO_EMC_B1_32 -> GPIO8_IO00 (AK4619 PDN/Reset)
    hw::mmio32(0x400E82D4u) = 0x0Eu;
    hw::mmio32(0x400E803Cu) = 0x0Au;  // GPIO_EMC_B1_11 -> GPIO7_IO11 (Analog Mute)
    hw::mmio32(0x400E8280u) = 0x0Eu;
    hw::mmio32(0x400E804Cu) = 0x0Au;  // GPIO_EMC_B1_15 -> GPIO7_IO15 (Analog Mute)
    hw::mmio32(0x400E8290u) = 0x0Eu;
    hw::mmio32(0x400E80A4u) = 0x0Au;  // GPIO_EMC_B1_37 -> GPIO8_IO05 (Headphone Amp Enable)
    hw::mmio32(0x400E82E8u) = 0x0Eu;

    // Configure AK4619 bit-bang I2C pins (GPIO11_IO13 SCL, GPIO11_IO14 SDA — V3.0.5 0x8bea..0x8c0c, +SION)
    hw::mmio32(0x400E8244u) = 0x1Au;  // GPIO_DISP_B2_12 -> GPIO11_IO13 + SION
    hw::mmio32(0x400E8248u) = 0x1Au;  // GPIO_DISP_B2_13 -> GPIO11_IO14 + SION
    hw::mmio32(0x400E8488u) = 0x0Eu;
    hw::mmio32(0x400E848Cu) = 0x0Eu;
    auto& g11 = hw::gpio(hw::kGpio11Base);
    g11.DR_SET = (kSclBit | kSdaBit);
    g11.GDIR |= (kSclBit | kSdaBit);

    set_analog_mute(true);

    auto& g8 = hw::gpio(hw::kGpio8Base);
    g8.GDIR |= kResetBit;
    g8.DR_CLEAR = kResetBit;
    busy_wait_us(20000u);  // 20 ms reset pulse (exact DWT timing)
    g8.DR_SET = kResetBit;
    busy_wait_us(50000u);  // 50 ms post-reset settle
#endif

    // 2. Program all 21 stock registers (count ACKs for diagnostics)
    uint8_t ok_cnt = 0;
    for (uint8_t reg = 0; reg < kNumStockRegs; ++reg) {
        if (write_register(reg, kStockAk4619Regs[reg])) {
            ++ok_cnt;
        }
    }
    acked_count_ = ok_cnt;
    initialized_ = (ok_cnt == kNumStockRegs);
    return initialized_;
}

}  // namespace mr::bsp
