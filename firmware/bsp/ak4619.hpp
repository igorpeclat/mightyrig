#pragma once
#include <stdint.h>

namespace mr::bsp {

// AK4619 Audio Codec Driver (NUX Mighty Plug Pro MP-3)
// - I2C bit-bang on GPIO11: SCL = bit 13 (GPIO_DISP_B2_12), SDA = bit 14 (GPIO_DISP_B2_13)
// - 7-bit I2C address: 0x10
// - Hardware reset: GPIO8[0] (active low)
// - Analog output mute: GPIO7 mask 0x8800 (low = muted)
class Ak4619Codec {
public:
    static constexpr uint8_t kI2cAddr7 = 0x10u;
    static constexpr uint32_t kNumStockRegs = 21u;

    // Leaves analog mute ON while resetting and configuring all 21 stock registers.
    bool init_muted() noexcept;

    // Releases or asserts analog output mute (call unmute ONLY after SAI1 DMA is running!).
    void set_analog_mute(bool muted) noexcept;

    bool write_register(uint8_t reg, uint8_t value) noexcept;

    // Digital soft-mute register helper (AK4619 reg 0x12/0x13)
    bool set_digital_mute(bool muted) noexcept;

    bool is_initialized() const noexcept { return initialized_; }
    uint8_t acked_count() const noexcept { return acked_count_; }

private:
    static void i2c_delay() noexcept;
    static void i2c_start() noexcept;
    static void i2c_stop() noexcept;
    static bool i2c_write_byte(uint8_t byte) noexcept;

    bool initialized_ = false;
    uint8_t acked_count_ = 0;
};

}  // namespace mr::bsp
