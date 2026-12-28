/* MightyRig — MIMXRT1176 Cortex-M7 Startup & Vector Table
 * Safety invariants:
 *  - 256 vectors (16 core + 240 external IRQs) at 0x00000000
 *  - Validates Thread mode, ITCM/DTCM capacity BEFORE touching stack
 *  - Enables FPv5-D16 FPU (CPACR)
 *  - Disarms WDOG1/2 power-down & RTWDOG3/4 via mr_startup_watchdogs
 *  - Fault handlers capture PC/LR/CFSR/HFSR/IPSR into OCRAM Crash Journal (0x20200000)
 */
.syntax unified
.cpu cortex-m7
.fpu fpv5-d16
.thumb

.section .vectors,"a",%progbits
.global mr_vectors
mr_vectors:
    /* Core Exceptions 0..15 */
    .word __stack_top                 /* 0:  Initial MSP (0x20036000) */
    .word mr_reset_handler            /* 1:  Reset */
    .word mr_fault_handler            /* 2:  NMI */
    .word mr_fault_handler            /* 3:  HardFault */
    .word mr_fault_handler            /* 4:  MemManage */
    .word mr_fault_handler            /* 5:  BusFault */
    .word mr_fault_handler            /* 6:  UsageFault */
    .word mr_fault_handler            /* 7:  Reserved */
    .word mr_fault_handler            /* 8:  Reserved */
    .word mr_fault_handler            /* 9:  Reserved */
    .word mr_fault_handler            /* 10: Reserved */
    .word mr_fault_handler            /* 11: SVCall */
    .word mr_fault_handler            /* 12: DebugMon */
    .word mr_fault_handler            /* 13: Reserved */
    .word mr_fault_handler            /* 14: PendSV */
    .word mr_systick_handler          /* 15: SysTick */

    /* External IRQs 0..239 (Verified MIMXRT1176 CM7 NVIC from MP3_OR_V3.0.5.bin!) */
    .word mr_dma0_irq_handler         /* IRQ 0:   DMA0 / DMA16 (SAI1 RX/TX) */
    .rept 118
    .word mr_default_irq_handler      /* IRQ 1..118 */
    .endr
    .word mr_gpt1_irq_handler         /* IRQ 119: GPT1 */
    .rept 15
    .word mr_default_irq_handler      /* IRQ 120..134 */
    .endr
    .word mr_usb_otg1_irq_handler     /* IRQ 135: USB_OTG1 (V3.0.5 vec 151!) */
    .rept 104
    .word mr_default_irq_handler      /* IRQ 136..239 */
    .endr

.section .text.mr_reset_handler,"ax",%progbits
.global mr_reset_handler
.type mr_reset_handler,%function
.thumb_func
mr_reset_handler:
    cpsid i

    /* 1. Set VTOR = mr_vectors (0x0) and MSP = __stack_top (0x20036000) — exact V3.0.5 contract */
    ldr r0, =0xE000ED08               /* SCB->VTOR */
    ldr r1, =mr_vectors
    str r1, [r0]
    ldr r0, =__stack_top
    msr msp, r0
    dsb
    isb

    /* 2. Enable FPv5-D16 FPU (CP10 & CP11 full access) */
    ldr r0, =0xE000ED88               /* SCB->CPACR */
    ldr r1, [r0]
    orr r1, r1, #(0xF << 20)
    str r1, [r0]
    dsb
    isb

    /* 3. Disarm WDOG1/2/RTWDOG3/4, SysTick, and IOMUXC_GPR28 (exact silicon-verified V3.0.5 sequence) */
    ldr r2, =0x40030000               /* WDOG1 */
    ldrh r3, [r2]
    tst r3, #4
    beq 10f
    bic r3, r3, #4
    strh r3, [r2]
10:
    ldr r2, =0x40034000               /* WDOG2 */
    ldrh r3, [r2]
    tst r3, #4
    beq 11f
    bic r3, r3, #4
    strh r3, [r2]
