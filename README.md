# DNA Orbit

A DNA-shaped spatial effect plugin. Two copies of the input signal ("strands")
orbit a shared centre axis on opposite sides, like the two strands of a DNA
helix rotating together. Left/right panning is combined with amplitude,
high-frequency, and micro-delay cues to fake a front/back circular motion on
top of ordinary stereo — it is not a simple auto-panner.

- **C++20 / JUCE 8.0.15 / CMake**
- Formats: **VST3**, **Audio Unit** (macOS only), **Standalone**
- Plugin name: **DNA Orbit** — internal code `DnaO` — manufacturer **Flower Pot Studio**

## 1. What it does

Each strand's position is:

```
xA = radius * sin(thetaA)      // left/right
zA = cos(thetaA)                // front/back
xB = radius * sin(thetaB)
zB = cos(thetaB)
```

In the default, fully symmetric state, `thetaB = thetaA + pi`, so the two
strands sit on exactly opposite sides of the shared axis and rotate together
at the same speed. Their **spatial centroid** — `((xA+xB)/2, (zA+zB)/2)` —
stays at the origin.

Important: **"centre = 0" describes the spatial centre of gravity of the two
strands, not silence.** DNA Orbit never cancels the signal in its normal
mode. Both strands keep the source's normal polarity at all times in HELIX
mode; polarity inversion is never used to create the "empty centre" effect.

## 2. HELIX vs. NULL CORE

| | HELIX (default) | NULL CORE (experimental) |
|---|---|---|
| Default state | **ON** (always active) | **OFF** |
| What it does | Places the two strands symmetrically; keeps normal polarity | Zeroes the **Mid** component of the **Wet** signal only (`Mid = 0`, output = Side only) |
| Mono safety | Safe — does not collapse to silence when summed to mono | **Not safe** — the processed (Wet) signal can nearly disappear in mono |
| Applies to | Dry and Wet | **Wet only.** Dry is always left untouched |
| Intended use | Everyday music production | Deliberate, occasional sound-design effect |

When NULL CORE is switched on, the UI shows a persistent red warning —
**「NULL CORE — モノラルにするとエフェクト音が消えます」** — and the toggle itself is
red. The warning tracks the *parameter*, so it stays correct under host
automation and preset loads, not just UI clicks. Switching NULL CORE on/off
crossfades over ~120 ms to avoid clicks. The **Core** knob (adds a centred copy of the source into the Wet
signal) has no audible effect while NULL CORE is on, since NULL CORE removes
exactly the Mid content Core would add — this is expected, not a bug.

## 3. The interface

The window has four fixed areas; UI text is Japanese (see ADR-019).

- **Header** (always visible) — the preset menu with ◀ ▶ and 戻す (revert),
  undo/redo, **A/B comparison** with a copy button, **モノ確認** (Mono
  Preview) and **バイパス** (the same state as the host's own Bypass).
- **Read-outs** — whether the centre axis is locked, how long one turn
  *really* takes right now (whatever decides it), both strands' positions and
  their midpoint, L/R correlation, and output peaks with an over-0dB warning.
- **The 3D visualiser**, which is also a control: drag sideways for 広がり,
  up/down for 立体感, wheel for 速さ, double-click to reset the first two.
- **The control panel**, with two tabs:

**基本 (Basic)**

| Label | Parameter | Meaning |
|---|---|---|
| 速さ | `rate` | How long one revolution takes |
| 広がり | `radius` | Left/right spread |
| 立体感 | `depth` | Front/back depth |
| 効果量 | `mix` | Blend against the dry signal |

**詳細 (Detail)** — grouped as 動き (テンポ同期, 1周の長さ, 位相, 方向,
対称性, 開始位相), 空間と音色 (ステレオ保持, ねじれ, 低音アンカー, 音色)
and ミックス (中心の芯, 出力, 音量補正, NULL CORE).

Every knob: **Shift**-drag for fine adjustment, double-click or Alt-click to
reset, click the value to type one, arrow keys when focused, right-click for a
menu that includes the host's own entries for that parameter (automation,
MIDI learn, …) where the host provides them.

A control that currently has no effect is dimmed and says so: 速さ while the
tempo or the song position decides the rate, 中心の芯 under NULL CORE, 開始位相
in Free mode, the cycle length when nothing is synced. The line at the panel's
top right says what drives the orbit; if Sync is on but the host reports no
tempo, it warns that the orbit is running off 速さ instead of showing a bare
"SYNC". See ADR-014.

### The 3D visualiser

The double helix is **not decoration: it is the true time-history of the two
strands' (x, z) positions.** The vertical axis is time, x is pan, z is
front/back depth. Two antipodal points rotating over time trace a double helix
as a matter of geometry, so the DNA shape falls out of the actual physics.
It reuses the same `OrbitMath` functions the audio path uses.

This makes the "+/- rotating, centre = 0" behaviour directly visible:

- The **centre line** is the running midpoint of the two strands, drawn over a
  dead-straight reference axis. At Symmetry 100% it sits exactly on that
  reference; below 100% it visibly waves off it and turns orange.
- The **readout** shows the physics literally — e.g. A +0.617 / B −0.617 /
  中心 0.000 when locked, versus A −0.231 / B −0.798 / 中心 −0.515 with 103° of
  phase error when drifting.
- The **top-down inset** shows the true instantaneous orbit (an ellipse, since
  only x is scaled by Radius) with A and B antipodal, plus a trail of the
  centroid's wander.

