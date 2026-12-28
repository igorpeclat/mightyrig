#include "cab_ir.hpp"

namespace mr::dsp {

bool CabIR::load(const float* taps, uint32_t count) noexcept {
    if (!taps || count == 0 || count > kMaxTaps) return false;
    for (uint32_t i = 0; i < count; ++i) {
        if (!is_finite_f32(taps[i])) return false;
    }
    // Auto-trim inaudible silence tail below -80 dB (1e-4)
    uint32_t trimmed = count;
    while (trimmed > 1 && mr::math::fabsf(taps[trimmed - 1u]) < 1e-4f) {
        --trimmed;
    }
    for (uint32_t i = 0; i < trimmed; ++i) ir_[i] = taps[i];
    for (uint32_t i = trimmed; i < kMaxTaps; ++i) ir_[i] = 0.0f;
    active_taps_ = trimmed;
    reset();
    return true;
}

void CabIR::reset() noexcept {
    for (float& v : hist_l_) v = 0.0f;
    for (float& v : hist_r_) v = 0.0f;
    pos_ = 0;
}

void CabIR::process(StereoBlock& io, uint32_t frames, const BlockParams& bp) noexcept {
    if (!bp.enabled || active_taps_ == 0) return;
    const float mix = clampf(bp.p[0], 0.0f, 1.0f);
    if (mix <= 0.0f) return;  // bit-exact dry pass-through
    const float gain = db_to_lin(clampf(bp.p[1], -30.0f, 12.0f));
    uint32_t taps = active_taps_;
    if (bp.p[2] > 0.0f) {
        const uint32_t req = static_cast<uint32_t>(clampf(bp.p[2], 5.0f, 85.0f) * 48.0f);
        if (req < taps) taps = req;
    }
    const bool stereo = (bp.flags & 0x01u) != 0;

    for (uint32_t i = 0; i < frames; ++i) {
        const float in_l = sanitize_f32(io.l[i]);
        const float in_r = stereo ? sanitize_f32(io.r[i]) : in_l;
        hist_l_[pos_] = in_l;
        if (stereo) hist_r_[pos_] = in_r;

        float acc_l = 0.0f;
        float acc_r = 0.0f;
        uint32_t idx = pos_;
        for (uint32_t k = 0; k < taps; ++k) {
            const float h = ir_[k];
            acc_l += h * hist_l_[idx];
            if (stereo) acc_r += h * hist_r_[idx];
            idx = (idx == 0u) ? (kMaxTaps - 1u) : (idx - 1u);
        }
        const float wet_l = sanitize_f32(acc_l * gain);
        const float wet_r = stereo ? sanitize_f32(acc_r * gain) : wet_l;
        io.l[i] = in_l * (1.0f - mix) + wet_l * mix;
        io.r[i] = in_r * (1.0f - mix) + wet_r * mix;

        pos_ = (pos_ + 1u == kMaxTaps) ? 0u : (pos_ + 1u);
    }
}

}  // namespace mr::dsp
