#include "usb_otg1.hpp"
#include "rt1176_regs.hpp"
#include "common/mr_freestanding.hpp"

namespace mr::bsp {

namespace {

// ChipIdea / EHCI USB_OTG1 register offsets (RT1170 RM Ch.66)
constexpr uint32_t kUsbCmd          = 0x140u;
constexpr uint32_t kUsbSts          = 0x144u;
constexpr uint32_t kUsbIntr         = 0x148u;
constexpr uint32_t kDeviceAddr      = 0x154u;
constexpr uint32_t kEndpointList    = 0x158u;
constexpr uint32_t kUsbMode         = 0x1A8u;
constexpr uint32_t kEndptSetupStat  = 0x1ACu;
constexpr uint32_t kEndptPrime      = 0x1B0u;
constexpr uint32_t kEndptFlush      = 0x1B4u;
constexpr uint32_t kEndptComplete   = 0x1BCu;
constexpr uint32_t kEndptCtrl0      = 0x1C0u;

struct alignas(64) Dqh {
    volatile uint32_t cap;
    volatile uint32_t curr_dtd;
    volatile uint32_t next_dtd;
    volatile uint32_t token;
    volatile uint32_t buf[5];
    volatile uint32_t reserved;
    volatile uint32_t setup[2];
    volatile uint32_t pad[4];
};
static_assert(sizeof(Dqh) == 64, "ChipIdea dQH must be 64 bytes");

struct alignas(32) Dtd {
    volatile uint32_t next;
    volatile uint32_t token;
    volatile uint32_t buf[5];
    volatile uint32_t pad;
};
static_assert(sizeof(Dtd) == 32, "ChipIdea dTD must be 32 bytes");

#if defined(__arm__) || defined(__ARM_ARCH)
#define MR_DMA_QH  __attribute__((section(".dma_nc.qh"), aligned(2048)))
#define MR_DMA_NC  __attribute__((section(".dma_nc"), aligned(32)))
#else
#define MR_DMA_QH  alignas(64)
#define MR_DMA_NC  alignas(32)
#endif

// 4 endpoints x 2 directions (EP0 control, EP1 CDC notify, EP2 CDC bulk, EP3 MIDI bulk)
MR_DMA_QH static Dqh g_dqh[8];
MR_DMA_NC static Dtd g_dtd[8];
MR_DMA_NC static uint8_t g_ep0_buf[128];
MR_DMA_NC static uint8_t g_cdc_out_buf[64];
MR_DMA_NC static uint8_t g_cdc_in_buf[512];

constexpr uint8_t kDeviceDesc[18] = {
    18, 0x01, 0x00, 0x02,  // USB 2.0
    0x02, 0x00, 0x00,      // Standard CDC-ACM Communications Device (instant Linux cdc_acm bind!)
    64,                    // EP0 MaxPacketSize
    0x09, 0x12,            // VID 0x1209 (open-source pid.codes dev)
    0x52, 0x4D,            // PID 0x4D52 ("MR" MightyRig)
    0x01, 0x00,            // bcdDevice 0.01
    1, 2, 3,               // String indices
    1                      // 1 configuration
};

// Minimal CDC-ACM Configuration Descriptor (67 bytes) for Phase 3 Silent Bring-Up
constexpr uint8_t kConfigDesc[67] = {
    // Configuration Descriptor (9)
    9, 0x02, 67, 0, 2, 1, 0, 0x80, 100,
    // Interface 0: CDC Communication (9)
    9, 0x04, 0, 0, 1, 0x02, 0x02, 0x01, 0,
    // CDC Header Functional (5)
    5, 0x24, 0x00, 0x10, 0x01,
    // CDC ACM Functional (4)
    4, 0x24, 0x02, 0x02,
    // CDC Union Functional (5)
    5, 0x24, 0x06, 0, 1,
    // CDC Call Mgmt Functional (5)
    5, 0x24, 0x01, 0x00, 1,
    // EP1 IN Interrupt (7)
    7, 0x05, 0x81, 0x03, 8, 0, 16,
    // Interface 1: CDC Data (9)
    9, 0x04, 1, 0, 2, 0x0A, 0x00, 0x00, 0,
    // EP2 OUT Bulk (7)
    7, 0x05, 0x02, 0x02, 64, 0, 0,
    // EP2 IN Bulk (7)
    7, 0x05, 0x82, 0x02, 64, 0, 0,
};

constexpr uint8_t kStrLang[4] = {4, 0x03, 0x09, 0x04};
constexpr uint8_t kStrMfr[20] = {
    20, 0x03, 'M',0,'i',0,'g',0,'h',0,'t',0,'y',0,'R',0,'i',0,'g',0
};
constexpr uint8_t kStrProd[28] = {
    28, 0x03, 'M',0,'i',0,'g',0,'h',0,'t',0,'y',0,'R',0,'i',0,'g',0,' ',0,'M',0,'P',0,'3',0
};
constexpr uint8_t kStrSer[18] = {
    18, 0x03, 'M',0,'R',0,'0',0,'0',0,'0',0,'0',0,'0',0,'1',0
};

static UsbOtg1Device g_usb;

inline volatile uint32_t& usbreg(uint32_t off) noexcept {
    return hw::mmio32(hw::kUsbOtg1Base + off);
}

}  // namespace

UsbOtg1Device& usb_otg1() noexcept {
    return g_usb;
}

void UsbOtg1Device::reset_controller() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    // 1. Enable 24 MHz reference (V3.0.5 0xb010) & CCM_LPCG_USB (0x40CC6E60, V3.0.5 0xb12c)
    hw::mmio32(0x40C84050u) &= ~1u;
    hw::mmio32(0x40C84060u) |= 1u;
    hw::mmio32(0x40CC6E60u) = 1u;
    __asm__ volatile("dsb\nisb" ::: "memory");

