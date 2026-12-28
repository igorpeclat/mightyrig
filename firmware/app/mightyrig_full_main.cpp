/* MightyRig Phase 4 — Full Standalone Firmware Entry Point
 * Integrates:
 *  - 3-Boot Guard + Crash Journal + Safe Mode (LED Orange, Audio Muted, USB CDC)
 *  - AK4619 Codec + SAI1 TDM4 / eDMA0 Ping-Pong (8 frames @ 48 kHz)
 *  - 16-Block Parallel AudioGraph (NAM A2 Lite, Cab IR, Whammy, Dual Delay, Cloud/Shimmer Freeze, Drives/EQ/Mod, Tuner)
 *  - 30s IMA-ADPCM RAM Looper in OCRAM2/3 (720 KiB)
 *  - FlexSPI1 Boot ROM API + Atomic Dual-Copy A/B Preset Bank (32 presets x 4 scenes)
 *  - USB_OTG1 CDC-ACM MR01 Control & Live Telemetry Protocol
 */
#include "boot/boot_guard.hpp"
#include "boot/mpu_cache.hpp"
#include "bsp/ak4619.hpp"
#include "bsp/battery_adc.hpp"
#include "bsp/flexspi_rom.hpp"
#include "bsp/gpio_ui.hpp"
#include "bsp/rt1176_regs.hpp"
#include "bsp/sai_dma.hpp"
#include "bsp/usb_otg1.hpp"
#include "common/mr_freestanding.hpp"
#include "dsp/graph.hpp"
#include "dsp/looper.hpp"
#include "protocol/control_proto.hpp"
#include "storage/atomic_bank.hpp"

extern "C" void mr_rtwdog3_refresh() noexcept;