Rendering is real 3D geometry — perspective projection, per-segment depth
sorting, shaded sphere sprites with specular and rim lighting — rasterised
through JUCE's normal 2D API. That means Direct2D on Windows and CoreGraphics
on macOS, i.e. GPU-composited, **without ever creating an OpenGL context** and
so without the context-loss and DAW-conflict failures that come with one.
It follows the display's refresh and draws at its physical resolution. Frame
cost is measured at runtime, and if it exceeds its budget the same helix is
drawn with fewer points, less often.

## 4. Parameters

| Parameter | ID | Range | Default | Notes |
|---|---|---|---|---|
| Rate | `rate` | 0.02 – 4.0 Hz | 0.12 Hz | Orbit speed (log-skewed). Displayed as seconds-per-revolution (`8.33秒/周`), which is far more intuitive for a slow orbit than Hz |
| Sync | `sync` | on/off | off | When on, Rate is derived from host tempo + Division |
| Sync Division | `division` | 4 bars / 2 bars / 1 bar / 1/2 / 1/4 / 1/8 | 1 bar | Cycle length in beats when Sync is on |
| Radius | `radius` | 0 – 100% | 80% | Left/right spread of both strands |
| Depth | `depth` | 0 – 100% | 55% | Strength of the front/back cues (gain, filtering, delay) |
| Symmetry | `symmetry` | 0 – 100% | 100% | 100% = centroid locked exactly at the origin. Below 100%, Strand B's rate differs slightly and the centroid drifts |
| Twist | `twist` | 0 – 20 ms | 5 ms | Extra delay on Strand B only, for decorrelation between the two strands |
| Core | `core` | 0 – 100% | 0% | Adds a centred copy of the source into the Wet signal |
| Null Core | `nullCore` | on/off | **off** | See section 2 above |
| Mix | `mix` | 0 – 100% | 35% | Equal-power Dry/Wet |
| Output | `output` | -12 – +6 dB | 0 dB | Final output trim |
| Auto Gain | `autoGain` | on/off | **on** | Level-matches Wet to Dry so moving Mix does not change perceived loudness |
| Stereo Preserve | `stereoPreserve` | 0 – 100% | **70%**, candidate pending listening (0% for projects saved before this parameter existed) | How much of the input's Side content is added back as a separate width "bed" alongside the strands. See below |
| Bass Anchor | `bassAnchorHz` | 20 – 500 Hz (log-skewed) | 120 Hz, "Off" at 20 Hz (20 Hz for projects saved before this parameter existed) | Content below this frequency bypasses the orbit entirely and stays at its original stereo position. See below |
| Character | `character` | Natural / Vivid / Deep | **Natural** | How strongly the back position is coloured (attenuation/cutoff/delay). Natural reproduces this plugin's original fixed sound exactly; Vivid and Deep darken and delay the back position progressively more |
| Phase Mode | `phaseMode` | Free / Retrigger / Host Lock | **Free** | Free: unchanged continuous phase (no PPQ dependency). Retrigger: snaps to Start Phase the instant host playback starts. Host Lock: phase is continuously derived from the host's PPQ position. See below |
| Start Phase | `startPhase` | 0 – 360° | 0° | The angle Retrigger snaps to, and the phase offset Host Lock's PPQ mapping is measured from. Has no audible effect while Phase Mode is Free |
| Direction | `direction` | CW / CCW | **CW** | Rotation direction, in every phase mode |
| Soft Bypass | `softBypass` | on/off | **off** | Bypass; also exposed to the host as the plugin's own Bypass parameter (ADR-018). Crossfades the final output to Dry over ~30ms; the orbit/filters/smoothers keep running underneath it. See below |
| Mono Preview | `monoPreview` | on/off | **off** | Monitoring-only: folds the final output down to mono over ~30ms, to check mono-compatibility. Applied after Soft Bypass, so it previews whatever is actually being heard. Ignored during offline rendering. See below |

When host tempo is unavailable while Sync is on, the plugin falls back
safely to the free-running Rate knob rather than guessing a tempo.

### Stereo Preserve

Before this parameter existed, both strands (and Core) were fed from a
single Mid downmix (`0.5 * (L + R)`), which meant a strongly anti-phase
stereo source (`L ≈ -R`) collapsed the Wet signal toward silence, and a wide
stereo source lost its left/right identity on the way in.

An earlier version of this parameter fixed that by feeding Strand A and
Strand B directly from `M + p*S` and `M - p*S`. That kept the two strands
exactly *geometrically* antipodal, but for an asymmetric input (e.g.
L-only, or anything hard-panned) it could make one strand's *energy* far
exceed the other's — so even though their positions stayed exactly
opposite, the perceptually-weighted centre drifted toward whichever strand
carried more signal. Measured at the shipped 70% default, an L-only input's
energy-weighted centre bias reached 94% of the geometric radius — in
practice, "one dancer, not two." See
`docs/commercial-upgrade/decisions/ADR-004-stereo-preserve-bed.md` for the
full derivation and measurements.

The current design fixes this structurally instead of by degree: both
strands and Core are **always** fed from Mid only, at any `stereoPreserve`
value, so their energies are exactly equal by construction (not just on
average) — the two strands' energy-weighted centre stays exactly on the
geometric centre regardless of input, `stereoPreserve`, or Symmetry. Stereo
width is restored by a separate, non-orbiting "bed" term instead:

