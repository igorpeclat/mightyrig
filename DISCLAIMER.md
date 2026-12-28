# Safety Disclaimer & Terms of Use

> **READ CAREFULLY BEFORE BUILDING OR FLASHING THIS FIRMWARE.**

## 1. Use Entirely at Your Own Risk

MightyRig is experimental, independent open-source bare-metal firmware provided
**"AS IS"**, without warranty of any kind, express or implied (see [LICENSE](LICENSE)).

Flashing custom firmware onto embedded hardware carries inherent risks,
including temporary or permanent device malfunction ("bricking"), data loss,
battery management issues, or unexpected audio output. **You assume full
responsibility** for any outcome on your hardware.

## 2. Hearing & Equipment Safety Warning

Because MightyRig drives the hardware audio codec (`AK4619`) and headphone
amplifier directly:

- **ALWAYS remove headphones from your ears and turn output volume down**
  before powering on a newly flashed build or testing DSP changes.
- Verify live telemetry (`codec_ok=1`, `pll_lock=1`, `overruns=0`, `faults=0`)
  and safe output levels before putting headphones on.
- Although the firmware enforces startup analog mute, a 20 ms linear unmute
  fade-in, and a hard `±0.98` soft limiter, bugs in experimental builds can
  still produce loud clicks, noise, or DC pops.

## 3. Bootloader & Recovery Safety

- MightyRig is designed **never** to overwrite the factory DFU bootloader
  region (`0x30000000–0x3003FFFF`) and enforces post-link ELF checks
  (`host/tools/post_link_audit.py`) before packing any `.bina` container.
- All FlexSPI NOR flash writes are strictly restricted to the user storage area
  (`0x30200000–0x30EFFFFF`) via the NXP Boot ROM API with mandatory readback
  verification.
- Before flashing MightyRig, always keep a verified copy of the official stock
  firmware downloaded from the manufacturer's website so you can return to
  factory firmware via blue-LED DFU mode (`PRESET + POWER` while connected over
  USB).

## 4. Warranty & Non-Affiliation

Installing third-party firmware may void your manufacturer warranty. This
project is not affiliated with, endorsed by, or supported by Cherub Technology
Co., Ltd. (NUX), NXP Semiconductors, or AKM.
