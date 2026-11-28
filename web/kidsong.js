// SPDX-License-Identifier: GPL-3.0-only
// RAINBOW37: a .mid file -> a song for Rainbow mode's FOLLOW and LISTEN (firmware/src/kid.c KU_*), and the SysEx that
// puts it into one of the keyboard's song slots (firmware/src/editor.c KSONG_*, web/EDITOR_PROTOCOL.md). Everything
// happens in the page: the file never leaves the computer except to the keyboard.
//
//   parseMidi(bytes)          a Standard MIDI File: its notes per track and channel, tempo, time signature
//   parts(midi)               the tracks / channels that could be the tune, the likeliest first
//   convert(midi, opts)       the song: the tune on the keys (F3..G5), its chords, its tempo and beat
//   encodeRecord(song)        the device's record (KU_REC bytes); validRecord(rec) as kid.c ku_valid
//   songText(song)            the song in kid.c KID_SONGS' notation (to read, or to add a free song to kid.c)
//   msgInfo / msgList / msgPut / msgErase, parseList / parseReply: the SysEx

export const KEY_LO = 53, KEY_HI = 79;              // F3 .. G5: the 27 keys (kid.c: key 0 .. 26)
export const MAXN = 112, MAXB = 32;                 // notes and rests, bars after the pickup (kid.c KS_MAXN, KS_MAXB)
export const REC = 320, NAME = 15, KU_CH = 24, KU_NOTE = 88, REST = 0xFF;
// kid.c KB_*: name, steps a bar (the order is the device's: tests/test_songs.mjs checks it against kid.c)
export const BEATS = [["DANCE", 16], ["MARCH", 16], ["SPOOKY", 16], ["ROCK", 16], ["DISCO", 16], ["HIP HOP", 16],
  ["TRAIN", 16], ["SAMBA", 16], ["REGGAE", 16], ["LULLABY", 16], ["HOEDOWN", 16], ["LOFI", 16], ["ACID", 16],
  ["WALTZ", 12], ["JIG", 12]];
export const KB = Object.fromEntries(BEATS.map(([n], i) => [n.replace(" ", ""), i]));
const PC_NAME = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];

// ------------------------------------------------------------------------------------------------- the file ---
function fail(msg) { return new Error(msg); }

export function parseMidi(bytes) {
  const b = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
  let p = 0;
  const tag = (at) => String.fromCharCode(b[at], b[at + 1], b[at + 2], b[at + 3]);
  const u32 = () => { const v = ((b[p] << 24) | (b[p + 1] << 16) | (b[p + 2] << 8) | b[p + 3]) >>> 0; p += 4; return v; };
  const u16 = () => { const v = (b[p] << 8) | b[p + 1]; p += 2; return v; };
  const vlq = () => { let v = 0, c; do { c = b[p++]; v = (v << 7) | (c & 0x7F); } while (c & 0x80 && p < b.length); return v; };
  let start = -1;
  for (let i = 0; i + 14 <= b.length && i < 64; i++) if (tag(i) === "MThd") { start = i; break; }   // (RIFF RMID too)
  if (start < 0) throw fail("This is not a MIDI file (no MThd).");
  p = start + 4;
  const hl = u32(), format = u16(), ntr = u16(), div = u16();
  if (div & 0x8000) throw fail("This MIDI file counts time in SMPTE frames, which is not supported.");
  if (!div) throw fail("This MIDI file has no time base.");
  p = start + 8 + hl;
  const tracks = [], tempos = [], sigs = [];
  let title = "";
  while (tracks.length < ntr && p + 8 <= b.length) {
    const id = tag(p); p += 4;
    const len = u32(), end = Math.min(p + len, b.length);
    if (id !== "MTrk") { p = end; continue; }
    let tick = 0, run = 0, name = "";
    const on = new Map(), notes = [];
    const text = (d) => String.fromCharCode(...d).replace(/[^\x20-\x7E]/g, " ").trim();
    while (p < end) {
      tick += vlq();
      let st = b[p];
      if (st & 0x80) { p++; if (st < 0xF0) run = st; } else if (run) st = run; else break;
      if (st === 0xFF) {
        const ty = b[p++], l = vlq(), d = b.subarray(p, p + l);
        p += l;
        if (ty === 0x51 && l === 3) tempos.push({ tick, us: (d[0] << 16) | (d[1] << 8) | d[2] });
        else if (ty === 0x58 && l >= 2) sigs.push({ tick, num: d[0], den: 1 << d[1] });
        else if (ty === 0x03 && !name) name = text(d);
        else if (ty === 0x2F) break;
        continue;
      }
      if (st === 0xF0 || st === 0xF7) { p += vlq(); continue; }
      const ch = st & 15, ty = st >> 4;
      const d1 = b[p++] & 0x7F, d2 = ty === 0xC || ty === 0xD ? 0 : b[p++] & 0x7F;
      const key = ch * 128 + d1;
      if (ty === 9 && d2) {
        if (!on.has(key)) on.set(key, []);
        on.get(key).push({ tick, vel: d2 });
      } else if (ty === 8 || ty === 9) {
        const q = on.get(key);
        if (q && q.length) { const s = q.shift(); notes.push({ t: s.tick, d: Math.max(1, tick - s.tick), p: d1, v: s.vel, ch }); }
      }
    }
    for (const [key, q] of on) for (const s of q) notes.push({ t: s.tick, d: Math.max(1, tick - s.tick), p: key & 127, v: s.vel, ch: key >> 7 });
    notes.sort((x, y) => x.t - y.t || y.p - x.p);
    if (!title && name && !notes.length) title = name;   // (a format 1 file's first track: the song's name)
    tracks.push({ name, notes });
    p = end;
  }
  if (!tracks.length) throw fail("This MIDI file has no tracks.");
  tempos.sort((x, y) => x.tick - y.tick);
  sigs.sort((x, y) => x.tick - y.tick);
  return { format, ppq: div, tracks, tempos, sigs, title };
}