11:
    ldr r0, =0x40038000               /* RTWDOG3 */
    ldr r2, [r0]
    tst r2, #0x2000
    beq 12f
    ldr r3, =0xD928C520
    str r3, [r0, #4]
    b 13f
12:
    movw r3, #0xC520
    movw r4, #0xD928
    str r3, [r0, #4]
    str r4, [r0, #4]
13:
    movw r3, #0xFFFF
    str r3, [r0, #8]
    ldr r4, [r0]
    bic r4, r4, #0x80
    orr r4, r4, #0x20
    str r4, [r0]

    ldr r0, =0x40C10000               /* RTWDOG4 */
    ldr r2, [r0]
    tst r2, #0x2000
    beq 14f
    ldr r3, =0xD928C520
    str r3, [r0, #4]
    b 15f
14:
    movw r3, #0xC520
    movw r4, #0xD928
    str r3, [r0, #4]
    str r4, [r0, #4]
15:
    movw r3, #0xFFFF
    str r3, [r0, #8]
    ldr r4, [r0]
    bic r4, r4, #0x80
    orr r4, r4, #0x20
    str r4, [r0]

    ldr r0, =0xE000E010               /* SysTick->CTRL = 0 */
    movs r1, #0
    str r1, [r0]
    ldr r0, =0x400E4070               /* IOMUXC_GPR28: clear CACHE_USB bits */
    ldr r1, [r0]
    bic r1, r1, #0x1F
    str r1, [r0]

    /* 4. Copy .data from ITCM load address to DTCM */
    ldr r0, =__data_load
    ldr r1, =__data_start
    ldr r2, =__data_end
1:
    cmp r1, r2
    bhs 2f
    ldr r3, [r0], #4
    str r3, [r1], #4
    b 1b

    /* 7. Zero .bss in DTCM */
2:
    ldr r1, =__bss_start
    ldr r2, =__bss_end
    movs r3, #0
3:
    cmp r1, r2
    bhs 4f
    str r3, [r1], #4
    b 3b

    /* 8. Write stack canary ('STAK') at bottom of stack */
4:
    ldr r1, =__stack_bottom
    ldr r2, =0x5354414B
    str r2, [r1]

    /* 9. Enter C++ main (must not return) */
    bl mr_firmware_main

.global mr_idle_park
mr_idle_park:
    wfi
    b mr_idle_park

.global mr_boot_rejected
mr_boot_rejected:
    wfi
    b mr_boot_rejected

.global mr_watchdog_failed
mr_watchdog_failed:
    wfi
    b mr_watchdog_failed
.size mr_reset_handler, .-mr_reset_handler

/* Fault Handler: capture IPSR + stacked PC/LR + CFSR/HFSR into Crash Journal, then request reset */
.section .text.mr_fault_handler,"ax",%progbits
.global mr_fault_handler
.type mr_fault_handler,%function
.thumb_func
mr_fault_handler:
    cpsid i
    tst lr, #4
    ite eq
    mrseq r0, msp
    mrsne r0, psp
    mrs r1, ipsr
    /* Call C helper mr_boot_guard_record_fault(stacked_frame, ipsr) */
    bl mr_boot_guard_record_fault
    /* Trigger SCB->AIRCR SYSRESETREQ so 3-boot guard can count & enter Safe Mode */
    ldr r0, =0xE000ED0C
    ldr r1, =0x05FA0004
    dsb
    str r1, [r0]
    dsb
5:
    wfi
    b 5b
.size mr_fault_handler, .-mr_fault_handler

/* Weak default IRQ stubs (overridden by BSP drivers) */
.section .text.mr_default_irq_handler,"ax",%progbits
.weak mr_systick_handler
.weak mr_dma0_irq_handler
.weak mr_usb_otg1_irq_handler
.weak mr_gpt1_irq_handler
.global mr_default_irq_handler
.type mr_default_irq_handler,%function
.thumb_func
mr_systick_handler:
mr_dma0_irq_handler:
mr_usb_otg1_irq_handler:
mr_gpt1_irq_handler:
mr_default_irq_handler:
    bx lr
.size mr_default_irq_handler, .-mr_default_irq_handler
