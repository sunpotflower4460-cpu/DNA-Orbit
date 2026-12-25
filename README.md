# DNA Orbit

What would music sound like if it travelled along the strands of a DNA
molecule, and you were inside it? DNA Orbit computes that, from the measured
proportions of real B-DNA. **Made for headphones.**

- **C++20 / JUCE 8.0.15 / CMake**
- Formats: **VST3**, **Audio Unit** (macOS only), **Standalone**
- Plugin name: **DNA Orbit** — internal code `DnaO` — manufacturer **Flower Pot Studio**

> Projects made with versions before state schema 4 open, but **sound
> different**: the earlier engine (two sound images on a circle) was removed.
> See `docs/commercial-upgrade/decisions/ADR-022-old-engine-removed.md`.

## 1. What it does

1. The left input gets on one strand, the right input on the other (a mono
   input on both).
2. The sound runs along the two strands in opposite directions, because they
   are antiparallel, and leaves them a little at every phosphate.
3. From each phosphate it travels through the air to each ear: later and
   quieter with distance, around the head, and coloured by a measured head.
4. The listener moves along the axis, one helical turn per revolution. Pitch
   shifts follow from that motion.

The output is the sum of those arrivals and nothing else. **There is no dry
layer, no panner and no LFO.** That the sound opens and closes twice per turn,
winds around the head and shimmers like a chorus all follows from the shape.

### What is real and what is not

| Real (measured) | Value |
|---|---|
| Handedness, strand directions | right-handed, antiparallel |
| Phosphate radius | 8.9 Å |
| Angle between the two phosphates of a pair | 144° (hence a wide and a narrow groove), 0.78 Å apart in height |
| Rise per base pair, pairs per turn | 3.32 Å, 10.5 |
| Speed of sound along the strand | 1.27 × the surrounding medium (1.9 km/s in fibres, 1.5 km/s in water; published values vary from 1.8 to 3.1 km/s) |
| Head | KEMAR dummy-head measurements |

| Not determined by physics | Choice |
|---|---|
| Size | Real DNA is about 2 nm across and does not interact with audible sound. It is magnified to room size (1 m radius by default); only the proportions are real |
| Position of the listener | On the axis, which in real DNA is filled with bases |
| How long sound stays on a strand | No measurement exists; it is a knob |
| Where the sound gets on | Beside the listener; also a knob |

Base-pair opening, thermal motion, bending and sequence-dependent twist are
left out rather than invented. Sources, checks and the reasoning are in
`docs/commercial-upgrade/decisions/ADR-021-real-dna-propagation.md`.

## 2. The interface

Four knobs are always visible. **くわしく調整** unfolds the fine adjustments
below them (the window grows downwards as far as the screen allows), and folds
them away again. Whether it is open is saved with the project.

The picture shows the same geometry the sound is computed from, lying on its
side: the listener's head in the centre, the two strands, and the phosphates
lighting up with the sound that is leaving them. The inset is a cross-section at
the head. Drag up/down for size, left/right for trail, use the wheel for speed;
Shift is fine, a double-click resets.

On the left: whether the shape is that of real DNA, seconds per turn, the length
of one turn, travelling speed, how far the strands are open at the head, the
left/right correlation and the output peaks.

**本物の値に戻す** puts the five parameters that have a measured value back to
it, in one undo step, and leaves everything else alone.

## 3. Parameters

Always visible:

| UI | ID | Range | Default |
|---|---|---|---|
| 速さ | `rate` | 50 – 0.25 s per turn | 3 s |
| DNAの大きさ | `dnaSize` | 0.3 – 4 m (strand radius) | 1 m |
| 鎖での残り | `trail` | 0.25 – 6 turns until −60 dB | 1 |
| 出力 | `output` | −12 – +6 dB | 0 dB |

Unfolded (★ = has a measured value, reset by 本物の値に戻す):

| UI | ID | Range | Default |
|---|---|---|---|
| 2本の開き角 ★ | `strandAngle` | 90 – 180° | 144° |
| 1巻きの塩基対 ★ | `pairsPerTurn` | 7 – 14 bp | 10.5 |
| 塩基対の間隔 ★ | `rise` | 2 – 5 Å | 3.32 Å |
| 巻く向き ★ | `handedness` | right / left | right |
| 鎖の中の速さ ★ | `strandSpeed` | 0.5 – 3 × | 1.27 × |
| 音の入口 | `entry` | 0 – 3 turns away | 0 |
| 走る向き | `readDirection` | 3'→5' / 5'→3' | 3'→5' |
| 頭の影響 | `headAmount` | 0 – 100 % | 100 % |
| 頭の大きさ | `headSize` | 13 – 22 cm | 17.5 cm |
| 姿勢 | `orientation` | standing along the DNA / facing along it | standing |
| 音量をそろえる | `autoGain` | on / off | on |
| テンポ同期 | `sync` | on / off | off |
| 1巻き | `division` | 4 bars – 1/8 bar | 1 bar |
| 位置 | `phaseMode` | Free / Retrigger / Host Lock | Free |
| 進む向き | `direction` | up / down | up |
| 開始位置 | `startPhase` | 0 – 360° | 0° |

