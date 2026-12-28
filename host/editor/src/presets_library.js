// MightyRig Preset Library (Baritone-Ready Signature Rigs) + TONE3000 NAM A2 Lite & WAV IR Loaders + UltraRig Converter

export const NAM_A2_LITE_WEIGHTS = 1871;
export const CAB_IR_MAX_TAPS = 4096;
export const TARGET_SAMPLE_RATE = 48000;

export const SIGNATURE_PRESETS = [
  {
    id: "lettieri-baritone",
    presetName: "Mark Lettieri Baritone",
    bpm: 102,
    inputHpfHz: 35,
    masterDb: 6.0,
    sceneNames: ["S1 Pocket Clean", "S2 Snarky Wah", "S3 Melody Grit", "S4 PolyBlue Sub"],
    blocks: [
      { type: 2,  enabled: true,  subtype: 0, flags: 0, p: [-64, 24, 75, 0, 0, 0, 0, 0] },
      { type: 3,  enabled: true,  subtype: 0, flags: 0, p: [-24, 4.5, 6, 120, 5.5, 0.82, 0, 0] },
      { type: 11, enabled: false, subtype: 0, flags: 1, p: [-12, 1.0, 25, 35, 0.55, 1.0, 28, 0] },
      { type: 10, enabled: false, subtype: 0, flags: 0, p: [0.72, 180, 2600, 0.65, 120, 0.88, 0, 0] },
      { type: 5,  enabled: false, subtype: 1, flags: 4, p: [0.42, 0.62, 2.5, 0.25, 0, 0, 0, 0] },
      { type: 6,  enabled: false, subtype: 0, flags: 0, p: [0, 2.0, 0, 0, 0, 0, 0, 0] },
      { type: 7,  enabled: false, subtype: 0, flags: 0, p: [1.0, 0, 40, 0, 0, 0, 0, 0] },
      { type: 8,  enabled: true,  subtype: 0, flags: 0, p: [-1.0, -3.0, 2.5, 2.0, 1.0, 0, 0, 0] },
      { type: 13, enabled: false, subtype: 0, flags: 1, p: [130, 260, 0.28, 0.24, 5200, 0, 0, 0] },
      { type: 14, enabled: true,  subtype: 1, flags: 1, p: [0.48, 0.46, 6500, 0.22, 0.15, 0.0, 0, 0] },
    ],
    // bits: 0=Gate,1=Comp,2=Whammy(-12st),3=AutoWah,4=Klon,5=NAM,6=IR,7=EQ,8=Delay,9=Plate
    sceneMasks: [0x283, 0x28B, 0x393, 0x397],
  },
  {
    id: "john-mayer-blues",
    presetName: "John Mayer Blues Rock",
    bpm: 84,
    inputHpfHz: 40,
    masterDb: 6.0,
    sceneNames: ["S1 Blackface", "S2 Edge TS9", "S3 Gravity Lead", "S4 Slow Dancing"],
    blocks: [
      { type: 2,  enabled: true,  subtype: 0, flags: 0, p: [-64, 20, 90, 0, 0, 0, 0, 0] },
      { type: 3,  enabled: true,  subtype: 0, flags: 0, p: [-20, 2.5, 14, 180, 3.0, 0.65, 0, 0] },
      { type: 5,  enabled: false, subtype: 0, flags: 4, p: [0.35, 0.58, 2.5, 0.18, 0, 0, 0, 0] },
      { type: 6,  enabled: false, subtype: 0, flags: 0, p: [0, 1.5, 0, 0, 0, 0, 0, 0] },
      { type: 7,  enabled: false, subtype: 0, flags: 0, p: [1.0, 0, 45, 0, 0, 0, 0, 0] },
      { type: 8,  enabled: true,  subtype: 0, flags: 0, p: [0.5, -1.5, 2.5, 1.5, 0.5, 0, 0, 0] },
      { type: 13, enabled: false, subtype: 0, flags: 1, p: [360, 540, 0.34, 0.26, 4200, 0, 0, 0] },
      { type: 14, enabled: true,  subtype: 2, flags: 1, p: [0.58, 0.62, 5400, 0.32, 0.18, 0.0, 0, 0] },
    ],
    // bits: 0=Gate,1=Comp,2=TS9,3=NAM,4=IR,5=EQ,6=Delay,7=Spring
    sceneMasks: [0xA3, 0xA5, 0xE7, 0xE5],
  },
  {
    id: "neo-soul-velvet",
    presetName: "Neo-Soul Velvet",
    bpm: 88,
    inputHpfHz: 38,
    masterDb: 6.0,
    sceneNames: ["S1 Velvet Clean", "S2 Warm BD-2", "S3 Pocket Wah", "S4 Shimmer Pad"],
    blocks: [
      { type: 2,  enabled: true,  subtype: 0, flags: 0, p: [-64, 22, 85, 0, 0, 0, 0, 0] },
      { type: 3,  enabled: true,  subtype: 0, flags: 0, p: [-24, 4.0, 10, 160, 4.5, 0.78, 0, 0] },
      { type: 10, enabled: false, subtype: 0, flags: 0, p: [0.62, 220, 2200, 0.55, 140, 0.72, 0, 0] },
      { type: 5,  enabled: false, subtype: 2, flags: 4, p: [0.28, 0.52, 1.5, 0.35, 0, 0, 0, 0] },
      { type: 6,  enabled: false, subtype: 0, flags: 0, p: [0, 1.0, 0, 0, 0, 0, 0, 0] },
      { type: 7,  enabled: false, subtype: 0, flags: 0, p: [1.0, 0, 45, 0, 0, 0, 0, 0] },
      { type: 9,  enabled: true,  subtype: 0, flags: 1, p: [0.65, 0.45, 0.38, 0, 0, 0, 0, 0] },
      { type: 13, enabled: false, subtype: 0, flags: 1, p: [340, 510, 0.38, 0.28, 4600, 0, 0, 0] },
      { type: 14, enabled: true,  subtype: 3, flags: 1, p: [0.76, 0.78, 5600, 0.38, 0.42, 0.18, 0, 0] },
    ],
    // bits: 0=Gate,1=Comp,2=Wah,3=BD2,4=NAM,5=IR,6=Chorus,7=Delay,8=Cloud
    sceneMasks: [0x143, 0x14B, 0x1C7, 0x1C3],
  },
  {
    id: "blues-reggae-dub",
    presetName: "Blues-Reggae Dub",
    bpm: 78,
    inputHpfHz: 45,
    masterDb: 6.0,
    sceneNames: ["S1 Crisp Skank", "S2 Dub Delay", "S3 Blues Solo", "S4 Dub Freeze"],
    blocks: [
      { type: 2,  enabled: true,  subtype: 0, flags: 0, p: [-62, 24, 70, 0, 0, 0, 0, 0] },
      { type: 3,  enabled: true,  subtype: 0, flags: 0, p: [-22, 3.5, 8, 120, 4.0, 0.75, 0, 0] },
      { type: 5,  enabled: false, subtype: 2, flags: 4, p: [0.46, 0.48, 2.5, 0.22, 0, 0, 0, 0] },
      { type: 6,  enabled: false, subtype: 0, flags: 0, p: [0, 1.5, 0, 0, 0, 0, 0, 0] },
      { type: 7,  enabled: false, subtype: 0, flags: 0, p: [1.0, 0, 40, 0, 0, 0, 0, 0] },
      { type: 8,  enabled: true,  subtype: 0, flags: 0, p: [-3.5, -1.5, 1.5, 3.0, 1.5, 0, 0, 0] },
      { type: 9,  enabled: false, subtype: 2, flags: 1, p: [0.45, 0.65, 0.45, 0.35, 0, 0, 0, 0] },
      { type: 13, enabled: false, subtype: 0, flags: 1, p: [385, 575, 0.58, 0.42, 3100, 0, 0, 0] },
      { type: 14, enabled: true,  subtype: 2, flags: 1, p: [0.68, 0.74, 4800, 0.38, 0.20, 0.0, 0, 0] },
    ],
    // bits: 0=Gate,1=Comp,2=BD2,3=NAM,4=IR,5=EQ,6=Phaser,7=DubDelay,8=Spring
    sceneMasks: [0x123, 0x1E3, 0x1A5, 0x1A3],
  },
  {
    id: "math-rock-sparkle",
    presetName: "Math Rock Sparkle",
    bpm: 136,
    inputHpfHz: 40,
    masterDb: 6.0,
    sceneNames: ["S1 Tap Clean", "S2 Klon Chime", "S3 Dual Tap", "S4 Octave +12"],
    blocks: [
      { type: 2,  enabled: true,  subtype: 0, flags: 0, p: [-62, 26, 65, 0, 0, 0, 0, 0] },
      { type: 3,  enabled: true,  subtype: 0, flags: 0, p: [-28, 6.0, 4, 110, 6.5, 0.88, 0, 0] },
      { type: 11, enabled: false, subtype: 0, flags: 1, p: [12, 1.0, 30, 40, 0.50, 0, 28, 0] },
      { type: 5,  enabled: false, subtype: 1, flags: 4, p: [0.36, 0.72, 2.0, 0.32, 0, 0, 0, 0] },
      { type: 6,  enabled: false, subtype: 0, flags: 0, p: [0, 2.0, 0, 0, 0, 0, 0, 0] },
      { type: 7,  enabled: false, subtype: 0, flags: 0, p: [1.0, 0, 35, 0, 0, 0, 0, 0] },
      { type: 8,  enabled: true,  subtype: 0, flags: 0, p: [-1.5, -2.0, 1.0, 3.0, 3.0, 0, 0, 0] },
      { type: 13, enabled: false, subtype: 0, flags: 1, p: [220, 330, 0.36, 0.32, 6800, 0, 0, 0] },
      { type: 14, enabled: true,  subtype: 1, flags: 1, p: [0.55, 0.58, 8200, 0.28, 0.25, 0.0, 0, 0] },
    ],
    // bits: 0=Gate,1=Comp,2=Whammy(+12),3=Klon,4=NAM,5=IR,6=EQ,7=Delay,8=Plate
    sceneMasks: [0x143, 0x14B, 0x1CB, 0x1C7],
  },
  {
    id: "ambient-whammy",
    presetName: "Ambient Whammy Rig",
    bpm: 120,
    inputHpfHz: 35,
    masterDb: 6.0,
    sceneNames: ["S1 Clean", "S2 Crunch", "S3 Whammy", "S4 Cloud"],
    blocks: [
      { type: 2,  enabled: true,  subtype: 0, flags: 0, p: [-62, 24, 80, 0, 0, 0, 0, 0] },
      { type: 11, enabled: false, subtype: 0, flags: 1, p: [12, 1.0, 60, 80, 0.70, 0, 28, 0] },
      { type: 5,  enabled: false, subtype: 1, flags: 4, p: [0.45, 0.55, 2, 0.20, 0, 0, 0, 0] },
      { type: 6,  enabled: false, subtype: 0, flags: 0, p: [0, 3, 0, 0, 0, 0, 0, 0] },
      { type: 7,  enabled: false, subtype: 0, flags: 0, p: [1.0, 0, 40, 0, 0, 0, 0, 0] },
      { type: 13, enabled: false, subtype: 0, flags: 1, p: [300, 450, 0.42, 0.35, 4800, 0, 0, 0] },
      { type: 14, enabled: false, subtype: 3, flags: 1, p: [0.82, 0.84, 5200, 0.45, 0.45, 0.20, 0, 0] },
    ],
    sceneMasks: [0x01, 0x25, 0x27, 0x61],
  },
];

