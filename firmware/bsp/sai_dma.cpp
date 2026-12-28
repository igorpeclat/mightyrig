#include "sai_dma.hpp"
#include "gpio_ui.hpp"
#include "rt1176_regs.hpp"
#include "common/mr_freestanding.hpp"

namespace mr::bsp {

namespace {

struct RegInit { uint32_t addr; uint32_t val; };

// Verified 12-register SAI1 TDM4 48 kHz stock configuration (MP3_OR_V3.0.5 / mighty-nam)
constexpr RegInit kSai1Config[12] = {
    {hw::kSai1Base + 0x0Cu, 0x00000010u},
    {hw::kSai1Base + 0x10u, 0x07000001u},
    {hw::kSai1Base + 0x14u, 0x00010000u},
    {hw::kSai1Base + 0x18u, 0x00031F1Bu},
    {hw::kSai1Base + 0x1Cu, 0x1F1F1F00u},
    {hw::kSai1Base + 0x60u, 0x00000000u},
    {hw::kSai1Base + 0x8Cu, 0x00000010u},
    {hw::kSai1Base + 0x90u, 0x47000001u},
    {hw::kSai1Base + 0x94u, 0x00010000u},
    {hw::kSai1Base + 0x98u, 0x00031F1Bu},
    {hw::kSai1Base + 0x9Cu, 0x1F1F1F00u},
    {hw::kSai1Base + 0xE0u, 0x00000000u},
};

#if defined(__arm__) || defined(__ARM_ARCH)
#define MR_SAI_DMA_NC __attribute__((section(".dma_nc"), aligned(32)))
#else
#define MR_SAI_DMA_NC alignas(32)
#endif

// 256B RX ping-pong + 256B TX ping-pong + 128B TCDs (strictly 32B-aligned in .dma_nc)
MR_SAI_DMA_NC static int32_t g_sai_rx_buf[2][Sai1DmaEngine::kHalfWords];
MR_SAI_DMA_NC static int32_t g_sai_tx_buf[2][Sai1DmaEngine::kHalfWords];
MR_SAI_DMA_NC static EdmaTcd g_sai_tcd[4];

static Sai1DmaEngine g_sai1;

#if defined(__arm__) || defined(__ARM_ARCH)
// Exact V3.0.5 AUDIO_PLL Analog Interface (r0=2, 0x11246..0x112ae):
// CTRL = 0x40C84820 + 0x60 = 0x40C84880, WDATA = +0x70 = 0x40C84890, RDATA = 0x40C848A0
static void ai_write_audio_pll(uint8_t reg_addr, uint32_t val) noexcept {
    constexpr uint32_t kAiCtrl  = 0x40C84880u;
    constexpr uint32_t kAiWdata = 0x40C84890u;
    const uint32_t prev_done = hw::mmio32(kAiCtrl) & 0x200u;
    hw::mmio32(kAiCtrl) &= ~0x10000u;  // RW = 0 (write)
    hw::mmio32(kAiCtrl) = (hw::mmio32(kAiCtrl) & ~0xFFu) | reg_addr;
    hw::mmio32(kAiWdata) = val;
    hw::mmio32(kAiCtrl) ^= 0x100u;     // Toggle trigger bit 8
    for (uint32_t t = 0; t < 50000u && ((hw::mmio32(kAiCtrl) & 0x200u) == prev_done); ++t) {
        __asm__ volatile("nop");
    }
    hw::mmio32(kAiCtrl) &= ~0x10000u;
}

static uint32_t ai_read_audio_pll(uint8_t reg_addr) noexcept {
    constexpr uint32_t kAiCtrl  = 0x40C84880u;
    constexpr uint32_t kAiRdata = 0x40C848A0u;
    const uint32_t prev_done = hw::mmio32(kAiCtrl) & 0x200u;
    hw::mmio32(kAiCtrl) |= 0x10000u;   // RW = 1 (read)
    hw::mmio32(kAiCtrl) = (hw::mmio32(kAiCtrl) & ~0xFFu) | reg_addr;
    hw::mmio32(kAiCtrl) ^= 0x100u;
    for (uint32_t t = 0; t < 50000u && ((hw::mmio32(kAiCtrl) & 0x200u) == prev_done); ++t) {
        __asm__ volatile("nop");
    }
    return hw::mmio32(kAiRdata);
}

// Initializes PLL_AUDIO to 393.216 MHz (24 MHz * (32 + 768000/1000000) / 2) ->
// CCM_CLOCK_ROOT[64] (/16) = 24.576 MHz MCLK -> SAI1 DIV=1 (/4) = 6.144 MHz BCLK = 48.000 kHz TDM4 (4x32b)!
static void init_audio_pll_and_sai1_clocks() noexcept {
    constexpr uint32_t kPllAudioCtrl = 0x40C84300u;
    // 1. Exact V3.0.5 CLOCK_InitAudioPll sequence (0xaa10..0xaac4)
    ai_write_audio_pll(0x04u, 0x00010000u);       // CTRL0_SET: BYPASS=1
    if ((hw::mmio32(kPllAudioCtrl) & 0x20002000u) == 0x20002000u) {
        hw::mmio32(kPllAudioCtrl) &= ~0x2000u;
        hw::mmio32(kPllAudioCtrl) |=  0x4000u;
        ai_write_audio_pll(0x08u, 0x00008000u);   // ENABLE=0
        ai_write_audio_pll(0x08u, 0x00004000u);   // POWERUP=0
        ai_write_audio_pll(0x08u, 0x00400000u);   // PLL_REG_EN=0
    }
    hw::mmio32(kPllAudioCtrl) |= 0x2000u;         // AUDIO_PLL_ENABLE
    ai_write_audio_pll(0x08u, 0x00004000u);       // CTRL0_CLR: POWERUP=0
    ai_write_audio_pll(0x30u, 1000000u);          // DENOMINATOR = 1,000,000
    ai_write_audio_pll(0x20u, 768000u);           // NUMERATOR   = 768,000
    uint32_t ctrl0 = ai_read_audio_pll(0x00u);
    ctrl0 = (ctrl0 & ~(0x7Fu | 0x0E000000u)) | 32u | (1u << 25);  // DIV_SELECT=32, POST_DIV_SEL=1 (/2)
    ai_write_audio_pll(0x00u, ctrl0);
    ai_write_audio_pll(0x04u, 0x00400000u);       // CTRL0_SET: PLL_REG_EN=1
    for (uint32_t i = 0; i < 30000u; ++i) { __asm__ volatile("nop"); }  // >= 100 us
    ai_write_audio_pll(0x04u, 0x00006000u);       // CTRL0_SET: HOLD_RING_OFF | POWERUP
    for (uint32_t i = 0; i < 70000u; ++i) { __asm__ volatile("nop"); }  // >= 225 us
    ai_write_audio_pll(0x08u, 0x00002000u);       // CTRL0_CLR: HOLD_RING_OFF=0
    for (uint32_t t = 0; t < 400000u && ((hw::mmio32(kPllAudioCtrl) & (1u << 29)) == 0u); ++t) {
        __asm__ volatile("nop");
    }
    ai_write_audio_pll(0x04u, 0x00008000u);       // CTRL0_SET: ENABLE=1
    hw::mmio32(kPllAudioCtrl) &= ~0x4000u;        // Clear clock gate
    ai_write_audio_pll(0x08u, 0x00010000u);       // CTRL0_CLR: BYPASS=0

    // 2. Configure CCM_CLOCK_ROOT[64] (SAI1 @ 0x40CC2000): MUX=4 (AUDIO_PLL), DIV=15 (/16 -> 24.576 MHz)
    uint32_t root = hw::mmio32(0x40CC2000u);
    root = (root & ~0x7FFu) | 0x40Fu;
    hw::mmio32(0x40CC2000u) = root;
    __asm__ volatile("dsb\nisb" ::: "memory");

    // 3. Drive SAI1 MCLK output (IOMUXC_GPR0 |= 0x100) + enable SAI1/eDMA0/DMAMUX0 clock gates
    hw::mmio32(0x400E4000u) |= (1u << 8);         // IOMUXC_GPR0: SAI1_MCLK_DIR
    hw::mmio32(0x40CC6F60u) = 1u;                 // CCM_LPCG_SAI1
    hw::mmio32(0x40CC62A0u) = 1u;                 // CCM_LPCG_EDMA0
    hw::mmio32(0x40CC62C0u) = 1u;                 // CCM_LPCG_DMAMUX0
    __asm__ volatile("dsb\nisb" ::: "memory");

    // 4. Configure SAI1 pin muxes + DAISY clears (GPIO_AD_17, 20, 21, 22, 23 -> ALT0+SION = 0x10, PAD = 0x02)
    constexpr uint32_t kSaiMux[5]   = {0x400E8150u, 0x400E815Cu, 0x400E8160u, 0x400E8164u, 0x400E8168u};
    constexpr uint32_t kSaiPad[5]   = {0x400E8394u, 0x400E83A0u, 0x400E83A4u, 0x400E83A8u, 0x400E83ACu};
    constexpr uint32_t kSaiDaisy[4] = {0x400E866Cu, 0x400E8674u, 0x400E867Cu, 0x400E8680u};
    for (int i = 0; i < 5; ++i) {
        hw::mmio32(kSaiMux[i]) = 0x10u;
        hw::mmio32(kSaiPad[i]) = 0x02u;
    }
    for (int i = 0; i < 4; ++i) {
        hw::mmio32(kSaiDaisy[i]) = 0u;
    }
    __asm__ volatile("dsb\nisb" ::: "memory");
}
#endif

}  // namespace

Sai1DmaEngine& sai1_dma() noexcept {
    return g_sai1;
}

void Sai1DmaEngine::unpack_tdm4_q31(const int32_t* rx_words,
                                    float* bt_l, float* bt_r,
                                    float* mic, float* guitar,
                                    uint32_t frames) noexcept {
    constexpr float kScale = 4.656612873077392578125e-10f;  // 2^-31
    for (uint32_t f = 0; f < frames; ++f) {
        const uint32_t base = f * kSlots;
        bt_l[f]   = static_cast<float>(rx_words[base + 0u]) * kScale;
        bt_r[f]   = static_cast<float>(rx_words[base + 1u]) * kScale;
        mic[f]    = static_cast<float>(rx_words[base + 2u]) * kScale;
        guitar[f] = static_cast<float>(rx_words[base + 3u]) * kScale;
    }
}

void Sai1DmaEngine::pack_tdm4_q31(const float* out_l, const float* out_r,
                                  int32_t* tx_words, uint32_t frames,
                                  float gain_ramp) noexcept {
    constexpr float kMaxQ31 = 2147483520.0f;  // Safe int32 ceiling avoiding UB overflow
    for (uint32_t f = 0; f < frames; ++f) {
        const float yl = mr::dsp::soft_limit(out_l[f] * gain_ramp, 0.98f);
        const float yr = mr::dsp::soft_limit(out_r[f] * gain_ramp, 0.98f);
        const int32_t ql = static_cast<int32_t>(yl * kMaxQ31);
        const int32_t qr = static_cast<int32_t>(yr * kMaxQ31);
        const uint32_t base = f * kSlots;
        tx_words[base + 0u] = ql;
        tx_words[base + 1u] = qr;
        tx_words[base + 2u] = ql;
        tx_words[base + 3u] = qr;
    }
}

bool Sai1DmaEngine::init(AudioBlockCallback cb, void* ctx, uint32_t arm_hz) noexcept {
    if (!cb) return false;
    cb_ = cb;
    ctx_ = ctx;
    running_ = false;
    muted_ = true;
    unmute_ramp_ = 0.0f;
    stats_ = {};
    // 8 frames @ 48 kHz = 1/6000 s per block
    stats_.budget_cycles = (arm_hz > 0u) ? (arm_hz / 6000u) : (996000000u / 6000u);

    mr::mem::set(g_sai_rx_buf, 0, sizeof(g_sai_rx_buf));
    mr::mem::set(g_sai_tx_buf, 0, sizeof(g_sai_tx_buf));
    mr::mem::set(g_sai_tcd, 0, sizeof(g_sai_tcd));

#if defined(__arm__) || defined(__ARM_ARCH)
    init_audio_pll_and_sai1_clocks();

    const uint32_t rx_addr = reinterpret_cast<uint32_t>(g_sai_rx_buf);
    const uint32_t tx_addr = reinterpret_cast<uint32_t>(g_sai_tx_buf);
    const uint32_t tcd_addr = reinterpret_cast<uint32_t>(g_sai_tcd);

    // Verify 32-byte alignment strictly
    if ((rx_addr | tx_addr | tcd_addr) & 31u) return false;

    // Configure DMAMUX0 (0x40074000) & eDMA0 CR (0x40070000) — verified V3.0.5 0x94d0..0x9502
    hw::mmio32(0x40074000u) = 0x80000136u;          // ch0  <- SAI1 RX (src 54)
    hw::mmio32(0x40074040u) = 0xC0000137u;          // ch16 <- SAI1 TX (src 55)
    hw::mmio32(hw::kEdma0Base + 0x00u) = 0x000004C0u;  // EDMA0->CR (EMLM=1)

    // Build circular 2-buffer scatter/gather TCD rings (RX: TCD[0..1], TX: TCD[2..3])
    for (uint32_t i = 0; i < 2u; ++i) {
        g_sai_tcd[i] = {
            hw::kSai1Base + 0xA0u, 0, 0x0202u, 64u, 0,
            rx_addr + 128u * i, 4, 2u, tcd_addr + 32u * (1u - i),
            0x0012u, 2u  // ESG=1, INTMAJOR=1
        };
        g_sai_tcd[2u + i] = {
            tx_addr + 128u * i, 4, 0x0202u, 64u, 0,
            hw::kSai1Base + 0x20u, 0, 2u, tcd_addr + 64u + 32u * (1u - i),
            0x0010u, 2u  // ESG=1
        };
    }

    // Configure SAI1 registers (keeping TCSR/RCSR disabled until start())
    hw::mmio32(hw::kSai1Base + 0x08u) = 0u;
    hw::mmio32(hw::kSai1Base + 0x88u) = 0u;
    for (const auto& r : kSai1Config) {
        hw::mmio32(r.addr) = r.val;
    }

    // Load initial TCDs into eDMA0 ch0 (RX) and ch16 (TX)
    auto* tcd0  = reinterpret_cast<EdmaTcd*>(hw::kEdma0Base + 0x1000u + 0u * 32u);
    auto* tcd16 = reinterpret_cast<EdmaTcd*>(hw::kEdma0Base + 0x1000u + 16u * 32u);
    *tcd0  = g_sai_tcd[0];
    *tcd16 = g_sai_tcd[2];
    __asm__ volatile("dsb" ::: "memory");
#endif
    return true;
}

void Sai1DmaEngine::start() noexcept {
    running_ = true;
#if defined(__arm__) || defined(__ARM_ARCH)
    // Enable eDMA0 RX ch0 & TX ch16 requests (8-bit SERQ @ +0x1B)
    *reinterpret_cast<volatile uint8_t*>(hw::kEdma0Base + 0x1Bu) = 0u;
    *reinterpret_cast<volatile uint8_t*>(hw::kEdma0Base + 0x1Bu) = 16u;
    hw::nvic_enable_irq(0u);  // DMA0_DMA16_IRQn

    // Enable SAI1 TX & RX DMA requests + engines (exact stock 0x80010001: TE/RE | FWF | FRDE)
    hw::mmio32(hw::kSai1Base + 0x08u) = 0x80010001u;
    hw::mmio32(hw::kSai1Base + 0x88u) = 0x80010001u;
#endif
}

void Sai1DmaEngine::stop_muted() noexcept {
    muted_ = true;
    running_ = false;
    unmute_ramp_ = 0.0f;
#if defined(__arm__) || defined(__ARM_ARCH)
    hw::mmio32(hw::kSai1Base + 0x08u) = 0u;
    hw::mmio32(hw::kSai1Base + 0x88u) = 0u;
    *reinterpret_cast<volatile uint8_t*>(hw::kEdma0Base + 0x1Au) = 0u;   // CERQ ch0
    *reinterpret_cast<volatile uint8_t*>(hw::kEdma0Base + 0x1Au) = 16u;  // CERQ ch16
#endif
}

void Sai1DmaEngine::on_dma_irq() noexcept {
    const uint32_t t0 = dwt_cycles();
    uint32_t half = 0u;

#if defined(__arm__) || defined(__ARM_ARCH)
    // Clear ch0 interrupt flag (CINT @ +0x1F)
    *reinterpret_cast<volatile uint8_t*>(hw::kEdma0Base + 0x1Fu) = 0u;
    const auto* tcd0 = reinterpret_cast<const EdmaTcd*>(hw::kEdma0Base + 0x1000u);
    const uint32_t tcd_base = reinterpret_cast<uint32_t>(g_sai_tcd);
    half = (tcd0->dlast_sga == tcd_base) ? 0u : 1u;
#endif

    float bt_l[kHalfFrames], bt_r[kHalfFrames], mic[kHalfFrames], guitar[kHalfFrames];
    float out_l[kHalfFrames]{}, out_r[kHalfFrames]{};

    unpack_tdm4_q31(g_sai_rx_buf[half], bt_l, bt_r, mic, guitar, kHalfFrames);

    if (running_ && cb_) {
        cb_(ctx_, guitar, bt_l, bt_r, out_l, out_r, kHalfFrames);
    }

    // 20 ms linear anti-pop ramp (~120 blocks of 8 frames @ 48 kHz)
    constexpr float kRampStep = 1.0f / 120.0f;
    if (muted_) {
        unmute_ramp_ = (unmute_ramp_ > kRampStep) ? (unmute_ramp_ - kRampStep) : 0.0f;
    } else {
        unmute_ramp_ = (unmute_ramp_ + kRampStep < 1.0f) ? (unmute_ramp_ + kRampStep) : 1.0f;
    }

    pack_tdm4_q31(out_l, out_r, g_sai_tx_buf[half], kHalfFrames, unmute_ramp_);

    const uint32_t dt = dwt_cycles() - t0;
    stats_.last_block_cycles = dt;
    if (dt > stats_.peak_block_cycles) stats_.peak_block_cycles = dt;
    stats_.irq_count += 1u;
    if (stats_.budget_cycles > 0u && dt > stats_.budget_cycles) {
        stats_.overrun_count += 1u;
    }
}

}  // namespace mr::bsp

extern "C" void mr_dma0_irq_handler() {
    mr::bsp::sai1_dma().on_dma_irq();
}