```
M = 0.5 * (L + R)
S = 0.5 * (L - R)
bedL =  p * S
bedR = -p * S
wetL = (strand A + strand B + Core, all Mid-fed) + bedL
wetR = (strand A + strand B + Core, all Mid-fed) + bedR
```

At `p = 0` the bed is silent, which is exactly the old shared-Mid behaviour
(including the anti-phase-collapses-to-silence case, unchanged). Mono input
(`L == R`) is unaffected at any `p`, since Side is always 0. Because
`bedL + bedR == 0` identically, the bed alone can never worsen mono
fold-down safety — measured across seven input conditions (dual mono,
L-only, R-only, a 6 dB L/R difference, uncorrelated stereo, anti-phase, a
wide pad), the mono-summed level stays within ~0.1% of its `p = 0` value at
every `stereoPreserve` setting (see ADR-004; reproducible via
`Tools/StereoPreserveAnalysis.cpp`, built with `-DDNA_ORBIT_BUILD_TOOLS=ON`).

**Compatibility**: a project saved before this parameter existed (state
schema 1) has no `stereoPreserve` node in its saved XML at all. Loading it
forces `stereoPreserve` to 0% rather than the new default, so the project
reproduces its original sound exactly — see `Tests/BaselineRegressionTests.cpp`
for the pinned numeric fingerprints (including a literal per-sample
reference-buffer comparison) and ADR-004 for the full design rationale,
including why the spec's proposed extra loudness-matching normalizer for
this knob was deliberately left out, and why 70% is a candidate default
pending real-material listening rather than a confirmed final value.

### Bass Anchor

Low frequencies panning and drifting with the orbit can make a kick or bass
feel unstable. `bassAnchorHz` splits the input in two
(`Source/dsp/CrossoverFilter.h`): content below it bypasses the orbit
entirely and is added straight into Wet at its original stereo position
(undelayed, unpanned); only the rest feeds the strands/Core/Stereo Preserve
bed. The upper band is defined as *input minus lower band*, so the two always
sum back to the exact input, phase included. That matters because Wet is mixed
with Dry: the Linkwitz-Riley crossover used originally was flat in magnitude
only, and cancelled against Dry by 15 dB at the crossover point (ADR-016).

At the range minimum (20Hz, displayed as "Off") the crossover is not just
narrowed to near-nothing — the DSP takes a dedicated bypass branch that
skips it entirely, so 20Hz is bit-identical to not having Bass Anchor at
all. That is what makes it safe as the schema-2-and-earlier compatible
value: a project saved before this parameter existed loads with it forced
to 20Hz.

### Character