/**
 * Tolerant JSON parser for .nam and external preset files:
 * strips UTF-8 BOM, trailing commas before } or ], and gives clear errors if HTML/ZIP is selected.
 */
export function parseTolerantJson(rawText, filename = "file") {
  let txt = String(rawText || "").replace(/^\uFEFF/, "").trim();
  if (txt.startsWith("<!DOCTYPE") || txt.startsWith("<html") || txt.startsWith("<HTML")) {
    throw new Error(`"${filename}" é uma página HTML (não o arquivo .nam real). Baixe o arquivo .nam direto no TONE3000.`);
  }
  if (txt.startsWith("PK\x03\x04")) {
    throw new Error(`"${filename}" é um arquivo .zip! Descompacte primeiro e selecione o arquivo .nam de dentro.`);
  }
  // Remove trailing commas before } or ] (common in JSON5 / older .nam exports)
  const cleaned = txt
    .replace(/,\s*([}\]])/g, "$1")
    .replace(/\bNaN\b/g, "0")
    .replace(/\b-?Infinity\b/g, "0");
  try {
    return JSON.parse(cleaned);
  } catch (e) {
    const preview = txt.slice(0, 140).replace(/\s+/g, " ");
    throw new Error(`${e.message}\nInício do arquivo "${filename}": "${preview}"`);
  }
}