namespace {

#if defined(__arm__) || defined(__ARM_ARCH)
#define MR_OCRAM_DSP __attribute__((section(".ocram_dsp"), aligned(32)))
#else
#define MR_OCRAM_DSP alignas(32)
#endif

// Large DSP buffers reside in physical OCRAM1+2+ECC (0x20250000..0x2035FFFF, NOLOAD -> 0 B flash .data)
MR_OCRAM_DSP static mr::dsp::AudioGraph g_graph;
MR_OCRAM_DSP static float g_delay_ring_l[mr::dsp::FxDualDelay::kMaxDelaySamples];
MR_OCRAM_DSP static float g_delay_ring_r[mr::dsp::FxDualDelay::kMaxDelaySamples];
MR_OCRAM_DSP static uint8_t g_flash_scratch_a[mr::storage::kRecordBytes];
MR_OCRAM_DSP static uint8_t g_flash_scratch_b[mr::storage::kRecordBytes];

// Zero-wait-state DTCM (.bss) holds 6s IMA-ADPCM looper + shared 16 KiB NAM/IR upload staging buffer
static mr::dsp::Looper g_looper;
static uint8_t g_looper_ram[144000];  // 6 s @ 48 kHz mono 4-bit IMA-ADPCM
static float g_upload_staging[mr::dsp::CabIR::kMaxTaps];  // 16 KiB shared by NAM (1871f) & Cab IR (4096f)
MR_OCRAM_DSP static mr::storage::PresetPayload g_active_preset;

static mr::bsp::Ak4619Codec g_codec;
static mr::bsp::FlexSpiRomDriver g_flash;
static mr::bsp::BatteryMonitor g_battery;

static uint8_t g_active_slot = 0;
static uint8_t g_active_scene = 0;
static uint8_t g_rx_accum[512];
static uint32_t g_rx_len = 0;
static uint8_t g_tx_frame[512];

struct FullTelemetryPayload {
    uint32_t fw_magic;           // "MR04"
    uint32_t arm_hz;
    uint32_t uptime_ms;
    uint16_t battery_mv;
    uint8_t  battery_pct;
    uint8_t  safe_mode_reason;
    uint8_t  active_preset;
    uint8_t  active_scene;
    uint8_t  looper_state;
    uint8_t  tuner_valid;
    float    tuner_hz;
    float    tuner_cents;
    int32_t  tuner_midi_note;
    float    output_peak;
    uint32_t cpu_last_cycles;
    uint32_t cpu_peak_cycles;
    uint32_t cpu_budget_cycles;
    uint32_t audio_overruns;
    uint32_t fault_count;
    uint32_t last_fault_pc;
    uint32_t sai_irq_count;
    uint32_t audio_flags;        // bit0=codec_ok, bit1=sai_started, bit2=audio_pll_locked
};

static void load_factory_default_preset(mr::storage::PresetPayload& p) noexcept {
    mr::mem::set(&p, 0, sizeof(p));
    const char name[] = "Ambient Whammy Rig";
    mr::mem::copy(p.name, name, sizeof(name));
    p.nam_slot = 0xFF;
    p.ir_slot = 0xFF;
    p.active_scene = 0;
    p.bpm = 120.0f;
    p.scene_count = 4;

    auto& g = p.base_graph;
    g.stage_count = 7;
    g.input_hpf_hz = 35.0f;  // Preserves baritone / drop-tuned guitar lows
    g.input_lpf_hz = 0.0f;
    g.master_db = 6.0f;      // Healthy headphone level, protected by ±0.98 soft limiter
    g.spillover_enabled = true;
    g.stereo_enabled = true;
    g.bypass_all = false;
    g.post_split.split_mode = mr::dsp::SplitMode::Series;
    g.post_split.join_mode = mr::dsp::JoinMode::Blend;

    // #1 (idx 0): Smart Noise Gate (gentle -62 dB threshold)
    g.stages[0].type = mr::dsp::BlockType::SmartGate;
    g.stages[0].enabled = true;
    g.stages[0].p[0] = -62.0f;
    g.stages[0].p[1] = 24.0f;
    g.stages[0].p[2] = 80.0f;

    // #2 (idx 1): Whammy (+12 st octave up, smooth ramp)
    g.stages[1].type = mr::dsp::BlockType::Whammy;
    g.stages[1].enabled = false;
    g.stages[1].flags = 1;
    g.stages[1].p[0] = 12.0f;
    g.stages[1].p[1] = 1.0f;
    g.stages[1].p[2] = 60.0f;
    g.stages[1].p[3] = 80.0f;
    g.stages[1].p[4] = 0.70f;
    g.stages[1].p[5] = 0.0f;

    // #3 (idx 2): Overdrive (Klon Centaur style, 2x OS)
    g.stages[2].type = mr::dsp::BlockType::Overdrive;
    g.stages[2].subtype = 1;  // Klon
    g.stages[2].flags = 4;    // 2x oversampling
    g.stages[2].enabled = false;
    g.stages[2].p[0] = 0.45f;
    g.stages[2].p[1] = 0.55f;
    g.stages[2].p[2] = 2.0f;
    g.stages[2].p[3] = 0.20f;

    // #4 (idx 3): NAM A2 Lite (clean identity until user uploads .nam)
    g.stages[3].type = mr::dsp::BlockType::AmpNamA2;
    g.stages[3].enabled = false;
    g.stages[3].p[0] = 0.0f;
    g.stages[3].p[1] = 3.0f;
    g.stages[3].p[2] = 0.0f;

    // #5 (idx 4): Cab IR (bypassed clean until user uploads .wav IR)
    g.stages[4].type = mr::dsp::BlockType::CabIR;
    g.stages[4].enabled = false;
    g.stages[4].p[0] = 80.0f;
    g.stages[4].p[1] = 8500.0f;
    g.stages[4].p[2] = 0.0f;

    // #6 (idx 5): Dual Stereo Delay (300 ms / 450 ms, ping-pong)
    g.stages[5].type = mr::dsp::BlockType::DualDelay;
    g.stages[5].flags = 1;
    g.stages[5].enabled = false;
    g.stages[5].p[0] = 300.0f;
    g.stages[5].p[1] = 450.0f;
    g.stages[5].p[2] = 0.42f;
    g.stages[5].p[3] = 0.35f;
    g.stages[5].p[4] = 4800.0f;

    // #7 (idx 6): Cloud Reverb (supports Freeze via flags bit 1)
    g.stages[6].type = mr::dsp::BlockType::Reverb;
    g.stages[6].subtype = 3;  // Cloud
    g.stages[6].flags = 1;
    g.stages[6].enabled = false;
    g.stages[6].p[0] = 0.82f;    // size
    g.stages[6].p[1] = 0.84f;    // decay
    g.stages[6].p[2] = 5200.0f;  // damping_hz
    g.stages[6].p[3] = 0.45f;    // mix
    g.stages[6].p[4] = 0.45f;    // mod_depth
    g.stages[6].p[5] = 0.20f;    // shimmer_amt
    g.stages[6].p[6] = 0.0f;     // level_db

    // S1 Clean (Green): Gate
    // S2 Crunch (Blue): Gate + Klon Overdrive + Dual Delay
    // S3 Lead/Whammy (Orange): Gate + Whammy (+12st) + Klon + Dual Delay
    // S4 Ambient Cloud (Red): Gate + Dual Delay + Cloud Reverb
    const uint8_t scene_masks[4] = {0x01u, 0x25u, 0x27u, 0x61u};
    for (uint32_t s = 0; s < mr::storage::kMaxScenes; ++s) {
        p.scenes[s].enabled_mask_lo = scene_masks[s];
        p.scenes[s].enabled_mask_hi = 0;
        p.scenes[s].master_db = 6.0f;
        for (uint32_t st = 0; st < mr::dsp::kMaxStages; ++st) {
            mr::mem::copy(p.scenes[s].params[st], g.stages[st].p, sizeof(g.stages[st].p));
        }
    }
}

static void apply_active_scene(bool keep_spillover) noexcept {
    if (g_active_scene >= mr::storage::kMaxScenes) g_active_scene = 0;
    mr::dsp::GraphConfig cfg = g_active_preset.base_graph;
    const auto& sc = g_active_preset.scenes[g_active_scene];
    cfg.master_db = sc.master_db;
    const uint16_t mask = static_cast<uint16_t>(sc.enabled_mask_lo)
                        | (static_cast<uint16_t>(sc.enabled_mask_hi) << 8);
    for (uint32_t st = 0; st < mr::dsp::kMaxStages; ++st) {
        cfg.stages[st].enabled = ((mask >> st) & 1u) != 0u;
        mr::mem::copy(cfg.stages[st].p, sc.params[st], sizeof(cfg.stages[st].p));
    }
#if defined(__arm__) || defined(__ARM_ARCH)
    uint32_t primask = 0;
    __asm__ volatile("mrs %0, primask\ncpsid i" : "=r"(primask) :: "memory");
    g_graph.configure(cfg, keep_spillover);
    __asm__ volatile("msr primask, %0" :: "r"(primask) : "memory");
#else
    g_graph.configure(cfg, keep_spillover);
#endif
}

static void audio_irq_callback(void*,
                               const float* guitar_in,
                               const float* bt_l,
                               const float* bt_r,
                               float* out_l,
                               float* out_r,
                               uint32_t frames) noexcept {
    mr::dsp::StereoBlock blk{};
    g_graph.process(guitar_in, bt_l, bt_r, blk.l, blk.r, frames);
    g_looper.process(blk, frames);
    for (uint32_t i = 0; i < frames; ++i) {
        out_l[i] = blk.l[i];
        out_r[i] = blk.r[i];
    }
}

static void handle_mr01_frame(const mr::proto::FrameHeader& hdr,
                              const uint8_t* payload,
                              mr::boot::BootGuard& guard,
                              mr::storage::AtomicPresetBank& bank,
                              const mr::bsp::ClockAudit& clk) noexcept {
    using namespace mr::proto;
    const auto op = static_cast<Opcode>(hdr.opcode);

    if (op == Opcode::Ping) {
        const uint8_t pong[4] = {'P', 'O', 'N', 'G'};
        const uint32_t n = encode_frame(Opcode::Ping, 0, hdr.seq, pong, 4, g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::GetTelemetry) {
        FullTelemetryPayload tp{};
        const auto& j = guard.journal();
        const auto b = g_battery.status();
        const auto st = mr::bsp::sai1_dma().stats();
        const auto t = g_graph.tuner().analyze();

        tp.fw_magic = 0x3430524Du;  // "MR04"
        tp.arm_hz = clk.arm_hz;
        tp.uptime_ms = mr::bsp::millis();
        tp.battery_mv = b.millivolts;
        tp.battery_pct = b.percent;
        tp.safe_mode_reason = static_cast<uint8_t>(j.safe_mode_reason);
        tp.active_preset = g_active_slot;
        tp.active_scene = g_active_scene;
        tp.looper_state = static_cast<uint8_t>(g_looper.state());
        tp.tuner_valid = t.valid ? 1u : 0u;
        tp.tuner_hz = t.freq_hz;
        tp.tuner_cents = t.cents;
        tp.tuner_midi_note = t.midi_note;
        tp.output_peak = g_graph.telemetry().output_peak;
        tp.cpu_last_cycles = st.last_block_cycles;
        tp.cpu_peak_cycles = st.peak_block_cycles;
        tp.cpu_budget_cycles = st.budget_cycles;
        tp.audio_overruns = st.overrun_count;
        tp.fault_count = j.fault_count;
        tp.last_fault_pc = j.last_fault_pc;
        tp.sai_irq_count = st.irq_count;
        uint32_t aflags = static_cast<uint32_t>(g_codec.acked_count()) << 8;
        if (g_codec.is_initialized()) aflags |= 1u;
        if (st.irq_count > 0u) aflags |= 2u;
#if defined(__arm__) || defined(__ARM_ARCH)
        if ((mr::hw::mmio32(0x40C84300u) & (1u << 29)) != 0u) aflags |= 4u;
#endif
        if (g_graph.nam().ready()) aflags |= 8u;
        if (g_graph.cab_ir().active_taps() > 0u) aflags |= 16u;
        tp.audio_flags = aflags;

        const uint32_t n = encode_frame(Opcode::GetTelemetry, 0, hdr.seq,
                                        reinterpret_cast<const uint8_t*>(&tp), sizeof(tp),
                                        g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::SelectScene && hdr.length >= 1) {
        if (payload[0] < mr::storage::kMaxScenes) {
            g_active_scene = payload[0];
            apply_active_scene(true);
        }
        const uint8_t ack[1] = {g_active_scene};
        const uint32_t n = encode_frame(Opcode::SelectScene, 0, hdr.seq, ack, 1, g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::SetBlockParam && hdr.length >= 7) {
        // [0]=stage_idx, [1]=enabled(0/1/255=keep), [2]=param_idx (0..7, 254=subtype, 255=flags), [3..6]=float32 LE
        const uint8_t st = payload[0];
        const uint8_t en = payload[1];
        const uint8_t pi = payload[2];
        float val = 0.0f;
        mr::mem::copy(&val, payload + 3, sizeof(val));
        if (st < mr::dsp::kMaxStages) {
            auto& sc = g_active_preset.scenes[g_active_scene];
            if (en <= 1u) {
                uint8_t& mask_byte = (st < 8u) ? sc.enabled_mask_lo : sc.enabled_mask_hi;
                const uint8_t bit = static_cast<uint8_t>(1u << (st & 7u));
                if (en != 0u) mask_byte |= bit;
                else mask_byte &= static_cast<uint8_t>(~bit);
            }
            if (pi < mr::dsp::kMaxParams) {
                sc.params[st][pi] = val;
            } else if (pi == 254u) {
                g_active_preset.base_graph.stages[st].subtype = static_cast<uint8_t>(val);
            } else if (pi == 255u) {
                g_active_preset.base_graph.stages[st].flags = static_cast<uint8_t>(val);
            }
            apply_active_scene(true);
        }
        const uint8_t ok[1] = {1};
        const uint32_t n = encode_frame(Opcode::SetBlockParam, 0, hdr.seq, ok, 1, g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::SetGraphTopology && hdr.length >= 20u) {
        // [0]=stage_count (1..16), [1]=split_mode, [2]=join_mode, [3]=active_scene,
        // [4..7]=master_db, [8..11]=input_hpf_hz, [12..19]=4*uint16 scene masks,
        // [20..]=stage_count * 4B (type, subtype, flags, branch)
        const uint8_t scnt = payload[0];
        if (scnt >= 1u && scnt <= mr::dsp::kMaxStages && hdr.length >= 20u + scnt * 4u) {
            auto& g = g_active_preset.base_graph;
            g.stage_count = scnt;
            g.post_split.split_mode = static_cast<mr::dsp::SplitMode>(payload[1] <= 3u ? payload[1] : 0u);
            g.post_split.join_mode = static_cast<mr::dsp::JoinMode>(payload[2] <= 1u ? payload[2] : 0u);
            float master_db = 6.0f, hpf_hz = 35.0f;
            mr::mem::copy(&master_db, payload + 4, 4);
            mr::mem::copy(&hpf_hz, payload + 8, 4);
            g.master_db = mr::dsp::clampf(master_db, -24.0f, 12.0f);
            g.input_hpf_hz = mr::dsp::clampf(hpf_hz, 0.0f, 250.0f);
            for (uint32_t s = 0; s < mr::storage::kMaxScenes; ++s) {
                uint16_t mask = 0;
                mr::mem::copy(&mask, payload + 12 + s * 2u, 2);
                g_active_preset.scenes[s].enabled_mask_lo = static_cast<uint8_t>(mask & 0xFFu);
                g_active_preset.scenes[s].enabled_mask_hi = static_cast<uint8_t>((mask >> 8) & 0xFFu);
                g_active_preset.scenes[s].master_db = g.master_db;
            }
            for (uint32_t i = 0; i < scnt; ++i) {
                const uint32_t off = 20u + i * 4u;
                g.stages[i].type = static_cast<mr::dsp::BlockType>(payload[off + 0u]);
                g.stages[i].subtype = payload[off + 1u];
                g.stages[i].flags = payload[off + 2u];
                g.stages[i].branch = payload[off + 3u] & 1u;
            }
            g_active_scene = payload[3] & 3u;
            apply_active_scene(true);
        }
        const uint8_t ok[1] = {1};
        const uint32_t n = encode_frame(Opcode::SetGraphTopology, 0, hdr.seq, ok, 1, g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::SetMasterVol && hdr.length >= 4u) {
        float db = 6.0f;
        mr::mem::copy(&db, payload, 4);
        db = mr::dsp::clampf(db, -24.0f, 12.0f);
        g_active_preset.base_graph.master_db = db;
        for (uint32_t s = 0; s < mr::storage::kMaxScenes; ++s) {
            g_active_preset.scenes[s].master_db = db;
        }
        apply_active_scene(true);
        const uint32_t n = encode_frame(Opcode::SetMasterVol, 0, hdr.seq,
                                        reinterpret_cast<const uint8_t*>(&db), 4,
                                        g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::SetStageFull && hdr.length >= 38u) {
        // [0]=stage_idx, [1]=type, [2]=subtype, [3]=flags, [4]=branch, [5]=enabled, [6..37]=8*float32 LE
        const uint8_t st = payload[0];
        if (st < mr::dsp::kMaxStages) {
            auto& g = g_active_preset.base_graph;
            g.stages[st].type = static_cast<mr::dsp::BlockType>(payload[1]);
            g.stages[st].subtype = payload[2];
            g.stages[st].flags = payload[3];
            g.stages[st].branch = payload[4] & 1u;
            float params[mr::dsp::kMaxParams];
            mr::mem::copy(params, payload + 6, sizeof(params));
            mr::mem::copy(g.stages[st].p, params, sizeof(params));
            for (uint32_t s = 0; s < mr::storage::kMaxScenes; ++s) {
                mr::mem::copy(g_active_preset.scenes[s].params[st], params, sizeof(params));
            }
            auto& cur = g_active_preset.scenes[g_active_scene];
            uint8_t& mb = (st < 8u) ? cur.enabled_mask_lo : cur.enabled_mask_hi;
            const uint8_t bit = static_cast<uint8_t>(1u << (st & 7u));
            if (payload[5]) mb |= bit;
            else mb &= static_cast<uint8_t>(~bit);
            apply_active_scene(true);
        }
        const uint8_t ok[1] = {1};
        const uint32_t n = encode_frame(Opcode::SetStageFull, 0, hdr.seq, ok, 1, g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::UploadNamChunk && hdr.length >= 8u) {
        uint16_t off = 0, cnt = 0;
        mr::mem::copy(&off, payload + 0, 2);
        mr::mem::copy(&cnt, payload + 2, 2);
        const uint8_t flags = payload[4];
        uint8_t resp[2] = {0, 0};
        if (cnt <= 64u && (static_cast<uint32_t>(off) + cnt) <= mr::dsp::NamA2Lite::kWeightCount
            && hdr.length >= 8u + static_cast<uint32_t>(cnt) * 4u) {
            if (cnt > 0u) {
                mr::mem::copy(g_upload_staging + off, payload + 8, static_cast<uint32_t>(cnt) * 4u);
            }
            resp[0] = 1u;
            if ((flags & 1u) != 0u) {
                bool loaded = false;
#if defined(__arm__) || defined(__ARM_ARCH)
                __asm__ volatile("cpsid i" ::: "memory");
#endif
                loaded = g_graph.nam().load(g_upload_staging, mr::dsp::NamA2Lite::kWeightCount);
#if defined(__arm__) || defined(__ARM_ARCH)
                __asm__ volatile("cpsie i" ::: "memory");
#endif
                resp[0] = loaded ? 1u : 0u;
                resp[1] = g_graph.nam().ready() ? 1u : 0u;
            }
        }
        const uint32_t n = encode_frame(Opcode::UploadNamChunk, 0, hdr.seq, resp, 2, g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::UploadIrChunk && hdr.length >= 8u) {
        uint16_t off = 0, cnt = 0;
        mr::mem::copy(&off, payload + 0, 2);
        mr::mem::copy(&cnt, payload + 2, 2);
        const uint8_t flags = payload[4];
        uint8_t resp[3] = {0, 0, 0};
        const uint32_t total = static_cast<uint32_t>(off) + cnt;
        if (cnt <= 64u && total <= mr::dsp::CabIR::kMaxTaps
            && hdr.length >= 8u + static_cast<uint32_t>(cnt) * 4u) {
            if (cnt > 0u) {
                mr::mem::copy(g_upload_staging + off, payload + 8, static_cast<uint32_t>(cnt) * 4u);
            }
            resp[0] = 1u;
            if ((flags & 1u) != 0u && total > 0u) {
                bool loaded = false;
#if defined(__arm__) || defined(__ARM_ARCH)
                __asm__ volatile("cpsid i" ::: "memory");
#endif
                loaded = g_graph.cab_ir().load(g_upload_staging, total);
#if defined(__arm__) || defined(__ARM_ARCH)
                __asm__ volatile("cpsie i" ::: "memory");
#endif
                resp[0] = loaded ? 1u : 0u;
                const uint16_t taps = static_cast<uint16_t>(g_graph.cab_ir().active_taps());
                resp[1] = static_cast<uint8_t>(taps & 0xFFu);
                resp[2] = static_cast<uint8_t>((taps >> 8) & 0xFFu);
            }
        }
        const uint32_t n = encode_frame(Opcode::UploadIrChunk, 0, hdr.seq, resp, 3, g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::LoadPreset && hdr.length >= 1 && payload[0] < mr::storage::kMaxPresets) {
        g_active_slot = payload[0];
        if (g_flash.is_ready()) {
            mr::storage::PresetPayload tmp{};
            if (bank.load(g_active_slot, tmp, g_flash_scratch_a, g_flash_scratch_b) == mr::storage::BankResult::Ok) {
                g_active_preset = tmp;
            }
        }
        g_active_scene = 0;
        apply_active_scene(true);
        const uint8_t ack[1] = {g_active_slot};
        const uint32_t n = encode_frame(Opcode::LoadPreset, 0, hdr.seq, ack, 1, g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::SavePreset && hdr.length >= 1 && payload[0] < mr::storage::kMaxPresets) {
        uint8_t status = 0;
        if (!g_flash.is_ready()) g_flash.init();
        if (g_flash.is_ready()) {
            const auto res = bank.save(payload[0], g_active_preset, g_flash_scratch_a, g_flash_scratch_b);
            status = (res == mr::storage::BankResult::Ok) ? 1u : 0u;
        }
        const uint32_t n = encode_frame(Opcode::SavePreset, 0, hdr.seq, &status, 1, g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::SetLooper && hdr.length >= 1) {
        switch (payload[0]) {
            case 0: g_looper.clear(); break;
            case 1: g_looper.start_record(); break;
            case 2: g_looper.start_play(); break;
            case 3: g_looper.start_overdub(); break;
            case 4: g_looper.stop(); break;
            default: break;
        }
        const uint8_t st = static_cast<uint8_t>(g_looper.state());
        const uint32_t n = encode_frame(Opcode::SetLooper, 0, hdr.seq, &st, 1, g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::EnterSafeMode) {
        guard.clear_faults_and_reset_counter();
        const uint8_t ok[2] = {'O', 'K'};
        const uint32_t n = encode_frame(Opcode::EnterSafeMode, 0, hdr.seq, ok, 2, g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }
}

}  // namespace

extern "C" void mr_firmware_main() {
    // 0. FIRST ACTION: latch POWER_HOLD (GPIO8_IO29 + GPIO8_IO02) so board stays powered!
    mr::bsp::board_latch_power_hold();

    // 1. Lock analog mute immediately on boot before anything touches audio or I2C
    mr::bsp::audio_codec_hold_silent();

    // 2. Configure MPU + I-Cache
    mr::boot::configure_mpu_and_caches();

    // 3. Evaluate 3-Boot Guard & PRESET button Safe Mode
    mr::boot::BootGuard guard(mr::boot::global_crash_journal());
    const bool safe_mode = guard.on_boot(mr::bsp::is_preset_button_pressed());

    // 4. Audit ARM clock, start 1 ms GPT1 + DWT, Battery & USB CDC
    const mr::bsp::ClockAudit clk = mr::bsp::audit_arm_clock_hz();
    mr::bsp::init_timers_and_dwt();
    g_battery.reset();
    mr::bsp::usb_otg1().init();

    // 5. CRITICAL: Zero NOLOAD .ocram_dsp buffers explicitly (no CRT zeroing of NOLOAD sections!)
    mr::mem::set(&g_graph, 0, sizeof(g_graph));
    mr::mem::set(g_delay_ring_l, 0, sizeof(g_delay_ring_l));
    mr::mem::set(g_delay_ring_r, 0, sizeof(g_delay_ring_r));
    mr::mem::set(&g_active_preset, 0, sizeof(g_active_preset));

    // Initialize DSP graph + 6s IMA-ADPCM Looper (FlexSPI ROM API kept lazy until SavePreset!)
    g_graph.bind_delay_memory(g_delay_ring_l, g_delay_ring_r);
    g_graph.set_muted(false);
    g_graph.reset();
    g_looper.attach_storage(g_looper_ram, sizeof(g_looper_ram));
    load_factory_default_preset(g_active_preset);

    mr::storage::AtomicPresetBank bank(mr::bsp::kPresetBankOffset, g_flash.as_flash_ops());
    apply_active_scene(false);

    // 6. Start Audio ONLY if NOT in Safe Mode!
    // Start SAI1 clocks/DMA first so AK4619 has 24.576 MHz MCLK active during & after I2C init!
    if (!safe_mode) {
        const bool sai_ok = mr::bsp::sai1_dma().init(audio_irq_callback, nullptr, clk.arm_hz);
        const bool codec_ok = g_codec.init_muted();
        if (sai_ok) {
            mr::bsp::sai1_dma().start();
            if (codec_ok) {
                g_codec.set_analog_mute(false);
                mr::bsp::sai1_dma().set_muted(false);  // 20 ms linear anti-pop fade-in
            }
        }
    }

#if defined(__arm__) || defined(__ARM_ARCH)
    __asm__ volatile("cpsie i" ::: "memory");
#endif

    mr::bsp::ButtonDebouncer preset_btn{};
    mr::bsp::ButtonDebouncer power_btn{};
    mr::bsp::ButtonDebouncer vol_up_btn{};
    mr::bsp::ButtonDebouncer vol_dn_btn{};
    uint32_t last_ms = mr::bsp::millis();

    for (;;) {
        mr_rtwdog3_refresh();
        mr::bsp::usb_otg1().poll();

        // Drain incoming MR01 control protocol frames
        uint8_t chunk[64];
        const uint32_t got = mr::bsp::usb_otg1().cdc_read(chunk, sizeof(chunk));
        for (uint32_t i = 0; i < got; ++i) {
            if (g_rx_len < sizeof(g_rx_accum)) {
                g_rx_accum[g_rx_len++] = chunk[i];
            } else {
                g_rx_len = 0;
            }
            if (g_rx_len >= mr::proto::kHeaderBytes) {
                mr::proto::FrameHeader hdr{};
                const uint8_t* payload = nullptr;
                if (mr::proto::decode_frame(g_rx_accum, g_rx_len, hdr, payload)) {
                    handle_mr01_frame(hdr, payload, guard, bank, clk);
                    g_rx_len = 0;
                } else if (g_rx_accum[0] != 'M') {
                    g_rx_len = 0;
                }
            }
        }

        const uint32_t now = mr::bsp::millis();
        if (now != last_ms) {
            last_ms = now;
            preset_btn.update(mr::bsp::is_preset_button_pressed());
            power_btn.update(mr::bsp::is_power_button_pressed());
            vol_up_btn.update(mr::bsp::is_vol_up_pressed());
            vol_dn_btn.update(mr::bsp::is_vol_down_pressed());
            // Hold POWER button for 1.5s (after 3s boot grace period) -> clean mute + power off!
            if (now > 3000u && power_btn.stable_pressed && power_btn.hold_ms >= 1500u) {
                mr::bsp::sai1_dma().stop_muted();
                g_codec.set_analog_mute(true);
                mr::bsp::board_power_off();
            }
            if (!safe_mode && vol_up_btn.rising_edge()) {
                const float db = mr::dsp::clampf(g_active_preset.base_graph.master_db + 2.0f, -24.0f, 12.0f);
                g_active_preset.base_graph.master_db = db;
                for (uint32_t s = 0; s < mr::storage::kMaxScenes; ++s) g_active_preset.scenes[s].master_db = db;
                apply_active_scene(true);
            }
            if (!safe_mode && vol_dn_btn.rising_edge()) {
                const float db = mr::dsp::clampf(g_active_preset.base_graph.master_db - 2.0f, -24.0f, 12.0f);
                g_active_preset.base_graph.master_db = db;
                for (uint32_t s = 0; s < mr::storage::kMaxScenes; ++s) g_active_preset.scenes[s].master_db = db;
                apply_active_scene(true);
            }
            if (!safe_mode && preset_btn.falling_edge()) {
                // Short press cycles scenes 0..3 smoothly with spillover
                g_active_scene = static_cast<uint8_t>((g_active_scene + 1u) % mr::storage::kMaxScenes);
                apply_active_scene(true);
            }
            if (!safe_mode && now >= mr::boot::kHealthyUptimeMs) guard.mark_healthy(now);

            // Status LED indicator
            if (safe_mode) {
                mr::bsp::set_status_led(((now / 250u) & 1u) ? mr::bsp::LedColor::Orange : mr::bsp::LedColor::Off);
            } else if (g_battery.status().valid && g_battery.status().low_cutoff) {
                mr::bsp::set_status_led(((now / 150u) & 1u) ? mr::bsp::LedColor::Red : mr::bsp::LedColor::Off);
            } else {
                const mr::bsp::LedColor scene_colors[4] = {
                    mr::bsp::LedColor::Green,
                    mr::bsp::LedColor::Blue,
                    mr::bsp::LedColor::Orange,
                    mr::bsp::LedColor::Red,
                };
                mr::bsp::set_status_led(scene_colors[g_active_scene & 3u]);
            }
        }
    }
}
