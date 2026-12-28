#include "fx_delay_dual.hpp"

namespace mr::dsp {

void FxDualDelay::reset() noexcept {
    if (buf_l_) mr::mem::set(buf_l_, 0, sizeof(float) * kMaxDelaySamples);
    if (buf_r_) mr::mem::set(buf_r_, 0, sizeof(float) * kMaxDelaySamples);
    write_pos_ = 0;
    damp_l_.reset();
    damp_r_.reset();
}

float FxDualDelay::sync_ms(float bpm, uint8_t subdiv, float free_ms) noexcept {
    if (subdiv == 0) return clampf(free_ms, 10.0f, 2000.0f);
    bpm = clampf(bpm, 40.0f, 240.0f);
    const float quarter = 60000.0f / bpm;
    float mult = 1.0f;
    switch (subdiv) {
        case 1: mult = 1.0f; break;           // 1/4
        case 2: mult = 0.75f; break;          // dotted 1/8
        case 3: mult = 0.5f; break;           // 1/8
        case 4: mult = 1.0f / 3.0f; break;    // 1/8 triplet
        case 5: mult = 0.25f; break;          // 1/16
        default: mult = 1.0f; break;
    }
    return clampf(quarter * mult, 10.0f, 2000.0f);
}

float FxDualDelay::read_delay(const float* buf, float delay_samples) const noexcept {
    delay_samples = clampf(delay_samples, 1.0f, static_cast<float>(kMaxDelaySamples - 2u));
    float pos = static_cast<float>(write_pos_) - delay_samples;
    if (pos < 0.0f) pos += static_cast<float>(kMaxDelaySamples);
    const uint32_t i0 = static_cast<uint32_t>(pos) % kMaxDelaySamples;
    const uint32_t i1 = (i0 + 1u == kMaxDelaySamples) ? 0u : (i0 + 1u);
    const float frac = pos - mr::math::floorf(pos);
    return buf[i0] * (1.0f - frac) + buf[i1] * frac;
}

void FxDualDelay::process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept {
    if (!bp.enabled || !buf_l_ || !buf_r_) return;
    const float mix = clampf(bp.p[3], 0.0f, 1.0f);
    const bool drain = (bp.flags & 0x04u) != 0;
    if (mix <= 0.0f && !drain) return;  // bit-exact bypass when mix == 0

    const bool ping_pong = (bp.flags & 0x01u) != 0;
    const bool freeze = (bp.flags & 0x02u) != 0;
    const float bpm = bp.p[5] > 0.0f ? bp.p[5] : 120.0f;
    const float ms_l = sync_ms(bpm, static_cast<uint8_t>(bp.p[6]), bp.p[0] > 0.0f ? bp.p[0] : 350.0f);
    const float ms_r = (bp.type == BlockType::DualDelay)
        ? sync_ms(bpm, static_cast<uint8_t>(bp.p[7]), bp.p[1] > 0.0f ? bp.p[1] : 262.5f)
        : ms_l;

    const float target_dl = ms_l * 48.0f;
    const float target_dr = ms_r * 48.0f;
    const float fb = freeze ? 1.0f : clampf(bp.p[2], 0.0f, 0.95f);
    const float damp_hz = clampf(bp.p[4] > 0.0f ? bp.p[4] : 6000.0f, 800.0f, 16000.0f);
    damp_l_.set_cutoff(damp_hz);
    damp_r_.set_cutoff(damp_hz);

    for (uint32_t i = 0; i < frames; ++i) {
        // Gentle slew on delay time to prevent clicks when changing tempo
        smooth_d_l_ += 0.002f * (target_dl - smooth_d_l_);
        smooth_d_r_ += 0.002f * (target_dr - smooth_d_r_);

        const float in_l = sanitize_f32(io.l[i]);
        const float in_r = sanitize_f32(io.r[i]);
        const float feed_l = (freeze || drain) ? 0.0f : in_l;
        const float feed_r = (freeze || drain) ? 0.0f : in_r;

        const float tap_l = read_delay(buf_l_, smooth_d_l_);
        const float tap_r = read_delay(buf_r_, smooth_d_r_);

        const float filt_l = freeze ? tap_l : damp_l_.process_lp(tap_l);
        const float filt_r = freeze ? tap_r : damp_r_.process_lp(tap_r);

        if (ping_pong) {
            buf_l_[write_pos_] = soft_limit(feed_l + filt_r * fb, 0.98f);
            buf_r_[write_pos_] = soft_limit(feed_r + filt_l * fb, 0.98f);
        } else {
            buf_l_[write_pos_] = soft_limit(feed_l + filt_l * fb, 0.98f);
            buf_r_[write_pos_] = soft_limit(feed_r + filt_r * fb, 0.98f);
        }

        io.l[i] = sanitize_f32(in_l * (1.0f - mix) + tap_l * mix);
        io.r[i] = sanitize_f32(in_r * (1.0f - mix) + tap_r * mix);

        write_pos_ = (write_pos_ + 1u == kMaxDelaySamples) ? 0u : (write_pos_ + 1u);
    }
}

}  // namespace mr::dsp
