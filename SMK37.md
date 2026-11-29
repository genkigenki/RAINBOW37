# Rainbow mode on the M-Vave SMK-37

> Unofficial SMK-37 build of [Rainbow mode](https://github.com/joshbartlettband-web/felucca-rainbow) by
> **joshbartlettband-web**. Offered upstream as
> [joshbartlettband-web/felucca-rainbow#1](https://github.com/joshbartlettband-web/felucca-rainbow/pull/1); once merged,
> use the original project and this repo will be archived. All credit to joshbartlettband-web.

Rainbow mode (see [RAINBOW.md](RAINBOW.md)) on the SMK-37 Pro, SMK-37 Elite and MKE-P37 (the Starrykey 37 Play
uses the Pro build). Unofficial; the FM-1 build is unchanged.

## Controls (the toy)

| SMK-37 | Does |
|---|---|
| Keys F3..G5 | the FM-1's 27 keys: the friend sings, the letter shows |
| Keys C3..E3, G#5..C6 | more notes; the friend hops |
| 16 pads | the white keys F3..G5 (low row at the bottom), in their note colours; bright while held or when FOLLOW, LISTEN, GUESS or CHORDS light the key |
| K1 | volume (never above the grown-ups' VOLUME) |
| K2 / K3 / K4 | beat speed / how the keys play / next friend |
| K5..K8 | BIG/SMALL, DAY/NIGHT, ECHO, WIGGLE (in FOLLOW, LISTEN or CHORDS: **K5** browses songs / chord lessons backward & forward) |
| Faders 1..4 (Sound bank, default) | **SOUND SHAPER**: BRIGHT/TONE, SWELL (attack), TAIL (release), FAT/GRIT (chorus + drive); resets when picking a new friend |
| Faders 1..4 (Mix bank, FADER BANK lit) | **BAND MIXER**: MAIN level, **LAYER 2** level (blends a 2nd friend underneath your keys), BASS level, DRUMS level |
| FADER BANK | tap: toggles Faders 1..4 between **FADER SOUND** and **FADER MIX** (soft takeover); **hold + `<` / `>` (or K4)**: picks any of the 73 friends as **Layer 2** (defaults to Jellyfish strings) |
| Pitch wheel | a slide, up to 2 semitones |
| Mod wheel | more wiggle |
| FX, SCALE, CHORD, NOTE REPEAT, PARA, GLOBE | HICCUP, BACKWARDS, SLEEPY, SQUEAKY, GIANT, FREEZE |
| ARP / SEQ / SEQ PLAY | sparkle / next beat (or song, lesson) / beat on-off |
| SEQ REC | **RECORD (no computer needed)**: while stopped, tap `SEQ REC` → play anything → press `SEQ PLAY` to hear your recording play back! While a beat is playing, tap `SEQ REC` to overdub a 4-bar loop (press `SEQ PLAY` or `SEQ REC` to finish overdubbing). **Hold 1.5 s** to clear |
| PATCH (HOME) | a surprise friend |
| BT (SAVE) | WRITE her own song, and back |
| OCTAVE- / OCTAVE+ | bigger / smaller |
| KNOB BANK | the next sky (in WRITE: a surprise friend) |
| < / > | the friend before / after in every mode (with FADER BANK held: Layer 2 friend before / after) |

All keys and pads play at one fixed velocity. No menu opens from the toy.

Grown-ups: PATCH held 1 s, then OCTAVE- / OCTAVE+ sets the VOLUME cap (PRESETS or < > the look-alikes);
PATCH + BT held 3 s opens **SNOOP37 (Dad Mode)** (or hold **SEQ** while powering on to boot straight into SNOOP37).

## SNOOP37 ("Dad Mode" — 4-Track Groovebox)

Built directly onto Felucca's 4-track, 13-engine synth/sequencer and master punch-in FX (`perform.c`), tailored for the SMK-37's 16 RGB pads, 4 faders, 8 knobs, and 37 velocity keys:

| Control | Does |
|---|---|
| **Power on holding `SEQ`** | Boot straight into **SNOOP37** (normal power-on always starts in Rainbow mode for kids) |
| **`PATCH + BT` (hold 3 s in Rainbow / 1.5 s in SNOOP37 or Felucca)** | Rainbow → **SNOOP37** → Rainbow (no reboot needed); from Full Felucca → back to **SNOOP37** |
| **`KNOB BANK` (tap in SNOOP37)** | Switch to **Full Felucca** UI for deep synth/menu/project editing |
| **37 Keys + Pitch / Mod Wheels** | Always play the selected track with full velocity, independent of the 16 pads |
| **Faders 1–4 + `FADER BANK`** | Live 4-track mixer with soft takeover: cycles **LVL / PAN / REV / DLY** across Tracks 1–4 |
| **K1 / K2 / K3 / K4** | Master Volume (uncapped) / **BPM** / **Track 1–4** / **Preset browse** |
| **K5–K8** | Selected track's 4 main sound macros (hold **`FX`** + K5–K8 for Master FX macros: Filter, Crush, Throw, Depth/Shimmer) |
| **`<` / `>`** | Switch engine on selected track (in **STEP** mode: switch 16-step page `1/4`..`4/4`) |
| **`SEQ PLAY` / `SEQ REC`** | Play/Stop and **Live Loop Overdub** on the selected track (**hold `SEQ REC` 1.5 s** to clear track) |
| **`ARP` / `SCALE` / `OCTAVE-` / `OCTAVE+`** | Arp on/off, Scale Lock on/off, keybed octave |
| **`FX` / `SEQ` / `CHORD` (or `PARA` to cycle)** | Switch the 16 RGB pads between **GROOVE**, **STEP**, and **DRUM** decks |
| **Pads — GROOVE deck (`FX`, default)** | Top row: **Pads 1–4** = Select Track 1–4, **Pads 5–8** = Mute Track 1–4 (`GLOBE` + pad = Solo). Bottom row: **8 Punch-In FX** (`1/8`, `1/16`, `1/32`, `REV`, `LPF`, `HPF`, `TAPE`, `FRZ` / `GLOBE`+Pad 16 = Shimmer). Tap **`NOTE REPEAT`** to toggle Hold vs Latch FX |
| **Pads — STEP deck (`SEQ`)** | 16-step visual sequencer grid with live playhead. Hold any key(s) on the keybed + tap a pad to stamp a note/chord; on Drums, tap **`CHORD`** to cycle lane (KICK..BELL) and `GLOBE` + pad for Accent |
| **Pads — DRUM + TOOLS deck (`CHORD`)** | Bottom row: **8 velocity-sensitive Drum Pads** (live-recordable into Track 4 while keys play synths). Top row: **Pads 1–4** = Track 1–4 Mute, **Pad 5** = `COOK` (mutate pattern), **Pad 6** = `RAND` (new beat/riff), **Pad 7** = momentary `1/16` Roll, **Pad 8** = Clear track |

## Build

```sh
BOARD=smk37 sh build.sh                 # build/rainbow37.fwsc (SMK-37 Pro, Starrykey)
BOARD=smk37 MODEL=elite sh build.sh     # build/rainbow37-elite.fwsc
BOARD=smk37 MODEL=mke sh build.sh       # build/rainbow37-mke.fwsc
sh build.sh                             # the FM-1, last: the tests use its files
sh tests/run_tests.sh
```

## Your own songs (FOLLOW and LISTEN)

The SMK-37 keeps 12 songs from MIDI files next to the built-in ones. The song uploader, `web/songs.html`, picks
the tune out of a .mid, fits it to the keys F3..G5, finds its chords and sends it over USB (Chrome or Edge). You can
choose the bars (a song holds 32 bars and 112 notes, so take a long song's chorus), the key, the tempo and the drums,
and hear it first. The file stays on the computer. On the keyboard the new song plays at once in LISTEN and FOLLOW;
SEQ goes through the built-in songs, then yours. They are kept in the flash, at 0xB1000 / 0xB2000 (A/B), and cleared
with the store like everything else.

To use the page without the website: `python3 -m http.server` in this folder, then open
`http://localhost:8000/web/songs.html`. The site build (`web/make_site.py`) puts it at `webapp/songs/`. The protocol
is in `web/EDITOR_PROTOCOL.md` (commands 96 to 98). The FM-1 build has no song slots: its flash has no room for them.

## Recording jams (`web/jam.html` and on-device Live Loop)

- **On the keyboard (`SEQ REC` → `SEQ PLAY`, no computer needed):**
  - **Without a beat (free-time recording):** tap `SEQ REC` (red LED lights; clock waits for your first key), play any melody or chords across all 37 keys & 16 pads, then press **`SEQ PLAY`** — your performance plays right back (pads light in note colours, the friend hops, and you can play live on top or change friends/sliders!). Press `SEQ PLAY` to stop/replay, `SEQ` to switch back to drum beats, or **hold `SEQ REC` 1.5 s** to clear.
  - **Over a beat (4-bar live loop):** start a beat with `SEQ PLAY`, tap `SEQ REC` to overdub into a 4-bar loop, then press `SEQ PLAY` (or `SEQ REC`) to disarm overdub while your loop + beat keep playing.
- **Over USB (`web/jam.html`):** the SMK-37 streams class-compliant stereo digital audio ("Felucca", 44.1/48 kHz) and USB MIDI over USB-C. Open `http://localhost:8000/web/jam.html` (or `webapp/jam/` on the built site) in Chrome or Edge to see a live rainbow note roll and waveform, record takes, listen back, and download **16-bit stereo `.wav`** and **`.mid`** files. Saved `.mid` files can also be dropped straight into `web/songs.html` to turn a jam into a `FOLLOW` / `LISTEN` song. *(On macOS, if "Felucca" USB audio is hidden, hold `PATCH + BT` 3 s → hold `PATCH` for Menu → `SYSTEM` → `USB SERIAL: OFF`.)*

## Install and roll back

Make a full flash backup first (see the fm1-to-smk37 guide, `docs/02-update-and-recovery.md`). Install with
`tools/fm1_install.py PACKAGE` or the web installer. The first start clears the stock firmware's settings area and
any other ported firmware's store (calibration and the way back to stock are kept). To go back, install M-Vave's
factory package for your model with M-Vave's updater.

No TRS MIDI IN on the SMK (that pin is a key row).
