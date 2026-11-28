// SPDX-License-Identifier: GPL-3.0-only
// RAINBOW37: web/songs.html's own script, run in node against a stand-in page (the elements it uses) and a stand-in
// keyboard (Web MIDI: INFO with the song slots tag, LIST, PUT, ERASE as editor.c answers them):
//   a .mid dropped: its tune chosen, its name and tempo, the beats of its bar, the picture drawn, sendable
//   the bars, the key and the tempo changed: the song follows; bars with no tune: said so, not sendable
//   connect: the keyboard found by its port, its 12 slots listed, the first empty one chosen
//   send: the record the keyboard gets is the page's song (ku_valid), the slot named; remove: the slot emptied
//   a firmware without song slots, or no keyboard: said so, nothing sent
//   node web/test_songs_page.mjs
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import * as K from "./kidsong.js";

const here = fileURLToPath(new URL(".", import.meta.url));
let bad = 0;
const check = (what, ok) => { console.log(`songs page: ${what.padEnd(90)} ${ok ? "ok" : "FAIL"}`); if (!ok) bad++; };
const tick = (ms = 0) => new Promise((r) => setTimeout(r, ms));

// ---- the page's elements
const html = readFileSync(here + "songs.html", "utf8");
const els = {};
class El {
  constructor(id, attrs) {
    this.id = id; this.listeners = {}; this.dataset = {}; this.textContent = ""; this._html = "";
    this.hidden = / hidden[ >]/.test(attrs); this.disabled = / disabled[ >]/.test(attrs);
    this.checked = / checked[ >]/.test(attrs);
    this.value = (/value="([^"]*)"/.exec(attrs) || [, ""])[1];
    this.classList = { add() {}, remove() {} };
    this.width = 1300; this.height = 440;
  }
  addEventListener(t, f) { (this.listeners[t] ||= []).push(f); }
  async fire(t, ev = {}) { for (const f of this.listeners[t] || []) await f({ target: this, preventDefault() {}, ...ev }); }
  set innerHTML(h) {                              // (a select's options: its value the selected or the first one's)
    this._html = h;
    const opts = [...h.matchAll(/<option value="([^"]*)"([^>]*)>/g)];
    if (opts.length) { const sel = opts.find((o) => / selected/.test(o[2])); this.value = (sel || opts[0])[1]; this.options = opts.map((o) => o[1]); }
  }
  get innerHTML() { return this._html; }
  get innerText() { return this._html.replace(/<[^>]+>/g, " "); }
  getContext() { return new Proxy({}, { get: (o, k) => (k in o ? o[k] : () => {}), set: (o, k, v) => { o[k] = v; return true; } }); }
}
for (const m of html.matchAll(/<(\w+)([^>]*?) id="([a-z]+)"([^>]*)>/g)) els[m[3]] = new El(m[3], m[2] + m[4] + " ");
let draws = 0;
els.roll.getContext = () => new Proxy({}, { get: (o, k) => (k === "clearRect" ? () => { draws++; } : k in o ? o[k] : () => {}), set: (o, k, v) => { o[k] = v; return true; } });
globalThis.document = { getElementById: (id) => els[id], documentElement: {} };
globalThis.getComputedStyle = () => ({ getPropertyValue: () => "#000" });
globalThis.matchMedia = () => ({ addEventListener() {} });
globalThis.requestAnimationFrame = () => 0;
globalThis.cancelAnimationFrame = () => {};
let confirms = 0;
globalThis.confirm = () => { confirms++; return true; };