    // 2. Enable USB1 480 MHz PLL (exact V3.0.5 CLOCK_EnableUsbhs0PhyPllClock 0xb030..0xb0e8!)
    constexpr uint32_t kPllSic = hw::kUsbPhy1Base + 0xA0u;
    hw::mmio32(hw::kUsbPhy1Base + 0x38u) = (1u << 31);  // CTRL_CLR: SFTRST = 0
    hw::mmio32(kPllSic + 0x04u) = 0x00201000u;          // PLL_SIC_SET: PLL_REG_ENABLE (bit21) | PLL_POWER (bit12)
    uint32_t sic = hw::mmio32(kPllSic);
    hw::mmio32(kPllSic) = (sic & ~0x01C00000u) | 0x00C00000u;  // DIV_SEL = 3 (480 MHz)
    hw::mmio32(kPllSic + 0x08u) = (1u << 16);           // PLL_SIC_CLR: BYPASS = 0
    hw::mmio32(kPllSic + 0x04u) = (1u << 6);            // PLL_SIC_SET: EN_USB_CLKS = 1
    hw::mmio32(hw::kUsbPhy1Base + 0x38u) = (1u << 30);  // CTRL_CLR: CLKGATE = 0
    hw::mmio32(hw::kUsbPhy1Base + 0x00u) = 0u;          // PWD = 0
    for (uint32_t t = 0; t < 500000u && ((hw::mmio32(kPllSic) & 0x80000000u) == 0u); ++t) {
        __asm__ volatile("nop");
    }

    // 3. Configure USBPHY1 UTMI levels (matches V3.0.5 0x13938..0x13956)
    hw::mmio32(hw::kUsbPhy1Base + 0x130u) = 0x1Fu;                   // USBPHY1_ANACTRL
    hw::mmio32(hw::kUsbPhy1Base + 0x34u) = (1u << 14) | (1u << 15);  // CTRL_SET: ENUTMILEVEL2 | ENUTMILEVEL3
    hw::mmio32(hw::kUsbPhy1Base + 0x00u) = 0u;                       // PWD = 0

    // Stop and reset USB_OTG1 controller (bounded wait so we never hang)
    usbreg(kUsbCmd) &= ~1u;
    usbreg(kUsbCmd) |= (1u << 1);  // RST
    for (uint32_t t = 0; t < 500000u && (usbreg(kUsbCmd) & (1u << 1)); ++t) {
        __asm__ volatile("nop");
    }

    // Clear ITC (Interrupt Threshold Control = 0 -> immediate interrupts, V3.0.5 0x12bfc)
    usbreg(kUsbCmd) &= ~0x00FF0000u;

