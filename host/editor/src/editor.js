import { MightyRigTransport, Opcode, parseTelemetry } from "./protocol_mr01.js";

const BLOCK_DEFS = {
  2: { name: "Smart Gate", cat: "drive", params: [
    { label: "Threshold", unit: "dB", min: -80, max: -10, step: 1, def: -52 },
    { label: "Attack", unit: "ms", min: 0.5, max: 30, step: 0.5, def: 2 },
    { label: "Release", unit: "ms", min: 10, max: 300, step: 5, def: 65 },
  ]},
  3: { name: "Compressor", cat: "drive", params: [
    { label: "Threshold", unit: "dB", min: -45, max: 0, step: 1, def: -22 },
    { label: "Ratio", unit: ":1", min: 1, max: 12, step: 0.5, def: 4 },
    { label: "Makeup", unit: "dB", min: 0, max: 18, step: 0.5, def: 5 },
    { label: "Blend", unit: "", min: 0, max: 1, step: 0.02, def: 0.8 },
  ]},
  5: { name: "Overdrive", cat: "drive", subtypes: ["TS9", "Klon", "BD-2", "RAT", "Big Muff"], params: [
    { label: "Drive", unit: "", min: 0, max: 1, step: 0.01, def: 0.45 },
    { label: "Tone", unit: "", min: 0, max: 1, step: 0.01, def: 0.55 },
    { label: "Level", unit: "dB", min: -12, max: 12, step: 0.5, def: 2 },
    { label: "Clean Blend", unit: "", min: 0, max: 1, step: 0.02, def: 0.20 },
  ]},
  6: { name: "NAM A2 Lite", cat: "amp", fileKind: "nam", params: [
    { label: "Input Trim", unit: "dB", min: -12, max: 12, step: 0.5, def: 0 },
    { label: "Gain", unit: "dB", min: -12, max: 18, step: 0.5, def: 3 },
    { label: "Output", unit: "dB", min: -18, max: 12, step: 0.5, def: 0 },
  ]},
  7: { name: "Cab IR", cat: "amp", fileKind: "ir", params: [
    { label: "Lo-Cut", unit: "Hz", min: 40, max: 250, step: 5, def: 80 },
    { label: "Hi-Cut", unit: "Hz", min: 3500, max: 14000, step: 100, def: 8500 },
    { label: "Level", unit: "dB", min: -18, max: 12, step: 0.5, def: 0 },
  ]},
  8: { name: "5-Band EQ", cat: "drive", params: [
    { label: "100 Hz", unit: "dB", min: -12, max: 12, step: 0.5, def: 0 },
    { label: "320 Hz", unit: "dB", min: -12, max: 12, step: 0.5, def: -1.5 },
    { label: "800 Hz", unit: "dB", min: -12, max: 12, step: 0.5, def: 1.5 },
    { label: "2.4 kHz", unit: "dB", min: -12, max: 12, step: 0.5, def: 1 },
    { label: "6.4 kHz", unit: "dB", min: -12, max: 12, step: 0.5, def: 0.5 },
  ]},
  9: { name: "Modulation", cat: "time", subtypes: ["Chorus", "Flanger", "Phaser", "Tremolo"], params: [
    { label: "Rate", unit: "Hz", min: 0.1, max: 8, step: 0.05, def: 0.8 },
    { label: "Depth", unit: "", min: 0, max: 1, step: 0.01, def: 0.5 },
    { label: "Mix", unit: "", min: 0, max: 1, step: 0.01, def: 0.45 },
  ]},
  10: { name: "AutoWah", cat: "pitch", params: [
    { label: "Sensitivity", unit: "", min: 0, max: 1, step: 0.01, def: 0.65 },
    { label: "Resonance Q", unit: "", min: 1, max: 12, step: 0.2, def: 4.5 },
    { label: "Mix", unit: "", min: 0, max: 1, step: 0.01, def: 0.85 },
  ]},
  11: { name: "Whammy", cat: "pitch", params: [
    { label: "Interval", unit: "st", min: -24, max: 24, step: 1, def: 12 },
    { label: "Pedal Pos", unit: "", min: 0, max: 1, step: 0.01, def: 1.0 },
    { label: "Rise Ramp", unit: "ms", min: 5, max: 600, step: 5, def: 60 },
    { label: "Fall Ramp", unit: "ms", min: 5, max: 600, step: 5, def: 80 },
    { label: "Mix", unit: "", min: 0, max: 1, step: 0.01, def: 1.0 },
    { label: "Level", unit: "dB", min: -12, max: 6, step: 0.5, def: 0 },
  ]},
  13: { name: "Dual Delay", cat: "time", hasFreeze: true, params: [
    { label: "Time L", unit: "ms", min: 20, max: 2000, step: 5, def: 300 },
    { label: "Time R", unit: "ms", min: 20, max: 2000, step: 5, def: 450 },
    { label: "Feedback", unit: "", min: 0, max: 0.95, step: 0.01, def: 0.42 },
    { label: "Mix", unit: "", min: 0, max: 1, step: 0.01, def: 0.35 },
    { label: "Tone LPF", unit: "Hz", min: 800, max: 12000, step: 100, def: 4800 },
  ]},
  14: { name: "Reverb", cat: "time", hasFreeze: true, subtypes: ["Hall", "Plate", "Spring", "Cloud", "Shimmer"], params: [
    { label: "Size", unit: "", min: 0.1, max: 1.0, step: 0.02, def: 0.82 },
    { label: "Decay", unit: "", min: 0.1, max: 0.98, step: 0.01, def: 0.84 },
    { label: "Damping", unit: "Hz", min: 1000, max: 14000, step: 100, def: 5200 },
    { label: "Mix", unit: "", min: 0, max: 1, step: 0.01, def: 0.45 },
    { label: "Mod Depth", unit: "", min: 0, max: 1, step: 0.02, def: 0.45 },
    { label: "Shimmer", unit: "", min: 0, max: 1, step: 0.02, def: 0.20 },
  ]},
};

