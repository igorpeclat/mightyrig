#!/usr/bin/env python3
"""MightyRig DFU tool for NUX Mighty Plug Pro (MP-3, VID 9527:c157, PLUGXDFU).

Supports offline container inspection, dry-run report expansion, byte-exact
BINA packing, non-destructive 0x56 version query, and SHA-256-gated streaming.
"""

from __future__ import annotations

import argparse
import dataclasses
import hashlib
import struct
import sys
import time
from pathlib import Path
from typing import Iterable, Iterator


VID = 0x9527
PID = 0xC157
EP_OUT = 0x02
EP_IN = 0x81

USB_REPORT_SIZE = 64
RECORD_SIZE = 540
RECORD_HEADER_SIZE = 28
PAGE_SIZE = 512
REPORT_DATA_SIZE = 60
REPORTS_PER_RECORD = 9

SETUP_OPERATION = 1
PAGE_OPERATION = 4
PRODUCT_ID = b"PLUGXDFU"
STOCK_V305_CONTAINER_SHA256 = (
    "39fa7057865f95e4c52c48544cd8284f4da606d3ac29e985e9b8938a3237467e"
)
STOCK_V305_PAYLOAD_SHA256 = (
    "e971240a1e333003804cfd154e5ee053026254bbf09b11499e8b4968d3600752"
)
APP_FLASH_BASE = 0x30040000
MAX_PAYLOAD_BYTES = 0xE00000  # 14 MiB safety ceiling


class DfuFormatError(ValueError):
    """Malformed NUX DFU container or BINA stream."""


@dataclasses.dataclass(frozen=True)
class ContainerSection:
    tag: bytes
    size: int
    offset: int


@dataclasses.dataclass(frozen=True)
class BinaInfo:
    product: bytes
    version: bytes
    declared_length: int
    image: bytes
    record_count: int

    @property
    def page_count(self) -> int:
        return len(self.image) // PAGE_SIZE


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def invert_bytes(data: bytes) -> bytes:
    return bytes(b ^ 0xFF for b in data)


def record_op(record: bytes) -> int:
    return int.from_bytes(record[2:4], "big")


def record_marker(record: bytes) -> int:
    return int.from_bytes(record[12:16], "big")


