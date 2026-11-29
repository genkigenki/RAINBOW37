// SPDX-License-Identifier: GPL-3.0-only
// RAINBOW37: web/kidsong.js (the song uploader's .mid conversion and SysEx) against the firmware's own songs:
//   the beats' order and bar lengths as kid.c's KB_* and KID_BEATS
//   each of kid.c's KID_SONGS written as a .mid (a tune track, a chord track; legato and staccato; format 0 and 1;
//   an octave too high) converts back to its notes, pickup, bar and chord roots
//   the tune taken from a part playing chords (its top note), bars chosen, long songs cut, names cleaned
//   records as kid.c ku_valid takes them; the SysEx packing as editor.c ed_unpack7 reads it
//   AMAZING GRACE as a .mid -> the record tests/kid_grace_rec.hex (byte for byte the firmware test's, kid_usong_test.c)
//   node web/test_songs.mjs            (UPDATE=1: write the fixture)
import { readFileSync, writeFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import * as K from "./kidsong.js";

const root = fileURLToPath(new URL("..", import.meta.url));
const kidc = readFileSync(root + "firmware/src/kid.c", "utf8");
let bad = 0;
const check = (what, ok) => { console.log(`songs: ${what.padEnd(96)} ${ok ? "ok" : "FAIL"}`); if (!ok) bad++; };

// ---- kid.c's beats and songs
const kbEnum = /enum \{ (KB_DANCE[^}]*)\}/.exec(kidc)[1].replace(/\/\*[\s\S]*?\*\//g, "").split(",").map((s) => s.trim())
  .filter((s) => s && s !== "KB_COUNT" && s !== "KB_ALL").map((s) => s.split("=")[0].trim());
const beatsSrc = kidc.slice(kidc.indexOf("static const kid_beat_t KID_BEATS[KB_ALL] = {"));
const beatRows = [...beatsSrc.slice(0, beatsSrc.indexOf("\n};")).matchAll(/\{"([A-Z ]+)", \d+, KD_\w+, \d+, \d+,(?:\s*(\d+),)?/g)];
check(`BEATS: the order of kid.c's KB_* (${kbEnum.length})`, kbEnum.length === K.BEATS.length &&
  kbEnum.every((e, i) => e === "KB_" + K.BEATS[i][0].replace(" ", "")));
check("BEATS: the names and bar lengths of KID_BEATS", beatRows.length === K.BEATS.length &&
  beatRows.every((m, i) => m[1] === K.BEATS[i][0]) && K.BEATS.every(([, l], i) => l === (/"[x.]+"/.exec(beatsSrc.split(/\n    \{"/)[i + 1])[0].length - 2)));

const PCL = { A: 9, B: 11, C: 0, D: 2, E: 4, F: 5, G: 7 };
const songsSrc = kidc.slice(kidc.indexOf("static const kid_song_t KID_SONGS[] = {"), kidc.indexOf("#define KID_NSONGS"));
const SONGS = [...songsSrc.matchAll(/\{"([A-Z0-9 '.!?#-]+)", (\d+), KB_(\w+), (\d+), (\d+), "([^"]*)",\s*((?:"[^"]*"\s*)+)\}/g)].map((m) => {
  const notes = [];
  for (const t of m[7].replace(/"\s*"/g, "").replace(/"/g, "").split(/\s+/).filter(Boolean)) {
    const x = /^([A-GR])(#?)(\d?)([whqes]?)(\.?)$/.exec(t);
    let d = { w: 16, h: 8, q: 4, e: 2, s: 1, "": 4 }[x[4]];
    if (x[5]) d += d / 2;
    notes.push([x[1] === "R" ? -1 : PCL[x[1]] + (x[2] ? 1 : 0) + 12 * (+x[3] + 1), d]);
  }
  const chords = m[6].split(" ").map((c) => c.split("/").map((h) => (PCL[h[0]] + (h[1] === "#" ? 1 : h[1] === "b" ? 11 : 0)) % 12));
  return { name: m[1], bpm: +m[2], beat: m[3], bar: +m[4], pick: +m[5], chords: chords.map((c) => (c.length > 1 ? c : [c[0], c[0]])), notes };
});
check(`kid.c: ${SONGS.length} songs read, every one`, SONGS.length >= 21 && SONGS.length === (songsSrc.match(/^\s*\{"/gm) || []).length);

// ---- a .mid writer (format 0 or 1, 480 ticks a quarter)
function vlq(v) { const o = [v & 0x7F]; while ((v >>= 7)) o.unshift((v & 0x7F) | 0x80); return o; }
function track(events) {                           // events: [tick, ...bytes], any order
  const ev = events.slice().sort((a, b) => a[0] - b[0] || ((a[1] & 0xF0) === 0x80 ? -1 : 1));
  const out = [];
  let t = 0, run = 0;
  for (const [tick, ...b] of ev) {
    out.push(...vlq(tick - t));
    t = tick;
    if (b[0] < 0xF0 && b[0] === run) out.push(...b.slice(1)); else out.push(...b);   // running status
    run = b[0] < 0xF0 ? b[0] : 0;
  }
  out.push(0, 0xFF, 0x2F, 0);
  return [0x4D, 0x54, 0x72, 0x6B, (out.length >>> 24) & 255, (out.length >>> 16) & 255, (out.length >>> 8) & 255, out.length & 255, ...out];
}
function midiFile(tracks, format = 1) {
  return new Uint8Array([0x4D, 0x54, 0x68, 0x64, 0, 0, 0, 6, 0, format, 0, tracks.length, 480 >> 8, 480 & 255, ...tracks.flat()]);
}
const meta = (tick, ty, data) => [tick, 0xFF, ty, data.length, ...data];
const text = (s) => [...s].map((c) => c.charCodeAt(0));
function noteEv(ch, t0, t1, p, v = 96, offAsOn = false) {
  return [[t0, 0x90 | ch, p, v], offAsOn ? [t1, 0x90 | ch, p, 0] : [t1, 0x80 | ch, p, 64]];
}
// a song as a .mid: the tune on channel 1, a chord on channel 2 for each half bar (root, third, fifth, the bass root)
function songMidi(s, o = {}) {
  const st = 120, num = s.bar === 12 ? (s.beat === "JIG" ? 6 : 3) : 4, den = s.bar === 12 && s.beat === "JIG" ? 8 : 4;
  const head = [meta(0, 0x51, [(6e7 / s.bpm) >> 16 & 255, (6e7 / s.bpm) >> 8 & 255, (6e7 / s.bpm) & 255]),
    meta(0, 0x58, [num, Math.log2(den), 24, 8]), meta(0, 0x03, text(o.title || s.name))];
  const tune = [meta(0, 0x03, text(o.tuneName || "Melody"))], acc = [meta(0, 0x03, text("Piano"))];
  const shift = o.shift || 0;
  let t = (o.lead || 0) * s.bar + (s.pick ? s.bar - s.pick : 0);
  for (const [p, d] of s.notes) {
    if (p >= 0) {
      const len = o.staccato ? Math.max(1, d * st * 0.8) : d * st;
      tune.push(...noteEv(0, t * st, t * st + len, p + shift, 90, o.offAsOn));
      if (o.harmony) tune.push(...noteEv(0, t * st, t * st + len, p + shift - 4, 70));   // (a third below: the top note is the tune)
    }
    t += d;
  }
  const full = (o.lead || 0) * s.bar + (s.pick ? s.bar : 0);
  s.chords.forEach((c, k) => c.forEach((r, h) => {
    const a = (full + k * s.bar + (h * s.bar) / 2) * st, z = a + (s.bar / 2) * st;
    for (const iv of [0, 4, 7]) acc.push(...noteEv(1, a, z - 10, 48 + ((r + iv) % 12), 70));
    acc.push(...noteEv(1, a, z - 10, 36 + r, 80));
  }));
  if (o.format0) return midiFile([track([...head, ...tune, ...acc])], 0);
  return midiFile([track(head), track(tune), track(acc)]);
}
const keysOf = (s) => s.notes.map(([p, d]) => [p < 0 ? K.REST : p - K.KEY_LO, d]);
// what the page gives back for a song of kid.c's: a short rest is its note let go early (legato: joined to it), rests
// one after another one rest, and a rest at the end is not in the .mid (nor the bar it fills alone)
function pageOf(s) {
  const out = [];
  for (const [k, d] of keysOf(s)) {
    const prev = out[out.length - 1];
    if (k === K.REST && prev && (prev[0] === K.REST || d <= 1 || d * 4 <= prev[1] + d)) prev[1] += d;   // (rests: one)
    else out.push([k, d]);
  }
  while (out.length && out[out.length - 1][0] === K.REST) out.pop();
  return out;
}
const restless = (s) => !s.notes.some(([p]) => p < 0);            // (no rest: staccato reads the same)
const barsOf = (s) => Math.ceil((pageOf(s).reduce((t, [, d]) => t + d, 0) - s.pick) / s.bar);
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
function roundTrip(s, o = {}, copts = {}) {
  const midi = K.parseMidi(songMidi(s, o));
  return K.convert(midi, copts);
}

// ---- kid.c's songs, back from a .mid
for (const s of SONGS) {
  const { song, warnings } = roundTrip(s);
  const roots = s.chords.slice(0, barsOf(s)).map((c) => c.map((r) => r + 1));
  const okNotes = same(song.notes, pageOf(s)), okCh = same(song.chords, roots);
  const okBeat = s.bar === 16 || K.BEATS[song.beat][0] === s.beat;
  check(`${s.name}: ${song.notes.length} notes, pickup ${song.pick}, bars of ${song.bar}, ${song.chords.length} bars' chords, ${song.bpm} bpm${warnings.length ? " (" + warnings.join(" ") + ")" : ""}`,
    okNotes && okCh && song.pick === s.pick && song.bar === s.bar && song.bpm === s.bpm && okBeat && song.name === K.cleanName(s.name) &&
    !K.validRecord(K.encodeRecord(song)).length);
  if (!okNotes) console.log("   notes", JSON.stringify(song.notes), "\n   want ", JSON.stringify(pageOf(s)));
  if (!okCh) console.log("   chords", JSON.stringify(song.chords), "\n   want  ", JSON.stringify(roots));
}

{
  const tw = SONGS.find((s) => s.name === "TWINKLE"), hb = SONGS.find((s) => s.name === "HAPPY BIRTHDAY");
  const want = keysOf(tw);
  const stac = SONGS.filter(restless).filter((s) => !same(roundTrip(s, { staccato: true }).song.notes, pageOf(s))).map((s) => s.name);
  check(`staccato notes (80 %): every song without rests (${SONGS.filter(restless).length}) the same notes, no rests${stac.length ? " (not: " + stac.join(", ") + ")" : ""}`, !stac.length);
  const ex = SONGS.filter((s) => !restless(s) || pageOf(s).length !== s.notes.length);
  const strict = ex.filter((s) => !same(roundTrip(s, {}, { legato: false }).song.notes, keysOf(s).reduce((o, n) => {
    if (n[0] === K.REST && o.length && o[o.length - 1][0] === K.REST) o[o.length - 1] = [K.REST, o[o.length - 1][1] + n[1]];
    else o.push([...n]);
    return o;
  }, []).filter((n, i, a) => n[0] !== K.REST || i < a.length - 1)));
  check(`legato off: the songs with rests (${ex.length}) keep every rest but the last (rests together: one)${strict.length ? " (not: " + strict.map((s) => s.name).join(", ") + ")" : ""}`, ex.length >= 4 && !strict.length);
  check("format 0, note-offs as note-ons of velocity 0, running status: the same", same(roundTrip(tw, { format0: true, offAsOn: true }).song.notes, want));
  const hi = roundTrip(tw, { shift: 24 });
  check("a tune two octaves too high: put back on the keys, nothing moved alone", same(hi.song.notes, want) && hi.info.octave === -2 &&
    !hi.warnings.some((w) => /moved/.test(w)));
  const tr = roundTrip(tw, {}, { transpose: 2 });
  check("transposed up a tone: notes and chord roots 2 higher", same(tr.song.notes, want.map(([k, d]) => [k + 2, d])) &&
    tr.song.chords[0][0] === 3);
  const harm = roundTrip(tw, { harmony: true });
  check("a tune track playing thirds under the tune: its top notes", same(harm.song.notes, want) &&
    harm.warnings.some((w) => /together/.test(w)));
  const lead = roundTrip(tw, { lead: 2 });
  check("two bars of rest before the tune: the song starts at its first note", same(lead.song.notes, want) && lead.song.pick === 0 &&
    lead.info.startBar === 2);
  const part = roundTrip(tw, {}, { startBar: 4, bars: 4 });
  check("bars 5 to 8 chosen: those bars' notes and chords only", same(part.song.notes, want.slice(14, 28)) &&
    same(part.song.chords, tw.chords.slice(4, 8).map((c) => c.map((r) => r + 1))));
  const hbs = roundTrip(hb, {}, { startBar: 1 });
  check("HAPPY BIRTHDAY from its first full bar: no pickup, its notes from the third", hbs.song.pick === 0 &&
    same(hbs.song.notes.slice(0, 3), keysOf(hb).slice(2, 5)));
  const parts = K.parts(K.parseMidi(songMidi(tw)));
  check("parts: the tune track first, the chords after it", parts.length === 2 && parts[0].label === "Melody" && parts[1].poly > 0.5);
  const bass = roundTrip(tw, {}, { part: parts[1] });
  check("the chord part chosen as the tune: its top notes, on the keys", bass.song.notes.length > 10 &&
    !K.validRecord(K.encodeRecord(bass.song)).length);
}

{   // a long song: 40 bars of quarter notes
  const s = { name: "LONG ONE", bpm: 120, beat: "DANCE", bar: 16, pick: 0, chords: Array.from({ length: 40 }, () => [0, 0]),
    notes: Array.from({ length: 160 }, (_, i) => [60 + (i % 8), 4]) };
  const { song, warnings } = roundTrip(s);
  check(`a song of 40 bars and 160 notes: cut to ${song.notes.length} notes, ${song.chords.length} bars, said so`,
    song.notes.length <= K.MAXN && song.chords.length <= K.MAXB && warnings.some((w) => /stops at bar/.test(w)) &&
    !K.validRecord(K.encodeRecord(song)).length);
  const later = roundTrip(s, {}, { startBar: 28 });
  check("... its last bars from a later first bar", same(later.song.notes, keysOf(s).slice(28 * 4)) && !later.warnings.some((w) => /stops/.test(w)));
}

{   // rests: a gap of a quarter stays, a sixteenth joins (legato)
  const s = { name: "GAPS", bpm: 100, beat: "DANCE", bar: 16, pick: 0, chords: [[0, 0]], notes: [[60, 3], [-1, 1], [62, 4], [-1, 4], [64, 4]] };
  const { song } = roundTrip(s);
  check("a sixteenth's gap joins the note before it, a quarter's after a quarter is a rest", same(song.notes, [[7, 4], [9, 4], [K.REST, 4], [11, 4]]));
  check("legato off: every gap a rest", same(roundTrip(s, {}, { legato: false }).song.notes, [[7, 3], [K.REST, 1], [9, 4], [K.REST, 4], [11, 4]]));
  const s2 = { ...s, notes: [[60, 8], [-1, 4], [62, 4], [-1, 2], [64, 2]] };
  check("a quarter's rest after a half note, an eighth's after a quarter: rests", same(roundTrip(s2).song.notes,
    [[7, 8], [K.REST, 4], [9, 4], [K.REST, 2], [11, 2]]));
}

check("names: accents, brackets and lower case cleaned, 15 at most", K.cleanName("Libérée, délivrée (2) - it's!") === "LIBEREE DELIVRE" &&
  K.cleanName("let_it_go 2.mid") === "LET IT GO 2.MID" && K.cleanName("") === "");
check("an empty name: MY SONG", roundTrip(SONGS[0], { title: "" }, { name: "" }).song.name === "MY SONG");

{   // records
  const base = K.encodeRecord(roundTrip(SONGS[0]).song);
  const bads = [[0, 0x58], [2, 2], [3, 20], [4, K.KB.WALTZ], [5, 10], [6, 16], [7, 0], [8, 0x61], [8, 0], [K.KU_CH, 13],
    [K.KU_NOTE, 27], [K.KU_NOTE + 1, 0]];
  check("records: kid.c's own songs valid; each broken field refused (as kid.c ku_valid)", !K.validRecord(base).length &&
    bads.every(([at, v]) => { const r = base.slice(); r[at] = v; return K.validRecord(r).length > 0; }));
  const r = base.slice();
  for (let i = 0; i < r[7]; i++) r[K.KU_NOTE + 2 * i] = K.REST;
  check("records: only rests refused", K.validRecord(r).length > 0);
}

{   // SysEx: packed as editor.c ed_unpack7 reads it
  const unpack = (a) => {                         // (editor.c ed_unpack7, line for line)
    const out = [];
    let i = 0;
    while (i < a.length) {
      const m = a[i++], k = Math.min(7, a.length - i);
      if (!k || m >> k) return null;
      for (let j = 0; j < k; j++) out.push(a[i++] | (((m >> j) & 1) << 7));
    }
    return out;
  };
  const rec = K.encodeRecord(roundTrip(SONGS[0]).song), m = K.msgPut(3, rec);
  check(`PUT: F0 7D 46 4C 97 slot, the record packed (${m.length} bytes: one frame of the device's 640)`,
    m[4] === 97 && m[5] === 3 && m.at(-1) === 0xF7 && m.length <= 640 && m.slice(1, -1).every((b) => b < 0x80) &&
    same(unpack(m.slice(6, -1)), Array.from(rec)));
  const list = [...K.HDR, 96, 12, 320 & 127, 320 >> 7, 1, 84, 12, ...text("AMAZING GRACE"), 0, ...Array(11).fill([0, 0, 0, 0]).flat(), 0xF7];
  const l = K.parseList(list);
  check("LIST: 12 slots, the record size, slot 0's name and tempo", l && l.n === 12 && l.rec === 320 && l.slots.length === 12 &&
    l.slots[0].used && l.slots[0].name === "AMAZING GRACE" && l.slots[0].bpm === 84 && !l.slots[1].used);
  check("INFO: the 4B 01 n tag at its end; none on another firmware", K.parseInfo([...K.HDR, 1, ...text("FELUCCA 1.2"), 0, 9, 0x4C, 1, 1, 0x4B, 1, 12, 0xF7]).slots === 12 &&
    K.parseInfo([...K.HDR, 1, ...text("FELUCCA 1.2"), 0, 9, 0x4C, 1, 1, 0xF7]).slots === 0);
  check("PUT's reply: slot, rc", same(K.parseReply([...K.HDR, 97, 3, 0, 0xF7], 97), { slot: 3, rc: 0 }));
}

{   // AMAZING GRACE (old, free to use): the record the firmware test puts into the keyboard
  const grace = { name: "AMAZING GRACE", bpm: 84, beat: "WALTZ", bar: 12, pick: 4,
    chords: [7, 7, 0, 7, 7, 7, 2].map((r) => [r, r]),
    notes: [[62, 4], [67, 8], [71, 2], [67, 2], [71, 8], [69, 4], [67, 8], [64, 4], [62, 8], [62, 4], [67, 8], [71, 2], [67, 2],
      [71, 8], [69, 4], [74, 12]] };
  const { song } = roundTrip(grace);
  const hex = Array.from(K.encodeRecord(song), (b) => b.toString(16).padStart(2, "0")).join("").replace(/(.{64})/g, "$1\n");
  const file = root + "tests/kid_grace_rec.hex";
  if (process.env.UPDATE) writeFileSync(file, hex);
  let fixture = "";
  try { fixture = readFileSync(file, "utf8"); } catch (_) { /* (none yet) */ }
  check("AMAZING GRACE as a .mid -> tests/kid_grace_rec.hex (kid_usong_test.c plays it)", fixture === hex);
}

console.log(bad ? `songs: ${bad} FAILED` : "songs: all ok");
process.exit(bad ? 1 : 0);