`character` (Natural / Vivid / Deep) scales the back position's
attenuation, filter cutoff, and delay together. **Natural is exactly this
plugin's original fixed values** (4dB attenuation, 5kHz cutoff, 8ms delay)
— not the spec's own suggested "Natural" numbers, deliberately: keeping
today's actual sound as the baseline meant Character needed no state-schema
bump or migration at all, since selecting the default changes nothing for
any existing project. Vivid (5dB/4kHz/10ms) and Deep (6.5dB/3kHz/14ms)
progressively darken and delay the back position from there. See
`docs/commercial-upgrade/decisions/ADR-006-character.md` for the reasoning,
including the spec section (§6.2's high-shelf/presence EQ) deliberately not
implemented yet.

### Host Phase Lock

`phaseMode` (Free / Retrigger / Host Lock), `startPhase` and `direction`
tie the orbit's phase to the host transport instead of letting it run
freely. **Free** (default) is exactly this plugin's original behaviour —
phase is integrated purely from Rate, with no dependency on PPQ at all.
**Retrigger** snaps Strand A's angle to `startPhase`/`direction` the instant
host playback transitions from stopped to playing, so every loop/replay
starts from the same visual and audible position. **Host Lock** goes
further: while playing, it derives the target angle from the
host's PPQ position (`target = 2π · frac(direction · (ppq − phaseOffsetBeats)
/ cycleBeats)`, with `cycleBeats` following the Sync Division mapping and
adjusted for the host's actual time signature, not just 4/4), and advances it
within the block at the host's tempo, so the orbit is where the song says it
should be at any block size, including the very large ones of an offline
bounce. Small errors decay with a 30 ms time constant. A transport jump
(loop point, scrubbing) crossfades to the new position over 30 ms, without a
click or a pitch sweep. If the host reports no position, the orbit free-runs.
See `docs/commercial-upgrade/decisions/ADR-007-host-phase-lock.md` and
`ADR-017-control-rate-engine.md` for the full
design, including why Sync-on does not implicitly default `phaseMode` to
Host Lock (kept fully independent and explicit, to avoid one parameter's
default reacting to another's state).

Like Character and Bass Anchor's own default, Free/0°/CW is bit-identical
to this engine's pre-existing behaviour, so **no state-schema bump was
needed** for any of these three new parameters.

### Soft Bypass

`softBypass` (the header's バイパス) is also what the plugin reports to the
host as its Bypass parameter, so the host's button and the plugin's button are
one state and both get the same click-free crossfade (ADR-018).

Unlike `processBlockBypassed()` (kept for hosts that do not use the parameter;
it runs the engine against a scratch buffer, see ADR-001), Soft Bypass needs
no separate code path at all: nothing upstream of the very last step in
`HelixEngine::process()` ever branches on it, so Bass Anchor, Stereo
Preserve, the orbit's angle, and every filter/smoother keep running
completely normally underneath it. The only change is a crossfade of the
*finished* output toward the sanitized dry input, over a 30ms linear ramp:

```
finalL += (dryL - finalL) * softBypassAmount
finalR += (dryR - finalR) * softBypassAmount
```

Because this happens after Mix, Output trim, and Core, a fully-engaged Soft
Bypass (`softBypassAmount == 1`) reproduces the input exactly, regardless of
what Mix/Output/NULL CORE are set to — the same "Bypass means input==output"
contract as any host's Bypass, ramped instead of instant. See
`docs/commercial-upgrade/decisions/ADR-008-soft-bypass.md` for the full
design and why 30ms was chosen (a little faster than NULL CORE's 120ms
mode-switch crossfade, since Bypass is meant to feel immediate).

**Compatibility**: off (the default) is exactly this engine's normal
processing — no state-schema bump was needed.

### Mono Preview

`monoPreview` (the header's モノ確認) is a
monitoring-only utility: it folds the final output down to mono over the
same 30ms linear ramp as Soft Bypass, to check mono-compatibility (whether
the stereo image collapses or cancels when summed to mono).

```
monoSum = 0.5 * (finalL + finalR)
finalL += (monoSum - finalL) * monoPreviewAmount
finalR += (monoSum - finalR) * monoPreviewAmount
```

It is applied *after* Soft Bypass, not before, so it always previews
whatever is actually being heard right now — the processed signal
normally, or the Dry signal if Soft Bypass is also engaged — rather than
always previewing the processed signal regardless of Bypass state.

Being last in the chain makes it the one control that deliberately breaks
the otherwise-universal "Mix 0% + Output 0dB reproduces Dry exactly"
invariant: at Mix 0% with Mono Preview engaged you hear the *mono fold-down
of Dry*, which is precisely what a mono check is for. Every sound-shaping
parameter still honours that invariant unconditionally.
`Tests/MonoPreviewTests.cpp` asserts the exact expected fold rather than
merely "differs from dry", so a future reordering that moved Mono Preview
ahead of the Dry/Wet mix would fail rather than quietly change what the
button previews.

**Compatibility**: off (the default) is exactly this engine's normal
processing — no state-schema bump was needed.

Because it is a listening aid, it is ignored while the host renders offline:
leaving it on by accident cannot turn a bounce into mono (ADR-018).

### A/B comparison

The A/B button swaps every sound parameter (and the preset name) with a second
stored setting; A→B / B→A copies the audible one over the other. Both are
saved with the project. Bypass and Mono Preview are not part of a slot.
Switching clears the undo history, since undoing a step made on A while B is
audible would produce a mixture of the two. See `Source/AbCompare.h`.

### Undo/Redo

Every parameter change and preset application supports Ctrl+Z / Ctrl+Shift+Z
(Cmd+Z / Cmd+Shift+Z on macOS) inside the plugin window. This uses APVTS's
standard mechanism: `DNAOrbitAudioProcessor` owns a `juce::UndoManager` and
passes it to its `AudioProcessorValueTreeState` constructor (instead of
`nullptr`), so every `SliderAttachment`/`ButtonAttachment`/`ComboBoxAttachment`
change is automatically undoable — no extra wiring per control.

Applying a factory preset opens a single named Undo transaction before
touching any parameter (`Presets::apply`'s optional `undoManagerForOneStep`
argument), so undoing a preset pick is one Ctrl+Z, not one per parameter it
touched. See `docs/commercial-upgrade/decisions/ADR-009-ui-ux-batch.md` for
the full design, including a note on why some of this had to be tested by
driving APVTS's underlying `ValueTree` directly rather than through a
message loop (`JUCE_MODAL_LOOPS_PERMITTED` is off for plugin targets, so
`Tests/UndoRedoTests.cpp` can't pump one the way a real host does).

The plugin build sets `EDITOR_WANTS_KEYBOARD_FOCUS TRUE` in `CMakeLists.txt`
specifically so these shortcuts work in VST3/AU, not just Standalone — see
`docs/commercial-upgrade/decisions/ADR-012-editor-keyboard-focus.md` for why
that flag matters (without it, JUCE adds the editor window with
`ComponentPeer::windowIgnoresKeyPresses` on macOS, so `keyPressed()` is
never called at all, regardless of `setWantsKeyboardFocus()`).

### Presets

Selectable from the header menu on either tab. Defined in `Source/Presets.h`
(GUI-independent, unit-tested) as a point in the full 20-parameter space, so
choosing one is deterministic: the result never depends on what was set
before, and it is a single undo step. The chosen preset's name is saved with
the project, and 戻す becomes available once anything has been changed.

Unless noted: Sync off, Phase Mode Free, clockwise, Output 0 dB, Auto Gain on,
Stereo Preserve 70%, Bass Anchor 120 Hz, Character Natural.

| Preset | Rate | Radius | Depth | Symmetry | Twist | Core | Mix | Differs in |
|---|---|---|---|---|---|---|---|---|
| ボーカルを広げる | 0.13 Hz | 85% | 65% | 100% | 5 ms | 5% | 62% | |
| ギターに揺らぎ | 0.11 Hz | 90% | 75% | 88% | 7 ms | 10% | 60% | |
| ピアノに空気感 | 0.09 Hz | 90% | 50% | 100% | 9 ms | 5% | 52% | Preserve 85%, Anchor 150 Hz |
| ドラムに空間を足す | 0.25 Hz | 95% | 40% | 100% | 3 ms | 0% | 48% | Preserve 90%, Anchor 200 Hz |
| パッドを回す | 0.18 Hz | 100% | 85% | 100% | 8 ms | 5% | 70% | |
| シンセを速く回す | 0.60 Hz | 100% | 85% | 100% | 9 ms | 0% | 65% | |
| 背後へ深く沈む | 0.08 Hz | 100% | 100% | 100% | 10 ms | 0% | 70% | Character Deep |
| 1小節で1周 | synced, 1 bar | 100% | 70% | 100% | 6 ms | 0% | 62% | Host Lock |
| 拍で刻む | synced, 1/4 bar | 100% | 35% | 100% | 4 ms | 0% | 60% | Host Lock, Anchor 150 Hz |
| 実験:漂う中心 | 0.30 Hz | 100% | 80% | 50% | 8 ms | 0% | 65% | Character Vivid |
| 実験:中心を消す | 0.06 Hz | 100% | 70% | 100% | 8 ms | 0% | 60% | NULL CORE on |

The first, second, fifth, sixth and last were tuned from measurements after a
listening report (ADR-010). The others were only checked with the same
measurements (`Tools/PresetIntensityAnalysis.cpp`), not by ear.

### Level matching (Auto Gain)

Measured, the raw wet path sits about **7 dB below dry** at defaults (about
10 dB for wide stereo input) and swings to roughly **+4 dB** at Core 100%, so
raising Mix used to lower the perceived level and made A/B comparison
misleading.

Auto Gain (on by default) cancels this with a gain derived purely from the
current geometry — it is **deterministic, not an RMS follower, so it cannot
pump**. Each channel carries three copies of the source at different delays
(strand A, strand B, and the undelayed Core), so the estimate sums their
powers plus the pairwise cross terms, weighted by a coherence factor from each
pair's delay difference. The makeup applies to the strands and Core only: the
anchored bass and the stereo bed were never attenuated, so they need none.

Measured result across an 81-point radius/depth/twist/core sweep: worst
deviation **-1.20 dB**; a tonal source lands at **-0.18 dB**. Two deliberate
exceptions, both documented rather than papered over:

- **NULL CORE is not compensated.** That mode is meant to be able to almost
  vanish in mono; for near-mono material the required boost would be unbounded.
- **Wide/uncorrelated stereo input stays ~3.6 dB down**, because the wet path
  is built from the mono downmix and the compensation is signal-independent by
  design.

Switch Auto Gain off in the 詳細 tab to get the raw, uncompensated wet level.

## 5. Signal flow

Order below matches `HelixEngine::process()`. Audio runs per sample; the
controls (positions, gains, delays) are computed every 16 samples and
interpolated, on a grid independent of the host's block size (ADR-017).

```
Input (sanitised: a non-finite sample becomes silence)
  |
  +- Dry path (kept untouched) ----------------------------------------+
  |                                                                     |
  +- Bass Anchor: phase-exact split (High = input - Low)               |
       |    (at 20Hz/"Off" a dedicated branch skips this entirely,     |
       |     so the orbit band is the raw input)                        |
       |                                                                |
       +- Low band ---------------------------------------------+      |
       |                                                         |      |
       +- Orbit band -> Mid = 0.5*(L+R),  Side = 0.5*(L-R)      |      |
            |                                                    |      |
            +- Strand A: Mid -> orbit pos -> depth gain ->        |      |
            |            depth LPF -> fractional delay ->         |      |
            |            equal-power pan x Auto Gain -----+      |      |
            +- Strand B: Mid -> (+ twist delay) -> same ---+      |      |
            |                                              |      |      |
            +- Core: Mid, centred, x Auto Gain -----------+       |      |
            |                                              |      |      |
            +- Stereo Preserve bed: +p*Side / -p*Side ----+       |      |
               (non-orbiting; bedL + bedR == 0 identically)|      |      |
                                                     Wet sum <---+      |
                                                          |             |
                                            [optional] NULL CORE        |
                                                   (Wet only)           |
                                                          |             |
                          Correlation-aware Dry/Wet mix <--------------+
                        (equal-power law, corrected by the running
                         Dry/Wet correlation; a no-op at Mix 0%/100%)
                                                          |
                                                    Output gain
                                                          |
                                    [optional] Soft Bypass crossfade -> Dry
                                                          |
                                    [optional] Mono Preview fold-down
                                                          |
                                                       Output
