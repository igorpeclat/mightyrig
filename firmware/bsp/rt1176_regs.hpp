#pragma once
#include <stdint.h>

namespace mr::hw {

// Verified MIMXRT1176 peripheral base addresses (MP3_OR_V3.0.5.bin + RT1170 RM Rev.5)
constexpr uint32_t kLpadc1Base   = 0x40050000u;
constexpr uint32_t kEdma0Base    = 0x40070000u;
constexpr uint32_t kLpuart6Base  = 0x40090000u;
constexpr uint32_t kFlexspi1Base = 0x400CC000u;
constexpr uint32_t kGpt1Base     = 0x400EC000u;
constexpr uint32_t kSai1Base     = 0x40404000u;
constexpr uint32_t kUsbOtg1Base  = 0x40430000u;
constexpr uint32_t kUsbPhy1Base  = 0x40434000u;
constexpr uint32_t kGpio7Base    = 0x40C5C000u;
constexpr uint32_t kGpio8Base    = 0x40C60000u;
constexpr uint32_t kGpio10Base   = 0x40C68000u;
constexpr uint32_t kGpio11Base   = 0x40C6C000u;
constexpr uint32_t kAnadigPllBase = 0x40C84000u;
constexpr uint32_t kCcmBase      = 0x40CC0000u;

// ARM Cortex-M7 Core Debug / DWT / NVIC / SCB
constexpr uint32_t kDemcrAddr    = 0xE000EDFCu;
constexpr uint32_t kDwtCtrlAddr  = 0xE0001000u;
constexpr uint32_t kDwtCyccntAddr = 0xE0001004u;
constexpr uint32_t kDwtLarAddr   = 0xE0001FB0u;
constexpr uint32_t kNvicIserBase = 0xE000E100u;

struct GpioRegs {
    volatile uint32_t DR;
    volatile uint32_t GDIR;
    volatile uint32_t PSR;
    volatile uint32_t ICR1;
    volatile uint32_t ICR2;
    volatile uint32_t IMR;
    volatile uint32_t ISR;
    volatile uint32_t EDGE_SEL;
    uint32_t reserved[25];
    volatile uint32_t DR_SET;
    volatile uint32_t DR_CLEAR;
    volatile uint32_t DR_TOGGLE;
};

struct GptRegs {
    volatile uint32_t CR;
    volatile uint32_t PR;
    volatile uint32_t SR;
    volatile uint32_t IR;
    volatile uint32_t OCR1;
    volatile uint32_t OCR2;
    volatile uint32_t OCR3;
    volatile uint32_t ICR1;
    volatile uint32_t ICR2;
    volatile uint32_t CNT;
};

inline volatile uint32_t& mmio32(uint32_t addr) noexcept {
    return *reinterpret_cast<volatile uint32_t*>(addr);
}

inline GpioRegs& gpio(uint32_t base) noexcept {
    return *reinterpret_cast<GpioRegs*>(base);
}

inline GptRegs& gpt1() noexcept {
    return *reinterpret_cast<GptRegs*>(kGpt1Base);
}

inline void nvic_enable_irq(uint32_t irq) noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    mmio32(kNvicIserBase + ((irq >> 5) * 4u)) = (1u << (irq & 31u));
#else
    (void)irq;
#endif
}

}  // namespace mr::hw
