#pragma once
// Fixed-topology NAM A2 Lite (48 kHz) adapted from MIT-licensed mighty-nam.
// Zero heap, zero JSON, zero transcendental calls in the WaveNet core.
#include <stdint.h>

namespace mr::dsp {

class NamA2Lite {
public:
    static constexpr uint32_t kWeightCount = 1871;
    static constexpr uint32_t kLayerCount = 23;
    static constexpr uint32_t kHistoryFloats = 19062;

    bool load(const float* weights, uint32_t count) noexcept;
    void reset() noexcept;
    bool ready() const noexcept { return ready_ != 0; }

    // Processes mono input -> mono output. If not ready, copies input unchanged.
    void process(const float* input, float* output, uint32_t frames) noexcept;

private:
    float weights_[kWeightCount]{};
    float history_[kHistoryFloats]{};
    float head_[48]{};
    uint32_t pos_[kLayerCount]{};
    uint32_t head_pos_ = 0;
    uint32_t ready_ = 0;
};

}  // namespace mr::dsp
