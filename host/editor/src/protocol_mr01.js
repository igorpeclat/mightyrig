// MightyRig MR01 Binary Framing + IEEE CRC-32 + WebSerial Transport & Demo Simulator
// Bit-exact match with firmware/protocol/control_proto.cpp

export const MR01_MAGIC = 0x3130524d; // "MR01" little-endian
export const HEADER_BYTES = 16;

export const Opcode = {
  Ping: 0x01,
  GetInfo: 0x02,
  GetTelemetry: 0x03,
  SetBlockParam: 0x10,
  ToggleBlock: 0x11,
  SelectScene: 0x12,
  GetTuner: 0x13,
  SetGraphTopology: 0x14,
  SetMasterVol: 0x15,
  SetStageFull: 0x16,
  LoadPreset: 0x20,
  SavePreset: 0x21,
  SetLooper: 0x22,
  SetSplitJoin: 0x23,
  UploadNamChunk: 0x30,
  UploadIrChunk: 0x31,
  EnterSafeMode: 0x7e,
  Error: 0xff,
};

export function crc32IEEE(bytes) {
  let crc = 0xffffffff;
  for (let i = 0; i < bytes.length; i++) {
    crc ^= bytes[i];
    for (let b = 0; b < 8; b++) {
      crc = (crc >>> 1) ^ (0xedb88320 & -(crc & 1));
    }
  }
  return (~crc) >>> 0;
}

export function encodeMR01(opcode, seq, payload = new Uint8Array(0), flags = 0) {
  const out = new Uint8Array(HEADER_BYTES + payload.length);
  const dv = new DataView(out.buffer);
  dv.setUint32(0, MR01_MAGIC, true);
  dv.setUint8(4, opcode);
  dv.setUint8(5, flags);
  dv.setUint16(6, payload.length, true);
  dv.setUint32(8, seq >>> 0, true);
  out.set(payload, HEADER_BYTES);

  // CRC over header[0..11] + payload[0..len-1]
  const crcInput = new Uint8Array(12 + payload.length);
  crcInput.set(out.subarray(0, 12), 0);
  crcInput.set(payload, 12);
  dv.setUint32(12, crc32IEEE(crcInput), true);
  return out;
}

export function decodeMR01(buf) {
  if (buf.length < HEADER_BYTES) return null;
  const dv = new DataView(buf.buffer, buf.byteOffset, buf.byteLength);
  if (dv.getUint32(0, true) !== MR01_MAGIC) return null;
  const opcode = dv.getUint8(4);
  const flags = dv.getUint8(5);
  const length = dv.getUint16(6, true);
  const seq = dv.getUint32(8, true);
  const expectedCrc = dv.getUint32(12, true);
  if (buf.length < HEADER_BYTES + length) return null;

  const payload = buf.subarray(HEADER_BYTES, HEADER_BYTES + length);
  const crcInput = new Uint8Array(12 + length);
  crcInput.set(buf.subarray(0, 12), 0);
  crcInput.set(payload, 12);
  if (crc32IEEE(crcInput) !== expectedCrc) return null;

  return { opcode, flags, length, seq, payload, consumed: HEADER_BYTES + length };
}

export class MightyRigTransport {
  constructor() {
    this.mode = "demo"; // "usb" | "demo"
    this.port = null;
    this.reader = null;
    this.writer = null;
    this.seq = 1;
    this.rxBuf = new Uint8Array(0);
    this.pending = new Map();
    this.demoState = {
      armHz: 996000000,
      uptimeStart: performance.now(),
      batteryMv: 4060,
      batteryPct: 86,
      safeModeReason: 0,
      activePreset: 0,
      activeScene: 0,
      looperState: 0,
      faultCount: 0,
      lastFaultPc: 0,
    };
  }

  async connectUSB() {
    if (!("serial" in navigator)) {
      throw new Error("WebSerial indisponível neste navegador. Use Chromium/Chrome ou modo Demo.");
    }
    this.port = await navigator.serial.requestPort({
      filters: [{ usbVendorId: 0x1209, usbProductId: 0x4d52 }],
    });
    await this.port.open({ baudRate: 115200 });
    this.writer = this.port.writable.getWriter();
    this.reader = this.port.readable.getReader();
    this.mode = "usb";
    this._readLoop();
    const pong = await this.send(Opcode.Ping);
    return pong;
  }

