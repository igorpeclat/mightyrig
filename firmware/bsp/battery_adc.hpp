#pragma once
#include <stdint.h>

namespace mr::bsp {

struct BatteryStatus {
    uint16_t millivolts = 3900;
    uint8_t percent = 75;
    bool low_cutoff = false;   // true when <= 4%
    bool valid = false;
};

// Pure conversion function (testable offline on host!)
// Matches MP3_OR_V3.0.5.bin Li-Ion divider (2.15V max ADC full-scale ~ 4.20V cell)
BatteryStatus battery_from_raw_adc(uint16_t raw_12bit) noexcept;

// Polls LPADC1 RESFIFO0 @ 0x40050300 and updates filtered BatteryStatus.
class BatteryMonitor {
public:
    void reset() noexcept;
    void poll() noexcept;
    BatteryStatus status() const noexcept { return current_; }

private:
    uint32_t filtered_q4_ = 0;
    bool primed_ = false;
    BatteryStatus current_{};
};

}  // namespace mr::bsp