/**
 * Extracts 48 kHz NAM A2 Lite (1,871 float32 weights) from either:
 *  - TONE3000 A2 SlimmableContainer (.nam containing config.submodels[].model)
 *  - Standalone A2 Lite WaveNet .nam
 */
export function extractNamA2Lite(jsonObj, filename = "capture.nam") {
  if (!jsonObj || typeof jsonObj !== "object") {
    throw new Error("JSON .nam inválido.");
  }

  let candidate = null;
  let containerKind = "Standalone";

  if (jsonObj.architecture === "SlimmableContainer" && Array.isArray(jsonObj.config?.submodels)) {
    containerKind = "TONE3000 A2 Container";
    for (const sub of jsonObj.config.submodels) {
      const m = sub?.model || sub;
      if (m && m.architecture === "WaveNet" && Array.isArray(m.weights) && m.weights.length === NAM_A2_LITE_WEIGHTS) {
        candidate = m;
        break;
      }
    }
    if (!candidate) {
      const sizes = jsonObj.config.submodels.map((s) => (s?.model || s)?.weights?.length || 0);
      throw new Error(`SlimmableContainer sem submodelo A2 Lite (1871 pesos). Encontrados: [${sizes.join(", ")}].`);
    }
  } else if (jsonObj.architecture === "WaveNet" && Array.isArray(jsonObj.weights)) {
    candidate = jsonObj;
  } else {
    throw new Error(`Arquitetura "${jsonObj.architecture || "desconhecida"}" não suportada. Use capturas NAM A2 / A2-Lite (48 kHz) do TONE3000.`);
  }

  const sr = Number(candidate.sample_rate || jsonObj.sample_rate || 48000);
  if (sr !== TARGET_SAMPLE_RATE) {
    throw new Error(`Sample rate ${sr} Hz não suportado (MightyRig exige 48000 Hz).`);
  }
  if (candidate.weights.length !== NAM_A2_LITE_WEIGHTS) {
    throw new Error(
      `Modelo com ${candidate.weights.length} pesos (provavelmente Standard/Full). ` +
      `O RT1176 exige NAM A2 Lite / Nano (${NAM_A2_LITE_WEIGHTS} pesos) — no TONE3000 baixe arquivos "NAM A2"!`
    );
  }

  const weights = new Float32Array(NAM_A2_LITE_WEIGHTS);
  for (let i = 0; i < NAM_A2_LITE_WEIGHTS; i++) {
    const v = Number(candidate.weights[i]);
    if (!Number.isFinite(v)) throw new Error(`Peso não-finito no índice ${i}.`);
    weights[i] = v;
  }

  return {
    weights,
    sampleRate: sr,
    containerKind,
    label: `${filename} (${containerKind} · 1871w · 48kHz)`,
  };
}