  async disconnect() {
    this.mode = "demo";
    try { if (this.reader) await this.reader.cancel(); } catch (_) {}
    try { if (this.writer) this.writer.releaseLock(); } catch (_) {}
    try { if (this.port) await this.port.close(); } catch (_) {}
    this.port = this.reader = this.writer = null;
  }

  async _readLoop() {
    while (this.mode === "usb" && this.reader) {
      try {
        const { value, done } = await this.reader.read();
        if (done) break;
        if (!value) continue;
        const merged = new Uint8Array(this.rxBuf.length + value.length);
        merged.set(this.rxBuf, 0);
        merged.set(value, this.rxBuf.length);
        this.rxBuf = merged;

        while (this.rxBuf.length >= HEADER_BYTES) {
          // Find full 4-byte "MR01" header magic so stray 'M' bytes never stall the parser
          let idx = -1;
          for (let i = 0; i <= this.rxBuf.length - 4; i++) {
            if (this.rxBuf[i] === 0x4d && this.rxBuf[i + 1] === 0x52 &&
                this.rxBuf[i + 2] === 0x30 && this.rxBuf[i + 3] === 0x31) {
              idx = i;
              break;
            }
          }
          if (idx < 0) {
            this.rxBuf = this.rxBuf.subarray(Math.max(0, this.rxBuf.length - 3));
            break;
          }
          if (idx > 0) this.rxBuf = this.rxBuf.subarray(idx);
          if (this.rxBuf.length < HEADER_BYTES) break;
          const dv = new DataView(this.rxBuf.buffer, this.rxBuf.byteOffset, this.rxBuf.byteLength);
          const expectedLen = dv.getUint16(6, true);
          if (expectedLen > 512) { this.rxBuf = this.rxBuf.subarray(4); continue; }
          if (this.rxBuf.length < HEADER_BYTES + expectedLen) break;
          const frame = decodeMR01(this.rxBuf);
          if (!frame) { this.rxBuf = this.rxBuf.subarray(4); continue; }
          this.rxBuf = this.rxBuf.subarray(frame.consumed);
          const resolver = this.pending.get(frame.seq);
          if (resolver) {
            this.pending.delete(frame.seq);
            resolver(frame);
          }
        }
      } catch (_) {
        break;
      }
    }
  }

  async send(opcode, payload = new Uint8Array(0)) {
    const seq = this.seq++;
    if (this.mode === "demo") {
      return this._demoRespond(opcode, seq, payload);
    }
    const wire = encodeMR01(opcode, seq, payload);
    await this.writer.write(wire);
    return new Promise((resolve, reject) => {
      const t = setTimeout(() => {
        this.pending.delete(seq);
        reject(new Error(`Timeout MR01 opcode 0x${opcode.toString(16)}`));
      }, 600);
      this.pending.set(seq, (frame) => {
        clearTimeout(t);
        resolve(frame);
      });
    });
  }

