#include "fx_dynamics_drives_mod.hpp"

namespace mr::dsp {

void FxGate::process(StereoBlock& io, const float* sidechain, uint32_t frames, const BlockParams& bp) noexcept {
    if (!bp.enabled) return;
    const float thresh = db_to_lin(clampf(bp.p[0], -90.0f, 0.0f));
    const float floor_gain = db_to_lin(-clampf(bp.p[1] > 0.0f ? bp.p[1] : 60.0f, 6.0f, 90.0f));
    const float rel_ms = clampf(bp.p[2] > 0.0f ? bp.p[2] : 120.0f, 5.0f, 600.0f);
    const float att_c = mr::math::expf(-1.0f / (0.002f * kSampleRate));
    const float rel_c = mr::math::expf(-1.0f / ((rel_ms * 0.001f) * kSampleRate));

    for (uint32_t i = 0; i < frames; ++i) {
        const float det = mr::math::fabsf(sanitize_f32(sidechain ? sidechain[i] : io.l[i]));
        const float c = (det > env_) ? att_c : rel_c;
        env_ = c * env_ + (1.0f - c) * det;
        const float target = (env_ >= thresh) ? 1.0f : floor_gain;
        const float gc = (target > gain_) ? att_c : rel_c;
        gain_ = gc * gain_ + (1.0f - gc) * target;
        io.l[i] = sanitize_f32(io.l[i] * gain_);
        io.r[i] = sanitize_f32(io.r[i] * gain_);
    }
}

void FxCompressor::process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept {
    if (!bp.enabled) return;
    const float mix = clampf(bp.p[5], 0.0f, 1.0f);
    if (mix <= 0.0f) return;
    const float thresh_db = clampf(bp.p[0], -50.0f, 0.0f);
    const float ratio = clampf(bp.p[1] >= 1.0f ? bp.p[1] : 4.0f, 1.0f, 20.0f);
    const float att_c = mr::math::expf(-1.0f / (clampf(bp.p[2] > 0.0f ? bp.p[2] : 8.0f, 1.0f, 100.0f) * 48.0f));
    const float rel_c = mr::math::expf(-1.0f / (clampf(bp.p[3] > 0.0f ? bp.p[3] : 150.0f, 20.0f, 1000.0f) * 48.0f));
    const float makeup = db_to_lin(clampf(bp.p[4], -12.0f, 24.0f));

    for (uint32_t i = 0; i < frames; ++i) {
        const float in_l = sanitize_f32(io.l[i]);
        const float in_r = sanitize_f32(io.r[i]);
        const float peak = mr::math::fmaxf(mr::math::fabsf(in_l), mr::math::fabsf(in_r));
        const float c = (peak > env_) ? att_c : rel_c;
        env_ = c * env_ + (1.0f - c) * peak;

        const float env_db = 20.0f * mr::math::log10f(env_ + 1e-6f);
        float gr_db = 0.0f;
        if (env_db > thresh_db) {
            gr_db = (thresh_db - env_db) * (1.0f - 1.0f / ratio);
        }
        last_gr_db_ = -gr_db;
        const float g = db_to_lin(gr_db) * makeup;
        io.l[i] = sanitize_f32(in_l * (1.0f - mix) + (in_l * g) * mix);
        io.r[i] = sanitize_f32(in_r * (1.0f - mix) + (in_r * g) * mix);
    }
}

float FxOverdrive::shape(float x, uint8_t subtype) const noexcept {
    switch (subtype) {
        case Klon:
            return mr::math::tanhf(x * 0.85f) + 0.15f * clampf(x, -1.0f, 1.0f);
        case RAT:
            return clampf(x, -0.7f, 0.7f) / 0.7f;
        case Muff: {
            float a = mr::math::tanhf(x * 1.4f);
            return mr::math::tanhf(a * 1.8f);
        }
        case BD2:
            return x >= 0.0f ? mr::math::tanhf(x * 1.2f) : mr::math::tanhf(x * 0.9f);
        case TS9:
        default:
            return mr::math::tanhf(x);
    }
}

void FxOverdrive::process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept {
    if (!bp.enabled) return;
    if (bp.type == BlockType::Boost) {
        const float g = db_to_lin(clampf(bp.p[0], -12.0f, 24.0f));
        for (uint32_t i = 0; i < frames; ++i) {
            io.l[i] = sanitize_f32(io.l[i] * g);
            io.r[i] = sanitize_f32(io.r[i] * g);
        }
        return;
    }

    const float drive = 1.0f + clampf(bp.p[0], 0.0f, 1.0f) * (bp.subtype == Muff ? 45.0f : 28.0f);
    const float tone_hz = 1200.0f + clampf(bp.p[1], 0.0f, 1.0f) * 6800.0f;
    const float level = db_to_lin(clampf(bp.p[2], -30.0f, 12.0f));
    const float clean = clampf(bp.p[3], 0.0f, 1.0f);
    const bool os2x = (bp.flags & 0x04u) != 0;

    pre_hp_.set_cutoff(bp.subtype == TS9 ? 320.0f : 80.0f);
    tone_lp_.set_cutoff(tone_hz);
    os_lp_.set_cutoff(16000.0f);

    for (uint32_t i = 0; i < frames; ++i) {
        const float in = sanitize_f32(io.l[i]);
        const float pre = pre_hp_.process_hp(in) * drive;
        float wet = 0.0f;
        if (os2x) {
            const float mid = 0.5f * (prev_x_ + pre);
            prev_x_ = pre;
            const float y0 = os_lp_.process_lp(shape(mid, bp.subtype));
            const float y1 = os_lp_.process_lp(shape(pre, bp.subtype));
            wet = 0.5f * (y0 + y1);
        } else {
            wet = shape(pre, bp.subtype);
        }
        wet = tone_lp_.process_lp(wet) * level;
        const float out = sanitize_f32(in * clean + wet * (1.0f - clean));
        io.l[i] = out;
        io.r[i] = out;
    }
}

void FxEq5Band::process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept {
    if (!bp.enabled) return;
    static constexpr float kFreqs[5] = {100.0f, 315.0f, 800.0f, 2000.0f, 5000.0f};
    const float level = db_to_lin(clampf(bp.p[5], -15.0f, 15.0f));
    for (uint32_t b = 0; b < 5; ++b) {
        bands_l_[b].set_peaking(kFreqs[b], 1.1f, clampf(bp.p[b], -12.0f, 12.0f));
        bands_r_[b].set_peaking(kFreqs[b], 1.1f, clampf(bp.p[b], -12.0f, 12.0f));
    }
    for (uint32_t i = 0; i < frames; ++i) {
        float xl = sanitize_f32(io.l[i]);
        float xr = sanitize_f32(io.r[i]);
        for (uint32_t b = 0; b < 5; ++b) {
            xl = bands_l_[b].process(xl);
            xr = bands_r_[b].process(xr);
        }
        io.l[i] = sanitize_f32(xl * level);
        io.r[i] = sanitize_f32(xr * level);
    }
}

void FxModulation::reset() noexcept {
    for (float& v : buf_l_) v = 0.0f;
    for (float& v : buf_r_) v = 0.0f;
    for (float& z : ap_z_) z = 0.0f;
    pos_ = 0;
    phase_ = 0.0f;
}

void FxModulation::process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept {
    if (!bp.enabled) return;
    const float mix = clampf(bp.p[2], 0.0f, 1.0f);
    if (mix <= 0.0f && bp.subtype != Tremolo) return;

    const float rate = clampf(bp.p[0] > 0.0f ? bp.p[0] : 1.0f, 0.1f, 14.0f);
    const float depth = clampf(bp.p[1], 0.0f, 1.0f);
    const float fb = clampf(bp.p[3], -0.8f, 0.8f);
    const float level = db_to_lin(clampf(bp.p[4], -18.0f, 12.0f));
    const bool stereo = (bp.flags & 0x01u) != 0;

    for (uint32_t i = 0; i < frames; ++i) {
        const float in_l = sanitize_f32(io.l[i]);
        const float in_r = sanitize_f32(io.r[i]);
        phase_ += rate / static_cast<float>(kSampleRate);
        if (phase_ >= 1.0f) phase_ -= 1.0f;
        const float lfo_l = 0.5f + 0.5f * mr::math::sinf(kTwoPi * phase_);
        const float lfo_r = stereo ? (0.5f + 0.5f * mr::math::cosf(kTwoPi * phase_)) : lfo_l;

        if (bp.subtype == Tremolo) {
            const float gl = (1.0f - depth * lfo_l) * level;
            const float gr = (1.0f - depth * lfo_r) * level;
            io.l[i] = sanitize_f32(in_l * gl);
            io.r[i] = sanitize_f32(in_r * gr);
        } else if (bp.subtype == Phaser) {
            const float fc = 300.0f + lfo_l * depth * 2200.0f;
            const float a = (mr::math::tanf(kPi * fc / kSampleRate) - 1.0f) / (mr::math::tanf(kPi * fc / kSampleRate) + 1.0f);
            float y = in_l;
            for (uint32_t s = 0; s < 4; ++s) {
                float out = -a * y + ap_z_[s];
                ap_z_[s] = sanitize_f32(y + a * out);
                y = out;
            }
            const float out = sanitize_f32((in_l * (1.0f - mix) + y * mix) * level);
            io.l[i] = out;
            io.r[i] = out;
        } else {
            // Chorus (6..22 ms) or Flanger (0.8..6 ms)
            const float base_d = (bp.subtype == Flanger) ? 40.0f : 320.0f;
            const float mod_d = (bp.subtype == Flanger) ? 220.0f : 500.0f;
            auto read_ring = [&](const float* ring, float d) {
                float p = static_cast<float>(pos_) - d;
                if (p < 0.0f) p += static_cast<float>(kBufSize);
                uint32_t a = static_cast<uint32_t>(p) & kBufMask;
                uint32_t b = (a + 1u) & kBufMask;
                float f = p - mr::math::floorf(p);
                return ring[a] * (1.0f - f) + ring[b] * f;
            };
            const float wl = read_ring(buf_l_, base_d + depth * mod_d * lfo_l);
            const float wr = read_ring(buf_r_, base_d + depth * mod_d * lfo_r);
            buf_l_[pos_] = soft_limit(in_l + wl * fb, 0.98f);
            buf_r_[pos_] = soft_limit(in_r + wr * fb, 0.98f);
            io.l[i] = sanitize_f32((in_l * (1.0f - mix) + wl * mix) * level);
            io.r[i] = sanitize_f32((in_r * (1.0f - mix) + wr * mix) * level);
            pos_ = (pos_ + 1u) & kBufMask;
        }
    }
}

void FxAutoWah::process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept {
    if (!bp.enabled) return;
    const float mix = clampf(bp.p[5], 0.0f, 1.0f);
    if (mix <= 0.0f) return;

    const float sens = clampf(bp.p[0], 0.05f, 1.0f);
    const float lo = clampf(bp.p[1] > 0.0f ? bp.p[1] : 300.0f, 80.0f, 1200.0f);
    const float hi = clampf(bp.p[2] > lo ? bp.p[2] : 2600.0f, lo + 100.0f, 6000.0f);
    const float q = 1.0f + clampf(bp.p[3], 0.0f, 1.0f) * 6.0f;
    const float rel_c = mr::math::expf(-1.0f / (clampf(bp.p[4] > 0.0f ? bp.p[4] : 120.0f, 15.0f, 600.0f) * 48.0f));
    const float att_c = mr::math::expf(-1.0f / (0.004f * kSampleRate));

    for (uint32_t i = 0; i < frames; ++i) {
        const float in_l = sanitize_f32(io.l[i]);
        const float in_r = sanitize_f32(io.r[i]);
        const float mag = mr::math::fabsf(in_l);
        const float c = (mag > env_) ? att_c : rel_c;
        env_ = c * env_ + (1.0f - c) * mag;

        const float sweep = clampf(env_ * sens * 6.0f, 0.0f, 1.0f);
        const float fc = lo + sweep * (hi - lo);
        filt_l_.set_bandpass(fc, q);
        filt_r_.set_bandpass(fc, q);
        const float wl = filt_l_.process(in_l) * 2.2f;
        const float wr = filt_r_.process(in_r) * 2.2f;
        io.l[i] = sanitize_f32(in_l * (1.0f - mix) + wl * mix);
        io.r[i] = sanitize_f32(in_r * (1.0f - mix) + wr * mix);
    }
}

}  // namespace mr::dsp