```

Both strands **and** Core are fed from `Mid` only, at any Stereo Preserve
value — that is what keeps the two strands' energies equal by construction
rather than on average, so the perceptually weighted centre cannot drift
(ADR-004). Width comes back through the separate, non-orbiting bed instead.
Dry always keeps the original L/R. Mono input has `Side == 0`, so the bed is
silent and Stereo Preserve has no effect at all on a mono source.

The last two stages are monitoring/utility rather than sound design, which
is why they sit after Output gain: Soft Bypass crossfades the *finished*
signal to Dry, and Mono Preview folds whatever is actually being heard.

## 6. Building on macOS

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

## 7. Building on Windows

Requirements: Visual Studio 2022 (Desktop C++ workload), CMake ≥ 3.22.

```powershell
git clone <this-repo> DNA-Orbit
cd DNA-Orbit
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Formats built: **Standalone**, **VST3** (AU is not available on Windows).

## 8. Building on Linux (used to validate this project during development)

Requires ALSA, X11, FreeType/Fontconfig, and GTK3 development packages
(`libasound2-dev libjack-jackd2-dev libcurl4-openssl-dev libfreetype6-dev
libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev
libxrandr-dev libxrender-dev libgtk-3-dev` on Debian/Ubuntu), plus
`fonts-noto-cjk` for the Japanese UI text. Same commands as macOS above. Formats built: **Standalone**, **VST3** (no AU on Linux).

