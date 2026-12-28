import { MightyRigTransport, Opcode, parseTelemetry } from "./protocol_mr01.js";
import {
  SIGNATURE_PRESETS,
  parseTolerantJson,
  extractNamA2Lite,
  parseAndResampleWavIR,
  importExternalPreset,
} from "./presets_library.js";

const SCENE_META = [
  { name: "S1 Clean",  short: "Clean",  ledName: "LED VERDE",    color: "var(--scene-0)" },
  { name: "S2 Crunch", short: "Crunch", ledName: "LED AZUL",     color: "var(--scene-1)" },
  { name: "S3 Whammy", short: "Whammy", ledName: "LED LARANJA",  color: "var(--scene-2)" },
  { name: "S4 Cloud",  short: "Cloud",  ledName: "LED VERMELHO", color: "var(--scene-3)" },
];

const CAT_COLORS = {
  dyn: "var(--cat-dyn)",
  pitch: "var(--cat-pitch)",
  drive: "var(--cat-drive)",
  amp: "var(--cat-amp)",
  mod: "var(--cat-mod)",
  delay: "var(--cat-delay)",
  reverb: "var(--cat-reverb)",
};

const BLOCK_DEFS = {
  2: { name: "Smart Gate", cat: "dyn", catLabel: "GATE", params: [
    { label: "Threshold", unit: "dB", min: -80, max: -10, step: 1, def: -62 },
    { label: "Attenuation", unit: "dB", min: 6, max: 80, step: 2, def: 24 },
    { label: "Release", unit: "ms", min: 10, max: 300, step: 5, def: 80 },
  ]},
  3: { name: "Compressor", cat: "dyn", catLabel: "COMP", params: [
    { label: "Threshold", unit: "dB", min: -45, max: 0, step: 1, def: -22 },
    { label: "Ratio", unit: ":1", min: 1, max: 12, step: 0.5, def: 4 },
    { label: "Attack", unit: "ms", min: 1, max: 80, step: 1, def: 8 },
    { label: "Release", unit: "ms", min: 20, max: 500, step: 10, def: 150 },
    { label: "Makeup", unit: "dB", min: 0, max: 18, step: 0.5, def: 5 },
    { label: "Blend", unit: "", min: 0, max: 1, step: 0.02, def: 0.8 },
  ]},
  5: { name: "Overdrive", cat: "drive", catLabel: "DRIVE", subtypes: ["TS9", "Klon", "BD-2", "RAT", "Big Muff"], params: [
    { label: "Drive", unit: "", min: 0, max: 1, step: 0.01, def: 0.45 },
    { label: "Tone", unit: "", min: 0, max: 1, step: 0.01, def: 0.55 },
    { label: "Level", unit: "dB", min: -12, max: 12, step: 0.5, def: 2 },
    { label: "Clean Blend", unit: "", min: 0, max: 1, step: 0.02, def: 0.20 },
  ]},
  6: { name: "NAM A2 Lite", cat: "amp", catLabel: "AMP", fileKind: "nam", params: [
    { label: "Input Trim", unit: "dB", min: -12, max: 12, step: 0.5, def: 0 },
    { label: "Gain", unit: "dB", min: -12, max: 18, step: 0.5, def: 3 },
    { label: "Output", unit: "dB", min: -18, max: 12, step: 0.5, def: 0 },
  ]},
  7: { name: "Cab IR", cat: "amp", catLabel: "CAB", fileKind: "ir", params: [
    { label: "Mix", unit: "", min: 0, max: 1, step: 0.02, def: 1.0 },
    { label: "Level", unit: "dB", min: -18, max: 12, step: 0.5, def: 0 },
    { label: "Length", unit: "ms", min: 5, max: 85, step: 5, def: 40 },
  ]},
  8: { name: "5-Band EQ", cat: "dyn", catLabel: "EQ", params: [
    { label: "100 Hz", unit: "dB", min: -12, max: 12, step: 0.5, def: 0 },
    { label: "315 Hz", unit: "dB", min: -12, max: 12, step: 0.5, def: -1.5 },
    { label: "800 Hz", unit: "dB", min: -12, max: 12, step: 0.5, def: 1.5 },
    { label: "2.0 kHz", unit: "dB", min: -12, max: 12, step: 0.5, def: 1 },
    { label: "5.0 kHz", unit: "dB", min: -12, max: 12, step: 0.5, def: 0.5 },
  ]},
  9: { name: "Modulation", cat: "mod", catLabel: "MOD", subtypes: ["Chorus", "Flanger", "Phaser", "Tremolo"], params: [
    { label: "Rate", unit: "Hz", min: 0.1, max: 8, step: 0.05, def: 0.8 },
    { label: "Depth", unit: "", min: 0, max: 1, step: 0.01, def: 0.5 },
    { label: "Mix", unit: "", min: 0, max: 1, step: 0.01, def: 0.45 },
  ]},
  10: { name: "AutoWah", cat: "pitch", catLabel: "WAH", params: [
    { label: "Sensitivity", unit: "", min: 0, max: 1, step: 0.01, def: 0.65 },
    { label: "Low Hz", unit: "Hz", min: 80, max: 800, step: 10, def: 220 },
    { label: "High Hz", unit: "Hz", min: 800, max: 5000, step: 50, def: 2400 },
    { label: "Resonance", unit: "", min: 0, max: 1, step: 0.02, def: 0.55 },
  ]},
  11: { name: "Whammy", cat: "pitch", catLabel: "PITCH", params: [
    { label: "Interval", unit: "st", min: -24, max: 24, step: 1, def: 12 },
    { label: "Pedal Pos", unit: "", min: 0, max: 1, step: 0.01, def: 1.0 },
    { label: "Rise Ramp", unit: "ms", min: 5, max: 600, step: 5, def: 60 },
    { label: "Fall Ramp", unit: "ms", min: 5, max: 600, step: 5, def: 80 },
    { label: "Mix", unit: "", min: 0, max: 1, step: 0.01, def: 0.70 },
    { label: "Level", unit: "dB", min: -12, max: 6, step: 0.5, def: 0 },
  ]},
  13: { name: "Dual Delay", cat: "delay", catLabel: "DELAY", hasFreeze: true, params: [
    { label: "Time L", unit: "ms", min: 20, max: 2000, step: 5, def: 300 },
    { label: "Time R", unit: "ms", min: 20, max: 2000, step: 5, def: 450 },
    { label: "Feedback", unit: "", min: 0, max: 0.95, step: 0.01, def: 0.42 },
    { label: "Mix", unit: "", min: 0, max: 1, step: 0.01, def: 0.35 },
    { label: "Tone LPF", unit: "Hz", min: 800, max: 12000, step: 100, def: 4800 },
  ]},
  14: { name: "Reverb", cat: "reverb", catLabel: "REVERB", hasFreeze: true, subtypes: ["Hall", "Plate", "Spring", "Cloud", "Shimmer"], params: [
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
  presetName: SIGNATURE_PRESETS[0].presetName,
  bpm: SIGNATURE_PRESETS[0].bpm,
  inputHpfHz: SIGNATURE_PRESETS[0].inputHpfHz,
  masterDb: SIGNATURE_PRESETS[0].masterDb,
  sceneNames: [...SIGNATURE_PRESETS[0].sceneNames],
  scene: 0,
  splitMode: 0,
  joinMode: 0,
  selectedIdx: 1,
  namFile: "Sem captura .nam (baixe A2 Lite no TONE3000)",
  irFile: "Sem Cab IR .wav",
  blocks: SIGNATURE_PRESETS[0].blocks.map((b) => ({ ...b, p: [...b.p] })),
  sceneMasks: [...SIGNATURE_PRESETS[0].sceneMasks],
};

async function syncFullRigToHardware() {
  const scnt = Math.min(16, state.blocks.length);
  const topo = new Uint8Array(20 + scnt * 4);
  const dv = new DataView(topo.buffer);
  topo[0] = scnt;
  topo[1] = state.splitMode & 3;
  topo[2] = state.joinMode & 1;
  topo[3] = state.scene & 3;
  dv.setFloat32(4, state.masterDb ?? 6.0, true);
  dv.setFloat32(8, state.inputHpfHz ?? 35.0, true);
  for (let s = 0; s < 4; s++) {
    dv.setUint16(12 + s * 2, (state.sceneMasks[s] ?? 0) & 0xFFFF, true);
  }
  for (let i = 0; i < scnt; i++) {
    const b = state.blocks[i];
    const o = 20 + i * 4;
    topo[o + 0] = b.type & 0xFF;
    topo[o + 1] = (b.subtype || 0) & 0xFF;
    topo[o + 2] = (b.flags || 0) & 0xFF;
    topo[o + 3] = (b.branch || 0) & 1;
  }
  try {
    await transport.send(Opcode.SetGraphTopology, topo);
    for (let i = 0; i < scnt; i++) {
      const b = state.blocks[i];
      const st = new Uint8Array(38);
      const sdv = new DataView(st.buffer);
      st[0] = i;
      st[1] = b.type & 0xFF;
      st[2] = (b.subtype || 0) & 0xFF;
      st[3] = (b.flags || 0) & 0xFF;
      st[4] = (b.branch || 0) & 1;
      st[5] = b.enabled ? 1 : 0;
      for (let k = 0; k < 8; k++) sdv.setFloat32(6 + k * 4, Number(b.p[k] || 0), true);
      await transport.send(Opcode.SetStageFull, st);
    }
  } catch (_) {}
}

async function uploadFloatArray(opcode, floats, onProgress) {
  const CHUNK = 64;
  for (let off = 0; off < floats.length; off += CHUNK) {
    const cnt = Math.min(CHUNK, floats.length - off);
    const isLast = (off + cnt) >= floats.length;
    const pay = new Uint8Array(8 + cnt * 4);
    const dv = new DataView(pay.buffer);
    dv.setUint16(0, off, true);
    dv.setUint16(2, cnt, true);
    pay[4] = isLast ? 1 : 0;
    for (let i = 0; i < cnt; i++) dv.setFloat32(8 + i * 4, floats[off + i], true);
    const resp = await transport.send(opcode, pay);
    if (!resp.payload || resp.payload[0] !== 1) {
      throw new Error(`Hardware rejeitou chunk @${off} (len ${cnt}).`);
    }
    if (onProgress) onProgress(off + cnt, floats.length);
  }
}

async function loadRigObject(rig) {
  state.presetName = rig.presetName;
  state.bpm = rig.bpm || 120;
  state.inputHpfHz = rig.inputHpfHz ?? 35;
  state.masterDb = rig.masterDb ?? 6.0;
  state.sceneNames = Array.isArray(rig.sceneNames) ? [...rig.sceneNames] : ["S1 Clean", "S2 Crunch", "S3 Whammy", "S4 Cloud"];
  state.blocks = rig.blocks.map((b) => ({ ...b, p: [...(b.p || [0,0,0,0,0,0,0,0])] }));
  state.sceneMasks = [...rig.sceneMasks];
  state.selectedIdx = Math.min(state.selectedIdx, Math.max(0, state.blocks.length - 1));
  applySceneMask(0);
  document.getElementById("presetName").value = state.presetName;
  document.getElementById("bpmInput").value = state.bpm;
  renderAll();
  await syncFullRigToHardware();
}

function applySceneMask(sceneIdx) {
  state.scene = sceneIdx & 3;
  const mask = state.sceneMasks[state.scene] ?? 0;
  state.blocks.forEach((b, i) => { b.enabled = ((mask >> i) & 1) !== 0; });
}

function syncCurrentSceneMask() {
  let mask = 0;
  state.blocks.forEach((b, i) => { if (b.enabled) mask |= (1 << i); });
  state.sceneMasks[state.scene] = mask;
}

function describeSceneEffects(sceneIdx) {
  const mask = state.sceneMasks[sceneIdx] ?? 0;
  const names = [];
  state.blocks.forEach((b, i) => {
    if (((mask >> i) & 1) === 0) return;
    const def = BLOCK_DEFS[b.type];
    if (!def) return;
    const sub = def.subtypes ? def.subtypes[b.subtype] : "";
    names.push(sub ? `${def.name} (${sub})` : def.name);
  });
  return names.length ? names.join(" · ") : "Bypass limpo";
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

function toggleFreezeByType(blockType) {
  const idx = state.blocks.findIndex((b) => b.type === blockType);
  if (idx < 0) return;
  const blk = state.blocks[idx];
  blk.enabled = true;
  blk.flags ^= 2;
  syncCurrentSceneMask();
  pushParam(idx, blk.enabled, 255, blk.flags);
  renderAll();
}

function applySceneTheme() {
  document.body.classList.remove("scene-theme-0", "scene-theme-1", "scene-theme-2", "scene-theme-3");
  document.body.classList.add(`scene-theme-${state.scene}`);
  const sm = SCENE_META[state.scene];
  const pill = document.getElementById("chainScenePill");
  if (pill) {
    pill.className = `scene-pill scene-${state.scene}`;
    pill.innerHTML = `<span class="scene-dot"></span>${sm.name} · ${sm.ledName}`;
  }
  const kicker = document.getElementById("stageSceneKicker");
  if (kicker) kicker.textContent = `${sm.name.toUpperCase()} · ${sm.ledName}`;
}

function renderChain() {
  const wrap = document.getElementById("chainWrap");
  wrap.innerHTML = "";
  state.blocks.forEach((blk, idx) => {
    if (idx > 0) {
      const arrow = document.createElement("span");
      arrow.className = "chain-arrow";
      arrow.textContent = "›";
      wrap.appendChild(arrow);
    }
    const def = BLOCK_DEFS[blk.type] || { name: `Block ${blk.type}`, cat: "dyn", catLabel: "FX" };
    const el = document.createElement("div");
    el.className = `node cat-${def.cat} ${blk.enabled ? "enabled" : "bypassed"} ${idx === state.selectedIdx ? "selected" : ""}`;
    el.draggable = true;
    const subLabel = def.subtypes ? def.subtypes[blk.subtype] || "" : "";
    const freezeBadge = (def.hasFreeze && (blk.flags & 2)) ? " ❄" : "";
    el.innerHTML = `
      <div class="head">
        <span>#${idx + 1}</span>
        <span class="power-btn" title="Ligar/Desligar bloco"></span>
      </div>
      <div class="title">${def.name}${freezeBadge}</div>
      <div class="tag-row">
        <span class="tag">${subLabel || def.catLabel}</span>
        <span class="state-txt">${blk.enabled ? "ON" : "OFF"}</span>
      </div>
    `;
    const toggleFn = (e) => {
      e.stopPropagation();
      blk.enabled = !blk.enabled;
      syncCurrentSceneMask();
      pushParam(idx, blk.enabled, 0, blk.p[0]);
      renderAll();
    };
    el.querySelector(".power-btn").addEventListener("click", toggleFn);
    el.addEventListener("dblclick", toggleFn);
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
        syncFullRigToHardware();
      }
    });
    wrap.appendChild(el);
  });
}

