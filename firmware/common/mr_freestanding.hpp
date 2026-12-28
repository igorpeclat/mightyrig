#pragma once
#include <stddef.h>
#include <stdint.h>

namespace mr::mem {

inline void* copy(void* dst, const void* src, size_t n) noexcept {
    auto* d = static_cast<uint8_t*>(dst);
    const auto* s = static_cast<const uint8_t*>(src);
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}

inline void* set(void* dst, int v, size_t n) noexcept {
    auto* d = static_cast<uint8_t*>(dst);
    const auto b = static_cast<uint8_t>(v);
    for (size_t i = 0; i < n; ++i) d[i] = b;
    return dst;
}

inline int cmp(const void* a, const void* b, size_t n) noexcept {
    const auto* pa = static_cast<const uint8_t*>(a);
    const auto* pb = static_cast<const uint8_t*>(b);
    for (size_t i = 0; i < n; ++i) {
        if (pa[i] != pb[i]) return static_cast<int>(pa[i]) - static_cast<int>(pb[i]);
    }
    return 0;
}

}  // namespace mr::mem

namespace mr::math {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kHalfPi = 1.57079632679489661923f;
constexpr float kInvTwoPi = 0.15915494309189533577f;
constexpr float kLn2 = 0.69314718055994530942f;
constexpr float kInvLn2 = 1.44269504088896340736f;
constexpr float kLog10_2 = 0.30102999566398119521f;

inline uint32_t float_to_bits(float x) noexcept {
    uint32_t u = 0;
    mr::mem::copy(&u, &x, sizeof(u));
    return u;
}

inline float bits_to_float(uint32_t u) noexcept {
    float x = 0.0f;
    mr::mem::copy(&x, &u, sizeof(x));
    return x;
}

inline float fabsf(float x) noexcept {
    return bits_to_float(float_to_bits(x) & 0x7FFFFFFFu);
}

inline float fmaxf(float a, float b) noexcept {
    return (a > b) ? a : b;
}

inline float floorf(float x) noexcept {
    if (x >= 8388608.0f || x <= -8388608.0f) return x;
    int32_t i = static_cast<int32_t>(x);
    float fi = static_cast<float>(i);
    return (fi > x) ? (fi - 1.0f) : fi;
}

inline long lroundf(float x) noexcept {
    return static_cast<long>(x >= 0.0f ? (x + 0.5f) : (x - 0.5f));
}

inline float sinf(float x) noexcept {
    // Range-reduce x into [-pi, pi], then reflect to [-pi/2, pi/2]
    float k = floorf(x * kInvTwoPi + 0.5f);
    x -= k * kTwoPi;
    if (x > kHalfPi) x = kPi - x;
    else if (x < -kHalfPi) x = -kPi - x;
    const float x2 = x * x;
    // Degree-9 minimax polynomial for sin(x) on [-pi/2, pi/2] (< 5e-8 error)
    return x * (1.0f + x2 * (-0.166666666f + x2 * (0.0083333315f
         + x2 * (-0.0001984090f + x2 * 2.7526e-6f))));
}

inline float cosf(float x) noexcept {
    return sinf(x + kHalfPi);
}

inline float tanf(float x) noexcept {
    const float c = cosf(x);
    if (fabsf(c) < 1e-7f) return (sinf(x) >= 0.0f) ? 1e7f : -1e7f;
    return sinf(x) / c;
}

inline float exp2f(float x) noexcept {
    if (x < -126.0f) return 0.0f;
    if (x > 127.0f) x = 127.0f;
    const float kf = floorf(x + 0.5f);
    const int32_t k = static_cast<int32_t>(kf);
    const float f = x - kf;  // [-0.5, 0.5]
    // Degree-6 polynomial for 2^f on [-0.5, 0.5] (< 5e-8 rel error)
    const float p = 1.0f + f * (0.69314718f + f * (0.24022651f
                  + f * (0.05550411f + f * (0.00961813f
                  + f * (0.00133336f + f * 0.000154035f)))));
    const uint32_t scale_bits = static_cast<uint32_t>(k + 127) << 23;
    return p * bits_to_float(scale_bits);
}

inline float expf(float x) noexcept {
    return exp2f(x * kInvLn2);
}

inline float log2f(float x) noexcept {
    if (x <= 0.0f) return -126.0f;
    uint32_t u = float_to_bits(x);
    int32_t e = static_cast<int32_t>((u >> 23) & 0xFFu) - 127;
    // Normalize mantissa m into [1, 2), then shift to [sqrt(0.5), sqrt(2)]
    float m = bits_to_float((u & 0x007FFFFFu) | 0x3F800000u);
    if (m > 1.41421356f) {
        m *= 0.5f;
        e += 1;
    }
    const float t = (m - 1.0f) / (m + 1.0f);
    const float t2 = t * t;
    // ln(m) = 2 * t * (1 + t^2/3 + t^4/5 + t^6/7)
    const float lnm = 2.0f * t * (1.0f + t2 * (0.33333333f + t2 * (0.2f + t2 * 0.14285714f)));
    return static_cast<float>(e) + lnm * kInvLn2;
}

inline float log10f(float x) noexcept {
    return log2f(x) * kLog10_2;
}

inline float powf(float base, float exp) noexcept {
    if (base <= 0.0f) return (exp == 0.0f) ? 1.0f : 0.0f;
    return exp2f(exp * log2f(base));
}

inline float tanhf(float x) noexcept {
    if (x > 9.0f) return 1.0f;
    if (x < -9.0f) return -1.0f;
    const float e2 = expf(-2.0f * fabsf(x));
    const float r = (1.0f - e2) / (1.0f + e2);
    return (x < 0.0f) ? -r : r;
}

}  // namespace mr::math
