#include "fx_reverb.hpp"

namespace mr::dsp {

namespace {
// Mutually prime base delay lengths (samples @ 48 kHz)
constexpr float kBaseLens[4] = {1499.0f, 1877.0f, 2269.0f, 2749.0f};
}  // namespace

void FxReverb::reset() noexcept {
    for (uint32_t c = 0; c < kNumLines; ++c) {
        for (float& v : lines_[c]) v = 0.0f;
        pos_[c] = 0;
        damp_[c].reset();
    }
    for (float& v : shim_buf_) v = 0.0f;
    shim_pos_ = 0;
    shim_phase_ = 0.0f;
    lfo_phase_ = 0.0f;
}

void FxReverb::process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept {
    if (!bp.enabled) return;
    const float mix = clampf(bp.p[3], 0.0f, 1.0f);
    const bool drain = (bp.flags & 0x04u) != 0;
    if (mix <= 0.0f && !drain) return;  // bit-exact bypass when mix == 0

    const bool freeze = (bp.flags & 0x02u) != 0;
    const bool is_cloud = (bp.subtype == Cloud);
    const bool is_shimmer = (bp.subtype == Shimmer);
    const bool is_spring = (bp.subtype == Spring);

    const float size = clampf(bp.p[0], 0.1f, 1.0f);
    const float scale = is_spring ? (0.35f + 0.35f * size) : (is_cloud ? (0.75f + 0.65f * size) : (0.5f + 0.7f * size));
    const float decay = freeze ? 0.9995f : clampf(bp.p[1], 0.05f, is_cloud ? 0.985f : 0.94f);
    const float damp_hz = clampf(bp.p[2] > 0.0f ? bp.p[2] : (is_cloud ? 4500.0f : 7000.0f), 800.0f, 16000.0f);
    const float mod_depth = clampf(bp.p[4], 0.0f, 1.0f) * (is_cloud ? 18.0f : 8.0f);
    const float shim_amt = is_shimmer ? clampf(bp.p[5], 0.0f, 0.85f) : 0.0f;
    const float level = db_to_lin(clampf(bp.p[6], -24.0f, 12.0f));

    for (uint32_t c = 0; c < kNumLines; ++c) damp_[c].set_cutoff(damp_hz);

    for (uint32_t i = 0; i < frames; ++i) {
        const float in_l = sanitize_f32(io.l[i]);
        const float in_r = sanitize_f32(io.r[i]);
        const float mono_in = (freeze || drain) ? 0.0f : 0.5f * (in_l + in_r);

        lfo_phase_ += (is_cloud ? 0.45f : 0.7f) / static_cast<float>(kSampleRate);
        if (lfo_phase_ >= 1.0f) lfo_phase_ -= 1.0f;

        float d[kNumLines];
        for (uint32_t c = 0; c < kNumLines; ++c) {
            const float lfo = mr::math::sinf(kTwoPi * (lfo_phase_ + 0.25f * static_cast<float>(c)));
            const float delay = clampf(kBaseLens[c] * scale + mod_depth * lfo, 32.0f, static_cast<float>(kLineCap - 4u));
            float rpos = static_cast<float>(pos_[c]) - delay;
            if (rpos < 0.0f) rpos += static_cast<float>(kLineCap);
            const uint32_t i0 = static_cast<uint32_t>(rpos) & kLineMask;
            const uint32_t i1 = (i0 + 1u) & kLineMask;
            const float frac = rpos - mr::math::floorf(rpos);
            float sample = lines_[c][i0] * (1.0f - frac) + lines_[c][i1] * frac;
            d[c] = freeze ? sample : damp_[c].process_lp(sample);
        }

        // Optional +12 semitone shimmer feedback tap
        float shim_sample = 0.0f;
        if (shim_amt > 0.0f && !freeze) {
            shim_buf_[shim_pos_] = 0.25f * (d[0] + d[1] + d[2] + d[3]);
            shim_phase_ -= 1.0f / 1024.0f;  // +1 octave: ratio=2 -> (1 - 2)/win
            if (shim_phase_ < 0.0f) shim_phase_ += 1.0f;
            float p2 = shim_phase_ + 0.5f;
            if (p2 >= 1.0f) p2 -= 1.0f;
            const float w1 = 0.5f * (1.0f - mr::math::cosf(kTwoPi * shim_phase_));
            const float w2 = 1.0f - w1;
            auto rd_shim = [&](float ph) {
                float p = static_cast<float>(shim_pos_) - (16.0f + ph * 1024.0f);
                if (p < 0.0f) p += static_cast<float>(kShimCap);
                uint32_t a = static_cast<uint32_t>(p) & kShimMask;
                uint32_t b = (a + 1u) & kShimMask;
                float f = p - mr::math::floorf(p);
                return shim_buf_[a] * (1.0f - f) + shim_buf_[b] * f;
            };
            shim_sample = (w1 * rd_shim(shim_phase_) + w2 * rd_shim(p2)) * shim_amt;
            shim_pos_ = (shim_pos_ + 1u) & kShimMask;
        }

        // Normalized 4x4 Hadamard orthogonal feedback matrix (unitary: factor 0.5)
        const float h0 = 0.5f * (d[0] + d[1] + d[2] + d[3]);
        const float h1 = 0.5f * (d[0] - d[1] + d[2] - d[3]);
        const float h2 = 0.5f * (d[0] + d[1] - d[2] - d[3]);
        const float h3 = 0.5f * (d[0] - d[1] - d[2] + d[3]);
        const float fb[4] = {h0, h1, h2, h3};

        for (uint32_t c = 0; c < kNumLines; ++c) {
            const float inject = mono_in * 0.5f + ((c & 1u) ? shim_sample : -shim_sample) * 0.5f;
            const float next = freeze ? (fb[c] * decay) : soft_limit(inject + fb[c] * decay, 0.98f);
            lines_[c][pos_[c]] = sanitize_f32(next);
            pos_[c] = (pos_[c] + 1u) & kLineMask;
        }

        const float wet_l = (d[0] + d[2]) * 0.5f * level;
        const float wet_r = (d[1] + d[3]) * 0.5f * level;
        io.l[i] = sanitize_f32(in_l * (1.0f - mix) + wet_l * mix);
        io.r[i] = sanitize_f32(in_r * (1.0f - mix) + wet_r * mix);
    }
}

}  // namespace mr::dsp