const NOTE_NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];
const LOOPER_LABELS = ["EMPTY", "REC", "PLAY", "OVERDUB", "STOPPED"];

const transport = new MightyRigTransport();

const state = {
  presetSlot: 0,
  presetName: "Ambient Whammy Rig",
  bpm: 120,
  scene: 0,
  splitMode: 0,
  joinMode: 0,
  selectedIdx: 4,
  namFile: "Default Clean (none)",
  irFile: "Default 4x12 (none)",
  blocks: [
    { type: 2, enabled: true, subtype: 0, flags: 0, p: [-62, 24, 80, 0, 0, 0, 0, 0] },
    { type: 11, enabled: false, subtype: 0, flags: 1, p: [12, 1.0, 60, 80, 0.70, 0, 28, 0] },
    { type: 5, enabled: false, subtype: 1, flags: 4, p: [0.45, 0.55, 2, 0.20, 0, 0, 0, 0] },
    { type: 6, enabled: false, subtype: 0, flags: 0, p: [0, 3, 0, 0, 0, 0, 0, 0] },
    { type: 7, enabled: false, subtype: 0, flags: 0, p: [80, 8500, 0, 0, 0, 0, 0, 0] },
    { type: 13, enabled: false, subtype: 0, flags: 1, p: [300, 450, 0.42, 0.35, 4800, 0, 0, 0] },
    { type: 14, enabled: false, subtype: 3, flags: 1, p: [0.82, 0.84, 5200, 0.45, 0.45, 0.20, 0, 0] },
  ],
  sceneMasks: [0x01, 0x25, 0x27, 0x61],
};

function applySceneMask(sceneIdx) {
  state.scene = sceneIdx;
  const mask = state.sceneMasks[sceneIdx] ?? 0;
  state.blocks.forEach((b, i) => { b.enabled = ((mask >> i) & 1) !== 0; });
}

function syncCurrentSceneMask() {
  let mask = 0;
  state.blocks.forEach((b, i) => { if (b.enabled) mask |= (1 << i); });
  state.sceneMasks[state.scene] = mask;
}

async function pushParam(stageIdx, enabled, paramIdx, val) {
  const pay = new Uint8Array(7);
  const dv = new DataView(pay.buffer);
  pay[0] = stageIdx;
  pay[1] = enabled ? 1 : 0;
  pay[2] = paramIdx;
  dv.setFloat32(3, val, true);
  try { await transport.send(Opcode.SetBlockParam, pay); } catch (_) {}
}

