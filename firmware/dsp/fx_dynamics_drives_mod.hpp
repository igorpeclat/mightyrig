#pragma once
#include "dsp_common.hpp"
#include <stdint.h>

namespace mr::dsp {

class FxGate {
public:
    void reset() noexcept { env_ = 0.0f; gain_ = 1.0f; }
    // sidechain may be nullptr (uses input); for SmartGate pass clean guitar.
    // p[0]=threshold_db (-90..0), p[1]=atten_db (6..90), p[2]=release_ms (10..500)
    void process(StereoBlock& io, const float* sidechain, uint32_t frames, const BlockParams& bp) noexcept;

private:
    float env_ = 0.0f;
    float gain_ = 1.0f;
};

class FxCompressor {
public:
    void reset() noexcept { env_ = 0.0f; }
    // p[0]=thresh_db (-50..0), p[1]=ratio (1..20), p[2]=attack_ms (1..100),
    // p[3]=release_ms (20..1000), p[4]=level_db (-12..+24), p[5]=mix (0..1)
    void process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept;
    float last_gain_reduction_db() const noexcept { return last_gr_db_; }

private:
    float env_ = 0.0f;
    float last_gr_db_ = 0.0f;
};

class FxOverdrive {
public:
    enum Subtype : uint8_t { TS9 = 0, Klon = 1, BD2 = 2, RAT = 3, Muff = 4 };
    void reset() noexcept { pre_hp_.reset(); tone_lp_.reset(); os_lp_.reset(); prev_x_ = 0.0f; }
    // p[0]=drive (0..1), p[1]=tone (0..1), p[2]=level_db (-30..+12), p[3]=clean_blend (0..1)
    // flags: bit2=2x oversampling
    void process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept;

private:
    float shape(float x, uint8_t subtype) const noexcept;
    OnePole pre_hp_{};
    OnePole tone_lp_{};
    OnePole os_lp_{};
    float prev_x_ = 0.0f;
};

class FxEq5Band {
public:
    void reset() noexcept { for (auto& b : bands_l_) b.reset(); for (auto& b : bands_r_) b.reset(); }
    // p[0..4]=band gains in dB (-12..+12) at 100, 315, 800, 2000, 5000 Hz; p[5]=level_db
    void process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept;

private:
    Biquad bands_l_[5]{};
    Biquad bands_r_[5]{};
};

class FxModulation {
public:
    static constexpr uint32_t kBufSize = 2048;
    static constexpr uint32_t kBufMask = kBufSize - 1u;
    enum Subtype : uint8_t { Chorus = 0, Flanger = 1, Phaser = 2, Tremolo = 3 };

    void reset() noexcept;
    // p[0]=rate_hz (0.1..12), p[1]=depth (0..1), p[2]=mix (0..1), p[3]=feedback (-0.8..0.8), p[4]=level_db
    void process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept;

private:
    float buf_l_[kBufSize]{};
    float buf_r_[kBufSize]{};
    uint32_t pos_ = 0;
    float phase_ = 0.0f;
    float ap_z_[4]{};
};

class FxAutoWah {
public:
    void reset() noexcept { env_ = 0.0f; filt_l_.reset(); filt_r_.reset(); }
    // p[0]=sensitivity (0..1), p[1]=low_hz (80..800), p[2]=high_hz (800..5000),
    // p[3]=resonance (0..1), p[4]=decay_ms (20..500), p[5]=mix (0..1)
    void process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept;

private:
    float env_ = 0.0f;
    Biquad filt_l_{};
    Biquad filt_r_{};
};

}  // namespace mr::dsp
