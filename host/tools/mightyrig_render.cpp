// Offline WAV showcase & oracle renderer using the exact MightyRig firmware DSP C++ code.
#include "dsp/graph.hpp"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace mr::dsp;

static float g_dly_l[FxDualDelay::kMaxDelaySamples];
static float g_dly_r[FxDualDelay::kMaxDelaySamples];

static void write_wav_stereo_16(const std::string& path,
                                const std::vector<float>& l,
                                const std::vector<float>& r) {
    const uint32_t n = static_cast<uint32_t>(l.size());
    const uint32_t data_bytes = n * 4u;
    const uint32_t riff_size = 36u + data_bytes;
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(riff_size);
    std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2);
    u32(kSampleRate); u32(kSampleRate * 4u); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(data_bytes);
    for (uint32_t i = 0; i < n; ++i) {
        int16_t sl = static_cast<int16_t>(clampf(l[i], -1.0f, 1.0f) * 32767.0f);
        int16_t sr = static_cast<int16_t>(clampf(r[i], -1.0f, 1.0f) * 32767.0f);
        std::fwrite(&sl, 2, 1, f);
        std::fwrite(&sr, 2, 1, f);
    }
    std::fclose(f);
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "Usage: %s <whammy|dual_delay|cloud_freeze> <out.wav>\n", argv[0]);
        return 1;
    }
    const std::string mode = argv[1];
    const std::string out_path = argv[2];

    AudioGraph g;
    g.bind_delay_memory(g_dly_l, g_dly_r);
    GraphConfig cfg{};
    cfg.input_hpf_hz = 40.0f;
    cfg.stereo_enabled = true;

    uint32_t total_samples = kSampleRate * 2u;  // 2 seconds
    std::vector<float> in(total_samples, 0.0f);

    if (mode == "whammy") {
        // Pure 440 Hz tone -> Whammy +12 semitones must peak near 880 Hz!
        for (uint32_t i = 0; i < total_samples; ++i) {
            in[i] = 0.45f * std::sin(kTwoPi * 440.0f * float(i) / float(kSampleRate));
        }
        cfg.stage_count = 1;
        cfg.stages[0] = {BlockType::Whammy, true, 0, 0, 0, {12.0f, 1.0f, 5.0f, 5.0f, 1.0f, 0.0f, 28.0f}};
    } else if (mode == "dual_delay") {
        // Short click at t=0.05s -> Dual Delay L=250 ms, R=375 ms!
        const uint32_t t0 = kSampleRate / 20u;
        for (uint32_t i = 0; i < 64; ++i) {
            in[t0 + i] = 0.7f * std::sin(kTwoPi * 1000.0f * float(i) / float(kSampleRate));
        }
        cfg.stage_count = 1;
        cfg.stages[0] = {BlockType::DualDelay, true, 0, 0, 0x00, {250.0f, 375.0f, 0.45f, 0.5f, 12000.0f, 120.0f, 0, 0}};
    } else if (mode == "cloud_freeze") {
        // Chord burst in first 0.5s, then silence while Cloud Freeze holds!
        for (uint32_t i = 0; i < kSampleRate / 2u; ++i) {
            float env = std::exp(-3.0f * float(i) / float(kSampleRate));
            in[i] = 0.25f * env * (std::sin(kTwoPi * 220.0f * float(i) / float(kSampleRate)) +
                                   std::sin(kTwoPi * 329.63f * float(i) / float(kSampleRate)) +
                                   std::sin(kTwoPi * 440.0f * float(i) / float(kSampleRate)));
        }
        cfg.stage_count = 1;
        cfg.stages[0] = {BlockType::Reverb, true, 0, FxReverb::Cloud, 0x01, {0.85f, 0.92f, 4500.0f, 0.65f, 0.5f, 0.0f, 0.0f}};
    } else {
        std::fprintf(stderr, "Unknown mode: %s\n", mode.c_str());
        return 1;
    }

    g.configure(cfg, false);
    std::vector<float> out_l(total_samples, 0.0f), out_r(total_samples, 0.0f);
    for (uint32_t pos = 0; pos < total_samples; pos += 32u) {
        if (mode == "cloud_freeze" && pos == kSampleRate / 2u) {
            cfg.stages[0].flags |= 0x02;  // Engage Freeze at t=0.5s!
            g.configure(cfg, true);
        }
        g.process(in.data() + pos, nullptr, nullptr, out_l.data() + pos, out_r.data() + pos, 32u);
    }
    write_wav_stereo_16(out_path, out_l, out_r);
    return 0;
}