function renderChain() {
  const wrap = document.getElementById("chainWrap");
  wrap.innerHTML = "";
  state.blocks.forEach((blk, idx) => {
    const def = BLOCK_DEFS[blk.type] || { name: `Block ${blk.type}`, cat: "drive" };
    const el = document.createElement("div");
    el.className = `node cat-${def.cat} ${blk.enabled ? "enabled" : "bypassed"} ${idx === state.selectedIdx ? "selected" : ""}`;
    el.draggable = true;
    const subLabel = def.subtypes ? def.subtypes[blk.subtype] || "" : "";
    const freezeBadge = (def.hasFreeze && (blk.flags & 2)) ? " · ❄" : "";
    el.innerHTML = `
      <div class="head">
        <span>#${idx + 1}</span>
        <span class="led" title="Ativar/Bypass"></span>
      </div>
      <div class="title">${def.name}${freezeBadge}</div>
      <div><span class="tag">${subLabel || def.cat.toUpperCase()}</span></div>
    `;
    el.querySelector(".led").addEventListener("click", (e) => {
      e.stopPropagation();
      blk.enabled = !blk.enabled;
      syncCurrentSceneMask();
      pushParam(idx, blk.enabled, 0, blk.p[0]);
      renderAll();
    });
    el.addEventListener("click", () => {
      state.selectedIdx = idx;
      renderAll();
    });
    el.addEventListener("dragstart", (e) => e.dataTransfer.setData("text/plain", String(idx)));
    el.addEventListener("dragover", (e) => e.preventDefault());
    el.addEventListener("drop", (e) => {
      e.preventDefault();
      const from = Number(e.dataTransfer.getData("text/plain"));
      if (Number.isInteger(from) && from !== idx) {
        const [moved] = state.blocks.splice(from, 1);
        state.blocks.splice(idx, 0, moved);
        state.selectedIdx = idx;
        syncCurrentSceneMask();
        renderAll();
      }
    });
    wrap.appendChild(el);
  });
}

