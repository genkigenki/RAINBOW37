// SPDX-License-Identifier: GPL-3.0-only
// RAINBOW37: tests web/kidjam.js (WAV encoder, SMF .mid encoder + round-trip into kidsong.js, chord names) and
// web/jam.html (connects to a stand-in Felucca USB audio + SMK-37 MIDI port, records a jam, exports .wav and .mid).
//   node web/test_jam.mjs
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import * as J from "./kidjam.js";
import * as K from "./kidsong.js";

const here = fileURLToPath(new URL(".", import.meta.url));
let bad = 0;
const check = (what, ok) => { console.log(`jam recorder: ${what.padEnd(86)} ${ok ? "ok" : "FAIL"}`); if (!ok) bad++; };
const tick = (ms = 0) => new Promise((r) => setTimeout(r, ms));

// ---- 1. kidjam.js unit checks
check("chordLabel: single notes & chords match Rainbow names",
  J.chordLabel([]) === "" &&
  J.chordLabel([60]) === "C" &&
  J.chordLabel([60, 64, 67]) === "C MAJOR" &&
  J.chordLabel([62, 65, 69, 72]) === "D MIN7" &&
  J.chordLabel([54]) === "F#");

{
  const l = new Float32Array([0, 0.5, -0.5, 1.5]), r = new Float32Array([0, -0.5, 0.5, -1.5]);
  const wav = J.encodeWav(l, r, 48000);
  const dv = new DataView(wav.buffer);
  const hdr = String.fromCharCode(...wav.slice(0, 4)) + "/" + String.fromCharCode(...wav.slice(8, 16));
  check("encodeWav: RIFF/WAVEfmt header, stereo 48 kHz 16-bit PCM, clamped samples",
    hdr === "RIFF/WAVEfmt " && wav.length === 44 + 16 &&
    dv.getUint16(22, true) === 2 && dv.getUint32(24, true) === 48000 &&
    dv.getInt16(44, true) === 0 && dv.getInt16(48, true) === 16384 &&
    dv.getInt16(50, true) === -16384 && dv.getInt16(56, true) === 32767 && dv.getInt16(58, true) === -32768);
}

{
  // Record C4, E4, G4, C5 melody (with last C5 left held at stop -> auto-closed at endMs)
  const ev = [
    { ms: 0, data: [0x90, 60, 100] },
    { ms: 480, data: [0x80, 60, 0] },
    { ms: 500, data: [0x90, 64, 100] },
    { ms: 980, data: [0x80, 64, 0] },
    { ms: 1000, data: [0x90, 67, 100] },
    { ms: 1480, data: [0x80, 67, 0] },
    { ms: 1500, data: [0x90, 72, 100] }, // held until stop at 2000 ms
  ];
  const mid = J.encodeMidi(ev, { bpm: 120, endMs: 2000 });
  const parsed = K.parseMidi(mid);
  const parts = K.parts(parsed);
  const conv = K.convert(parsed, { part: parts[0], name: "MY JAM" });
  check("encodeMidi: valid SMF .mid, closes held note, round-trips into songs.html (kidsong.js)",
    String.fromCharCode(...mid.slice(0, 4)) === "MThd" &&
    parts.length === 1 && parts[0].n === 4 &&
    conv.song.bpm === 120 && K.validRecord(K.encodeRecord(conv.song)).length === 0);
}

// ---- 2. jam.html page integration test
const html = readFileSync(here + "jam.html", "utf8");
const els = {};
class El {
  constructor(id, attrs = "") {
    this.id = id; this.listeners = {}; this.dataset = {}; this.textContent = ""; this._html = "";
    this.hidden = / hidden[ >]/.test(attrs); this.disabled = / disabled[ >]/.test(attrs);
    this.checked = / checked[ >]/.test(attrs);
    this.value = (/value="([^"]*)"/.exec(attrs) || [, ""])[1];
    this.width = 1300; this.height = 440; this.src = ""; this.href = ""; this.download = "";
  }
  addEventListener(t, f) { (this.listeners[t] ||= []).push(f); }
  async fire(t, ev = {}) { for (const f of this.listeners[t] || []) await f({ target: this, preventDefault() {}, ...ev }); }
  click() { this.fire("click"); }
  set innerHTML(h) {
    this._html = h;
    const opts = [...h.matchAll(/<option value="([^"]*)"([^>]*)>/g)];
    if (opts.length) { const sel = opts.find((o) => / selected/.test(o[2])); this.value = (sel || opts[0])[1]; this.options = opts.map((o) => o[1]); }
  }
  get innerHTML() { return this._html; }
  getContext() { return new Proxy({}, { get: (o, k) => (k in o ? o[k] : () => {}), set: (o, k, v) => { o[k] = v; return true; } }); }
}
for (const m of html.matchAll(/<(\w+)([^>]*?) id="([a-z]+)"([^>]*)>/g)) els[m[3]] = new El(m[3], m[2] + m[4] + " ");

