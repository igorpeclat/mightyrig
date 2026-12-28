#pragma once
#include "dsp_common.hpp"
#include "nam_a2_lite.hpp"
#include "cab_ir.hpp"
#include "fx_whammy.hpp"
#include "fx_delay_dual.hpp"
#include "fx_reverb.hpp"
#include "fx_dynamics_drives_mod.hpp"
#include "tuner.hpp"
#include <stdint.h>

namespace mr::dsp {

struct ParallelSplitConfig {
    SplitMode split_mode = SplitMode::Series;
    JoinMode join_mode = JoinMode::Blend;
    float crossover_hz = 250.0f;
    float branch_a_db = 0.0f;
    float branch_b_db = 0.0f;
    float width = 1.0f;
};

struct GraphConfig {
    uint8_t stage_count = 0;
    BlockParams stages[kMaxStages]{};
    ParallelSplitConfig post_split{};
    float input_hpf_hz = 55.0f;
    float input_lpf_hz = 0.0f;  // 0 = off
    float master_db = 0.0f;
    bool spillover_enabled = true;
    bool stereo_enabled = true;
    bool bypass_all = false;
};

struct Telemetry {
    uint32_t blocks_processed = 0;
    uint32_t nonfinite_sanitized = 0;
    uint32_t overload_events = 0;
    float input_peak = 0.0f;
    float output_peak = 0.0f;
};

// Complete 16-block UltraRig-style DSP Graph Engine (zero heap allocation).
// Delay rings are bound from external OCRAM pool to keep DTCM compact.
class AudioGraph {
public:
    void bind_delay_memory(float* dly_l, float* dly_r) noexcept {
        dual_delay_.bind_memory(dly_l, dly_r);
    }

    void reset() noexcept;
    bool configure(const GraphConfig& cfg, bool keep_spillover = true) noexcept;
    void set_muted(bool muted) noexcept { muted_ = muted; }

    NamA2Lite& nam() noexcept { return nam_; }
    CabIR& cab_ir() noexcept { return cab_ir_; }
    Tuner& tuner() noexcept { return tuner_; }
    const Telemetry& telemetry() const noexcept { return telem_; }

    // Processes mono guitar input (plus optional stereo backing) -> stereo output.
    void process(const float* guitar_in,
                 const float* backing_l,
                 const float* backing_r,
                 float* out_l,
                 float* out_r,
                 uint32_t frames) noexcept;

private:
    void run_stage(StereoBlock& io, const float* clean_in, uint32_t frames, const BlockParams& bp) noexcept;

    GraphConfig cfg_{};
    Telemetry telem_{};

    OnePole in_hpf_{};
    OnePole in_lpf_{};
    Biquad xover_lp_l_{}, xover_lp_r_{};
    Biquad xover_hp_l_{}, xover_hp_r_{};

    FxGate hard_gate_{};
    FxGate smart_gate_{};
    FxCompressor comp_{};
    FxOverdrive drive_{};
    NamA2Lite nam_{};
    CabIR cab_ir_{};
    FxEq5Band eq_{};
    FxModulation mod_{};
    FxAutoWah wah_{};
    FxWhammy whammy_{};
    FxDualDelay dual_delay_{};
    FxReverb reverb_{};
    Tuner tuner_{};

    // Soft unmute / fade-in ramp (20 ms = 960 samples @ 48 kHz)
    bool muted_ = false;
    float fade_gain_ = 1.0f;
    uint32_t spillover_frames_ = 0;
};

}  // namespace mr::dsp
