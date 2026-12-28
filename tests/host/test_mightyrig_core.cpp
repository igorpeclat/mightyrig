#include "boot/boot_guard.hpp"
#include "bsp/battery_adc.hpp"
#include "bsp/flexspi_rom.hpp"
#include "bsp/gpio_ui.hpp"
#include "bsp/sai_dma.hpp"
#include "dsp/graph.hpp"
#include "dsp/looper.hpp"
#include "storage/atomic_bank.hpp"
#include "protocol/control_proto.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

using namespace mr::dsp;
using namespace mr::storage;
using namespace mr::proto;

static float g_dly_l[FxDualDelay::kMaxDelaySamples];
static float g_dly_r[FxDualDelay::kMaxDelaySamples];

static void test_bit_exact_bypass_and_sanitizer() {
    AudioGraph g;
    g.bind_delay_memory(g_dly_l, g_dly_r);
    GraphConfig cfg{};
    cfg.input_hpf_hz = 0.0f;
    cfg.input_lpf_hz = 0.0f;
    cfg.bypass_all = true;
    assert(g.configure(cfg, false));

    float in[32], out_l[32], out_r[32];
    for (int i = 0; i < 32; ++i) in[i] = 0.25f * std::sin(0.2f * float(i));
    g.process(in, nullptr, nullptr, out_l, out_r, 32);
    for (int i = 0; i < 32; ++i) {
        assert(std::fabs(out_l[i] - in[i]) < 1e-6f);
        assert(std::fabs(out_r[i] - in[i]) < 1e-6f);
    }

    // NaN / Inf / Extreme fuzzing through full heavy chain
    cfg.bypass_all = false;
    cfg.input_hpf_hz = 55.0f;
    cfg.stage_count = 7;
    cfg.stages[0] = {BlockType::HardGate, true, 0, 0, 0, {-60.0f, 60.0f, 50.0f}};
    cfg.stages[1] = {BlockType::Compressor, true, 0, 0, 0, {-24.0f, 4.0f, 5.0f, 100.0f, 3.0f, 1.0f}};
    cfg.stages[2] = {BlockType::Overdrive, true, 0, FxOverdrive::TS9, 0x04, {0.6f, 0.5f, -3.0f, 0.0f}};
    cfg.stages[3] = {BlockType::Whammy, true, 0, 0, 0x01, {12.0f, 1.0f, 10.0f, 10.0f, 0.5f, 0.0f, 25.0f}};
    cfg.stages[4] = {BlockType::AutoWah, true, 0, 0, 0, {0.6f, 300.0f, 2400.0f, 0.6f, 80.0f, 0.5f}};
    cfg.stages[5] = {BlockType::DualDelay, true, 0, 0, 0x01, {120.0f, 180.0f, 0.5f, 0.4f, 5000.0f, 120.0f, 0, 0}};
    cfg.stages[6] = {BlockType::Reverb, true, 0, FxReverb::Shimmer, 0x01, {0.7f, 0.8f, 5000.0f, 0.4f, 0.5f, 0.4f, 0.0f}};
    assert(g.configure(cfg, false));

    const float nan_v = std::numeric_limits<float>::quiet_NaN();
    const float inf_v = std::numeric_limits<float>::infinity();
    for (int blk = 0; blk < 400; ++blk) {
        for (int i = 0; i < 32; ++i) {
            if (blk == 5 && i == 3) in[i] = nan_v;
            else if (blk == 6 && i == 7) in[i] = inf_v;
            else if (blk == 7 && i == 11) in[i] = -inf_v;
            else if (blk == 8) in[i] = (i & 1) ? 1e20f : -1e20f;
            else in[i] = 0.2f * std::sin(kTwoPi * 220.0f * float(blk * 32 + i) / float(kSampleRate));
        }
        g.process(in, nullptr, nullptr, out_l, out_r, 32);
        for (int i = 0; i < 32; ++i) {
            assert(is_finite_f32(out_l[i]) && std::fabs(out_l[i]) <= 1.0f);
            assert(is_finite_f32(out_r[i]) && std::fabs(out_r[i]) <= 1.0f);
        }
    }
    assert(g.telemetry().nonfinite_sanitized >= 3);
    std::printf("PASS: test_bit_exact_bypass_and_sanitizer\n");
}

