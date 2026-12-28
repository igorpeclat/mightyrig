// Fixed C3 NAM A2 Lite (48 kHz) implementation.
// Adapted from santismo/mighty-nam (MIT) & NAM Core v0.5.2 (MIT, Steve Atkinson).
#include "nam_a2_lite.hpp"
#include "dsp_common.hpp"

namespace mr::dsp {

namespace {
constexpr uint32_t kKernels[23] = {
    6, 6, 6, 6, 6, 6, 6,
    6, 6, 6, 6, 6, 6, 6,
    15, 15,
    6, 6, 6, 6, 6, 6, 6
};
constexpr uint32_t kDilations[23] = {
    1, 3, 7, 17, 41, 101, 239,
    1, 3, 7, 17, 41, 101, 239,
    1, 13,
    1, 3, 7, 17, 41, 101, 239
};

constexpr uint32_t compute_history_size() {
    uint32_t n = 0;
    for (uint32_t i = 0; i < 23; ++i) {
        n += 3u * ((kKernels[i] - 1u) * kDilations[i] + 1u);
    }
    return n;
}
static_assert(compute_history_size() == NamA2Lite::kHistoryFloats);
}  // namespace

bool NamA2Lite::load(const float* w, uint32_t count) noexcept {
    ready_ = 0;
    if (!w || count != kWeightCount) return false;
    for (uint32_t i = 0; i < count; ++i) {
        if (!is_finite_f32(w[i])) return false;
    }
    for (uint32_t i = 0; i < 3; ++i) weights_[i] = w[i];
    uint32_t wi = 3;
    for (uint32_t layer = 0; layer < kLayerCount; ++layer) {
        const uint32_t k = kKernels[layer];
        for (uint32_t tap = 0; tap < k; ++tap) {
            for (uint32_t c = 0; c < 3; ++c) {
                for (uint32_t r = 0; r < 3; ++r) {
                    weights_[wi + tap * 9u + c * 3u + r] = w[wi + (r * 3u + c) * k + tap];
                }
            }
        }
        wi += 9u * k;
        for (uint32_t i = 0; i < 18; ++i) weights_[wi + i] = w[wi + i];
        wi += 18u;
    }
    for (uint32_t tap = 0; tap < 16; ++tap) {
        for (uint32_t c = 0; c < 3; ++c) {
            weights_[wi + tap * 3u + c] = w[wi + c * 16u + tap];
        }
    }
    weights_[wi + 48u] = w[wi + 48u];
    weights_[wi + 49u] = w[wi + 49u];
    ready_ = 1;
    reset();
    return true;
}

void NamA2Lite::reset() noexcept {
    for (float& v : history_) v = 0.0f;
    for (float& v : head_) v = 0.0f;
    for (uint32_t& p : pos_) p = 0;
    head_pos_ = 0;
}

void NamA2Lite::process(const float* input, float* output, uint32_t frames) noexcept {
    if (!ready_) {
        for (uint32_t t = 0; t < frames; ++t) output[t] = input[t];
        return;
    }
    for (uint32_t t = 0; t < frames; ++t) {
        const float x = sanitize_f32(input[t]);
        float lin[3] = {weights_[0] * x, weights_[1] * x, weights_[2] * x};
        float sum[3] = {0.0f, 0.0f, 0.0f};
        uint32_t wi = 3;
        uint32_t hi = 0;

        for (uint32_t layer = 0; layer < kLayerCount; ++layer) {
            const uint32_t k = kKernels[layer];
            const uint32_t d = kDilations[layer];
            const uint32_t length = (k - 1u) * d + 1u;
            const uint32_t p = pos_[layer];
            float* ring = history_ + hi;
            ring[3u * p + 0u] = lin[0];
            ring[3u * p + 1u] = lin[1];
            ring[3u * p + 2u] = lin[2];

            float z[3] = {0.0f, 0.0f, 0.0f};
            uint32_t col = (p + 1u == length) ? 0u : (p + 1u);
            const float* w = weights_ + wi;

#if defined(__arm__) && defined(__ARM_FP)
            uint32_t taps = k;
            const float* tap_history = ring + 3u * col;
            const float* history_end = ring + 3u * length;
            const uint32_t history_step = d * 12u;
            const uint32_t history_span = length * 12u;
            float z0 = 0.0f, z1 = 0.0f, z2 = 0.0f;
            __asm__ volatile(
                "1:\n"
                "vldmia %[history], {s12-s14}\n"
                "vldmia %[weights]!, {s3-s11}\n"
                "vmul.f32 s15, s3, s12\n"
                "vmul.f32 s16, s4, s12\n"
                "vmul.f32 s17, s5, s12\n"
                "vmla.f32 s15, s6, s13\n"
                "vmla.f32 s16, s7, s13\n"
                "vmla.f32 s17, s8, s13\n"
                "vmla.f32 s15, s9, s14\n"
                "vmla.f32 s16, s10, s14\n"
                "vmla.f32 s17, s11, s14\n"
                "vadd.f32 %[z0], %[z0], s15\n"
                "vadd.f32 %[z1], %[z1], s16\n"
                "vadd.f32 %[z2], %[z2], s17\n"
                "add %[history], %[history], %[step]\n"
                "cmp %[history], %[end]\n"
                "it hs\n"
                "subhs %[history], %[history], %[span]\n"
                "subs %[taps], %[taps], #1\n"
                "bne 1b\n"
                : [history] "+&r"(tap_history), [weights] "+&r"(w), [taps] "+&r"(taps),
                  [z0] "+&t"(z0), [z1] "+&t"(z1), [z2] "+&t"(z2)
                : [step] "r"(history_step), [end] "r"(history_end), [span] "r"(history_span)
                : "s3", "s4", "s5", "s6", "s7", "s8", "s9", "s10", "s11",
                  "s12", "s13", "s14", "s15", "s16", "s17", "cc", "memory");
            z[0] = z0;
            z[1] = z1;
            z[2] = z2;
#else
            for (uint32_t tap = 0; tap < k; ++tap) {
                const float a = ring[3u * col + 0u];
                const float b = ring[3u * col + 1u];
                const float c = ring[3u * col + 2u];
                z[0] += (w[0] * a + w[3] * b) + w[6] * c;
                z[1] += (w[1] * a + w[4] * b) + w[7] * c;
                z[2] += (w[2] * a + w[5] * b) + w[8] * c;
                w += 9;
                col += d;
                if (col >= length) col -= length;
            }
#endif
            wi += 9u * k;
            for (uint32_t c = 0; c < 3; ++c) z[c] += weights_[wi + c];
            wi += 3u;
            for (uint32_t c = 0; c < 3; ++c) {
                z[c] += weights_[wi + c] * x;
                if (z[c] < 0.0f) z[c] *= 0.01f;  // LeakyReLU(0.01)
                sum[c] += z[c];
            }
            wi += 3u;
            for (uint32_t r = 0; r < 3; ++r) {
                float y = (weights_[wi + r * 3u] * z[0] + weights_[wi + r * 3u + 1u] * z[1]) +
                          weights_[wi + r * 3u + 2u] * z[2];
                y += weights_[wi + 9u + r];
                lin[r] += y;
            }
            wi += 12u;
            hi += 3u * length;
            pos_[layer] = (p + 1u == length) ? 0u : (p + 1u);
        }

        head_[head_pos_ * 3u + 0u] = sum[0];
        head_[head_pos_ * 3u + 1u] = sum[1];
        head_[head_pos_ * 3u + 2u] = sum[2];

        float y = 0.0f;
        for (uint32_t tap = 0; tap < 16u; ++tap) {
            const uint32_t col = (head_pos_ + 1u + tap) & 15u;
            y += (weights_[wi + tap * 3u] * head_[col * 3u] +
                  weights_[wi + tap * 3u + 1u] * head_[col * 3u + 1u]) +
                 weights_[wi + tap * 3u + 2u] * head_[col * 3u + 2u];
        }
        y += weights_[wi + 48u];
        output[t] = sanitize_f32(y * weights_[wi + 49u]);
        head_pos_ = (head_pos_ + 1u) & 15u;
    }
}

}  // namespace mr::dsp