def expected_progress_byte(page_index: int, page_count: int) -> int:
    if page_count <= 1:
        return 100
    # Matches NUX official PLUGXDFU generator byte-for-byte across all 27,792 pages.
    return min(100, 1 + ((page_index + 1) * 99) // page_count)


def find_container_sections(data: bytes) -> list[ContainerSection]:
    if not data.startswith(b"NUX DFU"):
        return []
    if len(data) < 956:
        raise DfuFormatError("NUX DFU container shorter than minimum header")
    if struct.unpack_from("<I", data, 8)[0] != len(data):
        raise DfuFormatError("NUX DFU container length header mismatch")
    product_str = data[20:276].split(b"\x00", 1)[0]
    if product_str != b"MIGHTY PLUG PRO DFU":
        raise DfuFormatError(
            f"Container product is {product_str!r}, expected b'MIGHTY PLUG PRO DFU'"
        )
    sections: list[ContainerSection] = []
    for offset in range(0x200, min(len(data) - 12, 0x300), 4):
        tag = data[offset : offset + 4]
        if tag not in (b"TEXT", b"BINA", b"EXTR"):
            continue
        size, sec_off = struct.unpack_from("<II", data, offset + 4)
        if sec_off < 956 or size == 0 or sec_off + size > len(data):
            raise DfuFormatError(f"Section {tag!r} out of bounds")
        sections.append(ContainerSection(tag, size, sec_off))
    by_tag = {s.tag: s for s in sections}
    if b"BINA" not in by_tag:
        raise DfuFormatError("NUX DFU container missing BINA section")
    return [by_tag[t] for t in (b"TEXT", b"BINA", b"EXTR") if t in by_tag]


def extract_bina(data: bytes) -> tuple[bytes, list[ContainerSection]]:
    sections = find_container_sections(data)
    if not sections:
        if not data or len(data) % RECORD_SIZE != 0:
            raise DfuFormatError(
                f"Raw BINA length {len(data):#x} is not a positive multiple of {RECORD_SIZE}"
            )
        return data, []
    bina_sec = next(s for s in sections if s.tag == b"BINA")
    return data[bina_sec.offset : bina_sec.offset + bina_sec.size], sections


def records_from_bina(bina: bytes) -> list[bytes]:
    if not bina or len(bina) % RECORD_SIZE != 0:
        raise DfuFormatError(f"Invalid BINA length {len(bina):#x}")
    return [bina[i : i + RECORD_SIZE] for i in range(0, len(bina), RECORD_SIZE)]


def parse_bina(bina: bytes, *, strict: bool = True) -> BinaInfo:
    records = records_from_bina(bina)
    if len(records) < 2:
        raise DfuFormatError("BINA requires setup record + at least one page")
    setup = records[0]
    if record_op(setup) != SETUP_OPERATION:
        raise DfuFormatError(f"Setup opcode {record_op(setup)} != {SETUP_OPERATION}")
    setup_payload = setup[RECORD_HEADER_SIZE:]
    product = invert_bytes(setup_payload[0:8])
    version = invert_bytes(setup_payload[8:16])
    l0, declared_len, l2 = struct.unpack_from(">III", setup_payload, 20)

    page_records = records[1:]
    image = b"".join(r[RECORD_HEADER_SIZE:] for r in page_records)

    if strict:
        if product != PRODUCT_ID:
            raise DfuFormatError(f"Product {product!r} != {PRODUCT_ID!r}")
        if l0 != 0 or l2 != 0:
            raise DfuFormatError(f"Unexpected setup length fields: {(l0, declared_len, l2)}")
        if declared_len != len(image):
            raise DfuFormatError(
                f"Declared payload {declared_len:#x} != actual {len(image):#x}"
            )
        if len(image) > MAX_PAYLOAD_BYTES:
            raise DfuFormatError(f"Payload {len(image):#x} exceeds safety limit")
        page_count = len(page_records)
        for idx, rec in enumerate(page_records):
            if record_op(rec) != PAGE_OPERATION:
                raise DfuFormatError(f"Page {idx} opcode {record_op(rec)} != {PAGE_OPERATION}")
            expected_marker = 0xFFFFFFFF if idx == page_count - 1 else idx
            if record_marker(rec) != expected_marker:
                raise DfuFormatError(
                    f"Page {idx} marker {record_marker(rec):#x} != {expected_marker:#x}"
                )
            if not (1 <= rec[0] <= 100):
                raise DfuFormatError(f"Page {idx} progress byte {rec[0]} out of 1..100")

    return BinaInfo(
        product=product,
        version=version,
        declared_length=declared_len,
        image=image,
        record_count=len(records),
    )


def build_bina(image: bytes, version: bytes) -> bytes:
    if not image or len(image) % PAGE_SIZE != 0:
        raise DfuFormatError(f"Image length {len(image):#x} must be a multiple of {PAGE_SIZE}")
    if len(image) > MAX_PAYLOAD_BYTES:
        raise DfuFormatError(f"Image length {len(image):#x} exceeds {MAX_PAYLOAD_BYTES:#x}")
    if len(version) != 8:
        raise DfuFormatError("Version must be exactly 8 ASCII bytes")

    setup_hdr = bytearray(RECORD_HEADER_SIZE)
    setup_hdr[0] = 1
    setup_hdr[2:4] = SETUP_OPERATION.to_bytes(2, "big")
    setup_pay = bytearray(PAGE_SIZE)
    setup_pay[0:8] = invert_bytes(PRODUCT_ID)
    setup_pay[8:16] = invert_bytes(version)
    struct.pack_into(">III", setup_pay, 20, 0, len(image), 0)

    out = [bytes(setup_hdr + setup_pay)]
    page_count = len(image) // PAGE_SIZE
    for idx in range(page_count):
        hdr = bytearray(RECORD_HEADER_SIZE)
        hdr[0] = expected_progress_byte(idx, page_count)
        hdr[2:4] = PAGE_OPERATION.to_bytes(2, "big")
        marker = 0xFFFFFFFF if idx == page_count - 1 else idx
        hdr[12:16] = marker.to_bytes(4, "big")
        out.append(bytes(hdr) + image[idx * PAGE_SIZE : (idx + 1) * PAGE_SIZE])
    return b"".join(out)


def reports_from_bina(bina: bytes) -> Iterator[bytes]:
    for rec in records_from_bina(bina):
        for seq in range(REPORTS_PER_RECORD):
            start = seq * REPORT_DATA_SIZE
            yield bytes((1, seq, 0, 0)) + rec[start : start + REPORT_DATA_SIZE]


class UsbDfu:
    def __init__(self) -> None:
        try:
            import usb.core  # type: ignore
            import usb.util  # type: ignore
        except ImportError as exc:
            raise RuntimeError("PyUSB (python-pyusb) is required for live USB commands") from exc
        self.usb_core = usb.core
        self.usb_util = usb.util
        self.device = None
        self.detached = False

    def __enter__(self) -> "UsbDfu":
        dev = self.usb_core.find(idVendor=VID, idProduct=PID)
        if dev is None:
            raise RuntimeError(
                f"NUX Mighty Plug Pro DFU ({VID:04x}:{PID:04x}) not found. "
                "Enter blue-LED DFU mode (hold PRESET + POWER/RESET) and check udev permissions."
            )
        self.device = dev
        if dev.is_kernel_driver_active(0):
            dev.detach_kernel_driver(0)
            self.detached = True
        self.usb_util.claim_interface(dev, 0)
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        if self.device is None:
            return
        try:
            self.usb_util.release_interface(self.device, 0)
        except Exception:
            pass
        if self.detached:
            try:
                self.device.attach_kernel_driver(0)
            except Exception as err:
                print(f"warning: could not reattach kernel driver: {err}", file=sys.stderr)
        self.usb_util.dispose_resources(self.device)

    def drain(self, timeout_ms: int = 25) -> list[bytes]:
        assert self.device is not None
        out: list[bytes] = []
        while True:
            try:
                out.append(bytes(self.device.read(EP_IN, USB_REPORT_SIZE, timeout=timeout_ms)))
            except self.usb_core.USBTimeoutError:
                return out

    def write_report(self, report: bytes, timeout_ms: int = 15000, retries: int = 8) -> None:
        assert self.device is not None
        if len(report) != USB_REPORT_SIZE:
            raise ValueError("HID report must be 64 bytes")
        last_err: Exception | None = None
        for attempt in range(1, retries + 1):
            try:
                n = self.device.write(EP_OUT, report, timeout=timeout_ms)
                if n == USB_REPORT_SIZE:
                    return
                last_err = RuntimeError(f"short HID write {n}/{USB_REPORT_SIZE}")
            except self.usb_core.USBError as err:
                last_err = err
            if attempt < retries:
                time.sleep(0.01)
        raise RuntimeError(f"HID write failed after {retries} attempts: {last_err}")

    def read_report(self, timeout_ms: int = 1500) -> bytes:
        assert self.device is not None
        return bytes(self.device.read(EP_IN, USB_REPORT_SIZE, timeout=timeout_ms))

    def query_version(self) -> tuple[str, bytes]:
        self.drain()
        self.write_report(bytes((0x56,)) + bytes(USB_REPORT_SIZE - 1))
        resp = self.read_report()
        if len(resp) != USB_REPORT_SIZE:
            raise RuntimeError(f"unexpected response length {len(resp)}")
        text = resp[3:19].split(b"\x00", 1)[0].rstrip(b"\xff").decode("ascii", errors="replace")
        return text, resp


def cmd_inspect(args: argparse.Namespace) -> None:
    data = args.path.read_bytes()
    bina, sections = extract_bina(data)
    info = parse_bina(bina, strict=not args.relaxed)
    print(f"path:            {args.path}")
    print(f"file size:       {len(data):,} ({len(data):#x})")
    print(f"file SHA-256:    {sha256(data)}")
    if sections:
        for s in sections:
            print(f"  section {s.tag.decode():4s}: offset={s.offset:#x} size={s.size:#x}")
    print(f"BINA SHA-256:    {sha256(bina)}")
    print(f"records/pages:   {info.record_count:,} / {info.page_count:,}")
    print(f"product:         {info.product!r}")
    print(f"version:         {info.version!r}")
    print(f"payload size:    {len(info.image):,} ({len(info.image):#x})")
    print(f"payload SHA-256: {sha256(info.image)}")
    print(f"HID reports:     {info.record_count * REPORTS_PER_RECORD:,}")


def cmd_dry_run(args: argparse.Namespace) -> None:
    data = args.path.read_bytes()
    bina, _ = extract_bina(data)
    info = parse_bina(bina)
    count = 0
    first = last = b""
    for rep in reports_from_bina(bina):
        if len(rep) != USB_REPORT_SIZE:
            raise AssertionError("non-64B report")
        if count == 0:
            first = rep
        last = rep
        count += 1
    print(f"BINA SHA-256:    {sha256(bina)}")
    print(f"payload SHA-256: {sha256(info.image)}")
    print(f"HID reports:     {count:,}")
    print(f"first report:    {first.hex()}")
    print(f"last report:     {last.hex()}")
    print("dry-run:         PASS (nothing sent over USB)")


def cmd_query(_args: argparse.Namespace) -> None:
    with UsbDfu() as dev:
        version, resp = dev.query_version()
    print(f"device:          {VID:04x}:{PID:04x}")
    print(f"version text:    {version!r}")
    print(f"raw response:    {resp.hex()}")


def cmd_stream(args: argparse.Namespace) -> None:
    data = args.path.read_bytes()
    bina, _ = extract_bina(data)
    info = parse_bina(bina)
    actual_sha = sha256(bina)
    if not args.execute:
        raise RuntimeError("Refusing to flash without --execute (run dry-run first)")
    if actual_sha != args.confirm_sha256.lower():
        raise RuntimeError(
            f"BINA SHA-256 mismatch: actual {actual_sha} != confirmed {args.confirm_sha256.lower()}"
        )
    total = info.record_count * REPORTS_PER_RECORD
    with UsbDfu() as dev:
        cur_ver, raw = dev.query_version()
        print(f"connected {VID:04x}:{PID:04x}, current version={cur_ver!r} raw[:16]={raw[:16].hex()}")
        if args.expected_device_version and cur_ver != args.expected_device_version:
            raise RuntimeError(
                f"Device version {cur_ver!r} != expected {args.expected_device_version!r}"
            )
        for idx, rep in enumerate(reports_from_bina(bina), 1):
            dev.write_report(rep)
            if idx == total or idx % (REPORTS_PER_RECORD * 64) == 0:
                print(f"\rstreaming {idx:,}/{total:,} ({idx * 100.0 / total:5.1f}%)", end="", flush=True)
        print()
        time.sleep(args.settle_seconds)
        try:
            post_ver, post_raw = dev.query_version()
            print(f"post-stream query: version={post_ver!r} raw[:16]={post_raw[:16].hex()}")
        except Exception as exc:
            print(f"post-stream note: device disconnected/restarted after final record ({exc})")


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest="cmd", required=True)

    pi = sub.add_parser("inspect", help="inspect NUX DFU container or BINA stream")
    pi.add_argument("path", type=Path)
    pi.add_argument("--relaxed", action="store_true")
    pi.set_defaults(func=cmd_inspect)

    pd = sub.add_parser("dry-run", help="validate and expand all 64-byte HID reports offline")
    pd.add_argument("path", type=Path)
    pd.set_defaults(func=cmd_dry_run)

    pq = sub.add_parser("query", help="send non-destructive 0x56 version query to 9527:c157")
    pq.set_defaults(func=cmd_query)

    ps = sub.add_parser("stream", help="stream a SHA-256-verified BINA image to 9527:c157")
    ps.add_argument("path", type=Path)
    ps.add_argument("--execute", action="store_true")
    ps.add_argument("--confirm-sha256", required=True)
    ps.add_argument("--expected-device-version")
    ps.add_argument("--settle-seconds", type=float, default=1.5)
    ps.set_defaults(func=cmd_stream)
    return p


def main(argv: Iterable[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    try:
        args.func(args)
    except (DfuFormatError, RuntimeError, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