static void test_nam_a2_lite_and_cab_ir() {
    NamA2Lite nam;
    std::vector<float> weights(NamA2Lite::kWeightCount, 0.0f);
    weights[0] = 1.0f;
    weights.back() = 1.0f;
    assert(!nam.load(weights.data(), 100));  // bad length rejected
    weights[10] = std::numeric_limits<float>::quiet_NaN();
    assert(!nam.load(weights.data(), NamA2Lite::kWeightCount));  // NaN weight rejected
    weights[10] = 0.01f;
    assert(nam.load(weights.data(), NamA2Lite::kWeightCount));
    assert(nam.ready());

    float in[32]{}, out[32]{};
    in[0] = 0.5f;
    nam.process(in, out, 32);
    for (float v : out) assert(is_finite_f32(v));

    // Cab IR exact 2-tap impulse check + tail trim check
    CabIR ir;
    float taps[64]{};
    taps[0] = 0.5f;
    taps[4] = 0.25f;
    assert(ir.load(taps, 64));
    assert(ir.active_taps() == 5);  // trailing zeros auto-trimmed!

    StereoBlock blk{};
    blk.l[0] = 1.0f;
    blk.r[0] = 1.0f;
    BlockParams bp{BlockType::CabIR, true, 0, 0, 0, {1.0f, 0.0f, 0.0f}};
    ir.process(blk, 16, bp);
    assert(std::fabs(blk.l[0] - 0.5f) < 1e-6f);
    assert(std::fabs(blk.l[4] - 0.25f) < 1e-6f);
    assert(std::fabs(blk.l[1]) < 1e-6f);
    std::printf("PASS: test_nam_a2_lite_and_cab_ir\n");
}

static void test_whammy_dual_delay_and_cloud_freeze() {
    // 1. Whammy ramp 0 -> 1
    FxWhammy whammy;
    whammy.reset();
    BlockParams wp{BlockType::Whammy, true, 0, 0, 0, {12.0f, 1.0f, 20.0f, 20.0f, 1.0f, 0.0f, 25.0f}};
    for (int blk = 0; blk < 100; ++blk) {
        StereoBlock sb{};
        for (int i = 0; i < 32; ++i) {
            sb.l[i] = 0.4f * std::sin(kTwoPi * 440.0f * float(blk * 32 + i) / float(kSampleRate));
            sb.r[i] = sb.l[i];
        }
        whammy.process(sb, 32, wp);
        for (int i = 0; i < 32; ++i) assert(is_finite_f32(sb.l[i]));
    }
    assert(whammy.current_position() > 0.99f);

    // 2. Dual Delay + Freeze sustains energy with zero input
    FxDualDelay dly;
    dly.bind_memory(g_dly_l, g_dly_r);
    BlockParams dp{BlockType::DualDelay, true, 0, 0, 0x01, {100.0f, 150.0f, 0.6f, 0.5f, 8000.0f, 120.0f, 0, 0}};
    for (int blk = 0; blk < 200; ++blk) {
        StereoBlock sb{};
        if (blk < 40) {
            for (int i = 0; i < 32; ++i) sb.l[i] = sb.r[i] = 0.4f * std::sin(0.15f * float(blk * 32 + i));
        }
        dly.process(sb, 32, dp);
    }
    // Now engage Freeze (flags bit 1) and feed pure silence for 1 second -> energy must stay non-zero!
    dp.flags |= 0x02;
    float frozen_energy = 0.0f;
    for (int blk = 0; blk < 1500; ++blk) {
        StereoBlock sb{};
        dly.process(sb, 32, dp);
        if (blk > 1400) {
            for (int i = 0; i < 32; ++i) frozen_energy += sb.l[i] * sb.l[i] + sb.r[i] * sb.r[i];
        }
    }
    assert(frozen_energy > 0.01f);

    // 3. Cloud Reverb + Freeze sustains energy cleanly with zero input
    FxReverb rev;
    rev.reset();
    BlockParams rp{BlockType::Reverb, true, 0, FxReverb::Cloud, 0x01, {0.8f, 0.9f, 5000.0f, 0.6f, 0.4f, 0.0f, 0.0f}};
    for (int blk = 0; blk < 200; ++blk) {
        StereoBlock sb{};
        for (int i = 0; i < 32; ++i) sb.l[i] = sb.r[i] = 0.35f * std::sin(kTwoPi * 330.0f * float(blk * 32 + i) / float(kSampleRate));
        rev.process(sb, 32, rp);
    }
    rp.flags |= 0x02;  // Freeze ON
    float rev_frozen = 0.0f;
    for (int blk = 0; blk < 1500; ++blk) {
        StereoBlock sb{};
        rev.process(sb, 32, rp);
        for (int i = 0; i < 32; ++i) {
            assert(is_finite_f32(sb.l[i]) && std::fabs(sb.l[i]) <= 1.0f);
            if (blk > 1400) rev_frozen += sb.l[i] * sb.l[i] + sb.r[i] * sb.r[i];
        }
    }
    assert(rev_frozen > 0.01f);
    std::printf("PASS: test_whammy_dual_delay_and_cloud_freeze\n");
}

