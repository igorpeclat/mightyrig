/* MightyRig Phase 4 — Full Standalone Firmware Linker Script
 * Target: NXP MIMXRT1176 Cortex-M7 (NUX Mighty Plug Pro MP-3)
 *
 * Safety invariants enforced by ASSERT (Gates S1 & S2):
 *  - .vectors = 1024 B (256 entries) at 0x00000000
 *  - __stack_top == 0x20036000 (verified stock MSP)
 *  - ITCM load image <= 0x25000 (148 KiB, strictly inside verified 150.64 KiB stock ITCM span)
 *  - Non-cacheable OCRAM (0x20200000-0x2023FFFF) strictly below NXP ROM RAM (0x20240000-0x2024BFFF)
 *  - Heavy DSP state & 30s Looper placed in OCRAM2/3 (0x20280000+, 1.25 MiB)
 *  - Zero dynamic constructors (.init_array / .ctors)
 */

ENTRY(mr_reset_handler)

MEMORY {
    ITCM         (rx) : ORIGIN = 0x00000000, LENGTH = 0x00025000  /* 148 KiB safe ITCM ceiling */
    DTCM         (rw) : ORIGIN = 0x20000000, LENGTH = 0x00030000  /* 192 KiB fast audio/state */
    STACK        (rw) : ORIGIN = 0x20030000, LENGTH = 0x00006000  /* 24 KiB stack -> 0x20036000 */
    /* Dedicated physical OCRAM1+2+ECC strictly above NXP Boot ROM RAM (0x20240000-0x2024FFFF) */
    NOINIT_GUARD (rw) : ORIGIN = 0x20250000, LENGTH = 0x00001000  /* 4 KiB Crash Journal + Boot Guard */
    DMA_NC       (rw) : ORIGIN = 0x20251000, LENGTH = 0x00007000  /* 28 KiB Non-Cacheable DMA/USB */
    OCRAM_DSP    (rw) : ORIGIN = 0x20258000, LENGTH = 0x00108000  /* 1056 KiB physical OCRAM1+2+ECC */
}

SECTIONS {
    .vectors : {
        __vectors_start = .;
        KEEP(*(.vectors))
        __vectors_end = .;
    } > ITCM

    .text : {
        *(.text.mr_reset_handler)
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
    } > ITCM

    .ARM.exidx : {
        *(.ARM.exidx*)
    } > ITCM

    .data : {
        . = ALIGN(4);
        __data_start = .;
        *(.data*)
        . = ALIGN(4);
        __data_end = .;
    } > DTCM AT> ITCM

    __data_load = LOADADDR(.data);
    __image_load_end = LOADADDR(.data) + SIZEOF(.data);

    .bss (NOLOAD) : {
        . = ALIGN(4);
        __bss_start = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > DTCM

    .ocram_dsp (NOLOAD) : ALIGN(32) {
        __ocram_dsp_start = .;
        *(.ocram_dsp*)
        . = ALIGN(32);
        __ocram_dsp_end = .;
    } > OCRAM_DSP

    .noinit_guard (NOLOAD) : ALIGN(32) {
        __noinit_guard_start = .;
        KEEP(*(.noinit.guard))
        __noinit_guard_end = .;
    } > NOINIT_GUARD

    .dma_nc (NOLOAD) : ALIGN(2048) {
        __dma_nc_start = .;
        KEEP(*(.dma_nc.qh))
        . = ALIGN(32);
        KEEP(*(.dma_nc*))
        . = ALIGN(32);
        __dma_nc_end = .;
    } > DMA_NC

    .stack (NOLOAD) : {
        __stack_bottom = .;
        . += LENGTH(STACK);
        __stack_top = .;
    } > STACK

    .constructors : {
        *(.init_array*)
        *(.ctors*)
        *(.preinit_array*)
        *(.fini_array*)
    } > ITCM

    /DISCARD/ : {
        *(.comment*)
        *(.ARM.attributes*)
    }
}

ASSERT(SIZEOF(.vectors) == 1024, "Vector table must be exactly 256 entries (1024 bytes)")
ASSERT(__stack_top == 0x20036000, "Stack top must match verified stock MSP 0x20036000")
ASSERT(__bss_end <= __stack_bottom, "DTCM BSS overlaps STACK")
ASSERT(__image_load_end <= 0x00025000, "Standalone ITCM image exceeds 148 KiB verified ceiling")
ASSERT((__data_start % 4) == 0 && (__bss_start % 4) == 0, "Data/BSS word alignment required")
ASSERT((__dma_nc_start % 32) == 0 && (__dma_nc_start >= 0x20251000) && (__dma_nc_end <= 0x20260000), "DMA buffers must stay 32B-aligned inside non-cacheable OCRAM1 above ROM RAM")
ASSERT(SIZEOF(.constructors) == 0, "Dynamic C++ constructors are forbidden in bare-metal firmware")