function renderInspector() {
  const blk = state.blocks[state.selectedIdx];
  const card = document.getElementById("inspectorCard");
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
  card.style.setProperty("--ic", CAT_COLORS[def.cat] || "var(--cyan)");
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
    fbtn.className = `btn ${frozen ? "freeze-on" : ""}`;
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
    lbl.className = "btn primary";
    lbl.innerHTML = `Carregar .nam A2 Lite (TONE3000) <input type="file" accept=".nam,.json" hidden />`;
    const info = document.createElement("span");
    info.style.fontSize = "0.8rem";
    info.style.color = "var(--muted)";
    info.textContent = state.namFile;
    lbl.querySelector("input").addEventListener("change", async (e) => {
      const f = e.target.files[0];
      if (!f) return;
      try {
        const parsed = parseTolerantJson(await f.text(), f.name);
        const nam = extractNamA2Lite(parsed, f.name);
        info.textContent = `Enviando ${nam.weights.length} pesos ao NUX...`;
        await uploadFloatArray(Opcode.UploadNamChunk, nam.weights, (done, tot) => {
          info.textContent = `Enviando NAM: ${Math.round((done * 100) / tot)}%`;
        });
        blk.enabled = true;
        syncCurrentSceneMask();
        await pushParam(state.selectedIdx, true, 0, blk.p[0]);
        state.namFile = `${nam.label} · ATIVO NO NUX`;
        renderAll();
      } catch (err) {
        alert(`Erro no .nam: ${err.message}`);
        info.textContent = state.namFile;
      }
    });
    extraEl.append(lbl, info);
  }
  if (def.fileKind === "ir") {
    const lbl = document.createElement("label");
    lbl.className = "btn primary";
    lbl.innerHTML = `Carregar Cab IR (.wav) <input type="file" accept=".wav" hidden />`;
    const info = document.createElement("span");
    info.style.fontSize = "0.8rem";
    info.style.color = "var(--muted)";
    info.textContent = state.irFile;
    lbl.querySelector("input").addEventListener("change", async (e) => {
      const f = e.target.files[0];
      if (!f) return;
      try {
        const ir = parseAndResampleWavIR(await f.arrayBuffer(), f.name);
        info.textContent = `Enviando ${ir.taps.length} taps ao NUX...`;
        await uploadFloatArray(Opcode.UploadIrChunk, ir.taps, (done, tot) => {
          info.textContent = `Enviando Cab IR: ${Math.round((done * 100) / tot)}%`;
        });
        blk.enabled = true;
        syncCurrentSceneMask();
        await pushParam(state.selectedIdx, true, 0, blk.p[0]);
        state.irFile = `${ir.label} · ATIVO NO NUX`;
        renderAll();
      } catch (err) {
        alert(`Erro no Cab IR .wav: ${err.message}`);
        info.textContent = state.irFile;
      }
    });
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
  applySceneTheme();

  document.querySelectorAll("#sceneTabs .scene-btn").forEach((b) => {
    const idx = Number(b.dataset.scene);
    b.classList.toggle("active", idx === state.scene);
    const labelSpan = b.querySelector("span:last-child");
    if (labelSpan && state.sceneNames[idx]) labelSpan.textContent = state.sceneNames[idx];
  });

  document.getElementById("stagePresetTitle").textContent =
    `${String(state.presetSlot + 1).padStart(2, "0")} — ${state.presetName}`;

  const stWrap = document.getElementById("stageScenes");
  stWrap.innerHTML = "";
  SCENE_META.forEach((sm, i) => {
    const btn = document.createElement("button");
    btn.className = `stage-scene scene-${i} ${i === state.scene ? "active" : ""}`;
    const label = (state.sceneNames[i] || sm.name).replace(/^S\d+\s*/, "");
    btn.innerHTML = `
      <div class="st-top">
        <span>SCENE ${i + 1} · ${sm.ledName}</span>
        <span class="st-led"></span>
      </div>
      <div class="st-name">${label}</div>
      <div class="st-fx">${describeSceneEffects(i)}</div>
    `;
    btn.addEventListener("click", () => selectScene(i));
    stWrap.appendChild(btn);
  });

  // Update Stage View quick Freeze buttons & active effect chips
  const revBlk = state.blocks.find((b) => b.type === 14);
  const dlyBlk = state.blocks.find((b) => b.type === 13);
  const btnFRev = document.getElementById("btnStageFreezeRev");
  const btnFDly = document.getElementById("btnStageFreezeDly");
  if (btnFRev) {
    const on = Boolean(revBlk && (revBlk.flags & 2));
    btnFRev.className = `btn stage-action-btn ${on ? "freeze-on" : ""}`;
    btnFRev.textContent = on ? "❄ FREEZE Reverb: ATIVO (F)" : "❄ FREEZE Reverb (F)";
  }
  if (btnFDly) {
    const on = Boolean(dlyBlk && (dlyBlk.flags & 2));
    btnFDly.className = `btn stage-action-btn ${on ? "freeze-on" : ""}`;
    btnFDly.textContent = on ? "❄ FREEZE Delay: ATIVO" : "❄ FREEZE Delay";
  }

  const chipsWrap = document.getElementById("stageActiveChain");
  if (chipsWrap) {
    chipsWrap.innerHTML = "";
    state.blocks.filter((b) => b.enabled).forEach((b) => {
      const def = BLOCK_DEFS[b.type];
      if (!def) return;
      const chip = document.createElement("span");
      chip.className = "stage-fx-chip";
      chip.style.setProperty("--nc", CAT_COLORS[def.cat] || "var(--cyan)");
      const sub = def.subtypes ? ` (${def.subtypes[b.subtype]})` : "";
      const frz = (def.hasFreeze && (b.flags & 2)) ? " ❄" : "";
      chip.textContent = `${def.name}${sub}${frz}`;
      chipsWrap.appendChild(chip);
    });
  }
}