/**
 * Parses standard RIFF WAV (16/24/32-bit PCM or 32-bit IEEE Float), downmixes to mono,
 * resamples automatically to 48 kHz if needed, and caps to 4,096 taps (85.3 ms).
 */
export function parseAndResampleWavIR(arrayBuffer, filename = "cab.wav") {
  const dv = new DataView(arrayBuffer);
  if (arrayBuffer.byteLength < 44) throw new Error("Arquivo WAV muito pequeno.");
  const riff = String.fromCharCode(dv.getUint8(0), dv.getUint8(1), dv.getUint8(2), dv.getUint8(3));
  const wave = String.fromCharCode(dv.getUint8(8), dv.getUint8(9), dv.getUint8(10), dv.getUint8(11));
  if (riff !== "RIFF" || wave !== "WAVE") throw new Error("Cabeçalho RIFF/WAVE inválido.");

  let audioFormat = 0, numChannels = 1, sampleRate = 48000, bitsPerSample = 16;
  let dataOffset = -1, dataSize = 0;

  let pos = 12;
  while (pos + 8 <= arrayBuffer.byteLength) {
    const id = String.fromCharCode(dv.getUint8(pos), dv.getUint8(pos + 1), dv.getUint8(pos + 2), dv.getUint8(pos + 3));
    const sz = dv.getUint32(pos + 4, true);
    const body = pos + 8;
    if (id === "fmt " && body + 16 <= arrayBuffer.byteLength) {
      audioFormat = dv.getUint16(body, true);
      numChannels = dv.getUint16(body + 2, true);
      sampleRate = dv.getUint32(body + 4, true);
      bitsPerSample = dv.getUint16(body + 14, true);
      if (audioFormat === 0xFFFE && body + 26 <= arrayBuffer.byteLength) {
        audioFormat = dv.getUint16(body + 24, true); // WAVE_FORMAT_EXTENSIBLE subformat
      }
    } else if (id === "data") {
      dataOffset = body;
      dataSize = Math.min(sz, arrayBuffer.byteLength - body);
      break;
    }
    pos = body + sz + (sz & 1);
  }

  if (dataOffset < 0 || dataSize <= 0) throw new Error("Chunk 'data' não encontrado no WAV.");
  if (audioFormat !== 1 && audioFormat !== 3) throw new Error(`Formato WAV não suportado (code ${audioFormat}).`);

  const bytesPerSample = bitsPerSample >> 3;
  const frameBytes = bytesPerSample * numChannels;
  const srcFrames = Math.floor(dataSize / frameBytes);
  if (srcFrames <= 0) throw new Error("WAV sem amostras.");

  const mono = new Float32Array(srcFrames);
  for (let f = 0; f < srcFrames; f++) {
    let sum = 0;
    for (let ch = 0; ch < numChannels; ch++) {
      const o = dataOffset + f * frameBytes + ch * bytesPerSample;
      let s = 0;
      if (audioFormat === 3 && bitsPerSample === 32) {
        s = dv.getFloat32(o, true);
      } else if (bitsPerSample === 16) {
        s = dv.getInt16(o, true) / 32768;
      } else if (bitsPerSample === 24) {
        let v = dv.getUint8(o) | (dv.getUint8(o + 1) << 8) | (dv.getUint8(o + 2) << 16);
        if (v & 0x800000) v |= 0xFF000000;
        s = v / 8388608;
      } else if (bitsPerSample === 32) {
        s = dv.getInt32(o, true) / 2147483648;
      }
      sum += Number.isFinite(s) ? s : 0;
    }
    mono[f] = sum / numChannels;
  }

  // Linear resample to 48 kHz if needed
  let out;
  if (sampleRate !== TARGET_SAMPLE_RATE) {
    const ratio = sampleRate / TARGET_SAMPLE_RATE;
    const outLen = Math.min(CAB_IR_MAX_TAPS, Math.max(1, Math.round(srcFrames / ratio)));
    out = new Float32Array(outLen);
    for (let i = 0; i < outLen; i++) {
      const srcIdx = i * ratio;
      const i0 = Math.floor(srcIdx);
      const i1 = Math.min(srcFrames - 1, i0 + 1);
      const frac = srcIdx - i0;
      out[i] = mono[i0] * (1 - frac) + mono[i1] * frac;
    }
  } else {
    const outLen = Math.min(CAB_IR_MAX_TAPS, srcFrames);
    out = mono.slice(0, outLen);
  }

  // Trim silent tail below -80 dB (keep at least 64 samples)
  let trimmed = out.length;
  while (trimmed > 64 && Math.abs(out[trimmed - 1]) < 1e-4) trimmed--;
  const taps = out.slice(0, trimmed);

  return {
    taps,
    origSampleRate: sampleRate,
    channels: numChannels,
    bitsPerSample,
    label: `${filename} (${taps.length} taps @ 48kHz${sampleRate !== 48000 ? `, resampled de ${sampleRate}Hz` : ""})`,
  };
}

