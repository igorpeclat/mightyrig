#include "fx_whammy.hpp"

namespace mr::dsp {

void FxWhammy::reset() noexcept {
    for (float& v : ring_l_) v = 0.0f;
    for (float& v : ring_r_) v = 0.0f;
    write_pos_ = 0;
    phase_ = 0.0f;
    current_pos_ = 0.0f;
}

float FxWhammy::read_interp(const float* buf, float delay) const noexcept {
    delay = clampf(delay, 1.0f, static_cast<float>(kRingSize - 2u));
    float p = static_cast<float>(write_pos_) - delay;
    while (p < 0.0f) p += static_cast<float>(kRingSize);
    const uint32_t i0 = static_cast<uint32_t>(p) & kRingMask;
    const uint32_t i1 = (i0 + 1u) & kRingMask;
    const float frac = p - mr::math::floorf(p);
    return buf[i0] * (1.0f - frac) + buf[i1] * frac;
}

void FxWhammy::process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept {
    if (!bp.enabled) return;
    const float mix = clampf(bp.p[4], 0.0f, 1.0f);
    if (mix <= 0.0f) return;  // bit-exact bypass when mix == 0

    const float target_st = clampf(bp.p[0], -24.0f, 24.0f);
    const float target_pos = clampf(bp.p[1], 0.0f, 1.0f);
    const float rise_ms = clampf(bp.p[2] > 0.0f ? bp.p[2] : 80.0f, 1.0f, 2000.0f);
    const float fall_ms = clampf(bp.p[3] > 0.0f ? bp.p[3] : 80.0f, 1.0f, 2000.0f);
    const float level = db_to_lin(clampf(bp.p[5], -24.0f, 12.0f));
    const float win_samples = clampf(bp.p[6] > 0.0f ? bp.p[6] : 28.0f, 12.0f, 45.0f) * 48.0f;
    const bool stereo = (bp.flags & 0x01u) != 0;

    const float rise_step = 1.0f / (rise_ms * 48.0f);
    const float fall_step = 1.0f / (fall_ms * 48.0f);

    for (uint32_t i = 0; i < frames; ++i) {
        if (current_pos_ < target_pos) {
            current_pos_ = clampf(current_pos_ + rise_step, 0.0f, target_pos);
        } else if (current_pos_ > target_pos) {
            current_pos_ = clampf(current_pos_ - fall_step, target_pos, 1.0f);
        }

        const float in_l = sanitize_f32(io.l[i]);
        const float in_r = stereo ? sanitize_f32(io.r[i]) : in_l;
        ring_l_[write_pos_] = in_l;
        if (stereo) ring_r_[write_pos_] = in_r;

        const float active_st = target_st * current_pos_;
        if (mr::math::fabsf(active_st) < 1e-4f) {
            io.l[i] = in_l * (1.0f - mix) + (in_l * level) * mix;
            io.r[i] = in_r * (1.0f - mix) + (in_r * level) * mix;
            write_pos_ = (write_pos_ + 1u) & kRingMask;
            continue;
        }

        const float ratio = mr::math::powf(2.0f, active_st / 12.0f);
        const float phase_inc = (1.0f - ratio) / win_samples;
        phase_ += phase_inc;
        while (phase_ >= 1.0f) phase_ -= 1.0f;
        while (phase_ < 0.0f) phase_ += 1.0f;

        float phase2 = phase_ + 0.5f;
        if (phase2 >= 1.0f) phase2 -= 1.0f;

        // Hann crossfade between two half-period-shifted read heads
        const float w1 = 0.5f * (1.0f - mr::math::cosf(kTwoPi * phase_));
        const float w2 = 1.0f - w1;
        const float d1 = 16.0f + phase_ * win_samples;
        const float d2 = 16.0f + phase2 * win_samples;

        const float wet_l = (w1 * read_interp(ring_l_, d1) + w2 * read_interp(ring_l_, d2)) * level;
        const float wet_r = stereo
            ? (w1 * read_interp(ring_r_, d1) + w2 * read_interp(ring_r_, d2)) * level
            : wet_l;

        io.l[i] = sanitize_f32(in_l * (1.0f - mix) + wet_l * mix);
        io.r[i] = sanitize_f32(in_r * (1.0f - mix) + wet_r * mix);
        write_pos_ = (write_pos_ + 1u) & kRingMask;
    }
}

}  // namespace mr::dsp
