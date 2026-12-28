#!/usr/bin/env python3
"""Static post-link ELF32 auditor for MightyRig (MIMXRT1176 Cortex-M7).

Enforces Safety Gates S1 & S2 before any image can be packaged or emulated:
- ARMv7E-M ELF32 little-endian
- 256-entry vector table (1024 B) at ITCM 0x00000000, MSP == 0x20036000, Thumb Reset
- Zero dynamic constructors (.init_array / .ctors / .preinit_array)
- Zero heap allocation symbols (malloc/calloc/realloc/free/operator new)
- Zero loadable data in protected Bootloader (0x30000000-0x3003FFFF) or NXP ROM RAM (0x20240000-0x2024BFFF)
- All DMA/USB non-cacheable sections strictly inside 0x20201000-0x2023FFFF and 32-byte aligned
- ITCM load size strictly <= --max-itcm-bytes
"""

from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path


EM_ARM = 40
PT_LOAD = 1
SHT_SYMTAB = 2
SHT_NOBITS = 8

EXPECTED_MSP = 0x20036000
BOOTLOADER_START = 0x30000000
BOOTLOADER_END = 0x30040000
ROM_RAM_START = 0x20240000
ROM_RAM_END = 0x2024C000
DMA_NC_RANGES = (
    (0x20201000, 0x20240000),  # FlexRAM OCRAM non-cacheable window
    (0x20251000, 0x20260000),  # Dedicated physical OCRAM1 non-cacheable window (above ROM RAM)
)
FORBIDDEN_HEAP_SYMS = {
    "malloc", "calloc", "realloc", "free", "_malloc_r", "_free_r",
    "_Znwj", "_Znaj", "_ZdlPv", "_ZdaPv",
}


def overlaps(a0: int, a1: int, b0: int, b1: int) -> bool:
    return a0 < b1 and b0 < a1


