// SPDX-License-Identifier: GPL-3.0-only
// RAINBOW37: pure helpers for web/jam.html (USB stereo audio -> 16-bit WAV, USB MIDI -> Standard MIDI File .mid,
// Rainbow note colours and chord names). Kept DOM-free so node tests check the files byte for byte.

export const PORT_RE = /fm-1|smk|elite|mke-p37|starry|felucca|rainbow|composite|usb-midi/i;
export const AUDIO_RE = /felucca|rainbow|smk|fm-1|m-vave|starry|mke/i;

// Rainbow mode's exact note colours (firmware/src/kid.c KID_NOTE_COL: C red, D orange, E yellow, F green, G teal, A purple, B pink)
export const NOTE_COL = [
  "#ec2834", "#f25e28", "#f8941c", "#fadc22", "#fce828", "#82d638",
  "#4ec87e", "#1eb096", "#5282c8", "#9254e2", "#be4cc8", "#ea44a8",
];
export const NOTE_NAME = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];

export const SMK_LO = 48; // C3 (lowest of the SMK-37's 37 keys)
export const SMK_HI = 84; // C6 (highest of the SMK-37's 37 keys)

// Name a set of held MIDI notes (e.g. [60, 64, 67] -> "C MAJOR"), matching kid.c's chord band
export function chordLabel(notes) {
  const uniq = [...new Set(notes.map((n) => ((n % 12) + 12) % 12))];
  if (!uniq.length) return "";
  if (uniq.length === 1) return NOTE_NAME[uniq[0]];
  const shapes = [
    [[0, 4, 7], "MAJOR"],
    [[0, 3, 7], "MINOR"],
    [[0, 4, 7, 11], "MAJ7"],
    [[0, 3, 7, 10], "MIN7"],
    [[0, 4, 7, 10], "SEVEN"],
    [[0, 3, 6], "DIM"],
    [[0, 5, 7], "SUS4"],
    [[0, 2, 7], "SUS2"],
  ];
  for (const root of uniq) {
    const rel = uniq.map((p) => (p + 12 - root) % 12).sort((a, b) => a - b);
    for (const [pat, name] of shapes) {
      if (pat.length === rel.length && pat.every((v, i) => v === rel[i])) return `${NOTE_NAME[root]} ${name}`;
    }
  }
  const ordered = [...notes].sort((a, b) => a - b);
  return [...new Set(ordered.map((n) => NOTE_NAME[((n % 12) + 12) % 12]))].slice(0, 5).join(" ");
}

// Concatenate an array of Float32Array chunks into one Float32Array
export function concatF32(chunks) {
  let total = 0;
  for (const c of chunks) total += c.length;
  const out = new Float32Array(total);
  let off = 0;
  for (const c of chunks) { out.set(c, off); off += c.length; }
  return out;
}

// Encode stereo (or mono when right is null/empty) Float32 samples [-1..1] into a 16-bit PCM RIFF .wav Uint8Array
export function encodeWav(left, right, sampleRate = 48000) {
  const sr = Math.max(8000, Math.round(sampleRate || 48000));
  const ch = right && right.length === left.length ? 2 : 1;
  const frames = left.length;
  const dataBytes = frames * ch * 2;
  const buf = new ArrayBuffer(44 + dataBytes);
  const v = new DataView(buf);
  const putStr = (off, s) => { for (let i = 0; i < s.length; i++) v.setUint8(off + i, s.charCodeAt(i)); };
  putStr(0, "RIFF");
  v.setUint32(4, 36 + dataBytes, true);
  putStr(8, "WAVE");
  putStr(12, "fmt ");
  v.setUint32(16, 16, true);
  v.setUint16(20, 1, true);               // PCM
  v.setUint16(22, ch, true);
  v.setUint32(24, sr, true);
  v.setUint32(28, sr * ch * 2, true);     // byte rate
  v.setUint16(32, ch * 2, true);          // block align
  v.setUint16(34, 16, true);              // bits per sample
  putStr(36, "data");
  v.setUint32(40, dataBytes, true);
  let p = 44;
  const s16 = (x) => {
    const c = x < -1 ? -1 : x > 1 ? 1 : x || 0;
    return c < 0 ? Math.round(c * 32768) : Math.round(c * 32767);
  };
  if (ch === 2) {
    for (let i = 0; i < frames; i++, p += 4) {
      v.setInt16(p, s16(left[i]), true);
      v.setInt16(p + 2, s16(right[i]), true);
    }
  } else {
    for (let i = 0; i < frames; i++, p += 2) v.setInt16(p, s16(left[i]), true);
  }
  return new Uint8Array(buf);
}

