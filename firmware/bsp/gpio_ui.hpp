#pragma once
#include <stdint.h>

namespace mr::bsp {

enum class LedColor : uint8_t {
    Off = 0,
    Green = 1,   // Healthy normal operation
    Orange = 2,  // Safe Mode (R+G)
    Blue = 3,    // DFU / USB active
    Red = 4,     // Fault / Low Battery
};

struct ClockAudit {
    uint32_t arm_hz = 0;
    uint32_t root_control = 0;
    uint32_t root_status0 = 0;
    uint32_t arm_pll = 0;
    bool derived_ok = false;
};

// MUST be called first in main(): latches POWER_HOLD (GPIO8_IO29 + GPIO8_IO02)
// and configures RGB LED + button muxes (exact V3.0.5 BOARD_InitPins hardware map).
void board_latch_power_hold() noexcept;

// Cleanly mutes audio, shuts off rails/LEDs, and releases POWER_HOLD (exact V3.0.5 0x5cde..0x5d04).
[[noreturn]] void board_power_off() noexcept;

// Immediately locks AK4619 into hardware RESET + analog MUTE (mandatory in Phase 3!).
void audio_codec_hold_silent() noexcept;

// Button inspection (active-low hardware inputs extracted from MP3_OR_V3.0.5.bin).
bool is_preset_button_pressed() noexcept;
bool is_power_button_pressed() noexcept;
bool is_vol_up_pressed() noexcept;
bool is_vol_down_pressed() noexcept;

// RGB status LED control (GPIO8/GPIO10).
void set_status_led(LedColor color) noexcept;

// DWT cycle counter & 1 ms GPT1 tick.
void init_timers_and_dwt() noexcept;
uint32_t millis() noexcept;
uint32_t dwt_cycles() noexcept;

// Read-only audit of current MIMXRT1176 ARM PLL frequency (24 MHz crystal).
ClockAudit audit_arm_clock_hz() noexcept;

// Software-debounced button events (call every 1 ms).
struct ButtonDebouncer {
    uint16_t hold_ms = 0;
    bool stable_pressed = false;
    bool prev_pressed = false;

    void update(bool raw_pressed) noexcept;
    bool rising_edge() const noexcept { return stable_pressed && !prev_pressed; }
    bool falling_edge() const noexcept { return !stable_pressed && prev_pressed; }
    bool held_at_least(uint16_t ms) const noexcept { return stable_pressed && hold_ms >= ms; }
};

}  // namespace mr::bsp