function renderAll() {
  renderChain();
  renderInspector();
  renderScenesAndStage();
}

async function selectScene(idx) {
  applySceneMask(idx);
  try { await transport.send(Opcode.SelectScene, new Uint8Array([state.scene])); } catch (_) {}
  renderAll();
}

function initControls() {
  const sigSel = document.getElementById("signatureSelect");
  if (sigSel) {
    SIGNATURE_PRESETS.forEach((p, idx) => {
      const opt = document.createElement("option");
      opt.value = idx;
      opt.textContent = p.presetName;
      sigSel.appendChild(opt);
    });
    sigSel.addEventListener("change", () => {
      const p = SIGNATURE_PRESETS[Number(sigSel.value)];
      if (p) loadRigObject(p);
    });
  }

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
    syncFullRigToHardware();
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
    syncFullRigToHardware();
  });

  document.getElementById("splitMode").addEventListener("change", (e) => {
    state.splitMode = Number(e.target.value);
    syncFullRigToHardware();
  });
  document.getElementById("joinMode").addEventListener("change", (e) => {
    state.joinMode = Number(e.target.value);
    syncFullRigToHardware();
  });

  document.getElementById("btnSaveFlash").addEventListener("click", async () => {
    try {
      await transport.send(Opcode.SavePreset, new Uint8Array([state.presetSlot]));
      alert(`Preset #${state.presetSlot + 1} ("${state.presetName}") salvo com gravação atômica A/B!`);
    } catch (e) {
      alert(`Erro ao salvar: ${e.message}`);
    }
  });

  const toggleStage = () => {
    document.body.classList.toggle("stage-mode");
    const btn = document.getElementById("btnStage");
    btn.classList.toggle("active", document.body.classList.contains("stage-mode"));
  };
  document.getElementById("btnStage").addEventListener("click", toggleStage);
  document.getElementById("btnExitStage").addEventListener("click", toggleStage);

  document.getElementById("btnStageFreezeRev").addEventListener("click", () => toggleFreezeByType(14));
  document.getElementById("btnStageFreezeDly").addEventListener("click", () => toggleFreezeByType(13));

  // Keyboard shortcuts: 1-4 scenes, F freeze reverb, Esc exit stage view
  window.addEventListener("keydown", (e) => {
    if (["INPUT", "SELECT", "TEXTAREA"].includes(document.activeElement?.tagName)) return;
    if (e.key >= "1" && e.key <= "4") selectScene(Number(e.key) - 1);
    else if (e.key === "f" || e.key === "F") toggleFreezeByType(14);
    else if (e.key === "Escape" && document.body.classList.contains("stage-mode")) toggleStage();
  });

  const volSlider = document.getElementById("masterVolSlider");
  const volVal = document.getElementById("masterVolVal");
  if (volSlider && volVal) {
    volSlider.addEventListener("input", async () => {
      const db = Number(volSlider.value);
      state.masterDb = db;
      volVal.textContent = `${db >= 0 ? "+" : ""}${db} dB`;
      const pay = new Uint8Array(4);
      new DataView(pay.buffer).setFloat32(0, db, true);
      try { await transport.send(Opcode.SetMasterVol, pay); } catch (_) {}
    });
  }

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
      badge.textContent = "USB AO VIVO (MR01)";
      badge.className = "badge ok";
      btn.textContent = "Desconectar USB";
      document.getElementById("diagBox").innerHTML = "<strong>USB MR01 conectado!</strong><br/>Sincronizando rig atual com o RT1176...";
      await syncFullRigToHardware();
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
      const obj = parseTolerantJson(await f.text(), f.name);
      const rig = importExternalPreset(obj);
      await loadRigObject(rig);
      alert(`Preset importado (${rig.source}): "${rig.presetName}" (${rig.blocks.length} blocos)`);
    } catch (err) {
      alert(`Falha ao importar preset: ${err.message}`);
    }
  });
}