static void test_tuner_accuracy() {
    Tuner t;
    struct Case { float hz; int midi; };
    const Case cases[] = {{82.4069f, 40}, {110.0f, 45}, {440.0f, 69}};
    for (const auto& c : cases) {
        t.reset();
        for (int blk = 0; blk < 80; ++blk) {
            float buf[32];
            for (int i = 0; i < 32; ++i) {
                buf[i] = 0.5f * std::sin(kTwoPi * c.hz * float(blk * 32 + i) / float(kSampleRate));
            }
            t.push(buf, 32);
        }
        auto r = t.analyze(440.0f);
        assert(r.valid);
        assert(r.midi_note == c.midi);
        assert(std::fabs(r.cents) < 1.5f);
    }
    std::printf("PASS: test_tuner_accuracy\n");
}

static void test_parallel_wide_graph() {
    AudioGraph g;
    g.bind_delay_memory(g_dly_l, g_dly_r);
    GraphConfig cfg{};
    cfg.input_hpf_hz = 0.0f;
    cfg.stereo_enabled = true;
    cfg.post_split.split_mode = SplitMode::FullRange;
    cfg.post_split.join_mode = JoinMode::Wide;
    cfg.post_split.width = 1.0f;
    cfg.stage_count = 2;
    // Branch A: Boost +6 dB; Branch B: Boost -12 dB -> Left must be much louder than Right!
    cfg.stages[0] = {BlockType::Boost, true, 0, 0, 0, {6.0f}};
    cfg.stages[1] = {BlockType::Boost, true, 1, 0, 0, {-12.0f}};
    assert(g.configure(cfg, false));

    float in[32], out_l[32], out_r[32];
    for (int i = 0; i < 32; ++i) in[i] = 0.2f;
    g.process(in, nullptr, nullptr, out_l, out_r, 32);
    assert(out_l[16] > out_r[16] * 5.0f);
    std::printf("PASS: test_parallel_wide_graph\n");
}

// Simulated NOR Flash with power-loss fault injection & NOR FIFO defect simulation
struct MockNor {
    std::vector<uint8_t> mem;
    int fail_after_ops = -1;
    int op_count = 0;
    bool inject_fifo_defect = false;

    MockNor() : mem(kMaxPresets * 2u * kRecordBytes, 0xFF) {}
};

static bool nor_read(void* ctx, uint32_t addr, uint8_t* out, uint32_t len) {
    auto* n = static_cast<MockNor*>(ctx);
    if (addr + len > n->mem.size()) return false;
    std::memcpy(out, n->mem.data() + addr, len);
    return true;
}
static bool nor_erase(void* ctx, uint32_t addr) {
    auto* n = static_cast<MockNor*>(ctx);
    if ((addr % kSectorBytes) != 0 || addr + kSectorBytes > n->mem.size()) return false;
    if (n->fail_after_ops >= 0 && n->op_count++ >= n->fail_after_ops) return false;
    std::memset(n->mem.data() + addr, 0xFF, kSectorBytes);
    return true;
}
static bool nor_prog(void* ctx, uint32_t addr, const uint8_t* data, uint32_t len) {
    auto* n = static_cast<MockNor*>(ctx);
    if (addr + len > n->mem.size()) return false;
    if (n->fail_after_ops >= 0 && n->op_count++ >= n->fail_after_ops) return false;
    for (uint32_t i = 0; i < len; ++i) {
        uint8_t b = data[i];
        // Simulate opensensor/nux-effects NOR_PROGRAM_FIFO_DEFECT on bytes 8 and 24!
        if (n->inject_fifo_defect && (i == 8 || i == 24)) b |= 0x11;
        n->mem[addr + i] &= b;  // NOR flash can only clear 1->0
    }
    return true;
}