function renderInspector() {
  const blk = state.blocks[state.selectedIdx];
  const titleEl = document.getElementById("inspTitle");
  const extraEl = document.getElementById("inspExtra");
  const grid = document.getElementById("paramsGrid");
  const toggleBtn = document.getElementById("btnToggleBlock");

  if (!blk) {
    titleEl.textContent = "Selecione um bloco";
    extraEl.innerHTML = "";
    grid.innerHTML = "";
    return;
  }

  const def = BLOCK_DEFS[blk.type];
  titleEl.textContent = `#${state.selectedIdx + 1} · ${def.name}`;
  toggleBtn.textContent = blk.enabled ? "● ATIVO" : "○ BYPASS";
  toggleBtn.className = `btn ${blk.enabled ? "active" : ""}`;

  extraEl.innerHTML = "";
  if (def.subtypes) {
    const sel = document.createElement("select");
    def.subtypes.forEach((st, i) => {
      const opt = document.createElement("option");
      opt.value = i;
      opt.textContent = `Modelo: ${st}`;
      if (i === blk.subtype) opt.selected = true;
      sel.appendChild(opt);
    });
    sel.addEventListener("change", () => {
      blk.subtype = Number(sel.value);
      pushParam(state.selectedIdx, blk.enabled, 254, blk.subtype);
      renderAll();
    });
    extraEl.appendChild(sel);
  }
  if (def.hasFreeze) {
    const fbtn = document.createElement("button");
    const frozen = (blk.flags & 2) !== 0;
    fbtn.className = `btn ${frozen ? "active" : ""}`;
    fbtn.style.marginLeft = "8px";
    fbtn.textContent = frozen ? "❄ FREEZE ATIVO" : "❄ Ativar FREEZE";
    fbtn.addEventListener("click", () => {
      blk.flags ^= 2;
      pushParam(state.selectedIdx, blk.enabled, 255, blk.flags);
      renderAll();
    });
    extraEl.appendChild(fbtn);
  }
  if (def.fileKind === "nam") {
    const lbl = document.createElement("label");
    lbl.className = "btn";
    lbl.innerHTML = `Carregar .nam A2 Lite (48kHz) <input type="file" accept=".nam,.json" hidden />`;
    lbl.querySelector("input").addEventListener("change", async (e) => {
      const f = e.target.files[0];
      if (!f) return;
      try {
        const parsed = JSON.parse(await f.text());
        const sr = parsed.sample_rate || 48000;
        const arch = parsed.architecture || "WaveNet";
        state.namFile = `${f.name} (${arch} · ${sr} Hz)`;
        alert(`NAM validado: ${state.namFile}`);
        renderInspector();
      } catch (err) {
        alert(`Arquivo .nam inválido: ${err.message}`);
      }
    });
    const info = document.createElement("span");
    info.style.marginLeft = "10px";
    info.style.fontSize = "0.8rem";
    info.style.color = "var(--muted)";
    info.textContent = state.namFile;
    extraEl.append(lbl, info);
  }
  if (def.fileKind === "ir") {
    const lbl = document.createElement("label");
    lbl.className = "btn";
    lbl.innerHTML = `Carregar Cab IR (.wav) <input type="file" accept=".wav" hidden />`;
    lbl.querySelector("input").addEventListener("change", async (e) => {
      const f = e.target.files[0];
      if (!f) return;
      const buf = await f.arrayBuffer();
      const dv = new DataView(buf);
      const sr = buf.byteLength >= 28 ? dv.getUint32(24, true) : 48000;
      state.irFile = `${f.name} (${sr} Hz · ${(buf.byteLength / 1024).toFixed(1)} KiB)`;
      alert(`Cab IR carregado: ${state.irFile}`);
      renderInspector();
    });
    const info = document.createElement("span");
    info.style.marginLeft = "10px";
    info.style.fontSize = "0.8rem";
    info.style.color = "var(--muted)";
    info.textContent = state.irFile;
    extraEl.append(lbl, info);
  }

  grid.innerHTML = "";
  def.params.forEach((pdef, pi) => {
    const val = blk.p[pi] ?? pdef.def;
    const div = document.createElement("div");
    div.className = "param";
    div.innerHTML = `
      <label><span>${pdef.label}</span><strong id="pv_${pi}">${val} ${pdef.unit}</strong></label>
      <input type="range" min="${pdef.min}" max="${pdef.max}" step="${pdef.step}" value="${val}" />
    `;
    const rng = div.querySelector("input");
    rng.addEventListener("input", () => {
      const nv = Number(rng.value);
      blk.p[pi] = nv;
      div.querySelector(`#pv_${pi}`).textContent = `${nv} ${pdef.unit}`;
      pushParam(state.selectedIdx, blk.enabled, pi, nv);
    });
    grid.appendChild(div);
  });
}

function renderScenesAndStage() {
  document.querySelectorAll("#sceneTabs .scene-btn").forEach((b) => {
    b.classList.toggle("active", Number(b.dataset.scene) === state.scene);
  });
  document.getElementById("stagePresetTitle").textContent =
    `${String(state.presetSlot + 1).padStart(2, "0")} — ${state.presetName}`;
  const stWrap = document.getElementById("stageScenes");
  stWrap.innerHTML = "";
  ["Scene 1 · Clean", "Scene 2 · Crunch", "Scene 3 · Lead", "Scene 4 · Ambient"].forEach((lbl, i) => {
    const btn = document.createElement("button");
    btn.className = `stage-scene ${i === state.scene ? "active" : ""}`;
    btn.textContent = lbl;
    btn.addEventListener("click", () => selectScene(i));
    stWrap.appendChild(btn);
  });
}

function renderAll() {
  renderChain();
  renderInspector();
  renderScenesAndStage();
}

async function selectScene(idx) {
  applySceneMask(idx);
  try { await transport.send(Opcode.SelectScene, new Uint8Array([idx])); } catch (_) {}
  renderAll();
}

