# MightyRig

**100% standalone, clean-room open-source bare-metal C/C++20 firmware and WebSerial editor for the NUX Mighty Plug Pro (MP-3) — NXP MIMXRT1176 Cortex-M7 @ 996 MHz + AK4619.**

> **Experimental Project — Read [DISCLAIMER.md](DISCLAIMER.md) before flashing.**
> MightyRig is an independent open-source project licensed under the [MIT License](LICENSE). It is **not** affiliated with Cherub Technology / NUX and distributes **zero** proprietary binaries or factory assets (see [NOTICE](NOTICE)).

---

## Highlights & Architecture

MightyRig replaces the application payload while leaving the factory DFU bootloader (`0x30000000–0x3003FFFF`) completely untouched, so you can always recover to official stock firmware in blue-LED DFU mode (`PRESET + POWER`).

- **Zero-dependency freestanding C++20 firmware** (`-ffreestanding -nostdinc++`, zero heap/libc/libm, deterministic hard-real-time audio).
- **16-block configurable DSP graph** (`48 kHz`, 8-frame ping-pong DMA = `166.7 µs` block):
  - **NAM A2 Lite** neural amp engine (WaveNet dilated Conv1D) + **Cab IR** convolver (up to 85 ms)
  - **Whammy / Pitch Shifter** (±24 semitones with expression ramp & rise/fall slew)
  - **Dual Stereo Delay** (up to 2000 ms, ping-pong, **Freeze**, 4 s spillover)
  - **5-Mode Reverb** (Hall, Plate, Spring, **Cloud**, **Shimmer** + **Freeze**)
  - **Smart Noise Gate**, **Compressor**, **5 Overdrive/Distortion models** (TS9, Klon, BD-2, RAT, Big Muff), **5-Band EQ**, **Modulation** (Chorus, Flanger, Phaser, Tremolo), **AutoWah**
  - **Chromatic YIN Tuner** & **IMA-ADPCM RAM Looper**
  - **4 Seamless Scenes per Preset** with tail spillover
- **Safety-First Embedded Design**:
  - **Gate S1/S2 Post-Link ELF Auditor** ([host/tools/post_link_audit.py](host/tools/post_link_audit.py)) verifying stock MSP (`0x20036000`), vector table, ITCM ceiling, non-cacheable DMA placement above NXP Boot ROM RAM (`0x20240000–0x2024FFFF`), and zero heap/dynamic constructors.
  - **3-Boot Guard & Crash Journal** in `.noinit.guard`: 3 consecutive crashes or holding `PRESET` at boot enters **Safe Mode** (audio muted, orange LED, USB telemetry online).
  - **Atomic Dual-Copy A/B Preset Storage** with IEEE CRC-32 via NXP Boot ROM FlexSPI API + mandatory post-program readback verification (strictly confined to `0x30200000–0x30EFFFFF`).
  - **Hardware anti-pop protection**: analog mute engaged at boot, 20 ms linear unmute ramp, hard `±0.98` soft limiter.
- **Native ChipIdea USB_OTG1 CDC-ACM (`MR01` binary CRC-32 protocol)** + **Browser WebSerial Editor** ([host/editor/](host/editor/)).

---

## Project Layout

```text
firmware/
  boot/       # Startup vectors, watchdog disarm, MPU/cache, 3-boot guard, linker scripts
  bsp/        # MIMXRT1176 GPIO/UI, USB_OTG1 CDC-ACM, AK4619 I2C, SAI1+eDMA0, FlexSPI ROM API
  common/     # Freestanding math & ABI helpers (zero libc/libm)
  dsp/        # NAM A2 Lite, Cab IR, Whammy, Dual Delay, Reverb, Drives/EQ/Mod, Tuner, Looper, Graph
  protocol/   # MR01 IEEE CRC-32 framed binary control & telemetry protocol
  storage/    # Dual-copy A/B atomic preset bank
  app/        # Phase 3 silent bring-up (diag_silent_main) & Phase 4 full firmware (mightyrig_full_main)
host/
  tools/      # mp3_dfu.py, post_link_audit.py, pack_nux_container.py, mr01_probe.py, offline renderer
  editor/     # Zero-build HTML/CSS/JS WebSerial editor + Demo Simulator + Stage View
tests/
  host/       # C++20 unit, DSP, protocol, and 69-point power-cut storage tests (ASan + UBSan)
  oracles/    # NumPy golden reference verification for DSP modules
  regression/ # DFU container & post-link audit safety gate tests
```

---

## Building & Running Tests (Linux)

