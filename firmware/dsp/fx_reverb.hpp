#pragma once
#include "dsp_common.hpp"
#include <stdint.h>

namespace mr::dsp {

// 4-line Modulated Hadamard FDN Reverb supporting Hall, Plate, Spring, Cloud, and Shimmer.
// Includes Freeze mode (captures current tail and holds indefinitely while guitar stays clean on top).
class FxReverb {
public:
    static constexpr uint32_t kNumLines = 4;
    static constexpr uint32_t kLineCap = 4096;   // Up to 85 ms per FDN line (long Cloud tails)
    static constexpr uint32_t kLineMask = kLineCap - 1u;
    static constexpr uint32_t kShimCap = 2048;
    static constexpr uint32_t kShimMask = kShimCap - 1u;

    enum Subtype : uint8_t {
        Hall = 0,
        Plate = 1,
        Spring = 2,
        Cloud = 3,
        Shimmer = 4,
    };

    void reset() noexcept;

    // p[0]=size (0..1), p[1]=decay (0..0.98), p[2]=damping_hz (1000..16000),
    // p[3]=mix (0..1), p[4]=mod_depth (0..1), p[5]=shimmer_amt (0..1),
    // p[6]=level_db (-24..+12)
    // flags: bit0=stereo, bit1=freeze, bit2=spillover_drain
    void process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept;

private:
    float lines_[kNumLines][kLineCap]{};
    uint32_t pos_[kNumLines]{};
    OnePole damp_[kNumLines]{};
    float lfo_phase_ = 0.0f;

    // Octave-up granular shimmer feedback buffer
    float shim_buf_[kShimCap]{};
    uint32_t shim_pos_ = 0;
    float shim_phase_ = 0.0f;
};

}  // namespace mr::dsp