function updateTunerUI(t) {
  const noteEl = document.getElementById("tunerNote");
  const metaEl = document.getElementById("tunerMeta");
  const needleEl = document.getElementById("tunerNeedle");
  const sNoteEl = document.getElementById("stageTunerNote");
  const sMetaEl = document.getElementById("stageTunerMeta");
  const sNeedleEl = document.getElementById("stageTunerNeedle");

  if (t.tuner.valid) {
    const note = NOTE_NAMES[((t.tuner.midi % 12) + 12) % 12];
    const oct = Math.floor(t.tuner.midi / 12) - 1;
    const txt = `${note}${oct}`;
    const meta = `${t.tuner.hz.toFixed(1)} Hz · ${t.tuner.cents >= 0 ? "+" : ""}${t.tuner.cents.toFixed(1)} cents`;
    const pct = 50 + Math.max(-50, Math.min(50, t.tuner.cents));
    const inTune = Math.abs(t.tuner.cents) <= 4.0;

    noteEl.textContent = txt;
    noteEl.classList.toggle("in-tune", inTune);
    metaEl.textContent = meta;
    needleEl.style.left = `${pct}%`;

    sNoteEl.textContent = txt;
    sNoteEl.classList.toggle("in-tune", inTune);
    sMetaEl.textContent = meta;
    sNeedleEl.style.left = `${pct}%`;
  } else if (transport.mode === "usb") {
    noteEl.textContent = "--";
    noteEl.classList.remove("in-tune");
    metaEl.textContent = "Aguardando nota na guitarra...";
    sNoteEl.textContent = "--";
    sNoteEl.classList.remove("in-tune");
    sMetaEl.textContent = "Toque uma corda...";
  }
}