In the header: バイパス (`softBypass`, also the host's own bypass, a 30 ms
crossfade) and モノ確認 (`monoPreview`, a mono fold-down for checking; ignored
while the host renders offline).

At large sizes the individual phosphates become audible as a texture: at 1 m
radius the chain is no longer continuous to sound above roughly 200 Hz.

### Level matching

How loud the sum of the arrivals is depends on the geometry. 音量をそろえる
estimates it from the arrival times and corrects it with a fixed gain; it does
not follow the signal, so it cannot pump. Measured: −0.7 to +0.5 dB over ten
geometries with music-like noise; −0.8 to +1.5 dB at the default on four
synthesized pieces. A distant entry with a long trail can end up about 6 dB
quiet. Very low bass is reinforced by about 5 dB at the default size, because
the arrivals add up in phase there.

### Changing the shape while playing

Sliding the delays would bend the pitch. Instead the old and the new geometry
are both rendered in full and crossfaded over 40 ms.

### Following the host

**Free** runs on its own. **Retrigger** returns to 開始位置 whenever playback
starts. **Host Lock** derives the position from the song position, using the
host's time signature, so it is the same on every playback and in every bounce
at any block size; a jump crossfades. Without a host tempo or position the
plugin runs at 速さ, and says so. See ADR-007 and ADR-017.

### A/B comparison

The A/B button swaps every sound parameter (and the preset name) with a second
stored setting; A→B / B→A copies the audible one over the other. Both are
saved with the project. Bypass and Mono Preview are not part of a slot.
Switching clears the undo history, since undoing a step made on A while B is
audible would produce a mixture of the two. See `Source/AbCompare.h`.

### Undo/Redo

Ctrl+Z / Ctrl+Shift+Z (or Ctrl+Y; Cmd on macOS) and the header's arrows undo
and redo what was done *in the editor*: one gesture is one step, a preset is
one step, and quick repeats on one knob (wheel notches, a held arrow key) merge.
Host automation is never recorded and never clears the redo history. This is
`Source/EditHistory.h`, which listens for change gestures; APVTS's own
UndoManager support is deliberately not used, see
`docs/commercial-upgrade/decisions/ADR-020-edit-history-and-review.md`.

The plugin build sets `EDITOR_WANTS_KEYBOARD_FOCUS TRUE` in `CMakeLists.txt`
specifically so these shortcuts work in VST3/AU, not just Standalone — see
`docs/commercial-upgrade/decisions/ADR-012-editor-keyboard-focus.md` for why
that flag matters (without it, JUCE adds the editor window with
`ComponentPeer::windowIgnoresKeyPresses` on macOS, so `keyPressed()` is
never called at all, regardless of `setWantsKeyboardFocus()`).

### Presets

Defined in `Source/Presets.h`. A preset names what it changes and puts every
other parameter to its default, so the result never depends on what was set
before; it is one undo step.

| Group | Presets |
|---|---|
| 本物の形のまま | 本物のDNA, ゆっくり通り抜ける, 速く通り抜ける, 小さく近いDNA, 大きく包むDNA, 鎖に長く残る, トンネルを進む |
| 曲に合わせる | 1小節で1巻き, 2小節で1巻き |
| 形を変える | 左右対称のらせん, 左巻きのらせん, 詰まったらせん, 伸びたらせん |

## 4. How it is built

| File | Role |
|---|---|
| `Source/dsp/DnaGeometry.h` | The dimensions and positions. The only definition; sound and picture both use it |
| `Source/dsp/HelixPropagation.*` | Strands, radiation, arrival at both ears |
| `Source/dsp/HeadModel.*`, `Resources/kemar.bin` | Path around the head and its measured colour (made by `Tools/prepare_kemar.py`) |
| `Source/dsp/HelixEngine.*` | Movement, host sync, bypass, mono check, meters |
| `Source/ui/HelixView3D.*`, `ReadoutPanel.*`, `PluginEditor.*` | The interface |

Delays and gains are computed at a fixed interval independent of the host's
block size and interpolated in between. No latency is reported: the first
arrival is taken as time zero. The reported tail follows the geometry (about
50 ms at the default).

## 5. Building on macOS

Requirements: Xcode command line tools, CMake ≥ 3.22.

```sh
git clone <this-repo> DNA-Orbit
cd DNA-Orbit
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
ctest --test-dir build --output-on-failure
```

Or generate an Xcode project:

```sh
cmake -S . -B build-xcode -G Xcode
cmake --build build-xcode --config Release
ctest --test-dir build-xcode -C Release --output-on-failure
```

JUCE is fetched automatically via CMake `FetchContent` from
`https://github.com/juce-framework/JUCE.git`, pinned to tag `8.0.15`. If you
need to build offline, clone JUCE yourself and point CMake at it:

```sh
git clone --branch 8.0.15 --depth 1 https://github.com/juce-framework/JUCE.git
cmake -S . -B build -DFETCHCONTENT_SOURCE_DIR_JUCE=$(pwd)/JUCE
```

