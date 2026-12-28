#!/usr/bin/env python3
"""
MightyRig — NUX MP-3 DFU Container Packer (Safety-Gated)

Refuses to pack ANY firmware unless:
  1. post_link_audit.py passes 100% of Gate S1 & S2 checks on the ELF.
  2. Binary size fits strictly inside the requested ITCM safety ceiling.
  3. Outputs exact BINA 512-byte DFU stream + SHA-256 manifest + paired stock restore command.

NEVER flashes hardware directly; streaming always requires explicit mp3_dfu.py --execute --confirm-sha256.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path

from mp3_dfu import PAGE_SIZE, build_bina, parse_bina, sha256
from post_link_audit import audit_elf


DEFAULT_STOCK_BIN = os.environ.get("MIGHTYRIG_STOCK_BIN", "")


def extract_raw_bin(elf_path: Path, raw_bin_path: Path) -> bytes:
    subprocess.run(
        ["llvm-objcopy", "-O", "binary", str(elf_path), str(raw_bin_path)],
        check=True,
    )
    return raw_bin_path.read_bytes()


def main() -> int:
    ap = argparse.ArgumentParser(description="Audit ELF and pack MightyRig NUX BINA DFU container.")
    ap.add_argument("elf", type=Path, help="Input ARM Cortex-M7 ELF file")
    ap.add_argument("-o", "--out-dir", type=Path, required=True, help="Output directory for .bin, .bina, manifest.json")
    ap.add_argument("--max-itcm-bytes", type=int, default=0x10000, help="ITCM ceiling (default 64 KiB)")
    ap.add_argument("--pad-to-bytes", type=lambda v: int(v, 0), default=0, help="Optional minimum padded payload size (0x00 fill)")
    ap.add_argument("--version", default="20261228", help="8-byte ASCII firmware version tag")
    ap.add_argument(
        "--stock-bin",
        type=Path,
        default=Path(DEFAULT_STOCK_BIN) if DEFAULT_STOCK_BIN else None,
        help="Optional paired stock firmware file for manifest restore command (or set MIGHTYRIG_STOCK_BIN)",
    )
    args = ap.parse_args()

    # Gate S1/S2: Mandatory post-link ELF audit BEFORE touching objcopy or packing!
    report = audit_elf(args.elf, max_itcm_bytes=args.max_itcm_bytes)
    if report["status"] != "PASS":
        print(f"PACK ABORTED: post_link_audit failed on {args.elf}:", file=sys.stderr)
        for err in report["errors"]:
            print(f"  - {err}", file=sys.stderr)
        return 2

    args.out_dir.mkdir(parents=True, exist_ok=True)
    stem = args.elf.stem
    raw_bin_path = args.out_dir / f"{stem}.bin"
    bina_path = args.out_dir / f"{stem}.bina"
    manifest_path = args.out_dir / f"{stem}.manifest.json"

    raw = extract_raw_bin(args.elf, raw_bin_path)
    if len(raw) == 0 or len(raw) > args.max_itcm_bytes:
        print(f"PACK ABORTED: raw binary size {len(raw)} outside (0, {args.max_itcm_bytes}]", file=sys.stderr)
        return 3

    # Pad to 512-byte DFU page boundary (or --pad-to-bytes) with 0x00 (matching stock V3.0.5 ITCM padding)
    target_len = max(len(raw), args.pad_to_bytes)
    rem = target_len % PAGE_SIZE
    if rem:
        target_len += PAGE_SIZE - rem
    padded = raw + (b"\x00" * (target_len - len(raw)))
    bina = build_bina(padded, version=args.version.encode("ascii"))
    info = parse_bina(bina, strict=True)
    assert info.image == padded
    bina_path.write_bytes(bina)

    raw_sha = sha256(raw)
    bina_sha = sha256(bina)
    stock_exists = bool(args.stock_bin and args.stock_bin.is_file())
    stock_sha = hashlib.sha256(args.stock_bin.read_bytes()).hexdigest() if stock_exists else None

    manifest = {
        "elf": str(args.elf.resolve()),
        "raw_bin": str(raw_bin_path.resolve()),
        "raw_size": len(raw),
        "padded_size": len(padded),
        "raw_sha256": raw_sha,
        "bina_file": str(bina_path.resolve()),
        "bina_size": len(bina),
        "bina_sha256": bina_sha,
        "bina_pages": info.page_count,
        "audit_report": report,
        "paired_stock_restore": {
            "stock_bin": str(args.stock_bin) if stock_exists else None,
            "stock_sha256": stock_sha,
            "restore_cmd": (
                f"python3 host/tools/mp3_dfu.py stream {args.stock_bin} "
                f"--execute --confirm-sha256 {stock_sha}"
                if stock_sha else "Download official stock firmware from NUX to restore"
            ),
        },
    }
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")

    print(f"PACK OK: {stem}")
    print(f"  raw_bin:     {raw_bin_path} ({len(raw)} B -> {len(padded)} B padded, SHA-256 {raw_sha[:16]}...)")
    print(f"  bina_stream: {bina_path} ({len(bina)} B, {info.page_count} pages, SHA-256 {bina_sha[:16]}...)")
    print(f"  manifest:    {manifest_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