function vlq(n) {
  let v = Math.max(0, n | 0);
  const out = [v & 0x7F];
  while ((v >>>= 7)) out.unshift((v & 0x7F) | 0x80);
  return out;
}

// Channel voice message byte length from status byte (0x80..0xEF); 0 for SysEx / system / invalid
export function midiMsgLen(status) {
  const hi = status & 0xF0;
  if (hi < 0x80 || hi >= 0xF0) return 0;
  return hi === 0xC0 || hi === 0xD0 ? 2 : 3;
}

// Encode recorded [{ ms, data: [status, d1, d2?] }, ...] into a Format-0 Standard MIDI File (.mid) Uint8Array.
// Any note still held at endMs gets a matching Note Off so the exported file never hangs in a DAW or songs.html.
export function encodeMidi(events, { bpm = 120, ppq = 480, endMs = null } = {}) {
  const cleanBpm = Math.max(30, Math.min(260, Math.round(bpm || 120)));
  const usPerBeat = Math.round(60_000_000 / cleanBpm);
  const msToTick = (ms) => Math.max(0, Math.round((Math.max(0, ms) * ppq * cleanBpm) / 60_000));

  const sorted = [];
  const held = new Map(); // (ch << 8 | note) -> ch
  let maxMs = 0;

  for (const ev of events || []) {
    if (!ev || !ev.data || !ev.data.length) continue;
    const st = ev.data[0] & 0xFF, len = midiMsgLen(st);
    if (!len || ev.data.length < len) continue;
    const msg = len === 2 ? [st, ev.data[1] & 0x7F] : [st, ev.data[1] & 0x7F, ev.data[2] & 0x7F];
    const ms = Math.max(0, +ev.ms || 0);
    if (ms > maxMs) maxMs = ms;
    const hi = st & 0xF0, ch = st & 0x0F, key = (ch << 8) | msg[1];
    if (hi === 0x90 && msg[2] > 0) held.set(key, ch);
    else if (hi === 0x80 || (hi === 0x90 && msg[2] === 0)) held.delete(key);
    sorted.push({ tick: msToTick(ms), msg });
  }

  const stopTick = msToTick(endMs != null ? Math.max(maxMs, +endMs || 0) : maxMs + 50);
  for (const [key, ch] of held.entries()) {
    sorted.push({ tick: stopTick, msg: [0x80 | ch, key & 0x7F, 0] });
  }
  sorted.sort((a, b) => a.tick - b.tick);

  const trk = [
    0x00, 0xFF, 0x51, 0x03, (usPerBeat >> 16) & 0xFF, (usPerBeat >> 8) & 0xFF, usPerBeat & 0xFF,
  ];
  let lastTick = 0;
  for (const e of sorted) {
    const dt = Math.max(0, e.tick - lastTick);
    lastTick = e.tick;
    trk.push(...vlq(dt), ...e.msg);
  }
  trk.push(0x00, 0xFF, 0x2F, 0x00); // End of Track

  const out = new Uint8Array(14 + 8 + trk.length);
  const v = new DataView(out.buffer);
  const putStr = (off, s) => { for (let i = 0; i < s.length; i++) out[off + i] = s.charCodeAt(i); };
  putStr(0, "MThd");
  v.setUint32(4, 6, false);
  v.setUint16(8, 0, false);        // Format 0
  v.setUint16(10, 1, false);       // 1 track
  v.setUint16(12, ppq, false);
  putStr(14, "MTrk");
  v.setUint32(18, trk.length, false);
  out.set(trk, 22);
  return out;
}