function initControls() {
  const sel = document.getElementById("presetSelect");
  for (let i = 0; i < 32; i++) {
    const opt = document.createElement("option");
    opt.value = i;
    opt.textContent = `${String(i + 1).padStart(2, "0")} · Slot ${i + 1}`;
    sel.appendChild(opt);
  }
  sel.addEventListener("change", async () => {
    state.presetSlot = Number(sel.value);
    try { await transport.send(Opcode.LoadPreset, new Uint8Array([state.presetSlot])); } catch (_) {}
    renderScenesAndStage();
  });

  document.getElementById("presetName").addEventListener("input", (e) => {
    state.presetName = e.target.value;
    renderScenesAndStage();
  });

  document.querySelectorAll("#sceneTabs .scene-btn").forEach((b) => {
    b.addEventListener("click", () => selectScene(Number(b.dataset.scene)));
  });

  document.getElementById("btnAddBlock").addEventListener("click", () => {
    if (state.blocks.length >= 16) return alert("Máximo de 16 blocos atingido!");
    const t = Number(document.getElementById("addBlockType").value);
    const def = BLOCK_DEFS[t];
    const p = [0, 0, 0, 0, 0, 0, 0, 0];
    def.params.forEach((pd, i) => { p[i] = pd.def; });
    state.blocks.push({ type: t, enabled: true, subtype: 0, flags: 1, p });
    state.selectedIdx = state.blocks.length - 1;
    syncCurrentSceneMask();
    renderAll();
  });

  document.getElementById("btnToggleBlock").addEventListener("click", () => {
    const blk = state.blocks[state.selectedIdx];
    if (!blk) return;
    blk.enabled = !blk.enabled;
    syncCurrentSceneMask();
    pushParam(state.selectedIdx, blk.enabled, 0, blk.p[0]);
    renderAll();
  });

  document.getElementById("btnRemoveBlock").addEventListener("click", () => {
    if (state.blocks.length <= 1) return;
    state.blocks.splice(state.selectedIdx, 1);
    state.selectedIdx = Math.max(0, state.selectedIdx - 1);
    syncCurrentSceneMask();
    renderAll();
  });

  document.getElementById("btnSaveFlash").addEventListener("click", async () => {
    try {
      await transport.send(Opcode.SavePreset, new Uint8Array([state.presetSlot]));
      alert(`Preset #${state.presetSlot + 1} ("${state.presetName}") salvo com gravação atômica A/B!`);
    } catch (e) {
      alert(`Erro ao salvar: ${e.message}`);
    }
  });

  document.getElementById("btnStage").addEventListener("click", () => {
    document.body.classList.toggle("stage-mode");
  });

  let lastTap = 0;
  document.getElementById("btnTap").addEventListener("click", () => {
    const now = performance.now();
    if (lastTap > 0 && now - lastTap < 2000) {
      const bpm = Math.max(40, Math.min(240, Math.round(60000 / (now - lastTap))));
      state.bpm = bpm;
      document.getElementById("bpmInput").value = bpm;
    }
    lastTap = now;
  });

  document.querySelectorAll("[data-looper]").forEach((btn) => {
    btn.addEventListener("click", async () => {
      const cmd = Number(btn.dataset.looper);
      try { await transport.send(Opcode.SetLooper, new Uint8Array([cmd])); } catch (_) {}
    });
  });

  document.getElementById("btnConnect").addEventListener("click", async () => {
    const badge = document.getElementById("connBadge");
    const btn = document.getElementById("btnConnect");
    if (transport.mode === "usb") {
      await transport.disconnect();
      badge.textContent = "DEMO SIMULATOR";
      badge.className = "badge warn";
      btn.textContent = "Conectar USB (WebSerial)";
      return;
    }
    try {
      await transport.connectUSB();
      badge.textContent = "USB CONECTADO (MR01)";
      badge.className = "badge ok";
      btn.textContent = "Desconectar USB";
      document.getElementById("diagBox").innerHTML = "<strong>USB MR01 conectado!</strong><br/>Lendo telemetria ao vivo do RT1176...";
      pollTelemetry();
    } catch (e) {
      alert(e.message);
    }
  });

  document.getElementById("btnExport").addEventListener("click", () => {
    const blob = new Blob([JSON.stringify({ schema: "mightyrig-v1", ...state }, null, 2)], { type: "application/json" });
    const a = document.createElement("a");
    a.href = URL.createObjectURL(blob);
    a.download = `${state.presetName.toLowerCase().replace(/[^a-z0-9]+/g, "_")}.mightyrig.json`;
    a.click();
  });

  document.getElementById("fileImport").addEventListener("change", async (e) => {
    const f = e.target.files[0];
    if (!f) return;
    try {
      const obj = JSON.parse(await f.text());
      if (!Array.isArray(obj.blocks)) throw new Error("Falta lista de blocos");
      state.presetName = obj.presetName || state.presetName;
      state.bpm = obj.bpm || 120;
      state.blocks = obj.blocks;
      state.sceneMasks = obj.sceneMasks || state.sceneMasks;
      document.getElementById("presetName").value = state.presetName;
      document.getElementById("bpmInput").value = state.bpm;
      renderAll();
    } catch (err) {
      alert(`Falha ao importar preset: ${err.message}`);
    }
  });
}

