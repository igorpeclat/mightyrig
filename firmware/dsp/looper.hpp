#pragma once
#include "dsp_common.hpp"
#include <stdint.h>

namespace mr::dsp {

enum class LooperState : uint8_t {
    Empty = 0,
    Recording = 1,
    Playing = 2,
    Overdubbing = 3,
    Stopped = 4,
};

struct ImaState {
    int32_t predictor = 0;
    int32_t index = 0;
};

// 30s @ 48 kHz mono 4-bit IMA-ADPCM = 720,000 bytes (fits cleanly in RT1176 OCRAM).
class Looper {
public:
    // Caller owns storage buffer (e.g. static OCRAM array on MCU, vector/array on host).
    void attach_storage(uint8_t* buf, uint32_t capacity_bytes) noexcept;
    void clear() noexcept;

    void start_record() noexcept;
    void start_play() noexcept;
    void start_overdub() noexcept;
    void stop() noexcept;

    void set_level(float level) noexcept { level_ = clampf(level, 0.0f, 1.5f); }
    void set_reverse(bool rev) noexcept { reverse_ = rev; }
    void set_half_speed(bool hs) noexcept { half_speed_ = hs; }

    LooperState state() const noexcept { return state_; }
    uint32_t length_samples() const noexcept { return length_samples_; }
    uint32_t position_samples() const noexcept { return pos_samples_; }
    uint32_t max_samples() const noexcept { return capacity_bytes_ * 2u; }

    // Processes mono-summed input and mixes looper playback into stereo io.
    void process(StereoBlock& io, uint32_t frames) noexcept;

private:
    static uint8_t encode_nibble(int16_t sample, ImaState& st) noexcept;
    static int16_t decode_nibble(uint8_t nib, ImaState& st) noexcept;

    uint8_t read_nibble(uint32_t sample_idx) const noexcept;
    void write_nibble(uint32_t sample_idx, uint8_t nib) noexcept;

    uint8_t* buf_ = nullptr;
    uint32_t capacity_bytes_ = 0;
    uint32_t length_samples_ = 0;
    uint32_t pos_samples_ = 0;
    LooperState state_ = LooperState::Empty;
    float level_ = 0.85f;
    bool reverse_ = false;
    bool half_speed_ = false;
    uint8_t half_toggle_ = 0;
    float last_sample_ = 0.0f;

    ImaState enc_{};
    ImaState dec_{};
    ImaState overdub_enc_{};
};

}  // namespace mr::dsp