// ---- the keyboard
const unpack = (a) => { const out = []; let i = 0; while (i < a.length) { const m = a[i++], k = Math.min(7, a.length - i); for (let j = 0; j < k; j++) out.push(a[i++] | (((m >> j) & 1) << 7)); } return out; };
const kb = { slots: Array.from({ length: 12 }, () => null), withSlots: true, sent: [], got: null };
function answer(m) {
  const H = K.HDR, txt = (s) => [...s].map((c) => c.charCodeAt(0));
  if (m[4] === 1) return [...H, 1, ...txt("FELUCCA 1.2"), 0, 9, 0x4C, 1, 1, ...(kb.withSlots ? [0x4B, 1, 12] : []), 0xF7];
  if (!kb.withSlots) return null;
  if (m[4] === 96) return [...H, 96, 12, 320 & 127, 320 >> 7, ...kb.slots.flatMap((s) => (s ? [1, s[3], s[5], ...txt(String.fromCharCode(...s.slice(8, 24)).replace(/\0.*$/s, "")), 0] : [0, 0, 0, 0])), 0xF7];
  if (m[4] === 97) {
    const rec = unpack(m.slice(6, -1)), ok = rec.length === 320 && !K.validRecord(Uint8Array.from(rec)).length;
    if (ok) { kb.slots[m[5]] = rec; kb.got = rec; }
    return [...H, 97, m[5], ok ? 0 : 1, 0xF7];
  }
  if (m[4] === 98) { kb.slots[m[5]] = null; return [...H, 98, m[5], 0, 0xF7]; }
  return null;
}
function port(name) {
  const p = { name, state: "connected", onmidimessage: null, open: async () => {} };
  return p;
}
const input = port("SMK-37 Elite"), output = port("SMK-37 Elite"), other = port("Some Synth");
output.send = (bytes) => {
  kb.sent.push(bytes);
  const r = answer(bytes);
  if (r) setTimeout(() => input.onmidimessage && input.onmidimessage({ data: Uint8Array.from(r) }), 5);
};
other.send = () => { throw new Error("never sent to other gear"); };
let ports = [input];
Object.defineProperty(globalThis, "navigator", { configurable: true, value: { requestMIDIAccess: async () =>
  ({ inputs: new Map(ports.map((p, i) => [i, p])), outputs: new Map([[0, output], [1, other]]) }) } });

// ---- the page's script, with kidsong.js from here
const js = /<script type="module">([\s\S]*?)<\/script>/.exec(html)[1].replace('import * as K from "./kidsong.js";', "");
globalThis.K = K;
await import("data:text/javascript;base64," + Buffer.from("const K = globalThis.K;\n" + js).toString("base64"));

// a .mid: TWINKLE as test_songs.mjs writes it, in two tracks and two octaves up
function vlq(v) { const o = [v & 0x7F]; while ((v >>= 7)) o.unshift((v & 0x7F) | 0x80); return o; }
function trk(ev) { ev.sort((a, b) => a[0] - b[0]); const o = []; let t = 0; for (const [tk, ...b] of ev) { o.push(...vlq(tk - t), ...b); t = tk; } o.push(0, 0xFF, 0x2F, 0); return [0x4D, 0x54, 0x72, 0x6B, 0, 0, o.length >> 8, o.length & 255, ...o]; }
const PC = { C: 0, D: 2, E: 4, F: 5, G: 7, A: 9 }, tune = "C4 C4 G4 G4 A4 A4 G4h F4 F4 E4 E4 D4 D4 C4h".split(" ");
const mel = [[0, 0xFF, 3, 6, ...[..."Melody"].map((c) => c.charCodeAt(0))]], acc = [];
let t = 0;
for (const x of tune) { const p = PC[x[0]] + 12 * (+x[1] + 1) + 24, d = x[2] === "h" ? 8 : 4; mel.push([t * 120, 0x90, p, 90], [(t + d) * 120, 0x80, p, 0]); t += d; }
"C F/C F/C G/C".split(" ").forEach((c, k) => c.split("/").concat(c.split("/")).slice(0, 2).forEach((h, i) => { const r = PC[h], a = (k * 16 + i * 8) * 120; acc.push([a, 0x91, 36 + r, 80], [a + 950, 0x81, 36 + r, 0]); }));
const head = [[0, 0xFF, 0x51, 3, 0x09, 0xF2, 0x7D], [0, 0xFF, 0x58, 4, 4, 2, 24, 8]];
const bytes = new Uint8Array([0x4D, 0x54, 0x68, 0x64, 0, 0, 0, 6, 0, 1, 0, 3, 1, 0xE0, ...trk(head), ...trk(mel), ...trk(acc)]);
const file = { name: "twinkle_little_star.mid", arrayBuffer: async () => bytes.buffer };

