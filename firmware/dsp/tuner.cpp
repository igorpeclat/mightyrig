#include "tuner.hpp"

namespace mr::dsp {

void Tuner::reset() noexcept {
    for (float& v : ring_) v = 0.0f;
    pos_ = 0;
    filled_ = 0;
}

void Tuner::push(const float* mono, uint32_t frames) noexcept {
    for (uint32_t i = 0; i < frames; ++i) {
        ring_[pos_] = sanitize_f32(mono[i]);
        pos_ = (pos_ + 1u) & (kWindow - 1u);
        if (filled_ < kWindow) ++filled_;
    }
}

Tuner::Reading Tuner::analyze(float a4_hz) const noexcept {
    Reading out{};
    if (filled_ < kWindow) return out;
    a4_hz = clampf(a4_hz, 415.0f, 466.0f);

    float buf[kWindow];
    float energy = 0.0f;
    for (uint32_t i = 0; i < kWindow; ++i) {
        buf[i] = ring_[(pos_ + i) & (kWindow - 1u)];
        energy += buf[i] * buf[i];
    }
    if (energy < 1e-4f) return out;

    // YIN difference function over lags 32 (1500 Hz) .. 1024 (46.8 Hz) — down to ~27 Hz via 1780 max lag?
    // With kWindow=2048, half window = 1024 -> supports down to 46.8 Hz (low F#1 / E1=41.2Hz needs lag ~1165).
    // Use M=800 correlation length -> max lag 1248 (38.5 Hz, covers low E1 bass & drop-D/C guitar!).
    constexpr uint32_t kCorrLen = 800;
    constexpr uint32_t kMinLag = 32;
    constexpr uint32_t kMaxLag = kWindow - kCorrLen;  // 1248

    float cmnd[kMaxLag + 1];
    cmnd[0] = 1.0f;
    float running_sum = 0.0f;
    uint32_t best_lag = 0;
    float best_val = 1.0f;

    for (uint32_t lag = 1; lag <= kMaxLag; ++lag) {
        float diff = 0.0f;
        for (uint32_t j = 0; j < kCorrLen; ++j) {
            const float d = buf[j] - buf[j + lag];
            diff += d * d;
        }
        running_sum += diff;
        cmnd[lag] = (running_sum > 1e-12f) ? (diff * static_cast<float>(lag) / running_sum) : 1.0f;
        if (lag >= kMinLag && cmnd[lag] < best_val) {
            best_val = cmnd[lag];
            best_lag = lag;
        }
    }

    // Pick first local dip below threshold 0.15 for fundamental accuracy (avoids subharmonic lock)
    uint32_t tau = 0;
    for (uint32_t lag = kMinLag; lag < kMaxLag; ++lag) {
        if (cmnd[lag] < 0.15f) {
            while (lag + 1u < kMaxLag && cmnd[lag + 1u] < cmnd[lag]) ++lag;
            tau = lag;
            break;
        }
    }
    if (tau == 0) {
        if (best_val > 0.25f || best_lag < kMinLag) return out;
        tau = best_lag;
    }

    // Parabolic interpolation around tau for sub-sample precision
    float refined = static_cast<float>(tau);
    if (tau > kMinLag && tau < kMaxLag) {
        const float s0 = cmnd[tau - 1u], s1 = cmnd[tau], s2 = cmnd[tau + 1u];
        const float denom = 2.0f * (2.0f * s1 - s2 - s0);
        if (mr::math::fabsf(denom) > 1e-9f) {
            refined += clampf((s2 - s0) / denom, -0.5f, 0.5f);
        }
    }

    const float freq = static_cast<float>(kSampleRate) / refined;
    const float midi_f = 69.0f + 12.0f * mr::math::log2f(freq / a4_hz);
    const int midi_i = static_cast<int>(mr::math::lroundf(midi_f));
    out.valid = true;
    out.freq_hz = freq;
    out.midi_note = static_cast<int8_t>(midi_i);
    out.cents = (midi_f - static_cast<float>(midi_i)) * 100.0f;
    return out;
}

}  // namespace mr::dsp