  _demoRespond(opcode, seq, payload) {
    const d = this.demoState;
    if (opcode === Opcode.Ping) {
      return { opcode, seq, payload: new Uint8Array([80, 79, 78, 71]) };
    }
    if (opcode === Opcode.SelectScene && payload.length >= 1) {
      d.activeScene = payload[0] & 3;
      return { opcode, seq, payload: new Uint8Array([d.activeScene]) };
    }
    if (opcode === Opcode.LoadPreset && payload.length >= 1) {
      d.activePreset = payload[0] & 31;
      return { opcode, seq, payload: new Uint8Array([d.activePreset]) };
    }
    if (opcode === Opcode.SavePreset) {
      return { opcode, seq, payload: new Uint8Array([1]) };
    }
    if (opcode === Opcode.SetLooper && payload.length >= 1) {
      const map = [0, 1, 2, 3, 4];
      d.looperState = map[payload[0]] ?? 0;
      return { opcode, seq, payload: new Uint8Array([d.looperState]) };
    }
    if (opcode === Opcode.UploadNamChunk) {
      return { opcode, seq, payload: new Uint8Array([1, 1]) };
    }
    if (opcode === Opcode.UploadIrChunk) {
      return { opcode, seq, payload: new Uint8Array([1, 0x00, 0x08]) };
    }
    if (opcode === Opcode.GetTelemetry) {
      const t = (performance.now() - d.uptimeStart) / 1000;
      const buf = new ArrayBuffer(60);
      const dv = new DataView(buf);
      dv.setUint32(0, 0x3430524d, true); // "MR04"
      dv.setUint32(4, d.armHz, true);
      dv.setUint32(8, Math.floor(t * 1000), true);
      dv.setUint16(12, d.batteryMv, true);
      dv.setUint8(14, d.batteryPct);
      dv.setUint8(15, d.safeModeReason);
      dv.setUint8(16, d.activePreset);
      dv.setUint8(17, d.activeScene);
      dv.setUint8(18, d.looperState);
      dv.setUint8(19, 1); // tuner valid
      const cents = Math.sin(t * 1.4) * 3.5;
      dv.setFloat32(20, 440 * Math.pow(2, cents / 1200), true);
      dv.setFloat32(24, cents, true);
      dv.setInt32(28, 69, true); // A4
      dv.setFloat32(32, 0.25 + 0.12 * Math.abs(Math.sin(t * 2.7)), true);
      dv.setUint32(36, 48500 + Math.floor(Math.sin(t * 3) * 1800), true);
      dv.setUint32(40, 56200, true);
      dv.setUint32(44, 166000, true); // 996 MHz / 6000 blocks/s
      dv.setUint32(48, 0, true);
      dv.setUint32(52, d.faultCount, true);
      dv.setUint32(56, d.lastFaultPc, true);
      return { opcode, seq, payload: new Uint8Array(buf) };
    }
    return { opcode, seq, payload: new Uint8Array([1]) };
  }
}

export function parseTelemetry(payload) {
  if (!payload || payload.length < 44) return null;
  const dv = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
  const magic = dv.getUint32(0, true);
  if (magic === 0x3330524d) {
    // Phase 3 Silent Bring-Up ("MR03")
    return {
      mode: "MR03 Silent Bring-Up",
      armHz: dv.getUint32(4, true),
      uptimeMs: dv.getUint32(8, true),
      batteryMv: dv.getUint16(12, true),
      batteryPct: dv.getUint8(14),
      safeModeReason: dv.getUint8(15),
      bootAttempts: dv.getUint32(16, true),
      totalBoots: dv.getUint32(20, true),
      faultCount: dv.getUint32(24, true),
      lastFaultPc: dv.getUint32(32, true),
      cpuPct: 0,
      outputPeak: 0,
      overruns: 0,
      tuner: { valid: false, hz: 0, cents: 0, midi: 69 },
    };
  }
  const cpuLast = dv.getUint32(36, true);
  const cpuPeak = dv.getUint32(40, true);
  const cpuBudget = dv.getUint32(44, true) || 166000;
  const saiIrqCount = payload.length >= 68 ? dv.getUint32(60, true) : 0;
  const audioFlags = payload.length >= 68 ? dv.getUint32(64, true) : 0;
  return {
    mode: "MR04 Full Standalone",
    armHz: dv.getUint32(4, true),
    uptimeMs: dv.getUint32(8, true),
    batteryMv: dv.getUint16(12, true),
    batteryPct: dv.getUint8(14),
    safeModeReason: dv.getUint8(15),
    activePreset: dv.getUint8(16),
    activeScene: dv.getUint8(17),
    looperState: dv.getUint8(18),
    tuner: {
      valid: dv.getUint8(19) !== 0,
      hz: dv.getFloat32(20, true),
      cents: dv.getFloat32(24, true),
      midi: dv.getInt32(28, true),
    },
    outputPeak: dv.getFloat32(32, true),
    cpuPct: Math.min(100, (cpuLast / cpuBudget) * 100),
    cpuPeakPct: Math.min(100, (cpuPeak / cpuBudget) * 100),
    overruns: dv.getUint32(48, true),
    faultCount: dv.getUint32(52, true),
    lastFaultPc: dv.getUint32(56, true),
    saiIrqCount,
    audioFlags,
  };
}
