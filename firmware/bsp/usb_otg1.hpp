#pragma once
#include <stdint.h>

namespace mr::bsp {

// Minimal zero-dependency MIMXRT1176 ChipIdea USB_OTG1 (0x40430000) device driver
// Exposes Composite CDC-ACM (for MR01 Editor/Telemetry) + USB-MIDI.
// All dQH/dTD/EP buffers are statically placed in .dma_nc (0x20201000..0x2023FFFF).
class UsbOtg1Device {
public:
    void init() noexcept;
    void poll() noexcept;

    bool is_configured() const noexcept { return configured_; }
    uint8_t diag_stage() const noexcept { return diag_stage_; }  // 0=idle, 1=reset, 2=setup, 3=configured
    uint32_t cdc_rx_available() const noexcept;
    uint32_t cdc_read(uint8_t* dst, uint32_t max_len) noexcept;
    bool cdc_write(const uint8_t* src, uint32_t len) noexcept;

    void on_irq() noexcept;

private:
    void reset_controller() noexcept;
    void handle_setup_packet() noexcept;
    void prime_ep_in(uint8_t ep, const void* buf, uint16_t len) noexcept;
    void prime_ep_out(uint8_t ep, void* buf, uint16_t len) noexcept;

    volatile bool configured_ = false;
    volatile uint8_t diag_stage_ = 0;
    uint8_t pending_addr_ = 0;
    uint16_t cdc_rx_head_ = 0;
    uint16_t cdc_rx_tail_ = 0;
    uint8_t cdc_rx_ring_[1024]{};
};

UsbOtg1Device& usb_otg1() noexcept;

}  // namespace mr::bsp
