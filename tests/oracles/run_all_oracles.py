#!/usr/bin/env python3
"""Numerical DSP golden oracles (NumPy FFT, delay timing, Cloud Freeze stability)."""

import argparse
import subprocess
import tempfile
import wave
from pathlib import Path
import numpy as np


def read_wav_stereo(path: Path):
    with wave.open(str(path), "rb") as w:
        sr = w.getframerate()
        raw = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(np.float32) / 32768.0
    return sr, raw[0::2], raw[1::2]


def run_oracles(build_dir: Path):
    renderer = build_dir / "mightyrig_render"
    assert renderer.is_file(), f"Missing {renderer}"

    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)

        # 1. Whammy +12 semitones: 440 Hz input -> FFT peak must land at 880 Hz (±15 Hz)
        whammy_wav = tmp / "whammy.wav"
        subprocess.run([str(renderer), "whammy", str(whammy_wav)], check=True)
        sr, l, _ = read_wav_stereo(whammy_wav)
        seg = l[sr // 2 : sr] * np.hanning(sr // 2)
        freqs = np.fft.rfftfreq(len(seg), 1.0 / sr)
        peak_hz = float(freqs[np.argmax(np.abs(np.fft.rfft(seg)))])
        print(f"Oracle Whammy +12st (440 Hz -> peak): {peak_hz:.2f} Hz")
        assert abs(peak_hz - 880.0) < 15.0, f"Expected ~880 Hz, got {peak_hz:.2f} Hz"

        # 2. Dual Delay: click at 50 ms, L delay=250 ms (echo at 300 ms), R delay=375 ms (echo at 425 ms)
        dly_wav = tmp / "dual_delay.wav"
        subprocess.run([str(renderer), "dual_delay", str(dly_wav)], check=True)
        sr, l, r = read_wav_stereo(dly_wav)
        # Search after dry click (t > 100 ms) for first echo peak in L and R
        start = int(0.10 * sr)
        end = int(0.55 * sr)
        peak_l_ms = (start + int(np.argmax(np.abs(l[start:end])))) * 1000.0 / sr
        peak_r_ms = (start + int(np.argmax(np.abs(r[start:end])))) * 1000.0 / sr
        print(f"Oracle Dual Delay echoes: L={peak_l_ms:.1f} ms (exp ~300 ms), R={peak_r_ms:.1f} ms (exp ~425 ms)")
        assert abs(peak_l_ms - 300.0) < 12.0, f"L echo {peak_l_ms} ms"
        assert abs(peak_r_ms - 425.0) < 12.0, f"R echo {peak_r_ms} ms"

        # 3. Cloud Freeze: silence input after 0.5 s, tail at 1.5..2.0 s must remain steady & non-clipping
        frz_wav = tmp / "cloud_freeze.wav"
        subprocess.run([str(renderer), "cloud_freeze", str(frz_wav)], check=True)
        sr, l, r = read_wav_stereo(frz_wav)
        rms_late = float(np.sqrt(np.mean(l[int(1.5 * sr) :] ** 2)))
        peak_all = float(np.max(np.abs(l)))
        print(f"Oracle Cloud Freeze late RMS (1.5-2.0s): {rms_late:.4f}, peak: {peak_all:.4f}")
        assert rms_late > 0.02 and peak_all <= 0.995, f"Freeze out of bounds: rms={rms_late}, peak={peak_all}"

    print("ALL DSP GOLDEN ORACLES PASSED!")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", type=Path, required=True)
    args = ap.parse_args()
    run_oracles(args.build_dir)