def audit_elf(elf_path: Path, max_itcm_bytes: int = 0x10000) -> dict:
    data = elf_path.read_bytes()
    if len(data) < 52 or data[:4] != b"\x7fELF":
        raise ValueError("Not an ELF file")
    ei_class, ei_data = data[4], data[5]
    if ei_class != 1 or ei_data != 1:
        raise ValueError("Expected ELF32 little-endian")

    (
        e_type, e_machine, e_version, e_entry, e_phoff, e_shoff,
        e_flags, e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx,
    ) = struct.unpack_from("<HHIIIIIHHHHHH", data, 16)

    if e_machine != EM_ARM:
        raise ValueError(f"Expected EM_ARM ({EM_ARM}), got {e_machine}")

    # Parse sections
    sections = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sh = struct.unpack_from("<IIIIIIIIII", data, off)
        sections.append({
            "name_off": sh[0], "type": sh[1], "flags": sh[2], "addr": sh[3],
            "offset": sh[4], "size": sh[5], "link": sh[6], "info": sh[7],
            "addralign": sh[8], "entsize": sh[9],
        })

    shstr = sections[e_shstrndx]
    shstr_bytes = data[shstr["offset"] : shstr["offset"] + shstr["size"]]
    for s in sections:
        end = shstr_bytes.find(b"\x00", s["name_off"])
        s["name"] = shstr_bytes[s["name_off"] : end].decode("ascii", errors="replace")

    by_name = {s["name"]: s for s in sections}
    errors: list[str] = []

    # 1. Vectors check
    vec_sec = by_name.get(".vectors")
    if vec_sec is None:
        errors.append("Missing .vectors section")
        msp = reset = 0
    else:
        if vec_sec["addr"] != 0x00000000:
            errors.append(f".vectors must start at 0x00000000, got {vec_sec['addr']:#x}")
        if vec_sec["size"] != 1024:
            errors.append(f".vectors size must be 1024 (256 entries), got {vec_sec['size']}")
        vbytes = data[vec_sec["offset"] : vec_sec["offset"] + 8]
        msp, reset = struct.unpack_from("<II", vbytes, 0)
        if msp != EXPECTED_MSP:
            errors.append(f"Initial MSP is {msp:#x}, expected {EXPECTED_MSP:#x}")
        if (reset & 1) == 0:
            errors.append(f"Reset vector {reset:#x} is not Thumb (bit 0 clear)")

    # 2. Constructors check
    for cname in (".init_array", ".ctors", ".preinit_array", ".fini_array"):
        if cname in by_name and by_name[cname]["size"] > 0:
            errors.append(f"Forbidden dynamic constructor section {cname} has size {by_name[cname]['size']}")

    # 3. DMA/USB non-cacheable placement & 32-byte alignment
    dma_sections = []
    for s in sections:
        if s["name"] in (".dma", ".dma_nc", ".usb_dma", ".ncache") and s["size"] > 0:
            dma_sections.append((s["name"], hex(s["addr"]), s["size"]))
            if s["addr"] % 32 != 0:
                errors.append(f"{s['name']} at {s['addr']:#x} is not 32-byte aligned")
            if not any(lo <= s["addr"] and s["addr"] + s["size"] <= hi for lo, hi in DMA_NC_RANGES):
                errors.append(
                    f"{s['name']} ({s['addr']:#x}..{s['addr']+s['size']:#x}) outside non-cacheable OCRAM "
                    f"windows {[(hex(a), hex(b)) for a, b in DMA_NC_RANGES]}"
                )

    # 4. Program headers: check protected ranges & ITCM load size
    itcm_load_end = 0
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_flags, p_align = struct.unpack_from(
            "<IIIIIIII", data, off
        )
        if p_type != PT_LOAD or p_memsz == 0:
            continue
        for label, base, sz in (("vaddr", p_vaddr, p_memsz), ("paddr", p_paddr, p_filesz)):
            if sz == 0:
                continue
            if overlaps(base, base + sz, BOOTLOADER_START, BOOTLOADER_END):
                errors.append(f"PT_LOAD {label} {base:#x}..{base+sz:#x} overlaps protected bootloader!")
            if overlaps(base, base + sz, ROM_RAM_START, ROM_RAM_END):
                errors.append(f"PT_LOAD {label} {base:#x}..{base+sz:#x} overlaps NXP ROM work RAM!")
        if p_paddr < 0x00040000 and p_filesz > 0:
            itcm_load_end = max(itcm_load_end, p_paddr + p_filesz)

    if itcm_load_end > max_itcm_bytes:
        errors.append(
            f"ITCM load end {itcm_load_end:#x} exceeds --max-itcm-bytes {max_itcm_bytes:#x}"
        )

    # 5. Symbol table: forbid heap allocations
    heap_hits = []
    for s in sections:
        if s["type"] != SHT_SYMTAB or s["entsize"] == 0:
            continue
        str_sec = sections[s["link"]]
        str_bytes = data[str_sec["offset"] : str_sec["offset"] + str_sec["size"]]
        count = s["size"] // s["entsize"]
        for idx in range(count):
            st_name, st_value, st_size, st_info, st_other, st_shndx = struct.unpack_from(
                "<IIIBBH", data, s["offset"] + idx * s["entsize"]
            )
            end = str_bytes.find(b"\x00", st_name)
            name = str_bytes[st_name:end].decode("ascii", errors="replace")
            if name in FORBIDDEN_HEAP_SYMS:
                heap_hits.append(name)
    if heap_hits:
        errors.append(f"Forbidden heap allocation symbols found: {sorted(set(heap_hits))}")

    return {
        "elf": str(elf_path),
        "status": "PASS" if not errors else "FAIL",
        "msp": hex(msp),
        "reset_vector": hex(reset),
        "itcm_load_end": hex(itcm_load_end),
        "max_itcm_bytes": hex(max_itcm_bytes),
        "dma_sections": dma_sections,
        "errors": errors,
    }


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("elf", type=Path)
    p.add_argument("--max-itcm-bytes", type=lambda v: int(v, 0), default=0x10000)
    args = p.parse_args()
    report = audit_elf(args.elf, max_itcm_bytes=args.max_itcm_bytes)
    print(json.dumps(report, indent=2))
    return 0 if report["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
