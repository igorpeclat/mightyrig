#include "battery_adc.hpp"
#include "rt1176_regs.hpp"

namespace mr::bsp {

BatteryStatus battery_from_raw_adc(uint16_t raw_12bit) noexcept {
    BatteryStatus st{};
    // Scale 12-bit ADC (0..4095) with 1.8V/2.15V divider calibration -> cell mV (3.20V..4.20V)
    const uint32_t mv = (static_cast<uint32_t>(raw_12bit) * 4300u) / 4095u;
    st.millivolts = static_cast<uint16_t>(mv);
    if (mv <= 3300u) {
        st.percent = 0u;
    } else if (mv >= 4180u) {
        st.percent = 100u;
    } else {
        st.percent = static_cast<uint8_t>(((mv - 3300u) * 100u) / (4180u - 3300u));
    }
    st.low_cutoff = (st.percent <= 4u);
    st.valid = (raw_12bit > 200u);
    return st;
}

void BatteryMonitor::reset() noexcept {
    filtered_q4_ = 0u;
    primed_ = false;
    current_ = {};
}

void BatteryMonitor::poll() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    // LPADC1 RESFIFO0 @ 0x40050300: bit 31 = VALID, bits 14:3 = 12-bit conversion value
    const uint32_t fifo = hw::mmio32(hw::kLpadc1Base + 0x300u);
    if ((fifo & 0x80000000u) == 0u) return;
    const uint16_t raw = static_cast<uint16_t>((fifo >> 3) & 0x0FFFu);
    if (!primed_) {
        filtered_q4_ = static_cast<uint32_t>(raw) << 4;
        primed_ = true;
    } else {
        // IIR alpha = 1/16
        filtered_q4_ = filtered_q4_ - (filtered_q4_ >> 4) + raw;
    }
    current_ = battery_from_raw_adc(static_cast<uint16_t>(filtered_q4_ >> 4));
#endif
}

}  // namespace mr::bsp
