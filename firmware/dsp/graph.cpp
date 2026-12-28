#include "graph.hpp"

namespace mr::dsp {

void AudioGraph::reset() noexcept {
    in_hpf_.reset();
    in_lpf_.reset();
    xover_lp_l_.reset();
    xover_lp_r_.reset();
    xover_hp_l_.reset();
    xover_hp_r_.reset();
    hard_gate_.reset();
    smart_gate_.reset();
    comp_.reset();
    drive_.reset();
    nam_.reset();
    cab_ir_.reset();
    eq_.reset();
    mod_.reset();
    wah_.reset();
    whammy_.reset();
    dual_delay_.reset();
    reverb_.reset();
    tuner_.reset();
    telem_ = {};
    fade_gain_ = muted_ ? 0.0f : 1.0f;
    spillover_frames_ = 0;
}

bool AudioGraph::configure(const GraphConfig& cfg, bool keep_spillover) noexcept {
    if (cfg.stage_count > kMaxStages) return false;
    for (uint32_t i = 0; i < cfg.stage_count; ++i) {
        for (uint32_t k = 0; k < kMaxParams; ++k) {
            if (!is_finite_f32(cfg.stages[i].p[k])) return false;
        }
    }
    if (!keep_spillover || !cfg.spillover_enabled) {
        dual_delay_.reset();
        reverb_.reset();
        spillover_frames_ = 0;
    } else {
        // Allow up to 4 s of tail drain if delay/reverb were turned off on scene switch
        spillover_frames_ = 4u * kSampleRate;
    }
    cfg_ = cfg;
    if (cfg_.input_hpf_hz > 0.0f) in_hpf_.set_cutoff(cfg_.input_hpf_hz);
    if (cfg_.input_lpf_hz > 0.0f) in_lpf_.set_cutoff(cfg_.input_lpf_hz);
    if (cfg_.post_split.split_mode == SplitMode::Crossover) {
        const float fc = clampf(cfg_.post_split.crossover_hz, 40.0f, 1000.0f);
        xover_lp_l_.set_lowpass(fc);
        xover_lp_r_.set_lowpass(fc);
        xover_hp_l_.set_highpass(fc);
        xover_hp_r_.set_highpass(fc);
    }
    return true;
}

void AudioGraph::run_stage(StereoBlock& io, const float* clean_in, uint32_t frames, const BlockParams& bp) noexcept {
    switch (bp.type) {
        case BlockType::None:
            break;
        case BlockType::HardGate:
            hard_gate_.process(io, nullptr, frames, bp);
            break;
        case BlockType::SmartGate:
            smart_gate_.process(io, clean_in, frames, bp);
            break;
        case BlockType::Compressor:
            comp_.process(io, frames, bp);
            break;
        case BlockType::Boost:
        case BlockType::Overdrive:
            drive_.process(io, frames, bp);
            break;
        case BlockType::AmpNamA2: {
            if (!bp.enabled) break;
            // p[0]=trim_db (-12..+12), p[1]=gain_db (-12..+12), p[2]=vol_db (-24..+12)
            const float pre_g = db_to_lin(clampf(bp.p[0] + bp.p[1], -24.0f, 24.0f));
            const float post_g = db_to_lin(clampf(bp.p[2], -24.0f, 12.0f));
            float in_m[kMaxBlockFrames];
            float out_m[kMaxBlockFrames];
            for (uint32_t i = 0; i < frames; ++i) in_m[i] = sanitize_f32(io.l[i] * pre_g);
            nam_.process(in_m, out_m, frames);
            for (uint32_t i = 0; i < frames; ++i) {
                const float y = sanitize_f32(out_m[i] * post_g);
                io.l[i] = y;
                io.r[i] = y;
            }
            break;
        }
        case BlockType::CabIR:
            cab_ir_.process(io, frames, bp);
            break;
        case BlockType::Eq5Band:
            eq_.process(io, frames, bp);
            break;
        case BlockType::Chorus:
            mod_.process(io, frames, bp);
            break;
        case BlockType::AutoWah:
            wah_.process(io, frames, bp);
            break;
        case BlockType::Whammy:
            whammy_.process(io, frames, bp);
            break;
        case BlockType::Delay:
        case BlockType::DualDelay:
            dual_delay_.process(io, frames, bp);
            break;
        case BlockType::Reverb:
            reverb_.process(io, frames, bp);
            break;
    }
}

void AudioGraph::process(const float* guitar_in,
                         const float* backing_l,
                         const float* backing_r,
                         float* out_l,
                         float* out_r,
                         uint32_t frames) noexcept {
    if (!guitar_in || !out_l || !out_r || frames == 0 || frames > kMaxBlockFrames) return;

    float clean[kMaxBlockFrames];
    StereoBlock main{};
    float in_peak = 0.0f;

    for (uint32_t i = 0; i < frames; ++i) {
        float x = guitar_in[i];
        if (!is_finite_f32(x)) {
            x = 0.0f;
            ++telem_.nonfinite_sanitized;
        }
        const float ax = mr::math::fabsf(x);
        if (ax > in_peak) in_peak = ax;
        clean[i] = x;

        if (!cfg_.bypass_all) {
            if (cfg_.input_hpf_hz > 0.0f) x = in_hpf_.process_hp(x);
            if (cfg_.input_lpf_hz > 0.0f) x = in_lpf_.process_lp(x);
        }
        main.l[i] = x;
        main.r[i] = x;
    }
    telem_.input_peak = in_peak;
    tuner_.push(clean, frames);

    if (!cfg_.bypass_all) {
        const bool has_parallel = (cfg_.post_split.split_mode != SplitMode::Series);
        bool has_branch_b = false;
        if (has_parallel) {
            for (uint32_t s = 0; s < cfg_.stage_count; ++s) {
                if (cfg_.stages[s].branch == 1 && cfg_.stages[s].enabled) {
                    has_branch_b = true;
                    break;
                }
            }
        }

        if (!has_branch_b) {
            // Pure series chain
            for (uint32_t s = 0; s < cfg_.stage_count; ++s) {
                run_stage(main, clean, frames, cfg_.stages[s]);
            }
        } else {
            // Run pre-split branch 0 stages until first branch-1 stage, then split A/B and join.
            uint32_t split_idx = cfg_.stage_count;
            for (uint32_t s = 0; s < cfg_.stage_count; ++s) {
                if (cfg_.stages[s].branch == 1) {
                    split_idx = s;
                    break;
                }
            }
            // Also find if there is a branch-0 parallel partner just before split_idx:
            // Any stage at index >= split_start with branch==0 runs in A, branch==1 runs in B.
            uint32_t split_start = (split_idx > 0) ? (split_idx - 1u) : 0u;
            for (uint32_t s = 0; s < split_start; ++s) {
                run_stage(main, clean, frames, cfg_.stages[s]);
            }

            StereoBlock br_a{};
            StereoBlock br_b{};
            if (cfg_.post_split.split_mode == SplitMode::Crossover) {
                for (uint32_t i = 0; i < frames; ++i) {
                    br_a.l[i] = xover_lp_l_.process(main.l[i]);
                    br_a.r[i] = xover_lp_r_.process(main.r[i]);
                    br_b.l[i] = xover_hp_l_.process(main.l[i]);
                    br_b.r[i] = xover_hp_r_.process(main.r[i]);
                }
            } else if (cfg_.post_split.split_mode == SplitMode::LeftRight) {
                for (uint32_t i = 0; i < frames; ++i) {
                    br_a.l[i] = main.l[i];
                    br_a.r[i] = main.l[i];
                    br_b.l[i] = main.r[i];
                    br_b.r[i] = main.r[i];
                }
            } else {
                // FullRange: keep unity level when both branches are dry (-6 dB compensation on join)
                br_a.copy_from(main, frames);
                br_b.copy_from(main, frames);
            }

            for (uint32_t s = split_start; s < cfg_.stage_count; ++s) {
                if (cfg_.stages[s].branch == 0) {
                    run_stage(br_a, clean, frames, cfg_.stages[s]);
                } else {
                    run_stage(br_b, clean, frames, cfg_.stages[s]);
                }
            }

            const float ga = db_to_lin(clampf(cfg_.post_split.branch_a_db, -24.0f, 12.0f));
            const float gb = db_to_lin(clampf(cfg_.post_split.branch_b_db, -24.0f, 12.0f));
            const float norm = (cfg_.post_split.split_mode == SplitMode::FullRange &&
                                cfg_.post_split.join_mode == JoinMode::Blend)
                                   ? 0.5f
                                   : 1.0f;
            for (uint32_t i = 0; i < frames; ++i) {
                if (cfg_.post_split.join_mode == JoinMode::Wide && cfg_.stereo_enabled) {
                    const float w = clampf(cfg_.post_split.width, 0.0f, 1.0f);
                    const float a = 0.5f * (br_a.l[i] + br_a.r[i]) * ga;
                    const float b = 0.5f * (br_b.l[i] + br_b.r[i]) * gb;
                    main.l[i] = a * (0.5f + 0.5f * w) + b * (0.5f - 0.5f * w);
                    main.r[i] = b * (0.5f + 0.5f * w) + a * (0.5f - 0.5f * w);
                } else {
                    main.l[i] = (br_a.l[i] * ga + br_b.l[i] * gb) * norm;
                    main.r[i] = (br_a.r[i] * ga + br_b.r[i] * gb) * norm;
                }
            }
        }
    }

    if (spillover_frames_ > 0) {
        spillover_frames_ = (spillover_frames_ > frames) ? (spillover_frames_ - frames) : 0u;
    }

    const float master = db_to_lin(clampf(cfg_.master_db, -48.0f, 12.0f));
    const float fade_step = 1.0f / (0.020f * kSampleRate);  // 20 ms anti-pop ramp
    float out_peak = 0.0f;

    for (uint32_t i = 0; i < frames; ++i) {
        if (muted_) {
            fade_gain_ = clampf(fade_gain_ - fade_step, 0.0f, 1.0f);
        } else {
            fade_gain_ = clampf(fade_gain_ + fade_step, 0.0f, 1.0f);
        }

        float yl = main.l[i] * master;
        float yr = cfg_.stereo_enabled ? (main.r[i] * master) : yl;

        if (backing_l && backing_r) {
            yl += sanitize_f32(backing_l[i]);
            yr += sanitize_f32(backing_r[i]);
        }

        // Safety output soft limiter + anti-pop fade
        yl = soft_limit(yl * fade_gain_, 0.98f);
        yr = soft_limit(yr * fade_gain_, 0.98f);
        out_l[i] = yl;
        out_r[i] = yr;

        const float pk = mr::math::fmaxf(mr::math::fabsf(yl), mr::math::fabsf(yr));
        if (pk > out_peak) out_peak = pk;
    }

    telem_.output_peak = out_peak;
    ++telem_.blocks_processed;
}

}  // namespace mr::dsp