    // Set Device mode (CM = 0b10) + Setup Lockout Off (SLOM = 1) + Force Full-Speed (64B bulk EP2)
    usbreg(kUsbMode) = 0x0000000Au;
    usbreg(0x184u) |= (1u << 24);  // PORTSC1.PFSC = 1 (12 Mbps Full-Speed: 64-byte Bulk EP2 compliant!)

    mr::mem::set(g_dqh, 0, sizeof(g_dqh));
    mr::mem::set(g_dtd, 0, sizeof(g_dtd));

    // EP0 OUT (idx 0) & EP0 IN (idx 1): max packet 64, IOS=1 on OUT
    g_dqh[0].cap = (1u << 29) | (64u << 16) | (1u << 15);
    g_dqh[0].next_dtd = 1u;
    g_dqh[1].cap = (1u << 29) | (64u << 16);
    g_dqh[1].next_dtd = 1u;

    // EP2 OUT (idx 4) & EP2 IN (idx 5): bulk 64B
    g_dqh[4].cap = (1u << 29) | (64u << 16);
    g_dqh[4].next_dtd = 1u;
    g_dqh[5].cap = (1u << 29) | (64u << 16);
    g_dqh[5].next_dtd = 1u;

    usbreg(kEndpointList) = reinterpret_cast<uint32_t>(g_dqh);
    usbreg(kUsbSts) = 0xFFFFFFFFu;
    usbreg(kUsbIntr) = (1u << 0) | (1u << 6);  // UE | URE
    usbreg(kUsbCmd) |= 1u;  // RS=1 (attach pull-up)
    hw::nvic_enable_irq(135u);  // Verified MIMXRT1176 USB_OTG1_IRQn = 135!
#endif
}

void UsbOtg1Device::init() noexcept {
    configured_ = false;
    pending_addr_ = 0;
    cdc_rx_head_ = 0;
    cdc_rx_tail_ = 0;
    reset_controller();
}

void UsbOtg1Device::prime_ep_in(uint8_t ep, const void* buf, uint16_t len) noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    const uint32_t idx = static_cast<uint32_t>(ep) * 2u + 1u;
    auto& td = g_dtd[idx];
    auto& qh = g_dqh[idx];
    const uint32_t addr = reinterpret_cast<uint32_t>(buf);
    td.next = 1u;
    td.token = (static_cast<uint32_t>(len) << 16) | (1u << 15) | 0x80u;  // IOC | Active
    td.buf[0] = addr;
    td.buf[1] = (addr & ~0xFFFu) + 0x1000u;
    qh.next_dtd = reinterpret_cast<uint32_t>(&td);
    qh.token = 0u;
    __asm__ volatile("dsb" ::: "memory");
    usbreg(kEndptPrime) = (1u << (16u + ep));
#else
    (void)ep; (void)buf; (void)len;
#endif
}

void UsbOtg1Device::prime_ep_out(uint8_t ep, void* buf, uint16_t len) noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    const uint32_t idx = static_cast<uint32_t>(ep) * 2u;
    auto& td = g_dtd[idx];
    auto& qh = g_dqh[idx];
    const uint32_t addr = reinterpret_cast<uint32_t>(buf);
    td.next = 1u;
    td.token = (static_cast<uint32_t>(len) << 16) | (1u << 15) | 0x80u;
    td.buf[0] = addr;
    td.buf[1] = (addr & ~0xFFFu) + 0x1000u;
    qh.next_dtd = reinterpret_cast<uint32_t>(&td);
    qh.token = 0u;
    __asm__ volatile("dsb" ::: "memory");
    usbreg(kEndptPrime) = (1u << ep);
#else
    (void)ep; (void)buf; (void)len;
#endif
}