## 9. Testing

```sh
cmake --build build --config Release -j
ctest --test-dir build --output-on-failure
```

For a fuller local pass — a static real-time-safety audit, Release + CTest,
ASan+UBSan + CTest, this project's own sources rebuilt with `-Werror`, and
`clang-tidy` (see `.clang-tidy`) — run:

```sh
./Tools/local_validate.sh
```

The real-time audit (`scripts/static-realtime-audit.sh`, also runnable on
its own) scans the DSP for constructs that must never reach the audio
thread — heap allocation, locking, filesystem/logging, message-thread
calls. It strips comments before scanning, since this project comments
heavily and phrases like "lock-free" would otherwise be reported as
allocations. It is a regression tripwire, not proof: it does not follow the
call graph, so a clean scan means "no obvious new hazard" and nothing
stronger.

```sh
./scripts/static-realtime-audit.sh
```

This is the local equivalent of the CI matrix's Linux lane; see
`MANUAL_REQUIRED.md`'s "CI" section for why this project runs no GitHub
Actions workflow, and what the macOS/Windows lanes still need (real
machines with those toolchains).

The suite (`Tests/DNAOrbitTests`, run via CTest) covers, using JUCE's
built-in `UnitTest` framework:

- **OrbitMath** — perfect-symmetry centroid lock (2000+ angles, < 1e-5
  error), same-position centroid, 90° analytical check, radius-mismatch
  centroid bias, rate-difference beat-cycle behaviour, equal-power pan
  unity-power check, front/back mapping.
- **HelixEngine** — silence-in sanity at parameter extremes, impulse-response
  finiteness, all 5 required sample rates × 12 block sizes (including 1, 2
  and 3 — hosts hand out one-sample buffers when splitting a block around a
  sample-accurate automation point, which is where anything computed once
  per block is most exposed),
  all-parameters-at-extremes stress test, long-run Symmetry-100% centroid
  stability (angles stay wrapped, centroid stays locked), parameter-jump
  click bound, Mix 0% == Dry, NULL CORE + Mix 100% mono cancellation, NULL
  CORE off does *not* cancel in mono, mono-in/stereo-out path.
- **State** — full parameter round-trip through `getStateInformation` /
  `setStateInformation`, crash-safety against null/garbage/empty state data,
  bus-layout support/rejection, bypass pass-through (including the oversized-
  block fallback), bypass keeping the engine's orbit phase advancing instead
  of freezing it, state schema versioning, migrating a pre-Phase-1 project's
  flat editor-state properties into their own `uiState` node, a fresh
  instance defaulting Stereo Preserve to 70%, and a schema-1 project loading
  with it forced to 0% instead.
- **Presets** — every factory preset sets all 20 parameters the same way
  regardless of prior state (determinism), the Modified indicator matching
  right after applying a preset and going false once nudged, and Revert
  (re-apply) restoring the matched state.
- **StereoPreserve** — 0% still collapses anti-phase input to silence
  (legacy path unaffected), above 0% keeps it audible, Wet level scales
  linearly with the parameter for anti-phase input, mono input is
  unaffected at any value, 100% ties the output to its originating channel,
  parameter automation is smoothed rather than stepped, and — the Phase 2.5
  re-verification (ADR-004) — L-only and R-only input produce an *identical*
  Strand+Core contribution at every Stereo Preserve value (differing only by
  the exact, predicted bed contribution), proving the energy-weighted centre
  stays on the geometric centre rather than drifting toward whichever
  strand an asymmetric input happens to favour.
- **LevelMatch** — the 81-point Auto Gain sweep described above, Auto Gain
  off restoring the raw level, the correlation meter against known
  mono/inverted signals, and the RMS meter returning to zero on silence.
  Driven with pink noise rather than white: the Depth low-pass has unity DC
  gain but removes real energy from a broadband signal, and white noise
  exaggerates that far beyond any real programme material. Also: Auto Gain's
  measured deviation across Stereo Preserve values (the bed is deliberately
  uncompensated - see ADR-004), and that the correlation-aware Mix Law
  removes the classic equal-power-law loudness bump at Mix 50% for strongly
  correlated Dry/Wet.