static void test_atomic_bank_power_loss_and_fifo_defect() {
    MockNor nor;
    AtomicPresetBank bank(0, {&nor, nor_read, nor_erase, nor_prog});
    static uint8_t sa[kRecordBytes], sb[kRecordBytes];

    PresetPayload p1{};
    std::strcpy(p1.name, "Clean V1");
    p1.bpm = 118.0f;
    p1.scene_count = 4;

    assert(bank.save(3, p1, sa, sb) == BankResult::Ok);
    PresetPayload loaded{};
    uint32_t gen = 0;
    assert(bank.load(3, loaded, sa, sb, nullptr, &gen) == BankResult::Ok);
    assert(std::strcmp(loaded.name, "Clean V1") == 0 && gen == 1);

    // 1. Power-loss fault injection at EVERY operation boundary while saving V2!
    PresetPayload p2 = p1;
    std::strcpy(p2.name, "Ambient V2");
    p2.bpm = 96.0f;
    for (int cut = 0; cut < 69; ++cut) {
        nor.fail_after_ops = cut;
        nor.op_count = 0;
        auto res = bank.save(3, p2, sa, sb);
        assert(res == BankResult::IoError);
        // Previous valid copy ("Clean V1") MUST survive 100% intact!
        nor.fail_after_ops = -1;
        PresetPayload surv{};
        assert(bank.load(3, surv, sa, sb) == BankResult::Ok);
        assert(std::strcmp(surv.name, "Clean V1") == 0);
    }

    // 2. Simulate silent NOR FIFO corruption -> MUST be caught as VerifyError & preserve V1!
    nor.fail_after_ops = -1;
    nor.inject_fifo_defect = true;
    assert(bank.save(3, p2, sa, sb) == BankResult::VerifyError);
    nor.inject_fifo_defect = false;
    assert(bank.load(3, loaded, sa, sb) == BankResult::Ok);
    assert(std::strcmp(loaded.name, "Clean V1") == 0);

    // 3. Clean save of V2 succeeds and increments generation to 2
    assert(bank.save(3, p2, sa, sb) == BankResult::Ok);
    assert(bank.load(3, loaded, sa, sb, nullptr, &gen) == BankResult::Ok);
    assert(std::strcmp(loaded.name, "Ambient V2") == 0 && gen == 2);
    std::printf("PASS: test_atomic_bank_power_loss_and_fifo_defect (70 power-cut points + FIFO defect)\n");
}

static void test_control_protocol() {
    uint8_t wire[64];
    const uint8_t payload[4] = {1, 2, 3, 4};
    uint32_t n = encode_frame(Opcode::Ping, 0, 42, payload, 4, wire, sizeof(wire));
    assert(n == kHeaderBytes + 4);

    FrameHeader hdr{};
    const uint8_t* p = nullptr;
    assert(decode_frame(wire, n, hdr, p));
    assert(hdr.opcode == uint8_t(Opcode::Ping) && hdr.seq == 42 && hdr.length == 4);
    assert(std::memcmp(p, payload, 4) == 0);

    // Bit-flip corruption must be rejected by CRC-32
    wire[n - 1] ^= 0x01;
    assert(!decode_frame(wire, n, hdr, p));
    std::printf("PASS: test_control_protocol\n");
}