void UsbOtg1Device::handle_setup_packet() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    if (diag_stage_ < 2u) diag_stage_ = 2u;

    // ChipIdea RM Ch.66.6.4.2 exact sequence:
    // 1. Clear ENDPTSETUPSTAT bit 0 FIRST
    // 2. Read setup[0..1] guarded by SUTW tripwire
    // 3. WAIT until ENDPTSETUPSTAT bit 0 reads 0 before priming EP0!
    usbreg(kEndptSetupStat) = 1u;
    uint32_t s0 = 0, s1 = 0;
    do {
        usbreg(kUsbCmd) |= (1u << 13);  // SUTW
        s0 = g_dqh[0].setup[0];
        s1 = g_dqh[0].setup[1];
    } while ((usbreg(kUsbCmd) & (1u << 13)) == 0u);
    usbreg(kUsbCmd) &= ~(1u << 13);
    for (uint32_t t = 0; t < 10000u && (usbreg(kEndptSetupStat) & 1u); ++t) {
        __asm__ volatile("nop");
    }
    // Flush any stale EP0 transfer before answering new SETUP
    usbreg(kEndptFlush) = 0x00010001u;
    for (uint32_t t = 0; t < 50000u && (usbreg(kEndptFlush) & 0x00010001u); ++t) {
        __asm__ volatile("nop");
    }

    const uint8_t bmReq = static_cast<uint8_t>(s0 & 0xFFu);
    const uint8_t bReq  = static_cast<uint8_t>((s0 >> 8) & 0xFFu);
    const uint16_t wVal = static_cast<uint16_t>((s0 >> 16) & 0xFFFFu);
    const uint16_t wLen = static_cast<uint16_t>((s1 >> 16) & 0xFFFFu);

    if ((bmReq & 0x60u) == 0x00u) {  // Standard request
        if (bReq == 0x05u) {  // SET_ADDRESS
            pending_addr_ = static_cast<uint8_t>(wVal & 0x7Fu);
            // Set address with USBADRA (bit 24) so hardware applies it after status IN
            usbreg(kDeviceAddr) = (static_cast<uint32_t>(pending_addr_) << 25) | (1u << 24);
            prime_ep_in(0, g_ep0_buf, 0);
            return;
        }
        if (bReq == 0x06u) {  // GET_DESCRIPTOR
            const uint8_t dtype = static_cast<uint8_t>(wVal >> 8);
            const uint8_t didx  = static_cast<uint8_t>(wVal & 0xFFu);
            const uint8_t* ptr = nullptr;
            uint16_t dlen = 0;
            if (dtype == 0x01u) { ptr = kDeviceDesc; dlen = sizeof(kDeviceDesc); }
            else if (dtype == 0x02u) { ptr = kConfigDesc; dlen = sizeof(kConfigDesc); }
            else if (dtype == 0x03u) {
                if (didx == 0) { ptr = kStrLang; dlen = sizeof(kStrLang); }
                else if (didx == 1) { ptr = kStrMfr; dlen = sizeof(kStrMfr); }
                else if (didx == 2) { ptr = kStrProd; dlen = sizeof(kStrProd); }
                else { ptr = kStrSer; dlen = sizeof(kStrSer); }
            }
            if (ptr) {
                uint16_t n = dlen < wLen ? dlen : wLen;
                if (n > sizeof(g_ep0_buf)) n = sizeof(g_ep0_buf);
                mr::mem::copy(g_ep0_buf, ptr, n);
                prime_ep_in(0, g_ep0_buf, n);
                prime_ep_out(0, g_ep0_buf, 0);
                return;
            }
        }
        if (bReq == 0x09u) {  // SET_CONFIGURATION
            // Enable EP2 OUT + IN (Bulk) and prime CDC OUT buffer
            usbreg(kEndptCtrl0 + 8u) = (1u << 23) | (1u << 22) | (2u << 18)
                                     | (1u << 7)  | (1u << 6)  | (2u << 2);
            configured_ = true;
            diag_stage_ = 3u;
            prime_ep_out(2, g_cdc_out_buf, sizeof(g_cdc_out_buf));
            prime_ep_in(0, g_ep0_buf, 0);
            return;
        }
    } else if ((bmReq & 0x60u) == 0x20u) {  // CDC Class request (SET/GET_LINE_CODING, SET_CONTROL_LINE_STATE)
        if ((bmReq & 0x80u) != 0u && wLen > 0u) {
            // GET_LINE_CODING: 115200 8N1
            static constexpr uint8_t kLineCoding[7] = {0x00, 0xC2, 0x01, 0x00, 0x00, 0x00, 0x08};
            const uint16_t n = wLen < 7u ? wLen : 7u;
            mr::mem::copy(g_ep0_buf, kLineCoding, n);
            prime_ep_in(0, g_ep0_buf, n);
            prime_ep_out(0, g_ep0_buf, 0);
        } else {
            if (wLen > 0u) {
                prime_ep_out(0, g_ep0_buf, wLen < 64u ? wLen : 64u);
            }
            prime_ep_in(0, g_ep0_buf, 0);
        }
        return;
    }

    // Unsupported request: STALL EP0
    usbreg(kEndptCtrl0) |= (1u << 16) | (1u << 0);
