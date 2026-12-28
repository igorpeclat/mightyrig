#pragma once
#include "common/mr_freestanding.hpp"
#include <stdint.h>

namespace mr::dsp {

constexpr uint32_t kSampleRate = 48000;
constexpr uint32_t kMaxBlockFrames = 32;
constexpr uint32_t kMaxStages = 16;
constexpr uint32_t kMaxParams = 8;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

inline bool is_finite_f32(float x) noexcept {
    uint32_t u = mr::math::float_to_bits(x);
    return (u & 0x7F800000u) != 0x7F800000u;
}

inline float sanitize_f32(float x) noexcept {
    if (!is_finite_f32(x)) return 0.0f;
    // Flush tiny denormals to zero to avoid Cortex-M7 slow paths.
    if (x > -1e-20f && x < 1e-20f) return 0.0f;
    return x;
}

inline float clampf(float x, float lo, float hi) noexcept {
    return x < lo ? lo : (x > hi ? hi : x);
}

inline float db_to_lin(float db) noexcept {
    return mr::math::powf(10.0f, db * 0.05f);
}

inline float soft_limit(float x, float ceiling = 0.98f) noexcept {
    x = sanitize_f32(x);
    if (x > ceiling) {
        float excess = x - ceiling;
        return ceiling + (1.0f - ceiling) * mr::math::tanhf(excess / (1.0f - ceiling));
    }
    if (x < -ceiling) {
        float excess = -x - ceiling;
        return -(ceiling + (1.0f - ceiling) * mr::math::tanhf(excess / (1.0f - ceiling)));
    }
    return x;
}

struct StereoBlock {
    float l[kMaxBlockFrames]{};
    float r[kMaxBlockFrames]{};

    void clear(uint32_t n) noexcept {
        for (uint32_t i = 0; i < n; ++i) {
            l[i] = 0.0f;
            r[i] = 0.0f;
        }
    }

    void copy_from(const StereoBlock& src, uint32_t n) noexcept {
        for (uint32_t i = 0; i < n; ++i) {
            l[i] = src.l[i];
            r[i] = src.r[i];
        }
    }
};

struct OnePole {
    float z = 0.0f;
    float a = 0.0f;

    void set_cutoff(float hz) noexcept {
        hz = clampf(hz, 10.0f, 22000.0f);
        a = mr::math::expf(-kTwoPi * hz / static_cast<float>(kSampleRate));
    }

    float process_lp(float x) noexcept {
        z = (1.0f - a) * x + a * z;
        return sanitize_f32(z);
    }

    float process_hp(float x) noexcept {
        return x - process_lp(x);
    }

    void reset() noexcept { z = 0.0f; }
};

struct Biquad {
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;

    void reset() noexcept { z1 = z2 = 0.0f; }

    void set_lowpass(float hz, float q = 0.70710678f) noexcept {
        hz = clampf(hz, 20.0f, 20000.0f);
        q = clampf(q, 0.2f, 20.0f);
        const float w0 = kTwoPi * hz / static_cast<float>(kSampleRate);
        const float cs = mr::math::cosf(w0), sn = mr::math::sinf(w0);
        const float alpha = sn / (2.0f * q);
        const float a0 = 1.0f + alpha;
        b0 = ((1.0f - cs) * 0.5f) / a0;
        b1 = (1.0f - cs) / a0;
        b2 = b0;
        a1 = (-2.0f * cs) / a0;
        a2 = (1.0f - alpha) / a0;
    }

    void set_highpass(float hz, float q = 0.70710678f) noexcept {
        hz = clampf(hz, 20.0f, 20000.0f);
        q = clampf(q, 0.2f, 20.0f);
        const float w0 = kTwoPi * hz / static_cast<float>(kSampleRate);
        const float cs = mr::math::cosf(w0), sn = mr::math::sinf(w0);
        const float alpha = sn / (2.0f * q);
        const float a0 = 1.0f + alpha;
        b0 = ((1.0f + cs) * 0.5f) / a0;
        b1 = -(1.0f + cs) / a0;
        b2 = b0;
        a1 = (-2.0f * cs) / a0;
        a2 = (1.0f - alpha) / a0;
    }

    void set_bandpass(float hz, float q = 1.0f) noexcept {
        hz = clampf(hz, 40.0f, 16000.0f);
        q = clampf(q, 0.2f, 20.0f);
        const float w0 = kTwoPi * hz / static_cast<float>(kSampleRate);
        const float cs = mr::math::cosf(w0), sn = mr::math::sinf(w0);
        const float alpha = sn / (2.0f * q);
        const float a0 = 1.0f + alpha;
        b0 = (sn * 0.5f) / a0;
        b1 = 0.0f;
        b2 = -b0;
        a1 = (-2.0f * cs) / a0;
        a2 = (1.0f - alpha) / a0;
    }

    void set_peaking(float hz, float q, float gain_db) noexcept {
        hz = clampf(hz, 25.0f, 18000.0f);
        q = clampf(q, 0.2f, 12.0f);
        gain_db = clampf(gain_db, -18.0f, 18.0f);
        const float A = mr::math::powf(10.0f, gain_db / 40.0f);
        const float w0 = kTwoPi * hz / static_cast<float>(kSampleRate);
        const float cs = mr::math::cosf(w0), sn = mr::math::sinf(w0);
        const float alpha = sn / (2.0f * q);
        const float a0 = 1.0f + alpha / A;
        b0 = (1.0f + alpha * A) / a0;
        b1 = (-2.0f * cs) / a0;
        b2 = (1.0f - alpha * A) / a0;
        a1 = (-2.0f * cs) / a0;
        a2 = (1.0f - alpha / A) / a0;
    }

    float process(float x) noexcept {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return sanitize_f32(y);
    }
};

enum class BlockType : uint8_t {
    None = 0,
    HardGate = 1,
    SmartGate = 2,
    Compressor = 3,
    Boost = 4,
    Overdrive = 5,     // TS9 / Klon / BD2 / RAT / Muff
    AmpNamA2 = 6,      // NAM A2 Lite 48 kHz + Input Trim + Gain/EQ/Vol
    CabIR = 7,         // Partitioned/FIR Cabinet IR (21..85 ms)
    Eq5Band = 8,       // 5-band parametric/graphic EQ
    Chorus = 9,        // Chorus / Flanger / Phaser / Tremolo
    AutoWah = 10,      // Envelope AutoWah / ObiWah
    Whammy = 11,       // Pitch Shifter / Whammy (footswitch ramp + MIDI CC)
    Delay = 12,        // Mono/Stereo Delay with Sync & Freeze
    DualDelay = 13,    // Dual parallel/ping-pong Delay with Sync & Freeze
    Reverb = 14,       // Hall / Plate / Spring / Cloud / Shimmer with Freeze
};

enum class SplitMode : uint8_t {
    Series = 0,
    FullRange = 1,     // Both branches get full signal
    Crossover = 2,     // Branch A = lows, Branch B = highs
    LeftRight = 3,     // Branch A = L, Branch B = R
};

enum class JoinMode : uint8_t {
    Blend = 0,         // Sum A + B equally into L and R
    Wide = 1,          // Branch A -> L, Branch B -> R (with width)
};

struct BlockParams {
    BlockType type = BlockType::None;
    bool enabled = false;
    uint8_t branch = 0;        // 0 = main/A, 1 = parallel B
    uint8_t subtype = 0;       // e.g. drive model / reverb mode / mod mode
    uint8_t flags = 0;         // bit0=stereo, bit1=freeze, bit2=oversample
    float p[kMaxParams]{};     // Normalized/physical parameters per block
};

}  // namespace mr::dsp
