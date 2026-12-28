#pragma once
#include "dsp_common.hpp"
#include <stdint.h>

namespace mr::dsp {

// Chromatic YIN/autocorrelation pitch detector (27 Hz .. 1500 Hz, ±0.5 cent target).
class Tuner {
public:
    static constexpr uint32_t kWindow = 2048;

    struct Reading {
        bool valid = false;
        float freq_hz = 0.0f;
        int8_t midi_note = 0;
        float cents = 0.0f;
    };

    void reset() noexcept;
    void push(const float* mono, uint32_t frames) noexcept;
    Reading analyze(float a4_hz = 440.0f) const noexcept;

private:
    float ring_[kWindow]{};
    uint32_t pos_ = 0;
    uint32_t filled_ = 0;
};

}  // namespace mr::dsp
