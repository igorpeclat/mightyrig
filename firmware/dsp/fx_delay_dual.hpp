#pragma once
#include "dsp_common.hpp"
#include <stdint.h>

namespace mr::dsp {

// Dual Stereo Delay (up to 2000 ms per line) with Tempo Sync, Damping, Ping-Pong, and Freeze.
// Caller supplies external OCRAM buffer (kMaxDelaySamples * 2 floats) to keep DTCM clean.
class FxDualDelay {
public:
    static constexpr uint32_t kMaxDelaySamples = 96000;  // 2000 ms @ 48 kHz

    void bind_memory(float* buf_l, float* buf_r) noexcept {
        buf_l_ = buf_l;
        buf_r_ = buf_r;
        reset();
    }
    void reset() noexcept;

    // Subdivision enum: 0=free(ms), 1=1/4, 2=dotted 1/8, 3=1/8, 4=triplet 1/8, 5=1/16
    static float sync_ms(float bpm, uint8_t subdiv, float free_ms) noexcept;

    // Single or Dual Delay:
    // p[0]=time_l_ms (10..2000), p[1]=time_r_ms (10..2000),
    // p[2]=feedback (0..0.95), p[3]=mix (0..1),
    // p[4]=damping_hz (800..16000), p[5]=bpm (40..240),
    // p[6]=subdiv_l (0..5), p[7]=subdiv_r (0..5)
    // flags: bit0=stereo/pingpong, bit1=freeze, bit2=spillover_drain (mute new input)
    void process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept;

private:
    float read_delay(const float* buf, float delay_samples) const noexcept;

    float* buf_l_ = nullptr;
    float* buf_r_ = nullptr;
    uint32_t write_pos_ = 0;
    float smooth_d_l_ = 16800.0f;
    float smooth_d_r_ = 12600.0f;
    OnePole damp_l_{};
    OnePole damp_r_{};
};

}  // namespace mr::dsp
