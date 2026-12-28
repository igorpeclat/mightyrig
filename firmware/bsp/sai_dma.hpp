#pragma once
#include "dsp/dsp_common.hpp"
#include <stdint.h>

namespace mr::bsp {

// Verified RT1176 eDMA0 TCD structure (32 bytes, 32-byte aligned in .dma_nc)
struct alignas(32) EdmaTcd {
    uint32_t saddr;
    int16_t  soff;
    uint16_t attr;
    uint32_t nbytes;
    int32_t  slast;
    uint32_t daddr;
    int16_t  doff;
    uint16_t citer;
    uint32_t dlast_sga;
    uint16_t csr;
    uint16_t biter;
};
static_assert(sizeof(EdmaTcd) == 32, "eDMA TCD must be 32 bytes");

struct AudioTimingStats {
    uint32_t last_block_cycles = 0;
    uint32_t peak_block_cycles = 0;
    uint32_t budget_cycles = 0;
    uint32_t irq_count = 0;
    uint32_t overrun_count = 0;
};

using AudioBlockCallback = void (*)(void* ctx,
                                    const float* guitar_in,
                                    const float* bt_l,
                                    const float* bt_r,
                                    float* out_l,
                                    float* out_r,
                                    uint32_t frames) noexcept;

// SAI1 (0x40404000) + eDMA0 (0x40070000) TDM4 Ping-Pong Audio Engine (8 frames @ 48 kHz = 166.7 us)
// RX TDM4 slots: 0=BT_L, 1=BT_R, 2=Mic, 3=Guitar
// TX TDM4 slots: 0=Out_L, 1=Out_R, 2=Out_L, 3=Out_R
class Sai1DmaEngine {
public:
    static constexpr uint32_t kSlots = 4u;
    static constexpr uint32_t kHalfFrames = 8u;
    static constexpr uint32_t kHalfWords = kSlots * kHalfFrames;  // 32 int32 = 128 B

    bool init(AudioBlockCallback cb, void* ctx, uint32_t arm_hz) noexcept;
    void start() noexcept;
    void stop_muted() noexcept;

    void set_muted(bool muted) noexcept { muted_ = muted; }
    bool is_muted() const noexcept { return muted_; }

    // Pure Q31 <-> float32 conversion & safety ceiling (also unit-tested on host!)
    static void unpack_tdm4_q31(const int32_t* rx_words,
                                float* bt_l, float* bt_r,
                                float* mic, float* guitar,
                                uint32_t frames) noexcept;
    static void pack_tdm4_q31(const float* out_l, const float* out_r,
                              int32_t* tx_words, uint32_t frames,
                              float gain_ramp) noexcept;

    void on_dma_irq() noexcept;
    AudioTimingStats stats() const noexcept { return stats_; }

private:
    AudioBlockCallback cb_ = nullptr;
    void* ctx_ = nullptr;
    volatile bool running_ = false;
    volatile bool muted_ = true;
    float unmute_ramp_ = 0.0f;  // 20 ms linear anti-pop ramp
    AudioTimingStats stats_{};
};

Sai1DmaEngine& sai1_dma() noexcept;

}  // namespace mr::bsp