let telemetryBusy = false;
async function pollTelemetry() {
  if (telemetryBusy) return;
  telemetryBusy = true;
  try {
    const frame = await transport.send(Opcode.GetTelemetry);
    const t = parseTelemetry(frame.payload);
    if (!t) return;

    document.getElementById("cpuVal").textContent = `${t.cpuPct.toFixed(0)}%`;
    const cpuFill = document.getElementById("cpuFill");
    cpuFill.style.width = `${t.cpuPct}%`;
    cpuFill.className = `meter-fill ${t.cpuPct > 80 ? "danger" : t.cpuPct > 65 ? "warn" : ""}`;

    const db = t.outputPeak > 1e-4 ? (20 * Math.log10(t.outputPeak)) : -60;
    document.getElementById("outVal").textContent = `${db.toFixed(1)} dB`;
    document.getElementById("outFill").style.width = `${Math.max(0, Math.min(100, (db + 60) * 1.66))}%`;

    document.getElementById("battVal").textContent = `${t.batteryPct}%`;
    const battFill = document.getElementById("battFill");
    battFill.style.width = `${t.batteryPct}%`;
    battFill.className = `meter-fill ${t.batteryPct <= 10 ? "danger" : t.batteryPct <= 25 ? "warn" : ""}`;

    if (t.tuner.valid) {
      const note = NOTE_NAMES[((t.tuner.midi % 12) + 12) % 12];
      const oct = Math.floor(t.tuner.midi / 12) - 1;
      document.getElementById("tunerNote").textContent = `${note}${oct}`;
      document.getElementById("tunerMeta").textContent = `${t.tuner.hz.toFixed(1)} Hz · ${t.tuner.cents >= 0 ? "+" : ""}${t.tuner.cents.toFixed(1)} cents`;
      const pct = 50 + Math.max(-50, Math.min(50, t.tuner.cents));
      document.getElementById("tunerNeedle").style.left = `${pct}%`;
    } else if (transport.mode === "usb") {
      document.getElementById("tunerNote").textContent = "--";
      document.getElementById("tunerMeta").textContent = "Aguardando nota na guitarra...";
    }

    document.getElementById("looperBadge").textContent = LOOPER_LABELS[t.looperState ?? 0] || "EMPTY";

    const codecStatus = t.audioFlags !== undefined
      ? `AK4619: ${(t.audioFlags & 1) ? "OK" : "FAIL"} · PLL: ${(t.audioFlags & 4) ? "LOCK" : "OFF"} · SAI1 IRQs: ${t.saiIrqCount}`
      : "";
    document.getElementById("diagBox").innerHTML = `
      Firmware: <strong>${t.mode}</strong>${transport.mode === "demo" ? " (Demo)" : " (AO VIVO)"}<br/>
      ARM PLL: ${(t.armHz / 1e6).toFixed(1)} MHz · Uptime: ${(t.uptimeMs / 1000).toFixed(1)}s<br/>
      Bateria: ${(t.batteryMv / 1000).toFixed(2)} V (${t.batteryPct}%) · CPU Peak: ${(t.cpuPeakPct ?? 0).toFixed(1)}%<br/>
      ${codecStatus ? codecStatus + "<br/>" : ""}Safe Mode: ${t.safeModeReason === 0 ? "Normal (OFF)" : `ATIVO (code ${t.safeModeReason})`}<br/>
      Audio Overruns: ${t.overruns} · Faults: ${t.faultCount} (PC 0x${t.lastFaultPc.toString(16)})
    `;
  } catch (err) {
    if (transport.mode === "usb") {
      document.getElementById("diagBox").innerHTML = `<strong>USB MR01:</strong> aguardando resposta (${err.message})`;
    }
  } finally {
    telemetryBusy = false;
  }
}

initControls();
renderAll();
setInterval(pollTelemetry, 250);
