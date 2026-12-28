#!/usr/bin/env python3
"""MightyRig MR01 live USB CDC probe (Ping + GetTelemetry)."""
from __future__ import annotations

import argparse
import struct
import sys
import time
import zlib
from pathlib import Path

import serial


MR01_MAGIC = 0x3130524D
OP_PING = 0x01
OP_GET_TELEMETRY = 0x03


def encode_mr01(opcode: int, seq: int, payload: bytes = b"", flags: int = 0) -> bytes:
    hdr_no_crc = struct.pack("<IBBHI", MR01_MAGIC, opcode, flags, len(payload), seq)
    crc = zlib.crc32(hdr_no_crc + payload) & 0xFFFFFFFF
    return hdr_no_crc + struct.pack("<I", crc) + payload


def decode_mr01(buf: bytes):
    idx = buf.find(b"MR01")
    if idx < 0 or len(buf) - idx < 16:
        return None
    buf = buf[idx:]
    magic, op, flags, length, seq, crc = struct.unpack_from("<IBBHII", buf, 0)
    if len(buf) < 16 + length:
        return None
    payload = buf[16 : 16 + length]
    calc = zlib.crc32(buf[:12] + payload) & 0xFFFFFFFF
    if calc != crc:
        return None
    return op, flags, seq, payload


def find_port() -> str:
    by_id = sorted(Path("/dev/serial/by-id").glob("*MightyRig*"))
    if by_id:
        return str(by_id[0])
    acms = sorted(Path("/dev").glob("ttyACM*"))
    if acms:
        return str(acms[0])
    raise RuntimeError("No MightyRig /dev/ttyACM* device found")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default=None)
    args = ap.parse_args()
    port = args.port or find_port()
    print(f"Opening {port}...")
    with serial.Serial(port, 115200, timeout=1.0) as ser:
        ser.reset_input_buffer()
        ser.write(encode_mr01(OP_PING, 1))
        time.sleep(0.05)
        raw = ser.read(64)
        dec = decode_mr01(raw)
        if not dec:
            raise RuntimeError(f"PING failed, raw={raw.hex()}")
        print(f"PING OK: seq={dec[2]} payload={dec[3]!r}")

        ser.write(encode_mr01(OP_GET_TELEMETRY, 2))
        time.sleep(0.05)
        raw = ser.read(128)
        dec = decode_mr01(raw)
        if not dec:
            raise RuntimeError(f"GetTelemetry failed, raw={raw.hex()}")
        pay = dec[3]
        magic = pay[:4].decode("ascii", errors="replace")
        if magic == "MR03":
            _, arm_hz, uptime_ms, batt_mv, batt_pct, safe_r, attempts, boots, faults, ipsr, pc, cfsr = (
                struct.unpack_from("<4sIIHBBIIIIII", pay, 0)
            )
            print(
                f"TELEMETRY [{magic}]: ARM={arm_hz/1e6:.1f} MHz | uptime={uptime_ms/1000:.2f}s | "
                f"batt={batt_mv} mV ({batt_pct}%) | safe_mode={safe_r} | "
                f"attempts={attempts} total_boots={boots} | faults={faults} (PC={pc:#x} CFSR={cfsr:#x})"
            )
        elif magic == "MR04":
            (
                _, arm_hz, uptime_ms, batt_mv, batt_pct, safe_r,
                preset, scene, looper_st, tuner_ok,
                tuner_hz, tuner_cents, tuner_midi, out_peak,
                cpu_last, cpu_peak, cpu_budget, overruns, faults, fault_pc
            ) = struct.unpack_from("<4sIIHBBBBBBffifIIIIII", pay, 0)
            extra = ""
            if len(pay) >= 68:
                sai_irqs, aflags = struct.unpack_from("<II", pay, 60)
                acks = (aflags >> 8) & 0xFF
                extra = (
                    f" | codec_ok={aflags & 1} ({acks}/21) pll_lock={(aflags >> 2) & 1} "
                    f"nam={(aflags >> 3) & 1} ir={(aflags >> 4) & 1} sai_irqs={sai_irqs}"
                )
            cpu_pct = (cpu_last * 100.0 / cpu_budget) if cpu_budget else 0.0
            peak_pct = (cpu_peak * 100.0 / cpu_budget) if cpu_budget else 0.0
            print(
                f"TELEMETRY [{magic}]: ARM={arm_hz/1e6:.1f} MHz | uptime={uptime_ms/1000:.2f}s | "
                f"CPU={cpu_pct:.1f}% (peak {peak_pct:.1f}%, {cpu_last}/{cpu_budget} cyc) | "
                f"overruns={overruns} | out_peak={out_peak:.3f} | "
                f"preset={preset+1} scene={scene+1} | tuner={tuner_hz:.1f}Hz (ok={tuner_ok}) | "
                f"faults={faults} (PC={fault_pc:#x}){extra}"
            )
        else:
            print(f"TELEMETRY [{magic}]: {len(pay)} bytes, hex={pay.hex()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