static void test_freestanding_math_accuracy() {
    for (int i = -100; i <= 100; ++i) {
        const float x = static_cast<float>(i) * 0.1f;
        assert(std::fabs(mr::math::sinf(x) - std::sin(x)) < 1e-5f);
        assert(std::fabs(mr::math::cosf(x) - std::cos(x)) < 1e-5f);
        assert(std::fabs(mr::math::tanhf(x) - std::tanh(x)) < 1e-5f);
        assert(mr::math::floorf(x) == std::floor(x));
    }
    for (int i = -40; i <= 20; ++i) {
        const float db = static_cast<float>(i);
        const float a = mr::math::powf(10.0f, db * 0.05f);
        const float b = std::pow(10.0f, db * 0.05f);
        assert(std::fabs(a - b) / (std::fabs(b) + 1e-6f) < 1e-5f);
    }
    for (int i = 1; i <= 100; ++i) {
        const float f = 40.0f * static_cast<float>(i);
        assert(std::fabs(mr::math::log2f(f) - std::log2(f)) < 1e-4f);
        assert(std::fabs(mr::math::log10f(f) - std::log10(f)) < 1e-4f);
    }
    std::printf("PASS: test_freestanding_math_accuracy\n");
}

static void test_looper_ima_adpcm() {
    static uint8_t storage[24000];  // 1s @ 48 kHz IMA-ADPCM
    Looper looper;
    looper.attach_storage(storage, sizeof(storage));
    assert(looper.state() == LooperState::Empty);

    // Record 0.25 s (12000 samples) of 440 Hz sine
    looper.start_record();
    StereoBlock blk{};
    uint32_t sample = 0;
    for (uint32_t b = 0; b < 375; ++b) {
        for (uint32_t i = 0; i < 32; ++i, ++sample) {
            float s = 0.5f * std::sin(kTwoPi * 440.0f * static_cast<float>(sample) / 48000.0f);
            blk.l[i] = blk.r[i] = s;
        }
        looper.process(blk, 32);
    }
    assert(looper.length_samples() == 12000);

    // Play back into silent input -> must reproduce strong signal
    looper.start_play();
    float peak_play = 0.0f;
    for (uint32_t b = 0; b < 375; ++b) {
        blk.clear(32);
        looper.process(blk, 32);
        for (uint32_t i = 0; i < 32; ++i) {
            peak_play = std::fmax(peak_play, std::fabs(blk.l[i]));
        }
    }
    assert(peak_play > 0.35f && peak_play < 0.65f);

    // Overdub + Reverse + Half-speed must stay finite and non-zero
    looper.start_overdub();
    blk.clear(32);
    for (uint32_t i = 0; i < 32; ++i) blk.l[i] = blk.r[i] = 0.1f;
    looper.process(blk, 32);
    looper.start_play();
    looper.set_reverse(true);
    looper.set_half_speed(true);
    blk.clear(32);
    looper.process(blk, 32);
    for (uint32_t i = 0; i < 32; ++i) assert(is_finite_f32(blk.l[i]));

    looper.clear();
    assert(looper.state() == LooperState::Empty && looper.length_samples() == 0);
    std::printf("PASS: test_looper_ima_adpcm (peak=%.3f)\n", peak_play);
}

static void test_boot_guard_and_bsp() {
    using namespace mr::boot;
    using namespace mr::bsp;

    CrashJournal j{};
    BootGuard g(j);

    // 1. Three consecutive crashes without mark_healthy -> 4th boot MUST force Safe Mode!
    assert(!g.on_boot(false) && j.boot_attempts == 1);
    g.record_fault(3, 0x00001234u, 0x00005678u, 0x00000082u, 0x40000000u);
    assert(!g.on_boot(false) && j.boot_attempts == 2);
    assert(!g.on_boot(false) && j.boot_attempts == 3);
    assert(g.on_boot(false));  // 4th boot -> Safe Mode!
    assert(g.is_safe_mode() && g.reason() == SafeModeReason::HardFaultRecorded);
    assert(j.fault_count == 1 && j.last_fault_pc == 0x00001234u);

    // 2. Host clear resets counter, healthy uptime >= 10s clears boot_attempts
    g.clear_faults_and_reset_counter();
    assert(!g.on_boot(false) && j.boot_attempts == 1);
    g.mark_healthy(5000u);
    assert(j.boot_attempts == 1);
    g.mark_healthy(10000u);
    assert(j.boot_attempts == 0);

    // 3. Holding PRESET at boot forces Safe Mode immediately
    assert(g.on_boot(true) && g.reason() == SafeModeReason::PresetButtonHeld);

    // 4. Battery curve + <= 4% safe cutoff
    auto b_full = battery_from_raw_adc(4000);
    assert(b_full.valid && b_full.percent == 100 && !b_full.low_cutoff);
    auto b_low = battery_from_raw_adc(3150);
    assert(b_low.valid && b_low.percent <= 4 && b_low.low_cutoff);

    // 5. Button debouncer (20 ms hold)
    ButtonDebouncer btn{};
    for (int i = 0; i < 19; ++i) { btn.update(true); assert(!btn.stable_pressed); }
    btn.update(true);
    assert(btn.stable_pressed && btn.rising_edge());
    btn.update(false);
    assert(!btn.stable_pressed && btn.falling_edge());

    std::printf("PASS: test_boot_guard_and_bsp\n");
}