await els.drop.fire("drop", { dataTransfer: { files: [file] } });
await tick(20);
check("a .mid dropped: the song shown, its tune track chosen", !els.edit.hidden && /Melody/.test(els.part.innerHTML) && els.part.value === "0");
check(`... named from the file (${els.name.value}), its tempo (${els.bpm.value})`, els.name.value === "TWINKLE LITTLE" && els.bpm.value == 92);
check("... bars 1 to 4, of 4 (4/4); 4/4 beats only", els.from.value == 1 && els.to.value == 4 && /of 4 \(4\/4\)/.test(els.barinfo.textContent) &&
  !/WALTZ/.test(els.beat.innerHTML) && /DANCE/.test(els.beat.innerHTML));
check(`... drawn; summed up: ${els.sum.textContent}`, draws > 0 && /14 notes, 4 bars/.test(els.sum.textContent));
check("... the song as notes (kid.c notation), two octaves down onto the keys", /"C4 C4 G4 G4 A4 A4 G4h/.test(els.text.textContent));
check("... not sendable before a keyboard is connected", els.send.disabled);

els.from.value = 2; els.to.value = 3;
await els.from.fire("input");
check(`bars 2 to 3: ${els.sum.textContent}`, /7 notes, 2 bars/.test(els.sum.textContent) && /"A4 A4 G4h F4 F4 E4 E4"/.test(els.text.textContent));
els.tr.value = "2";
await els.tr.fire("change");
check("up 2 semitones: the notes 2 higher", /"B4 B4 A4h G4 G4 F#4 F#4"/.test(els.text.textContent));
els.bpm.value = 70;
await els.bpm.fire("input");
check("tempo 70: the song's", / at 70/.test(els.sum.textContent));
els.from.value = 9; els.to.value = 9;
await els.from.fire("input");
check(`bars with no tune: said so (${els.ferr.textContent}), not sendable`, /no notes/.test(els.ferr.textContent) && els.send.disabled);
els.from.value = 1; els.to.value = 4; els.tr.value = "0"; els.bpm.value = 92;
await els.from.fire("input");

ports = [];
await els.conn.fire("click");
await tick(20);
check(`no keyboard: said so (${els.cstat.textContent.slice(0, 40)}…), nothing sent`, /No keyboard found/.test(els.cstat.textContent) && !kb.sent.length);
ports = [other, input];
kb.withSlots = false;
await els.conn.fire("click");
await tick(50);
check("a firmware without song slots: said so, other gear never sent anything", /without song slots/.test(els.cstat.textContent) && els.dev.hidden);
kb.withSlots = true;
kb.slots[0] = Array.from(K.encodeRecord({ name: "OLD ONE", bpm: 100, beat: 0, bar: 16, pick: 0, notes: [[0, 4]], chords: [] }));
await els.conn.fire("click");
await tick(80);
check(`connect: ${els.cstat.textContent}; 12 slots listed, slot 2 (the first empty) chosen`, /connected/.test(els.cstat.textContent) &&
  !els.dev.hidden && (els.slots.innerHTML.match(/<tr>/g) || []).length === 12 && /OLD ONE/.test(els.slots.innerHTML) &&
  /value="1" checked/.test(els.slots.innerHTML) && !els.send.disabled);

await els.send.fire("click");
await tick(80);
const want = K.encodeRecord(K.convert(K.parseMidi(bytes), { name: "TWINKLE LITTLE" }).song);
check(`send: ${els.status.textContent}`, /is in slot 2/.test(els.status.textContent) && !els.after.hidden && kb.slots[1] &&
  JSON.stringify(kb.got) === JSON.stringify(Array.from(want)) && /TWINKLE LITTLE/.test(els.slots.innerHTML));
check("... nothing asked (an empty slot)", confirms === 0);

await els.slots.fire("change", { target: { name: "slot", value: "0" } });
await els.send.fire("click");
await tick(80);
check("sent into slot 1 (OLD ONE): asked first, replaced", confirms === 1 && /is in slot 1/.test(els.status.textContent) &&
  !/OLD ONE/.test(els.slots.innerHTML));

await els.slots.fire("click", { target: { dataset: { erase: "1" } } });
await tick(80);
check(`remove slot 2: asked, ${els.status.textContent}`, confirms === 2 && /Slot 2 is empty/.test(els.status.textContent) && !kb.slots[1]);

console.log(bad ? `songs page: ${bad} FAILED` : "songs page: all ok");
process.exit(bad ? 1 : 0);