- **BaselineRegression** — schema-1 RMS/peak/checksum fingerprints for three
  fixed signals, plus (following a request to distinguish "numerically
  regression-compatible" from a literal claim of bit-for-bit equality) a
  genuine sample-by-sample comparison against a literal reference buffer for
  a short, fully deterministic scenario.
- **Geometry** — that the helix's stored shape is identical at 0.02 Hz and
  4 Hz (measured difference: 0.0 rad), that `phi == pi` puts the centroid at
  zero for every stored sample (residual 1.7e-15, the floating-point floor),
  that a phase error visibly displaces it, that a long message-thread stall
  resynthesises rather than looping, and that the projection fits inside the
  component at every supported window size and never folds over.
- **CrossoverFilter** — that Low + High reconstructs the input exactly,
  sample for sample, that Low/High are attenuated on the wrong side of the
  crossover, silence-in/silence-out, and finite output across sample rates
  and extreme crossover frequencies.
- **BassAnchor** — that 20Hz (Off) is bit-identical to never having Bass
  Anchor at all, that low-frequency content stays tied to its input channel
  instead of being smeared by orbit panning, that high-frequency content
  still orbits normally, and that Mix 0% still matches Dry exactly.
- **Character** — that Natural (default) is bit-identical to never having
  Character at all, that Vivid/Deep measurably darken the back position
  more than Natural (progressively), finite output across sample rates and
  Twist's maximum stacked with Deep's longer back delay, and that Mix 0%
  still matches Dry exactly at every value.
- **HostPhaseLock** — that Retrigger resets to Start Phase exactly (and
  only) at the instant playback starts, that Host Lock converges to the
  PPQ-derived target angle with no steady-state error and then tracks it,
  that Direction (CCW) reverses which way Host Lock's phase advances, that
  the per-sample correction stays smooth (no sample-to-sample jump beyond
  the existing tolerance) even across a large transport jump, and that
  identical PPQ/parameter sequences produce identical output
  (offline-bounce determinism).
- **SoftBypass** — that off (default) is bit-identical to never having Soft
  Bypass at all, that engaging it converges to exactly Dry within the 30ms
  ramp regardless of Mix/Output/NULL CORE and that disengaging it restores
  the processed signal (not stuck at Dry), that the orbit phase keeps
  advancing while it is engaged, and that the crossfade itself produces no
  audible sample-to-sample jump.
- **MonoPreview** — that off (default) is bit-identical to never having Mono
  Preview at all, that engaging it folds L/R to exactly equal within the
  30ms ramp and that disengaging it restores the stereo image, that it
  applies after Soft Bypass (both engaged together previews the mono-folded
  Dry signal), that at Mix 0% it folds the *Dry* signal to the exact
  expected mono sum (pinning the one deliberate exception to the "Mix 0% ==
  Dry" invariant, so a reordering ahead of the Dry/Wet mix fails here), and
  that the crossfade produces no audible sample-to-sample jump.
- **TailLength** — measures how long the engine keeps producing output above
  -60dBFS after its input goes silent, and asserts `getTailLengthSeconds()`
  covers it, at 44.1/48/96/192kHz. Covers the real worst case — the lowest
  *engaged* Bass Anchor crossover (21Hz; 20Hz takes the bypass branch), which
  rings for up to about 67ms.
- **UndoRedo** — that `apvts` is wired to the processor's own UndoManager,
  that undoing/redoing a single parameter change works, that multiple
  changes grouped into one transaction undo/redo together (the mechanism
  `Presets::apply`'s one-step-per-preset behaviour relies on), and that
  `Presets::apply` opens a transaction named after the preset when given an
  UndoManager.
- **PresetIntensity** — that every factory preset measures a minimum stereo
  width (1 - L/R correlation) on a mono-centred test signal, guarding
  against the presets silently drifting back to the barely-audible values
  ADR-010 replaced after a listening report.

- **EngineQuality** — no notch or bass boost at the default settings, Host
  Lock on the song position at any block size and in both directions, output
  independent of block size, no clicks from Character, Bass Anchor or
  transport jumps, Direction in Free mode, recovery from NaN/Inf/huge samples,
  and the delay interpolator's treble response.
- **ProcessorBehaviour** — host Bypass, Mono Preview offline, 3/4 bars under
  Sync, `reset()`, A/B comparison, presets as one undo step, modification
  detection, legacy projects leaving nothing to undo, the editor's size and
  tab surviving a reload, and every displayed value being accepted as input.

## 10. Where the build output lands

After `cmake --build build --config Release`:

- Standalone: `build/DNAOrbit_artefacts/Release/Standalone/DNA Orbit`
  (`.app` on macOS, `.exe` on Windows)
- VST3: `build/DNAOrbit_artefacts/Release/VST3/DNA Orbit.vst3`
- AU (macOS only): `build/DNAOrbit_artefacts/Release/AU/DNA Orbit.component`

## 11. JUCE version

**8.0.15**, pinned via `GIT_TAG` in `CMakeLists.txt`'s `FetchContent_Declare`.

## 12. Licensing

See `LICENSE_NOTES.md`. JUCE is dual-licensed (AGPLv3/free tiers vs. paid
Indie/Pro tiers); **confirm which tier applies before distributing a built
copy of DNA Orbit**, since obligations (source availability, splash screen,
attribution) differ between tiers. This build deliberately leaves JUCE's
splash-screen requirement at its default (enabled), matching the free
tiers' terms.

## 13. Known limitations

- **Built and tested on Linux in this environment** (VST3 + Standalone
  only — AU is macOS-only and could not be built or verified here). The
  CMake configuration targets macOS as primary and is Windows-buildable,
  but neither macOS nor Windows builds were exercised in this session; use
  the build commands above to verify on those platforms.
- No `pluginval` or DAW was available in this environment, so validation is
  limited to the automated CTest suite plus headless screenshot rendering.
- **This container has no audio device, so the Standalone build's visualiser
  is frozen** — with no audio callback, `processBlock` never runs and the
  orbit phase never advances. That is an environment limitation, not a
  plugin bug. The `RenderShots` tool (below) exists to work around it, and
  is what was used to verify the animated locked/drifting behaviour.
- Presets are applied from the UI menu; they are not exposed as DAW
  program-change slots (`getNumPrograms()` is still 1).
- Japanese text needs a Japanese font installed. macOS (Hiragino) and
  Windows (Yu Gothic UI) have one by default; on Linux install
  `fonts-noto-cjk`, otherwise the labels fall back to a face with no CJK
  coverage.
- Sync Division uses the host's time signature, or 4/4 if it reports none.
- The interface is Japanese only.
- The back-position filter/delay/gain model (section 5) is a set of
  perceptual approximations, not a physically modelled 3D audio engine —
  by design, per the spec (no HRTF, no true binaural front/back cues).
- The 3D view's vertical axis is time, not a third audio dimension. The
  audio itself uses only pan (x) and the front/back cues (z).
- Auto Gain does not compensate NULL CORE, and leaves wide/uncorrelated
  stereo input about 3.6 dB down — both deliberate, see section 4.
- Renderer performance was measured only on this container's software
  rasteriser. On macOS/Windows the same code runs on CoreGraphics/Direct2D
  and should be faster, but that has not been measured on real hardware.

### Developer tool: `RenderShots`

Renders editor screenshots headlessly by driving the processor directly and
pumping the message loop, so the visualiser animates without an audio device:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DDNA_ORBIT_BUILD_TOOLS=ON
cmake --build build --config Release -j --target DNAOrbitRenderShots
./build/DNAOrbitRenderShots <output-directory>
```

It writes fourteen shots at 2x resolution: both tabs, a preset, two drift
shots, counter-clockwise rotation, NULL CORE, bypass, Sync without a host
tempo, Host Lock with a simulated 120 BPM transport, and both tabs at the
minimum (780x540) and maximum (1600x1100) window sizes. The last four exist
because a label that fits at the default size can still be clipped at the
minimum (ADR-014). Off by default (`DNA_ORBIT_BUILD_TOOLS=OFF`).

### Other developer tools

All behind the same `-DDNA_ORBIT_BUILD_TOOLS=ON` flag, none shipped:

- **`DNAOrbitRenderAudioSample`** — renders dry/wet WAV pairs of a
  synthesized pad, a vocal-ish tone, and a strummed guitar chord
  (Karplus-Strong, so the pluck decays like a real string rather than
  sounding like stacked sines), each through the factory preset built for
  that material. Every source starts mono-centred, so all width and
  movement in the wet file is the effect's. Clip lengths come from each
  preset's revolution time — under about two full turns the motion reads as
  a fixed off-centre image rather than as motion. Synthesized proxies, not
  recordings: useful for hearing what the effect does to sustained versus
  decaying material, not evidence about real tracks.
- **`DNAOrbitPresetIntensityAnalysis`** — measures how audible a parameter
  set actually is (stereo width, pan movement, level vs. dry in stereo and
  mono), with per-parameter sweeps. This is what ADR-010's preset re-tuning
  was based on.
- **`DNAOrbitStereoPreserveAnalysis`** — the Stereo Preserve measurements
  cited in ADR-004.
- **`DNAOrbitBenchmarkDSP`** — deterministic throughput benchmark across
  sample rates, block sizes and instance counts. Absolute numbers from a
  shared/virtualised machine are meaningless (see ADR-005); the value is
  before/after comparison in one session on one machine.

## 14. Manual checks to run in a real DAW before shipping

- [ ] Load in at least one DAW as VST3 (and AU, on macOS) and confirm the
      plugin scans, loads, and its editor opens at 940×660, resizable
      between 780×540 and 1600×1100.
- [ ] Confirm all Japanese text renders correctly (no boxes or garbled
      characters) on the target OS, at both small and large window sizes.
- [ ] Switch between the 基本 and 詳細 tabs; confirm the selected tab and the
      window size are restored after closing and reopening the editor.
- [ ] Try each preset from the プリセット menu and confirm it sounds sensible
      on the source it is named for.
- [ ] Watch CPU while the editor is open vs closed, and with several
      instances open at once — the visualiser stops its timer when hidden,
      so confirm that actually happens in your host.
- [ ] Automate Rate, Radius, Depth, Symmetry, Twist, Core, Mix, Output from
      the DAW and confirm no clicks/zippering.
- [ ] Toggle Null Core repeatedly while playing audio; confirm the
      crossfade is click-free and the warning text appears/disappears.
- [ ] Set 対称性 to 100% and watch the centre line: it should be dead
      straight, sitting exactly on the reference axis, with 中心軸 固定
      and a readout of A +x / B −x / 中心 0.000. Lower it and confirm the
      line visibly waves, turns orange, and the status becomes 中心軸 ゆらぎ.
      Return it to 100% and confirm it re-locks smoothly within ~0.2 s
      rather than snapping.
- [ ] Toggle 音量補正 while playing and sweep 効果量 0→100%; with it on
      the perceived level should stay put, with it off it should drop.
- [ ] Sum a HELIX-mode mix to mono and confirm the signal does **not**
      disappear. Sum a NULL CORE mix to mono and confirm the Wet portion
      **does** collapse toward silence while Dry (if Mix < 100%) remains.
- [ ] Enable Sync, change host tempo and Sync Division, confirm the orbit
      rate follows tempo; disable/break tempo reporting (e.g. a plain audio
      track host) and confirm it falls back to the free Rate value instead
      of glitching.
- [ ] Save a project, close and reopen it (or bounce state through your
      DAW's own load/save), confirm every knob, toggle, and the Division
      choice come back exactly as left.
- [ ] Feed mono and stereo tracks into the plugin (mono track routed to a
      stereo bus) and confirm both input configurations sound sensible and
      produce no channel-count errors.
- [ ] Listen on headphones and on speakers; confirm the "orbit" character
      doesn't degenerate into a flat left/right tremolo, especially with
      Depth raised above ~50%.
- [ ] Check CPU load with several instances running simultaneously.
