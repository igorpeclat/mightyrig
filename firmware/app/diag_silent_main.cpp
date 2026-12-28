/* MightyRig Phase 3 — Standalone Minimum #1 ("Silent Bring-Up")
 * Safety guarantees:
 *  - AK4619 codec strictly locked in RESET + MUTE at line 1 (guaranteed silent!).
 *  - 3-Boot Guard + Crash Journal in OCRAM .noinit (0x20200000).
 *  - Holding PRESET button at boot forces Safe Mode (blinking Orange LED + USB CDC).
 *  - Exposes MR01 CDC telemetry (ARM clock, battery mV/%, boot_attempts, Crash Journal).
 *  - Zero Flash writes, zero heap, <= 64 KiB ITCM.
 */
#include "boot/boot_guard.hpp"
#include "boot/mpu_cache.hpp"
#include "bsp/battery_adc.hpp"
#include "bsp/gpio_ui.hpp"
#include "bsp/usb_otg1.hpp"
#include "protocol/control_proto.hpp"
#include "common/mr_freestanding.hpp"

extern "C" void mr_rtwdog3_refresh() noexcept;

namespace {

struct SilentTelemetryPayload {
    uint32_t fw_magic;           // "MR03" (Phase 3 Silent Bring-Up)
    uint32_t arm_hz;
    uint32_t uptime_ms;
    uint16_t battery_mv;
    uint8_t  battery_pct;
    uint8_t  safe_mode_reason;
    uint32_t boot_attempts;
    uint32_t total_boots;
    uint32_t fault_count;
    uint32_t last_fault_ipsr;
    uint32_t last_fault_pc;
    uint32_t last_fault_cfsr;
};

static uint8_t g_rx_accum[256];
static uint32_t g_rx_len = 0;
static uint8_t g_tx_frame[256];

static void handle_mr01_frame(const mr::proto::FrameHeader& hdr,
                              mr::boot::BootGuard& guard,
                              const mr::bsp::ClockAudit& clk,
                              const mr::bsp::BatteryMonitor& batt) noexcept {
    using namespace mr::proto;
    const auto op = static_cast<Opcode>(hdr.opcode);

    if (op == Opcode::Ping) {
        const uint8_t pong[4] = {'P', 'O', 'N', 'G'};
        const uint32_t n = encode_frame(Opcode::Ping, 0, hdr.seq, pong, 4, g_tx_frame, sizeof(g_tx_frame));
        if (n > 0) mr::bsp::usb_otg1().cdc_write(g_tx_frame, n);
        return;
    }

    if (op == Opcode::GetTelemetry) {
        SilentTelemetryPayload tp{};
        const auto& j = guard.journal();
        const auto b = batt.status();
        tp.fw_magic = 0x3330524Du;  // "MR03"
        tp.arm_hz = clk.arm_hz;
        tp.uptime_ms = mr::bsp::millis();
        tp.battery_mv = b.millivolts;
        tp.battery_pct = b.percent;
        tp.safe_mode_reason = static_cast<uint8_t>(j.safe_mode_reason);
        tp.boot_attempts = j.boot_attempts;
        tp.total_boots = j.total_boots;
        tp.fault_count = j.fault_count;
        tp.last_fault_ipsr = j.last_fault_ipsr;
        tp.last_fault_pc = j.last_fault_pc;
        tp.last_fault_cfsr = j.last_fault_cfsr;

        const uint32_t n = encode_frame(Opcode::GetTelemetry, 0, hdr.seq,
                                        reinterpret_cast<const uint8_t*>(&tp), sizeof(tp),
                                        g_tx_frame, sizeof(g_tx_frame));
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
    // 0. FIRST ACTION: latch POWER_HOLD (GPIO8_IO29 + GPIO8_IO02) so board stays powered after releasing POWER button!
    mr::bsp::board_latch_power_hold();

    // 1. Lock AK4619 hardware RESET + analog MUTE (100% silent bring-up)
    mr::bsp::audio_codec_hold_silent();
    mr::bsp::set_status_led(mr::bsp::LedColor::Green);

    // 2. Configure MPU (non-cacheable OCRAM DMA/USB, ROM RAM protected, Flash RO) + I-Cache
    mr::boot::configure_mpu_and_caches();

    // 3. Evaluate 3-Boot Guard & PRESET Safe Mode override
    mr::boot::BootGuard guard(mr::boot::global_crash_journal());
    const bool preset_held = mr::bsp::is_preset_button_pressed();
    const bool safe_mode = guard.on_boot(preset_held);

    // 4. Audit ARM PLL clock (read-only) & start 1 ms GPT1 + DWT
    const mr::bsp::ClockAudit clk = mr::bsp::audit_arm_clock_hz();
    mr::bsp::init_timers_and_dwt();

    // 5. Start Battery Monitor + USB_OTG1 (CDC-ACM)
    mr::bsp::BatteryMonitor battery;
    battery.reset();
    mr::bsp::usb_otg1().init();

    // Enable interrupts globally now that vectors, MPU, GPT1 and USB are ready
#if defined(__arm__) || defined(__ARM_ARCH)
    __asm__ volatile("cpsie i" ::: "memory");
#endif

    mr::bsp::ButtonDebouncer preset_btn{};
    uint32_t last_ms = mr::bsp::millis();

    for (;;) {
        mr_rtwdog3_refresh();
        mr::bsp::usb_otg1().poll();

        // Drain incoming CDC bytes and decode MR01 protocol frames
        uint8_t chunk[32];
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
                    handle_mr01_frame(hdr, guard, clk, battery);
                    g_rx_len = 0;
                } else if (g_rx_accum[0] != 'M') {
                    // Resync byte stream if misaligned
                    g_rx_len = 0;
                }
            }
        }

        const uint32_t now = mr::bsp::millis();
        if (now != last_ms) {
            last_ms = now;
            preset_btn.update(mr::bsp::is_preset_button_pressed());

            // Mark healthy after 10 seconds of continuous operation
            if (!safe_mode && now >= mr::boot::kHealthyUptimeMs) {
                guard.mark_healthy(now);
            }

            // Status LED: Safe Mode=Orange fast | USB stage: 3=Blue solid, 2=Red solid (SETUP), 1=Orange slow (RESET), 0=Green blink
            if (safe_mode) {
                const bool blink = ((now / 200u) & 1u) != 0u;
                mr::bsp::set_status_led(blink ? mr::bsp::LedColor::Orange : mr::bsp::LedColor::Off);
            } else {
                const uint8_t st = mr::bsp::usb_otg1().diag_stage();
                if (st >= 3u) {
                    mr::bsp::set_status_led(mr::bsp::LedColor::Blue);
                } else if (st == 2u) {
                    mr::bsp::set_status_led(mr::bsp::LedColor::Red);
                } else if (st == 1u) {
                    const bool blink = ((now / 400u) & 1u) != 0u;
                    mr::bsp::set_status_led(blink ? mr::bsp::LedColor::Orange : mr::bsp::LedColor::Off);
                } else {
                    const bool blink = ((now / 500u) & 1u) != 0u;
                    mr::bsp::set_status_led(blink ? mr::bsp::LedColor::Green : mr::bsp::LedColor::Off);
                }
            }
        }
    }
}