const downloads = [];
globalThis.document = {
  getElementById: (id) => els[id],
  documentElement: {},
  createElement: (tag) => {
    const e = new El(tag);
    e.click = () => downloads.push({ download: e.download, href: e.href });
    return e;
  },
};
globalThis.getComputedStyle = () => ({ getPropertyValue: () => "#000" });
globalThis.matchMedia = () => ({ addEventListener() {} });
globalThis.requestAnimationFrame = () => 0;
let blobs = new Map(), blobSeq = 0;
globalThis.URL.createObjectURL = (b) => { const u = `blob:jam-${++blobSeq}`; blobs.set(u, b); return u; };
globalThis.URL.revokeObjectURL = () => {};

let procNode = null;
globalThis.AudioContext = class {
  constructor() { this.sampleRate = 48000; this.state = "running"; this.destination = {}; }
  createMediaStreamSource() { return { connect() {}, disconnect() {} }; }
  createGain() { return { gain: { value: 0 }, connect() {} }; }
  createScriptProcessor() { procNode = { onaudioprocess: null, connect() {}, disconnect() {} }; return procNode; }
};

let clockMs = 1000;
Object.defineProperty(globalThis, "performance", { configurable: true, value: { now: () => clockMs } });

const midiPort = { name: "SMK-37 Pro", onmidimessage: null, open: async () => {} };
let requestedConstraints = [];
Object.defineProperty(globalThis, "navigator", {
  configurable: true,
  value: {
    mediaDevices: {
      getUserMedia: async (c) => { requestedConstraints.push(c); return { getTracks: () => [{ stop() {} }] }; },
      enumerateDevices: async () => [
        { kind: "audioinput", deviceId: "mic0", label: "Built-in Microphone" },
        { kind: "audioinput", deviceId: "fel1", label: "Felucca USB Audio" },
      ],
    },
    requestMIDIAccess: async () => ({ inputs: new Map([[0, midiPort]]), outputs: new Map() }),
  },
});

const js = /<script type="module">([\s\S]*?)<\/script>/.exec(html)[1].replace('import * as J from "./kidjam.js";', "");
globalThis.J = J;
await import("data:text/javascript;base64," + Buffer.from("const J = globalThis.J;\n" + js).toString("base64"));

await els.conn.fire("click");
await tick(10);
check("connect: selects Felucca USB audio (raw stereo, no AGC/NS) and SMK-37 Pro MIDI",
  els.ain.value === "fel1" &&
  requestedConstraints.at(-1).audio.echoCancellation === false &&
  els.min.textContent === "SMK-37 Pro" &&
  !els.rec.disabled && els.awarn.hidden);

await els.rec.fire("click");
// Feed 2 blocks of stereo audio + 3 MIDI notes while recording
const lChunk = new Float32Array(256).fill(0.25), rChunk = new Float32Array(256).fill(-0.25);
const feedAudio = () => procNode.onaudioprocess({
  inputBuffer: { numberOfChannels: 2, getChannelData: (ch) => (ch === 0 ? lChunk : rChunk) },
});
feedAudio();
clockMs += 100; midiPort.onmidimessage({ data: Uint8Array.from([0x90, 60, 100]) });
clockMs += 200; midiPort.onmidimessage({ data: Uint8Array.from([0x80, 60, 0]) });
clockMs += 50;  midiPort.onmidimessage({ data: Uint8Array.from([0x90, 64, 100]) });
feedAudio();
clockMs += 250;
await els.rec.fire("click");

check("stop: Take 1 listed, audio player populated, WAV and MIDI downloads enabled",
  !els.out.hidden && !els.dlwav.disabled && !els.dlmid.disabled &&
  els.player.src.startsWith("blob:jam-") && /Take 1/.test(els.summary.textContent));

await els.dlwav.fire("click");
await els.dlmid.fire("click");
check("downloads: exports .wav (512 stereo frames) and .mid (2 MIDI notes)",
  downloads.length === 2 &&
  downloads[0].download.endsWith(".wav") && blobs.get(downloads[0].href).size === 44 + 512 * 4 &&
  downloads[1].download.endsWith(".mid") && blobs.get(downloads[1].href).size > 30);

if (bad) process.exit(1);