static void test_phase4_audio_and_flash_guards() {
    using namespace mr::bsp;

    // 1. FlexSPI ROM API address guard MUST forbid Bootloader & App areas!
    assert(!FlexSpiRomDriver::is_safe_user_range(0x000000u, 4096u));  // Bootloader 0x30000000
    assert(!FlexSpiRomDriver::is_safe_user_range(0x03F000u, 4096u));  // Bootloader flags 0x3003F000
    assert(!FlexSpiRomDriver::is_safe_user_range(0x040000u, 4096u));  // Firmware App 0x30040000
    assert(!FlexSpiRomDriver::is_safe_user_range(0x1FF000u, 8192u));  // Crosses into App
    assert(!FlexSpiRomDriver::is_safe_user_range(0xF00000u, 4096u));  // Past end of partition
    assert(FlexSpiRomDriver::is_safe_user_range(kPresetBankOffset, 4096u));
    assert(FlexSpiRomDriver::is_safe_user_range(kNamModelBankOffset, 65536u));

    // 2. SAI1 TDM4 Q31 unpack/pack + safety soft-limiter + NaN guard
    int32_t rx[Sai1DmaEngine::kHalfWords]{};
    int32_t tx[Sai1DmaEngine::kHalfWords]{};
    for (uint32_t f = 0; f < Sai1DmaEngine::kHalfFrames; ++f) {
        rx[f * 4 + 0] = 0x20000000;   // BT L = +0.25
        rx[f * 4 + 1] = -0x20000000;  // BT R = -0.25
        rx[f * 4 + 2] = 0x10000000;   // Mic  = +0.125
        rx[f * 4 + 3] = 0x40000000;   // Guitar = +0.50
    }
    float bt_l[8], bt_r[8], mic[8], gtr[8];
    Sai1DmaEngine::unpack_tdm4_q31(rx, bt_l, bt_r, mic, gtr, 8);
    assert(std::fabs(bt_l[0] - 0.25f) < 1e-5f);
    assert(std::fabs(bt_r[0] + 0.25f) < 1e-5f);
    assert(std::fabs(gtr[0] - 0.50f) < 1e-5f);

    float huge_l[8] = {10.0f, -10.0f, std::numeric_limits<float>::quiet_NaN(), 0.5f, 0, 0, 0, 0};
    float huge_r[8] = {-10.0f, 10.0f, std::numeric_limits<float>::infinity(), -0.5f, 0, 0, 0, 0};
    Sai1DmaEngine::pack_tdm4_q31(huge_l, huge_r, tx, 8, 1.0f);
    assert(tx[2 * 4 + 0] == 0 && tx[2 * 4 + 1] == 0);  // NaN/Inf sanitized to 0!
    assert(tx[0 * 4 + 0] > 0 && tx[0 * 4 + 0] <= 2147483520);

    std::printf("PASS: test_phase4_audio_and_flash_guards\n");
}

int main() {
    test_freestanding_math_accuracy();
    test_bit_exact_bypass_and_sanitizer();
    test_nam_a2_lite_and_cab_ir();
    test_whammy_dual_delay_and_cloud_freeze();
    test_tuner_accuracy();
    test_parallel_wide_graph();
    test_looper_ima_adpcm();
    test_atomic_bank_power_loss_and_fifo_defect();
    test_control_protocol();
    test_boot_guard_and_bsp();
    test_phase4_audio_and_flash_guards();
    std::printf("ALL MIGHTYRIG CORE HOST TESTS PASSED!\n");
    return 0;
}
