/* MightyRig — Ultra-Minimal Hardware Bring-Up Probe (Gate G2-0)
 * Zero MPU, zero Cache, zero USB, zero SysTick, zero SYSRESETREQ.
 * Exact V3.0.5 Reset + SystemInit watchdog disarm + POWER_HOLD (GPIO8_IO29 + GPIO8_IO02)
 * + solid/blinking Green LED (GPIO8_IO14) + AK4619 held in reset/mute.
 */
.syntax unified
.cpu cortex-m7
.fpu fpv5-d16
.thumb

.section .vectors,"a",%progbits
.global mr_vectors
mr_vectors:
    .word __stack_top                 /* 0: MSP = 0x20036000 */
    .word mr_reset_handler            /* 1: Reset */
    .rept 254
    .word mr_park_forever             /* 2..255: Never SYSRESETREQ */
    .endr

.section .text.mr_reset_handler,"ax",%progbits
.global mr_reset_handler
.type mr_reset_handler,%function
.thumb_func
mr_reset_handler:
    cpsid i

    /* 1. Exact V3.0.5 Reset_Handler VTOR + MSP */
    ldr r0, =0xE000ED08
    ldr r1, =0x00000000
    str r1, [r0]
    ldr r2, [r1]
    msr msp, r2
    dsb
    isb

    /* 2. Exact V3.0.5 SystemInit WDOG1/2/RTWDOG3/4 + SysTick disarm */
    ldr r2, =0x40030000               /* WDOG1 */
    ldrh r3, [r2]
    tst r3, #4
    beq 1f
    bic r3, r3, #4
    strh r3, [r2]
1:
    ldr r2, =0x40034000               /* WDOG2 */
    ldrh r3, [r2]
    tst r3, #4
    beq 2f
    bic r3, r3, #4
    strh r3, [r2]
2:
    ldr r0, =0x40038000               /* RTWDOG3 */
    ldr r2, [r0]
    tst r2, #0x2000
    beq 3f
    ldr r3, =0xD928C520
    str r3, [r0, #4]
    b 4f
3:
    movw r3, #0xC520
    movw r4, #0xD928
    str r3, [r0, #4]
    str r4, [r0, #4]
4:
    movw r3, #0xFFFF
    str r3, [r0, #8]
    ldr r4, [r0]
    bic r4, r4, #0x80
    orr r4, r4, #0x20
    str r4, [r0]

    ldr r0, =0x40C10000               /* RTWDOG4 */
    ldr r2, [r0]
    tst r2, #0x2000
    beq 5f
    ldr r3, =0xD928C520
    str r3, [r0, #4]
    b 6f
5:
    movw r3, #0xC520
    movw r4, #0xD928
    str r3, [r0, #4]
    str r4, [r0, #4]
6:
    movw r3, #0xFFFF
    str r3, [r0, #8]
    ldr r4, [r0]
    bic r4, r4, #0x80
    orr r4, r4, #0x20
    str r4, [r0]

    ldr r0, =0xE000E010               /* SysTick->CTRL = 0 */
    movs r1, #0
    str r1, [r0]

    /* 3. Enable IOMUXC (0x40CC6620) & GPIO (0x40CC6660) clock gates */
    movs r1, #1
    ldr r0, =0x40CC6620
    str r1, [r0]
    ldr r0, =0x40CC6660
    str r1, [r0]
    dsb
    isb

    /* 4. Hold AK4619 muted/reset (GPIO7 0x8800 = 0, GPIO8[0] = 0) */
    ldr r0, =0x40C5C000               /* GPIO7 */
    movw r1, #0x8800
    str r1, [r0, #0x88]               /* DR_CLEAR */
    ldr r2, [r0, #0x04]               /* GDIR */
    orr r2, r2, r1
    str r2, [r0, #0x04]

    /* 5. Latch POWER_HOLD_MAIN (GPIO8_IO29) + POWER_HOLD_RAIL (GPIO8_IO02) + Green LED (GPIO8_IO14) */
    ldr r4, =0x40C60000               /* GPIO8 */
    movs r1, #1
    str r1, [r4, #0x88]               /* GPIO8[0] = 0 (AK4619 reset) */

    ldr r1, =0x20004004               /* bit29 (PWR_MAIN) | bit14 (LED_GREEN) | bit2 (PWR_RAIL) */
    str r1, [r4, #0x84]               /* DR_SET */
    ldr r2, [r4, #0x04]               /* GDIR */
    orr r2, r2, r1
    orr r2, r2, #1                    /* bit0 output */
    str r2, [r4, #0x04]

    /* Configure IOMUXC ALT5+SION (0x0A) for GPIO8_IO29, GPIO8_IO02, GPIO8_IO14 */
    movs r1, #0x0A
    movs r2, #0x0E
    ldr r0, =0x400E8104               /* GPIO8_IO29 mux */
    str r1, [r0]
    ldr r0, =0x400E8348               /* GPIO8_IO29 pad */
    str r2, [r0]
    ldr r0, =0x400E8098               /* GPIO8_IO02 mux */
    str r1, [r0]
    movs r3, #0x04
    ldr r0, =0x400E82DC               /* GPIO8_IO02 pad */
    str r3, [r0]
    ldr r0, =0x400E80C8               /* GPIO8_IO14 (Green LED) mux */
    str r1, [r0]
    ldr r0, =0x400E830C               /* GPIO8_IO14 pad */
    str r2, [r0]

    /* Also set GPIO10_IO27 HIGH (exact V3.0.5 BOARD_InitPins) */
    ldr r0, =0x40C68000               /* GPIO10 */
    mov.w r3, #0x08000000
    str r3, [r0, #0x84]               /* DR_SET */
    ldr r5, [r0, #0x04]
    orr r5, r5, r3
    str r5, [r0, #0x04]
    ldr r0, =0x400E81FC
    str r1, [r0]
    movs r3, #0x04
    ldr r0, =0x400E8440
    str r3, [r0]

    /* 6. Toggle Green LED (GPIO8_IO14) forever with pure CPU delay loop! */
    mov.w r5, #0x4000
.Lblink_loop:
    str r5, [r4, #0x8C]               /* GPIO8->DR_TOGGLE bit 14 (Green LED) */
    ldr r6, =0x01800000               /* ~0.25s..0.5s busy delay */
.Ldelay:
    subs r6, r6, #1
    bne .Ldelay
    b .Lblink_loop

.global mr_park_forever
.type mr_park_forever,%function
.thumb_func
mr_park_forever:
    b mr_park_forever