### Prerequisites
- `clang` / `clang++`, `lld`, `llvm-objcopy`, `cmake`, `ninja`
- `python3`, `pyserial`, `pyusb` (or `hidapi` for DFU), `numpy` (for DSP oracles)

### 1. Host Unit Tests (ASan + UBSan) & Regression Gates

```bash
cmake -S . -B build/host -G Ninja -DMIGHTYRIG_BUILD_HOST_TESTS=ON
cmake --build build/host -j
ctest --test-dir build/host --output-on-failure

python3 tests/regression/test_phase1_tools.py
python3 tests/oracles/run_all_oracles.py
```

### 2. Cross-Compile ARM Cortex-M7 Firmware, Audit & Pack

```bash
cmake -S . -B build/arm -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/arm-cortex-m7.cmake
cmake --build build/arm --target mightyrig_full.elf -j

python3 host/tools/pack_nux_container.py \
  build/arm/mightyrig_full.elf \
  -o build/arm/out \
  --max-itcm-bytes 151552 \
  --version MR040002
```

`pack_nux_container.py` automatically runs `post_link_audit.py` and refuses to generate a `.bina` image if any safety gate fails.

---

## Flashing & Stock Recovery

> **Warning:** Always remove headphones and lower volume before testing a new build. See [DISCLAIMER.md](DISCLAIMER.md).

### Enter Blue-LED DFU Mode (`9527:c157`)
1. Connect the pedal to your computer over USB.
2. Hold **`PRESET` + `POWER`** until the LED turns solid blue.
3. Verify DFU detection (read-only):

```bash
python3 host/tools/mp3_dfu.py query
```

### Flash MightyRig (`--execute` + SHA-256 confirmation required)

```bash
# Inspect SHA-256 from build/arm/out/mightyrig_full.manifest.json, then:
python3 -u host/tools/mp3_dfu.py stream \
  build/arm/out/mightyrig_full.bina \
  --execute \
  --confirm-sha256 <BINA_SHA256_FROM_MANIFEST>
```

After streaming completes, unplug USB, power off (`PRESET + RESET`), power on with `POWER`, reconnect USB, and verify live telemetry:

```bash
python3 host/tools/mr01_probe.py
```

### Return to Official Factory Firmware
Download the official `MP3_OR_V3.0.5.bin` firmware directly from NUX, enter blue-LED DFU mode (`PRESET + POWER`), and stream it with `mp3_dfu.py stream <path/to/MP3_OR_V3.0.5.bin> --execute --confirm-sha256 <SHA256>` (or use the official NUX Device Updater).

---

## Running the WebSerial Editor

```bash
python3 -m http.server 8765 --directory host/editor
```

Open `http://127.0.0.1:8765` in Chromium/Chrome (WebSerial enabled) and click **Conectar USB (WebSerial)**. Without hardware connected, the editor runs in **Demo Simulator** mode.

---

## Current Status & Roadmap

- [x] **Phase 1 (Gate G0)**: Byte-exact DFU tool & live stock V3.0.5 restore verified on silicon
- [x] **Phase 2**: Freestanding C++20 DSP suite, atomic A/B storage, `MR01` protocol, ASan/UBSan + NumPy oracles
- [x] **Phase 3 (Gate G2)**: Standalone MIMXRT1176 bare-metal boot (`996 MHz`) + native `USB_OTG1` CDC-ACM live on silicon
- [x] **Phase 4a (Gate G3 — Live Audio Verified on Silicon!)**: `AK4619` (`21/21` ACK), `AUDIO_PLL` lock (`393.216 MHz`), `SAI1`/`eDMA0` TDM4 `48 kHz` (`6,000 IRQs/s`, `~3.6% CPU`, `0 overruns`, `0 faults`), live guitar audio + YIN tuner (down to `38.5 Hz` baritone) + 4 scenes + WebSerial Editor + native 1.5s `POWER`-hold shutdown
- [ ] **Phase 4b**: Real `.nam` A2 Lite & `.wav` Cab IR upload over USB CDC + FlexSPI atomic A/B preset persistence validation + live graph topology sync (`SetGraphTopology`)
- [ ] **Phase 5**: USB Audio (UAC2 48 kHz 24-bit) & USB MIDI endpoints + physical `VOL+`/`VOL-` buttons
- [ ] **Phase 6**: Bluetooth (`LPUART6` BLE MIDI + BT Audio mix)

---

## License & Legal

- Licensed under the **MIT License** — see [LICENSE](LICENSE).
- Third-party attributions & trademark notices — see [NOTICE](NOTICE).
- Hardware & hearing safety terms — see [DISCLAIMER.md](DISCLAIMER.md).