/**
 * Imports either native mightyrig-v1 JSON OR best-effort UltraRig JSON preset format.
 */
export function importExternalPreset(obj) {
  if (!obj || typeof obj !== "object") throw new Error("JSON inválido.");

  // 1. Native MightyRig format
  if (obj.schema === "mightyrig-v1" && Array.isArray(obj.blocks)) {
    return {
      source: "MightyRig",
      presetName: obj.presetName || "Imported Rig",
      bpm: Number(obj.bpm || 120),
      inputHpfHz: Number(obj.inputHpfHz || 35),
      masterDb: Number(obj.masterDb ?? 6.0),
      sceneNames: Array.isArray(obj.sceneNames) ? obj.sceneNames : ["S1 Clean", "S2 Crunch", "S3 Whammy", "S4 Cloud"],
      blocks: obj.blocks.slice(0, 16),
      sceneMasks: Array.isArray(obj.sceneMasks) ? obj.sceneMasks : [0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF],
    };
  }

  // 2. UltraRig / generic block-chain preset converter
  const rawChain = obj.chain || obj.effects || obj.modules || obj.slots || obj.blocks;
  if (!Array.isArray(rawChain)) {
    throw new Error("Formato não reconhecido (esperado JSON do MightyRig ou cadeia de blocos UltraRig).");
  }

  const mapType = (item) => {
    const key = String(item.type || item.kind || item.module || item.name || "").toLowerCase();
    if (key.includes("gate") || key.includes("noise")) return { type: 2, subtype: 0, p: [-62, 24, 80, 0, 0, 0, 0, 0] };
    if (key.includes("comp")) return { type: 3, subtype: 0, p: [-22, 4, 8, 150, 5, 0.8, 0, 0] };
    if (key.includes("whammy") || key.includes("pitch") || key.includes("oct")) return { type: 11, subtype: 0, p: [Number(item.semitones ?? 12), 1.0, 50, 60, Number(item.mix ?? 0.65), 0, 28, 0] };
    if (key.includes("wah")) return { type: 10, subtype: 0, p: [0.65, 220, 2400, 0.55, 140, 0.8, 0, 0] };
    if (key.includes("drive") || key.includes("od") || key.includes("dist") || key.includes("fuzz") || key.includes("klon") || key.includes("ts")) {
      const sub = key.includes("klon") ? 1 : key.includes("rat") ? 3 : key.includes("muff") || key.includes("fuzz") ? 4 : key.includes("bd") ? 2 : 0;
      return { type: 5, subtype: sub, flags: 4, p: [Number(item.drive ?? item.gain ?? 0.45), Number(item.tone ?? 0.55), Number(item.level ?? 2), Number(item.blend ?? 0.2), 0, 0, 0, 0] };
    }
    if (key.includes("nam") || key.includes("amp")) return { type: 6, subtype: 0, p: [0, Number(item.gain ?? 2), Number(item.output ?? 0), 0, 0, 0, 0, 0] };
    if (key.includes("cab") || key.includes("ir")) return { type: 7, subtype: 0, p: [1.0, 0, 40, 0, 0, 0, 0, 0] };
    if (key.includes("eq")) return { type: 8, subtype: 0, p: [0, -1.5, 1.5, 1, 0.5, 0, 0, 0] };
    if (key.includes("chorus") || key.includes("flang") || key.includes("phas") || key.includes("trem") || key.includes("mod")) {
      const sub = key.includes("flang") ? 1 : key.includes("phas") ? 2 : key.includes("trem") ? 3 : 0;
      return { type: 9, subtype: sub, p: [Number(item.rate ?? 0.8), Number(item.depth ?? 0.5), Number(item.mix ?? 0.45), 0, 0, 0, 0, 0] };
    }
    if (key.includes("delay") || key.includes("echo")) {
      return { type: 13, subtype: 0, flags: item.freeze ? 3 : 1, p: [Number(item.timeL ?? item.time ?? 300), Number(item.timeR ?? 450), Number(item.feedback ?? 0.42), Number(item.mix ?? 0.35), 4800, 0, 0, 0] };
    }
    if (key.includes("reverb") || key.includes("cloud") || key.includes("shimmer") || key.includes("spring") || key.includes("plate")) {
      const sub = key.includes("shimmer") ? 4 : key.includes("cloud") ? 3 : key.includes("spring") ? 2 : key.includes("plate") ? 1 : 0;
      return { type: 14, subtype: sub, flags: item.freeze ? 3 : 1, p: [0.78, Number(item.decay ?? 0.78), 5200, Number(item.mix ?? 0.4), 0.35, sub === 4 ? 0.4 : 0.15, 0, 0] };
    }
    return null;
  };

  const blocks = [];
  let mask = 0;
  for (const item of rawChain) {
    if (blocks.length >= 16) break;
    const m = mapType(item);
    if (!m) continue;
    const enabled = item.enabled !== undefined ? Boolean(item.enabled) : !Boolean(item.bypassed);
    if (enabled) mask |= (1 << blocks.length);
    blocks.push({ type: m.type, enabled, subtype: m.subtype || 0, flags: m.flags ?? 1, p: m.p });
  }
  if (!blocks.length) throw new Error("Nenhum bloco compatível encontrado no preset importado.");

  return {
    source: "UltraRig / External Converted",
    presetName: obj.name || obj.presetName || "UltraRig Converted",
    bpm: Number(obj.bpm || 120),
    inputHpfHz: 35,
    masterDb: 6.0,
    sceneNames: ["S1 Main", "S2 Alt", "S3 Lead", "S4 Ambient"],
    blocks,
    sceneMasks: [mask, mask, mask, mask],
  };
}