#endif
}

void UsbOtg1Device::on_irq() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    const uint32_t sts = usbreg(kUsbSts);
    if (sts) usbreg(kUsbSts) = sts;

    if (sts & (1u << 6)) {  // USB Reset
        if (diag_stage_ < 1u) diag_stage_ = 1u;
        usbreg(kDeviceAddr) = 0u;
        usbreg(kEndptSetupStat) = usbreg(kEndptSetupStat);
        usbreg(kEndptComplete) = usbreg(kEndptComplete);
        for (uint32_t t = 0; t < 50000u; ++t) {
            usbreg(kEndptFlush) = 0x00FF00FFu;
            if (((usbreg(kEndptPrime) | usbreg(kEndptFlush)) & 0x00FF00FFu) == 0u) break;
        }
        configured_ = false;
    }

    if (usbreg(kEndptSetupStat) & 1u) {
        handle_setup_packet();
    }

    const uint32_t comp = usbreg(kEndptComplete);
    if (comp) {
        usbreg(kEndptComplete) = comp;
        if (comp & (1u << 2)) {  // EP2 OUT (CDC RX)
            const uint32_t rem = (g_dtd[4].token >> 16) & 0x7FFFu;
            const uint32_t got = (rem <= sizeof(g_cdc_out_buf))
                               ? (sizeof(g_cdc_out_buf) - rem) : 0u;
            for (uint32_t i = 0; i < got; ++i) {
                const uint16_t next = static_cast<uint16_t>((cdc_rx_head_ + 1u) & 1023u);
                if (next != cdc_rx_tail_) {
                    cdc_rx_ring_[cdc_rx_head_] = g_cdc_out_buf[i];
                    cdc_rx_head_ = next;
                }
            }
            prime_ep_out(2, g_cdc_out_buf, sizeof(g_cdc_out_buf));
        }
    }
#endif
}

void UsbOtg1Device::poll() noexcept {
#if defined(__arm__) || defined(__ARM_ARCH)
    if (usbreg(kUsbSts) || (usbreg(kEndptSetupStat) & 1u) || usbreg(kEndptComplete)) {
        __asm__ volatile("cpsid i" ::: "memory");
        on_irq();
        __asm__ volatile("cpsie i" ::: "memory");
    }
#endif
}

uint32_t UsbOtg1Device::cdc_rx_available() const noexcept {
    return static_cast<uint32_t>((cdc_rx_head_ - cdc_rx_tail_) & 1023u);
}

uint32_t UsbOtg1Device::cdc_read(uint8_t* dst, uint32_t max_len) noexcept {
    uint32_t n = 0;
    while (n < max_len && cdc_rx_tail_ != cdc_rx_head_) {
        dst[n++] = cdc_rx_ring_[cdc_rx_tail_];
        cdc_rx_tail_ = static_cast<uint16_t>((cdc_rx_tail_ + 1u) & 1023u);
    }
    return n;
}

bool UsbOtg1Device::cdc_write(const uint8_t* src, uint32_t len) noexcept {
    if (!configured_ || len == 0 || len > sizeof(g_cdc_in_buf)) return false;
#if defined(__arm__) || defined(__ARM_ARCH)
    if (g_dtd[5].token & 0x80u) return false;  // Previous TX still active
    mr::mem::copy(g_cdc_in_buf, src, len);
    prime_ep_in(2, g_cdc_in_buf, static_cast<uint16_t>(len));
    return true;
#else
    (void)src; (void)len;
    return false;
#endif
}

}  // namespace mr::bsp

extern "C" void mr_usb_otg1_irq_handler() {
    mr::bsp::usb_otg1().on_irq();
}