// the tracks / channels that could be the tune (not channel 10: drums), the likeliest first
export function parts(midi) {
  const out = [];
  midi.tracks.forEach((tr, ti) => {
    const chs = [...new Set(tr.notes.map((n) => n.ch))].filter((c) => c !== 9);
    for (const ch of chs) {
      const notes = tr.notes.filter((n) => n.ch === ch);
      if (!notes.length) continue;
      let poly = 0;
      for (let i = 1; i < notes.length; i++) if (notes[i].t < notes[i - 1].t + notes[i - 1].d - midi.ppq / 8) poly++;
      const avg = notes.reduce((s, n) => s + n.p, 0) / notes.length;
      const named = /melod|vocal|voice|lead|sing|tune|solo|right|flute|whistle|soprano|main/i.test(tr.name);
      const label = `${tr.name || `Track ${ti + 1}`}${chs.length > 1 || !tr.name ? ` (channel ${ch + 1})` : ""}`;
      const score = avg + (named ? 25 : 0) - 60 * (poly / notes.length) + Math.min(notes.length, 200) / 20;
      out.push({ track: ti, ch, label, n: notes.length, avg: Math.round(avg), poly: poly / notes.length, score, notes });
    }
  });
  return out.sort((a, b) => b.score - a.score);
}

// ------------------------------------------------------------------------------------------ the conversion ---
export function cleanName(s) {
  return String(s || "").normalize("NFD").replace(/[̀-ͯ]/g, "").toUpperCase().replace(/[_]+/g, " ")
    .replace(/[^A-Z0-9 !\-?.'#]/g, "").replace(/\s+/g, " ").trim().slice(0, NAME).trim();
}

export function barOf(sig) {                       // a bar in sixteenths: 12 for 3/4, 6/8 (and 12/8: two of them)
  const num = sig ? sig.num : 4, den = sig ? sig.den : 4, len = (num * 16) / den;
  return (num === 3 && den === 4) || (den === 8 && len % 12 === 0) ? 12 : 16;
}

export function defaultBeat(bar, sig, bpm) {
  if (bar === 12) return sig && sig.den === 8 ? KB.JIG : KB.WALTZ;
  return bpm < 84 ? KB.LULLABY : KB.DANCE;
}

function chordRoot(w, bass) {                     // a half bar's pitch-class weights -> the root (0..11), -1 none
  let best = -1, bs = 0;
  const tot = w.reduce((a, b) => a + b, 0);
  if (tot <= 0) return -1;
  for (let r = 0; r < 12; r++) {
    for (const third of [4, 3]) {
      const s = w[r] + 0.8 * w[(r + third) % 12] + 0.6 * w[(r + 7) % 12] + 1.2 * bass[r] -
        0.3 * (w[(r + 1) % 12] + w[(r + 6) % 12] + w[(r + 11) % 12]);
      if (s > bs + 1e-9) { bs = s; best = r; }
    }
  }
  return best;
}

// opts: part (an entry of parts(), default the likeliest), startBar (0-based, default the tune's first bar), bars
// (default as many as fit), transpose (semitones, added to the octave that fits best), bpm, beat, name, legato
// (default true: a gap of a sixteenth, or of at most a quarter of the time from its note's start to the next note's,
// is the note let go early, not a rest; false: every gap a rest)
export function convert(midi, opts = {}) {
  const warnings = [];
  const ppq = midi.ppq, step = ppq / 4;
  const sig = midi.sigs[0] || null;
  if (midi.sigs.some((s) => s.num !== (sig || {}).num || s.den !== (sig || {}).den)) warnings.push("The time signature changes in this file; the first one is used.");
  const bar = barOf(sig);
  const fileBar = sig ? (sig.num * 16) / sig.den : 16;
  if (fileBar !== bar && fileBar !== 2 * bar && 2 * fileBar !== bar)
    warnings.push(`Its bars of ${sig.num}/${sig.den} are played as bars of ${bar === 12 ? "3/4" : "4/4"}.`);
  const fileBpm = midi.tempos.length ? Math.round(60e6 / midi.tempos[0].us) : 120;
  if (new Set(midi.tempos.map((t) => t.us)).size > 1) warnings.push("The tempo changes in this file; the first one is used.");
  const bpm = Math.max(40, Math.min(240, Math.round(opts.bpm || fileBpm)));
  const all = parts(midi);
  if (!all.length) throw fail("There are no notes in this file (other than drums).");
  const part = opts.part || all[0];
  const q = (t) => Math.round(t / step);

  // the tune, one note at a time: the highest note of those starting together, each cut where the next starts
  const at = new Map();
  for (const n of part.notes) {
    const s = q(n.t), e = Math.max(s + 1, q(n.t + n.d)), o = at.get(s);
    if (!o || n.p > o.p) at.set(s, { s, e: Math.max(e, o ? o.e : 0), p: n.p });
  }
  let seq = [...at.values()].sort((a, b) => a.s - b.s);
  if (seq.length < part.notes.length) warnings.push(`${part.notes.length - seq.length} notes played together were left out: the highest of each plays.`);
  for (let i = 0; i + 1 < seq.length; i++) if (seq[i].e > seq[i + 1].s) seq[i].e = seq[i + 1].s;

  // the bars chosen
  const sb = opts.startBar != null ? Math.max(0, opts.startBar | 0) : Math.floor((seq[0] ? seq[0].s : 0) / bar);
  const s0 = sb * bar, s1 = opts.bars ? s0 + opts.bars * bar : Infinity;
  seq = seq.filter((n) => n.s >= s0 && n.s < s1).map((n) => ({ ...n, e: Math.min(n.e, s1) }));
  if (!seq.length) throw fail("There are no notes of the tune in these bars.");
  const first = seq[0].s, off = first % bar, pick = off ? bar - off : 0;   // (a tune starting inside a bar: a pickup)
  const full = first + pick, limit = full + MAXB * bar;

  // the notes and rests, from the first note
  const legato = opts.legato !== false;
  let toks = [], t = first, cut = false;
  for (const n of seq) {
    if (n.s >= limit) { cut = true; break; }
    const gap = n.s - t, last = toks[toks.length - 1];
    if (gap > 0) {
      if (legato && last && last.p >= 0 && (gap <= 1 || gap * 4 <= last.len + gap)) last.len += gap;
      else toks.push({ p: -1, len: gap });
    }
    toks.push({ p: n.p, len: Math.min(n.e, limit) - n.s });
    t = Math.min(n.e, limit);
  }
  {   // (legato: the last note let go early too, held to its beat; a beat a quarter, or a dotted one in 6/8)
    const last = toks[toks.length - 1], beat = sig && sig.den === 8 ? 6 : 4, ext = (beat - ((t - full) % beat + beat) % beat) % beat;
    if (legato && last && last.p >= 0 && ext && ext * 4 <= last.len + ext && t + ext <= limit) last.len += ext;
  }
  if (toks.length > MAXN) {
    toks = toks.slice(0, MAXN);
    while (toks.length && toks[toks.length - 1].p < 0) toks.pop();
    cut = true;
  }
  const end = first + toks.reduce((a, k) => a + k.len, 0);
  const nb = Math.max(0, Math.ceil((end - full) / bar));
  if (cut) warnings.push(`The song stops at bar ${Math.ceil(end / bar)}: a song holds ${MAXB} bars and ${MAXN} notes and rests. Choose a later first bar for the rest.`);
  for (const k of toks) if (k.len > 255) { k.len = 255; warnings.push("A very long note was shortened."); }

  // onto the keys: the octave that fits the most notes (the closest to the middle), then each note left over moved by
  // octaves; the transposition on top
  const tr = opts.transpose | 0, ps = toks.filter((k) => k.p >= 0).map((k) => k.p + tr);
  let oct = 0, bestIn = -1, bestD = 1e9;
  for (let o = -48; o <= 48; o += 12) {
    const inr = ps.filter((p) => p + o >= KEY_LO && p + o <= KEY_HI).length;
    const mid = ps.reduce((a, p) => a + p + o, 0) / Math.max(1, ps.length), d = Math.abs(mid - 66);
    if (inr > bestIn || (inr === bestIn && d < bestD)) { bestIn = inr; bestD = d; oct = o; }
  }
  let moved = 0;
  for (const k of toks) {
    if (k.p < 0) continue;
    let p = k.p + tr + oct;
    while (p < KEY_LO) { p += 12; moved++; }
    while (p > KEY_HI) { p -= 12; moved++; }
    k.p = p;
  }
  if (moved) warnings.push(`${moved} notes were moved by an octave to fit the keys (F3 to G5).`);

  // the chords: each half bar's notes of every part but the drums, the lowest one counted more (the bass)
  const others = midi.tracks.flatMap((tr2) => tr2.notes.filter((n) => n.ch !== 9));
  const chords = [];
  let prev = 0;
  for (let k = 0; k < nb; k++) {
    const half = [];
    for (let h = 0; h < 2; h++) {
      const a = (full + k * bar + (h * bar) / 2) * step, z = a + (bar / 2) * step;
      const w = new Array(12).fill(0), bass = new Array(12).fill(0);
      let low = 128;
      for (const n of others) if (n.t < z && n.t + n.d > a) low = Math.min(low, n.p);
      for (const n of others) {
        const ov = Math.min(z, n.t + n.d) - Math.max(a, n.t);
        if (ov <= 0) continue;
        const pc = (((n.p + tr) % 12) + 12) % 12, wt = ov * (0.5 + n.v / 254);
        w[pc] += wt;
        if (n.p === low) bass[pc] += wt;
      }
      const r = chordRoot(w, bass);
      half.push(r < 0 ? prev : r + 1);
      prev = half[h];
    }
    chords.push(half);
  }

  const name = cleanName(opts.name != null ? opts.name : midi.title) || "MY SONG";
  const beat = opts.beat != null && BEATS[opts.beat] && BEATS[opts.beat][1] === bar ? opts.beat : defaultBeat(bar, sig, bpm);
  const song = { name, bpm, beat, bar, pick, notes: toks.map((k) => [k.p < 0 ? REST : k.p - KEY_LO, k.len]), chords };
  return { song, warnings, info: { fileBpm, sig: sig ? `${sig.num}/${sig.den}` : "4/4", startBar: sb, bars: nb, octave: oct / 12,
    firstBar: Math.floor(q(part.notes[0].t) / bar), lastBar: Math.ceil(Math.max(...part.notes.map((n) => q(n.t + n.d)), 1) / bar),
    endBar: Math.ceil(end / bar) } };
}

// ------------------------------------------------------------------------------------------------ the record ---
export function encodeRecord(song) {
  const r = new Uint8Array(REC);
  r[0] = 0x4B; r[1] = 0x53; r[2] = 1;
  r[3] = song.bpm; r[4] = song.beat; r[5] = song.bar; r[6] = song.pick; r[7] = song.notes.length;
  const nm = cleanName(song.name);
  for (let i = 0; i < nm.length; i++) r[8 + i] = nm.charCodeAt(i);
  song.chords.slice(0, MAXB).forEach(([a, b], i) => { r[KU_CH + 2 * i] = a; r[KU_CH + 2 * i + 1] = b; });
  song.notes.slice(0, MAXN).forEach(([k, l], i) => { r[KU_NOTE + 2 * i] = k; r[KU_NOTE + 2 * i + 1] = l; });
  return r;
}

// as kid.c ku_valid: the record the device takes
export function validRecord(r) {
  const why = [];
  if (r.length !== REC || r[0] !== 0x4B || r[1] !== 0x53 || r[2] !== 1) why.push("not a song record");
  if (r[3] < 40 || r[3] > 240) why.push("tempo out of 40..240");
  if (r[5] !== 16 && r[5] !== 12) why.push("a bar is 16 or 12 sixteenths");
  if (r[4] >= BEATS.length || (BEATS[r[4]] && BEATS[r[4]][1] !== r[5])) why.push("the beat does not fit the bar");
  if (r[6] >= r[5]) why.push("the pickup is a bar or more");
  if (!r[7] || r[7] > MAXN) why.push(`1..${MAXN} notes`);
  if (!r[8]) why.push("no name");
  for (let i = 0; i < 16; i++) if (r[8 + i] && (i === 15 || !/[A-Z0-9 !\-?.'#]/.test(String.fromCharCode(r[8 + i])))) why.push("a name of A-Z 0-9 ! - ? . ' # and spaces, 15 at most");
  for (let i = 0; i < 2 * MAXB; i++) if (r[KU_CH + i] > 12) why.push("a chord root out of range");
  let t = 0, any = false;
  for (let i = 0; i < r[7] && i < MAXN; i++) {
    const k = r[KU_NOTE + 2 * i], l = r[KU_NOTE + 2 * i + 1];
    if ((k > 26 && k !== REST) || !l) why.push("a note off the keys or of no length");
    any ||= k !== REST;
    t += l;
  }
  if (!any) why.push("no notes, only rests");
  if (t > r[6] + MAXB * r[5]) why.push(`longer than ${MAXB} bars`);
  return [...new Set(why)];
}

export function noteName(key) { const p = key + KEY_LO; return `${PC_NAME[p % 12]}${Math.floor(p / 12) - 1}`; }
const LEN = { 16: "w", 8: "h", 4: "q", 2: "e", 1: "s", 24: "w.", 12: "h.", 6: "q.", 3: "e." };
export function songText(song) {
  const notes = song.notes.map(([k, l]) => `${k === REST ? "R" : noteName(k)}${LEN[l] != null ? (LEN[l] === "q" && k !== REST ? "" : LEN[l]) : `(${l})`}`);
  const chords = song.chords.map(([a, b]) => { const n = (r) => (r ? PC_NAME[r - 1] : "-"); return a === b ? n(a) : `${n(a)}/${n(b)}`; });
  return { notes: notes.join(" "), chords: chords.join(" ") };
}

// --------------------------------------------------------------------------------------------------- SysEx ---
export const HDR = [0xF0, 0x7D, 0x46, 0x4C];
export const CMD = { INFO: 1, LIST: 96, PUT: 97, ERASE: 98 };
export const RC = { 0: "saved", 1: "the keyboard did not take this song", 2: "the keyboard has no flash for songs",
  3: "stop the music on the keyboard first", 4: "writing the keyboard's flash failed" };

export function pack7(data) {                     // editor.c ed_unpack7: a byte of high bits, then up to 7 low parts
  const out = [];
  for (let i = 0; i < data.length; i += 7) {
    const g = data.slice(i, i + 7);
    let m = 0;
    g.forEach((v, j) => { m |= (v >> 7) << j; });
    out.push(m, ...Array.from(g, (v) => v & 0x7F));
  }
  return out;
}
export const msgInfo = () => [...HDR, CMD.INFO, 0xF7];
export const msgList = () => [...HDR, CMD.LIST, 0xF7];
export const msgPut = (slot, rec) => [...HDR, CMD.PUT, slot, ...pack7(Array.from(rec)), 0xF7];
export const msgErase = (slot) => [...HDR, CMD.ERASE, slot, 0xF7];

// INFO's reply: the number of song slots (the tag 4B 01 n, last), 0 for a firmware without them; null: not INFO's
export function parseInfo(m) {
  if (m.length < 8 || HDR.some((v, i) => m[i] !== v) || m[4] !== CMD.INFO) return null;
  let ver = "";
  for (let i = 5; i < m.length && m[i] && m[i] !== 0xF7; i++) ver += String.fromCharCode(m[i]);
  const n = m.length;
  return { version: ver, slots: m[n - 4] === 0x4B && m[n - 3] === 1 ? m[n - 2] : 0 };
}
export function parseList(m) {
  if (m.length < 9 || HDR.some((v, i) => m[i] !== v) || m[4] !== CMD.LIST) return null;
  const slots = [], n = m[5];
  let p = 8;
  for (let i = 0; i < n && p < m.length - 1; i++) {
    const used = m[p], bpm = m[p + 1], bar = m[p + 2];
    p += 3;
    let name = "";
    while (p < m.length - 1 && m[p]) name += String.fromCharCode(m[p++]);
    p++;
    slots.push({ slot: i, used: !!used, bpm, bar, name });
  }
  return { n, rec: m[6] | (m[7] << 7), slots };
}
export function parseReply(m, cmd) {             // PUT / ERASE: slot, rc
  if (m.length !== 8 || HDR.some((v, i) => m[i] !== v) || m[4] !== cmd) return null;
  return { slot: m[5], rc: m[6] };
}
