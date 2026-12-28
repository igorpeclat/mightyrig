#pragma once
#include "dsp_common.hpp"
#include <stdint.h>

namespace mr::dsp {

// Dual-window granular Pitch Shifter / Whammy (-24..+24 semitones).
// Supports both footswitch ramp (rise_ms / fall_ms) and direct expression pedal (0..1).
class FxWhammy {
public:
    static constexpr uint32_t kRingSize = 4096;  // Power of 2 (~85 ms)
    static constexpr uint32_t kRingMask = kRingSize - 1u;

    void reset() noexcept;

    // p[0]=semitones (-24..+24), p[1]=position (0..1, 1=full shift),
    // p[2]=rise_ms (5..1000), p[3]=fall_ms (5..1000),
    // p[4]=mix (0..1), p[5]=level_db (-24..+12), p[6]=window_ms (15..45)
    void process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept;

    float current_position() const noexcept { return current_pos_; }

private:
    float read_interp(const float* buf, float delay) const noexcept;

    float ring_l_[kRingSize]{};
    float ring_r_[kRingSize]{};
    uint32_t write_pos_ = 0;
    float phase_ = 0.0f;
    float current_pos_ = 0.0f;
};

}  // namespace mr::dsp
