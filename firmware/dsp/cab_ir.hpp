#pragma once
#include "dsp_common.hpp"
#include <stdint.h>

namespace mr::dsp {

// Cabinet Impulse Response convolver (48 kHz, up to 85 ms = 4080 taps).
// Supports automatic silence tail trimming and configurable runtime length.
class CabIR {
public:
    static constexpr uint32_t kMaxTaps = 4080;  // 85 ms @ 48 kHz

    bool load(const float* taps, uint32_t count) noexcept;
    void reset() noexcept;
    bool loaded() const noexcept { return active_taps_ > 0; }
    uint32_t active_taps() const noexcept { return active_taps_; }

    // p[0]=mix (0..1), p[1]=level_db (-30..+12), p[2]=length_ms (0=full, 5..85)
    void process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept;

private:
    float ir_[kMaxTaps]{};
    float hist_l_[kMaxTaps]{};
    float hist_r_[kMaxTaps]{};
    uint32_t active_taps_ = 0;
    uint32_t pos_ = 0;
};

}  // namespace mr::dsp