Formats built: **Standalone**, **VST3**, **AU** (AU only builds on macOS).

## 6. Building on Windows

Requirements: Visual Studio 2022 (Desktop C++ workload), CMake ≥ 3.22.

```powershell
git clone <this-repo> DNA-Orbit
cd DNA-Orbit
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Formats built: **Standalone**, **VST3** (AU is not available on Windows).

## 7. Building on Linux (used to validate this project during development)

Requires ALSA, X11, FreeType/Fontconfig, and GTK3 development packages
(`libasound2-dev libjack-jackd2-dev libcurl4-openssl-dev libfreetype6-dev
libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev
libxrandr-dev libxrender-dev libgtk-3-dev` on Debian/Ubuntu), plus
`fonts-noto-cjk` for the Japanese UI text. Same commands as macOS above. Formats built: **Standalone**, **VST3** (no AU on Linux).

## 8. Testing

```sh
cmake --build build --config Release -j
ctest --test-dir build --output-on-failure
```

For a fuller pass (static real-time audit, Release + CTest, ASan+UBSan + CTest,
`-Werror`, `clang-tidy`):

```sh
./Tools/local_validate.sh
```

The real-time audit is a token scan, a tripwire rather than proof.

What the suite (`Tests/`) checks, beyond state, undo, presets and layout:

- **The shape is that of DNA.** Dimensions, handedness, antiparallel strands.
  Its computed diffraction pattern lacks the fourth layer line, as in the
  famous X-ray photograph 51; a symmetric helix does not show that gap.
- **The sound is that of the shape.** Arrival times, 1/distance and pitch shifts
  against theory; the output against the sum of the arrivals; mirror-image ears
  when a groove faces the listener; two openings per turn without a bias.
- **It behaves as a plugin.** All sample rates and block sizes, extreme values,
  corrupt input, no clicks and no pitch sweeps on changes, block-size
  independence, identical bounces, exact bypass, tail length.

## 9. Where the build output lands

After `cmake --build build --config Release`:

- Standalone: `build/DNAOrbit_artefacts/Release/Standalone/DNA Orbit`
  (`.app` on macOS, `.exe` on Windows)
- VST3: `build/DNAOrbit_artefacts/Release/VST3/DNA Orbit.vst3`
- AU (macOS only): `build/DNAOrbit_artefacts/Release/AU/DNA Orbit.component`

## 10. JUCE version

**8.0.15**, pinned via `GIT_TAG` in `CMakeLists.txt`'s `FetchContent_Declare`.

## 11. Licensing

See `LICENSE_NOTES.md`. JUCE is dual-licensed; **confirm which tier applies
before distributing a built copy**.

The head measurements are Copyright 1994 by the MIT Media Laboratory: B. Gardner
and K. Martin, "HRTF Measurements of a KEMAR Dummy-Head Microphone", MIT Media
Lab Perceptual Computing Technical Report #280. They are free to use without
restrictions provided the authors are cited, so **keep this citation in anything
you distribute**.

## 12. Known limitations

- Made for headphones. On speakers, lower 頭の影響: the room and your own head
  add their colour again.
- Built and tested on Linux only. macOS, Windows, `pluginval` and real DAWs
  have not been tried; see `MANUAL_REQUIRED.md`.
- The Standalone build shows a still picture without an audio device.
- Presets are not exposed as host programs. The interface is Japanese only and
  needs a Japanese font (on Linux: `fonts-noto-cjk`).
- It needs far more CPU than the old engine: every phosphate is followed to
  each ear. On the shared development container, one instance took about 4-6 %
  of a core at 48 kHz by default, and up to about 19 % with 鎖での残り at 6.

### Developer tools

Built with `-DDNA_ORBIT_BUILD_TOOLS=ON`, never shipped:

- `DNAOrbitRenderShots <dir>` — screenshots of the editor in thirteen states
- `DNAOrbitRenderAudioSample <dir>` — synthesized test sounds through the plugin
- `DNAOrbitBenchmarkDSP [seconds]` — throughput; only useful for comparing two
  builds on the same machine in one sitting

## 13. Manual checks in a real DAW before shipping

- [ ] It scans, loads, and opens at 940×660. くわしく調整 makes the window grow
      and shrink again in this host, and nothing is clipped at 780×540 (folded),
      780×700 (unfolded) and 1600×1200.
- [ ] On headphones: the sound opens and closes and winds around the head,
      without a layer of the original on top and without drifting to one side.
- [ ] Every preset, and every control in the foldout, on real material.
- [ ] 本物の値に戻す returns the shape, and the read-out says 本物のDNAの形.
- [ ] Automate 速さ, DNAの大きさ and 鎖での残り: no clicks, no pitch sweeps.
- [ ] Tempo sync and Host Lock: tempo changes, loops, two identical bounces.
- [ ] Save, close, reopen: everything returns, including the foldout.
- [ ] A project from an older version opens without an error.
- [ ] Mono and stereo tracks; mono fold-down of the mix.
- [ ] CPU with several instances, editor open and closed.