let telemetryBusy = false;
async function pollTelemetry() {
  if (telemetryBusy) return;
  telemetryBusy = true;
  try {
    const frame = await transport.send(Opcode.GetTelemetry);
    const t = parseTelemetry(frame.payload);
    if (!t) return;

    // Follow physical PRESET button scene changes automatically!
    if (transport.mode === "usb" && typeof t.activeScene === "number" && (t.activeScene & 3) !== state.scene) {
      applySceneMask(t.activeScene & 3);
      renderAll();
    }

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

    updateTunerUI(t);

    const lp = LOOPER_LABELS[t.looperState ?? 0] || "EMPTY";
    document.getElementById("looperBadge").textContent = lp;
    const sLp = document.getElementById("stageLooperBadge");
    if (sLp) sLp.textContent = `LOOPER: ${lp}`;

    const codecStatus = t.audioFlags !== undefined
      ? `AK4619: ${(t.audioFlags & 1) ? "OK" : "FAIL"} (${(t.audioFlags >> 8) & 0xFF}/21) · PLL: ${(t.audioFlags & 4) ? "LOCK" : "OFF"} · NAM: ${(t.audioFlags & 8) ? "ATIVO" : "OFF"} · IR: ${(t.audioFlags & 16) ? "ATIVO" : "OFF"} · IRQs: ${t.saiIrqCount}`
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
applySceneMask(0);
renderAll();
setInterval(pollTelemetry, 250);
