#!/usr/bin/env python3
"""Phase 1 offline safety & regression tests for mp3_dfu.py and post_link_audit.py."""

import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "host" / "tools"))

import mp3_dfu
import post_link_audit

_STOCK_ENV = os.environ.get("MIGHTYRIG_STOCK_BIN", "")
STOCK_BIN = Path(_STOCK_ENV) if _STOCK_ENV else None


def test_mp3_dfu_byte_exact():
    # Always verify synthetic BINA framing, CRC, and --execute/--confirm-sha256 safety gates
    with tempfile.TemporaryDirectory() as td:
        syn_img = bytes((i * 37) & 0xFF for i in range(mp3_dfu.PAGE_SIZE * 4))
        syn_bina = mp3_dfu.build_bina(syn_img, b"MR040002")
        syn_info = mp3_dfu.parse_bina(syn_bina, strict=True)
        assert syn_info.product == b"PLUGXDFU"
        assert syn_info.version == b"MR040002"
        assert syn_info.image == syn_img
        syn_path = Path(td) / "synthetic.bina"
        syn_path.write_bytes(syn_bina)
        assert mp3_dfu.main(["inspect", str(syn_path)]) == 0
        assert mp3_dfu.main(["dry-run", str(syn_path)]) == 0
        assert mp3_dfu.main(["stream", str(syn_path), "--confirm-sha256", mp3_dfu.sha256(syn_bina)]) == 1
        assert mp3_dfu.main(["stream", str(syn_path), "--execute", "--confirm-sha256", "0" * 64]) == 1

    if STOCK_BIN is None or not STOCK_BIN.is_file():
        print("PASS: test_mp3_dfu_byte_exact (synthetic; set MIGHTYRIG_STOCK_BIN to also check stock image)")
        return

    raw = STOCK_BIN.read_bytes()
    assert mp3_dfu.sha256(raw) == mp3_dfu.STOCK_V305_CONTAINER_SHA256
    bina, sections = mp3_dfu.extract_bina(raw)
    assert [s.tag for s in sections] == [b"TEXT", b"BINA", b"EXTR"]
    info = mp3_dfu.parse_bina(bina, strict=True)
    assert info.product == b"PLUGXDFU"
    assert info.version == b"20240812"
    assert mp3_dfu.sha256(info.image) == mp3_dfu.STOCK_V305_PAYLOAD_SHA256

    rebuilt = mp3_dfu.build_bina(info.image, info.version)
    assert rebuilt == bina, "build_bina must match official PLUGXDFU BINA byte-for-byte"

    assert mp3_dfu.main(["inspect", str(STOCK_BIN)]) == 0
    assert mp3_dfu.main(["dry-run", str(STOCK_BIN)]) == 0
    assert mp3_dfu.main(["stream", str(STOCK_BIN), "--confirm-sha256", mp3_dfu.sha256(bina)]) == 1
    assert mp3_dfu.main(["stream", str(STOCK_BIN), "--execute", "--confirm-sha256", "0" * 64]) == 1
    print("PASS: test_mp3_dfu_byte_exact (full stock + synthetic)")


def _link_test_elf(tmp: Path, *, msp: int, dma_addr: int, add_malloc: bool = False) -> Path:
    asm = tmp / "entry.S"
    ld = tmp / "test.ld"
    obj = tmp / "entry.o"
    elf = tmp / "test.elf"
    extra_sym = ".global malloc\nmalloc:\n bx lr\n" if add_malloc else ""
    asm.write_text(f"""
.syntax unified
.cpu cortex-m7
.thumb
.section .vectors,"a",%progbits
.word {msp:#x}
.word _start
.rept 254
.word _start
.endr
.section .text,"ax",%progbits
.global _start
.thumb_func
_start:
 wfi
 b _start
{extra_sym}
.section .dma,"aw",%nobits
.space 640
""")
    ld.write_text(f"""
ENTRY(_start)
MEMORY {{
  ITCM (rx) : ORIGIN = 0x00000000, LENGTH = 0x10000
  DMA  (rw) : ORIGIN = {dma_addr:#x}, LENGTH = 0x1000
}}
SECTIONS {{
  .vectors : {{ KEEP(*(.vectors)) }} > ITCM
  .text    : {{ *(.text*) }} > ITCM
  .dma (NOLOAD) : ALIGN(32) {{ KEEP(*(.dma)) }} > DMA
}}
""")
    subprocess.run(
        ["clang", "--target=arm-none-eabi", "-mcpu=cortex-m7", "-mthumb", "-c", str(asm), "-o", str(obj)],
        check=True,
    )
    subprocess.run(["ld.lld", "-T", str(ld), str(obj), "-o", str(elf)], check=True)
    return elf


def test_post_link_audit():
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        # 1. Valid ELF must pass
        good = _link_test_elf(tmp, msp=0x20036000, dma_addr=0x20210000)
        rep = post_link_audit.audit_elf(good)
        assert rep["status"] == "PASS", rep

        # 2. Bad MSP must fail
        bad_msp = _link_test_elf(tmp, msp=0x20020000, dma_addr=0x20210000)
        rep = post_link_audit.audit_elf(bad_msp)
        assert rep["status"] == "FAIL" and any("MSP" in e for e in rep["errors"]), rep

        # 3. DMA overlapping NXP ROM RAM (0x20240000) must fail
        bad_dma = _link_test_elf(tmp, msp=0x20036000, dma_addr=0x20240000)
        rep = post_link_audit.audit_elf(bad_dma)
        assert rep["status"] == "FAIL" and any("ROM" in e or "non-cacheable" in e for e in rep["errors"]), rep

        # 4. Forbidden heap symbol (malloc) must fail
        bad_heap = _link_test_elf(tmp, msp=0x20036000, dma_addr=0x20210000, add_malloc=True)
        rep = post_link_audit.audit_elf(bad_heap)
        assert rep["status"] == "FAIL" and any("heap" in e for e in rep["errors"]), rep
    print("PASS: test_post_link_audit (valid + 3 negative safety gates)")


if __name__ == "__main__":
    test_mp3_dfu_byte_exact()
    test_post_link_audit()
    print("ALL PHASE 1 TESTS PASSED!")
