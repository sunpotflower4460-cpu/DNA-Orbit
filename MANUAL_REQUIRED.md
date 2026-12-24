# Manual verification required

This file lists everything the commercial-upgrade package
(`docs/commercial-upgrade/`) asks for that **cannot be executed or verified
automatically in this development environment** (a Linux container with no
audio device, no macOS/Windows, no real DAW, no Apple developer certificate,
and no installed `pluginval`/VST3 Validator/`auval`). Nothing in this file
has been run. Where a section below is not listed, it means the corresponding
package requirement either doesn't apply or has been automated already (see
`docs/commercial-upgrade/00_README_使い方.md` for the source spec and the git
log for what has actually been done).

Per the package's own rule ("実行していないビルド・試聴・DAW確認を確認済みと
書かない" — never mark unexecuted verification as done), everything here is
listed as **not done**, with the exact command or setup needed to do it.

## Other platforms

- **macOS build** (Standalone/VST3/AU, Apple Silicon + Intel/Universal):
  ```sh
  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
  cmake --build build --config Release -j
  ctest --test-dir build --output-on-failure
  ```
  Not run here — this environment has no macOS. AU format specifically only
  builds on macOS at all (`FORMATS Standalone VST3 AU` in `CMakeLists.txt`
  only produces AU there).

- **Windows build** (Standalone/VST3, MSVC):
  ```powershell
  cmake -S . -B build -G "Visual Studio 17 2022" -A x64
  cmake --build build --config Release
  ctest --test-dir build -C Release --output-on-failure
  ```
  Not run here. The `M_PI` portability fix (this repo now uses
  `orbitmath::pi` everywhere instead) was made specifically to reduce risk on
  this platform, but the actual MSVC compile has not been attempted.

## Validators

- **pluginval** (strictness 10): not installed here; would need to be built
  or downloaded on a machine with an internet connection and then run against
  the built VST3/AU/Standalone artifacts, e.g.
  `pluginval --strictness-level 10 --validate "build/DNAOrbit_artefacts/Release/VST3/DNA Orbit.vst3"`.
- **Steinberg VST3 Validator**: not installed; run against the built `.vst3`
  bundle on macOS/Windows.
- **`auval`**: macOS-only tool; not available here. Once an AU build exists
  on macOS: `auval -v aufx DnaO FpSt`.

## Real DAW verification

None of Logic Pro, Ableton Live, Cubase, Studio One, REAPER, or FL Studio are
installed here. The full per-DAW checklist in
`docs/commercial-upgrade/04_QA_商用リリース仕様書.md` §6 and
`docs/commercial-upgrade/08_手動試聴_DAW検証仕様書.md` needs a human with
those DAWs installed. This includes: scan, load, editor resize, presets,
save/reopen project, automation, tempo change, loop, bypass, offline bounce,
freeze, mono/stereo track routing, multiple instances, remove/reinsert.

One offline-bounce case is worth checking specifically (see
`docs/commercial-upgrade/decisions/ADR-013-tail-length.md`): bounce a clip
with **Bass Anchor set near its 20Hz minimum** and confirm the tail is not
truncated. That setting engages the lowest crossover, whose ringing
measures about 67ms — longer than the 50ms the plugin used to report to hosts. `getTailLengthSeconds()` is now 0.1 and
`Tests/TailLengthTests.cpp` pins the measurement, but only a real host can
confirm the host actually honours the declared tail.

## Manual listening

`docs/commercial-upgrade/08_手動試聴_DAW検証仕様書.md` requires actual
listening (headphones, stereo speakers, mono fold-down, various source
material) to judge musical/perceptual quality — comb-filtering character,
whether fast Motion is nauseating, whether Bass Anchor's crossover sounds
seamless, whether Character presets feel distinct, whether Stereo Preserve's
default (70%, see the Phase 2 commit for the reasoning) sounds right across
real vocal/pad/guitar material. Nothing here substitutes automated DSP tests
(which do run, and do check the numeric claims — e.g. anti-phase no longer
silencing Wet, Mix-sweep RMS deviation bounds) for actually listening.

- **Factory preset intensity, re-tuned from a user listening report** (see
  `docs/commercial-upgrade/decisions/ADR-010-preset-intensity.md`): the
  original shipped presets measured as very nearly mono (width, i.e.
  1 - L/R correlation, as low as 0.045 for "ボーカルを広げる") on a
  synthesized pad, and a real listener confirmed this by ear before any
  measurement was taken. All 5 presets were re-tuned (mostly via Mix, with
  smaller Radius/Depth/Twist/Core moves) and now measure 0.234-0.648 on the
  same synthesized source - `Tests/PresetIntensityTests.cpp` pins a
  minimum-width floor so this can't silently regress. What is NOT yet
  confirmed by ear:
  1. Whether the new values are now *too* strong, or still not enough, on
     real vocal/pad/guitar/drum material rather than a synthesized pad -
     the width metric is a reasonable proxy but not a substitute for
     listening across real source material types (see
     `08_手動試聴_DAW検証仕様書.md`'s input list).
  2. Whether the ~0.7-0.8dB level dip most presets now show relative to Dry
     (from the higher Mix, only partly offset by Auto Gain) is audible as
     a loudness drop when switching a preset on/off, versus masked by Auto
     Gain as intended.
  3. "実験:中心を消す" (NULL CORE) specifically dips ~2.9dB in stereo at
     its new Mix - deliberately left uncompensated (see the ADR for why a
     flat output trim was tried and rejected: it would also undo the
     mono-cancellation this preset exists to demonstrate). Whether that
     stereo dip reads as "the experimental mode has a real cost" (intended)
     or "sounds broken" (not intended) needs a real ear.
  `Tools/PresetIntensityAnalysis.cpp` (build with `-DDNA_ORBIT_BUILD_TOOLS=ON`)
  reproduces the measurements cited in ADR-010 on demand, including sweeps
  of each parameter individually for further tuning.

- **Stereo Preserve default (70%) and high-value character** (see
  `docs/commercial-upgrade/decisions/ADR-004-stereo-preserve-bed.md`, which
  supersedes ADR-003's now-abandoned design): Phase 2.5 re-verified Stereo
  Preserve's physics and found the original `sourceA = M+p*S`/`sourceB = M-p*S`
  design could bias the *energy-weighted* centre toward one strand for
  asymmetric input (e.g. L-only) even though the two strands stayed exactly
  antipodal in *position* — up to 94% of the geometric radius at the shipped
  70% default for hard-panned material. The current design (both strands
  always Mid-fed, Side content added as a separate non-orbiting "bed")
  eliminates that by construction, verified in
  `Tests/StereoPreserveTests.cpp`. Two things still need real ears rather
  than automated tests:
  1. **70% is a candidate, not a confirmed final default.** Pick the value
     via `08_手動試聴_DAW検証仕様書.md` across real vocal/pad/guitar
     material, then update `Parameters.h`'s `stereoPreserveDefaultPercent`
     deliberately (with a commit explaining the listening result), not by
     guessing further.
  2. **High Stereo Preserve values (especially with hard-panned or very
     wide/uncorrelated source material) measurably push the output
     correlation strongly negative** (see ADR-004's measurement table -
     down to roughly -0.7 to -0.9 for L-only material at 70-100%). This is
     the input's own Side content being passed through, not synthesized
     decorrelation, and the mono-summed level stays essentially unaffected
     (also measured), but whether it *sounds* natural/wide versus
     unnaturally phasey at high settings needs a listening judgement this
     environment cannot make.
  3. The spec's proposed extra loudness-matching normalizer for this knob
     (independent of the above) was deliberately NOT implemented, for the
     reasons in ADR-003/ADR-004 (conflict with schema-1 numerical-regression
     compatibility at the spec's literal values). If real listening finds
     moving Stereo Preserve noticeably changes perceived Wet loudness,
     ADR-003 already has a concrete fallback design (a relative normalizer
     anchored to 0 dB at 0%) ready to implement as a future ADR.
  `Tools/StereoPreserveAnalysis.cpp` (build with `-DDNA_ORBIT_BUILD_TOOLS=ON`)
  reproduces the numeric measurements cited in ADR-004 on demand.

- **Bass Anchor crossover character and default (120Hz)** (see
  `docs/commercial-upgrade/decisions/ADR-016-phase-exact-bass-anchor.md`):
  exact reconstruction and the absence of a notch at the default settings are
  verified numerically, but whether the transition *sounds* seamless on real
  kick/bass material needs real ears, and 120Hz has not been tuned by
  listening. **Existing projects that use Bass Anchor will sound different**
  (the notch around the crossover is gone); check a few.
- **CPU cost of Bass Anchor + everything else, on real hardware/DAWs, with
  multiple instances**: ADR-017 moved everything expensive to a 16-sample
  control rate, which took the benchmark from roughly 234-376 to roughly 85
  ns/sample in this container. Only the ratio means anything; how many
  instances a real session can carry has to be measured in one.

  **Spec §11.3's numeric targets cannot be evaluated here, in either
  direction.** They are: under 0.5% realtime at 48kHz/64 samples with one
  instance and the editor closed, under a 1% delta with the editor open,
  stable at 10 instances, no dropouts at 192kHz. `Tools/BenchmarkDSP.cpp`
  now exists and covers those configurations, but this container is shared
  and virtualised with no fixed clock — the same build measured 260 and 448
  ns/sample/instance in one session depending only on what else was
  compiling at the time. So the figures it prints here neither demonstrate
  the target is met nor that it is missed; they are not evidence either way.
  What the tool does give is the thing §11.3 actually asks for
  ("絶対数値は実機依存のため…前版比の回帰検出を重視する"): run it before and
  after a change on one machine in one sitting, and the ratio is meaningful.
  The absolute targets need a quiet, real machine, with the editor-open
  delta measured in an actual host.

- **Character (Natural/Vivid/Deep) intensity and quality** (see
  `docs/commercial-upgrade/decisions/ADR-006-character.md`): Vivid/Deep's
  attenuation/cutoff/delay numbers are new values chosen to progress
  sensibly from Natural (which is deliberately this plugin's original fixed
  sound, unchanged), not values verified by listening. Whether Vivid feels
  meaningfully different from Deep, whether either sounds musically useful
  rather than just "more filtered," and whether the single-pole cutoff
  shift is a strong enough spectral cue (the spec's §6.2 high-shelf/
  presence EQ was deliberately not implemented - see the ADR) all need real
  ears on real source material.

- **Host Phase Lock behaviour in a real DAW** (see
  `docs/commercial-upgrade/decisions/ADR-007-host-phase-lock.md`): the PPQ
  math, the 30ms error decay, accuracy at any block size, the crossfade across
  jumps, and offline-bounce determinism are all verified numerically in
  `Tests/HostPhaseLockTests.cpp` against a synthetic playhead, but none of
  the following have been checked against a real host transport:
  1. **Loop points.** Whether Host Lock's re-target-every-block design
     actually feels seamless (no audible click/glide) at the exact instant
     a DAW's loop wraps back to the loop start, across a few different
     DAWs' loop implementations (some report PPQ discontinuously at the
     wrap, some interpolate).
  2. **Tempo changes and scrubbing.** Whether the 30ms time constant feels
     right (not too sluggish, not clicky) when a host's tempo changes
     mid-playback or the user scrubs the timeline, since this container has
     no way to drive a real, human-operated transport.
  3. **Offline bounce reproducibility end-to-end.** `Tests/HostPhaseLockTests.cpp`
     proves determinism for a synthetic identical PPQ sequence fed twice to
     a fresh engine; it does not prove that a real DAW's offline-bounce
     engine actually feeds PPQ deterministically block-to-block (this is a
     property of the host, not of this plugin, but the end-to-end result
     still needs a real bounce-and-compare check).
  4. **Retrigger vs. Host Lock, chosen musically.** Whether Retrigger's
     simpler "snap once on play" is what most users actually want by
     default versus Host Lock's continuous tracking is a UX judgement call,
     not something the numeric tests can answer.

- **Bypass in a real host** (see
  `docs/commercial-upgrade/decisions/ADR-018-unified-bypass.md`): the host's
  Bypass and the plugin's バイパス are now one parameter with a 30ms crossfade.
  Checked with a minimal JUCE-based VST3 host, not with any DAW. Confirm per
  DAW that the two buttons follow each other, that no click is audible, and
  that 30ms feels immediate. Also confirm that a bounce with モノ確認 left on
  comes out in stereo (it relies on the host announcing offline rendering).

- **The "what is driving the orbit" status line, with a real host tempo**
  (see `docs/commercial-upgrade/decisions/ADR-014-inert-control-visibility.md`):
  the Rate knob is ignored entirely when Sync is on and the host supplies a
  tempo or Host Lock is following the song, and the editor says so (the line at
  the control panel's top right, the 1周 read-out, and the dimmed knob). All of
  these states were checked visually with a simulated transport
  (`Tools/RenderShots.cpp`), but not with a real host. Check in a DAW that:
  1. With Sync on and a known tempo, 1周 shows the right duration.
  2. The wording is actually clear to a user rather than merely accurate.
  3. 「曲の位置に追従中」 appears only while the transport is rolling, and
     「再生待ち」 when stopped.

- **Mono Preview real-ear check** (see
  `docs/commercial-upgrade/decisions/ADR-009-ui-ux-batch.md`): the mono
  fold-down math and its 30ms ramp are verified numerically in
  `Tests/MonoPreviewTests.cpp`, but whether it is actually useful as a
  mono-compatibility check on real, wide-stereo/Stereo-Preserve-heavy
  material (does it clearly reveal cancellation the way engineers expect
  from this kind of utility) needs a real listening session.

- **Undo/Redo end-to-end in a real host** (see
  `docs/commercial-upgrade/decisions/ADR-009-ui-ux-batch.md` and
  `ADR-012-editor-keyboard-focus.md`): the Undo/Redo mechanism itself (a
  single parameter change, a multi-parameter transaction, `Presets::apply`'s
  one-transaction-per-preset behaviour) is verified in
  `Tests/UndoRedoTests.cpp` by driving APVTS's ValueTree directly, because
  this headless container's test runner has no message loop to pump
  (`JUCE_MODAL_LOOPS_PERMITTED` is off for plugin targets, so
  `MessageManager::runDispatchLoopUntil()` isn't available) and
  AudioProcessorValueTreeState only mirrors parameter changes into that
  ValueTree - the thing Undo/Redo actually records - via its own internal
  ~10Hz timer. The full path (dragging knobs and the 3D view with a mouse,
  then Ctrl+Z / Ctrl+Shift+Z) was since exercised once by hand on the built
  VST3 in a minimal JUCE-based host under Xvfb, and worked; that is not a DAW.

  ADR-012 fixed a real bug found by comparing this branch's
  `CMakeLists.txt` against a parallel one: `EDITOR_WANTS_KEYBOARD_FOCUS`
  was `FALSE`, which (per JUCE's `detail/juce_VSTWindowUtilities.h`) adds
  the editor to the desktop with `ComponentPeer::windowIgnoresKeyPresses`
  in VST3/AU - the window then never receives a key event at all, so
  `keyPressed()` was silently dead in every plugin format and Ctrl+Z only
  ever worked in the Standalone build. That is now `TRUE`, confirmed via
  `compile_commands.json` to actually flip
  `JucePlugin_EditorRequiresKeyboardFocus` to 1, and both `DNAOrbit_VST3`
  and `DNAOrbit_Standalone` still build clean. What still needs a real
  host:
  1. That Ctrl+Z/Ctrl+Shift+Z now actually fire inside a real VST3/AU host,
     not just in Standalone.
  2. Whether `EDITOR_WANTS_KEYBOARD_FOCUS TRUE` costs anything - i.e.
     whether a host's own shortcuts (spacebar transport is the classic
     casualty) stop reaching the host while the plugin editor has focus.
     `keyPressed()` returns `false` for every key except the two Undo/Redo
     chords specifically so unhandled keys can be forwarded, but whether a
     given host's JUCE wrapper interaction actually does that forwarding
     needs checking per DAW.

- **The redesigned editor** (see
  `docs/commercial-upgrade/decisions/ADR-019-editor-redesign.md`): checked by
  screenshot and with a simulated mouse on Linux only. Still to check:
  1. macOS and Windows: fonts (Hiragino W3/W6, Yu Gothic UI), HiDPI scaling,
     smoothness of the 3D view, and that nothing is clipped.
  2. The right-click menu shows the host's own entries in hosts that offer
     them.
  3. After clicking a control, the host's space bar still starts and stops
     playback.
  4. VoiceOver / Narrator read the controls sensibly.
- **The six new presets** (ピアノに空気感, ドラムに空間を足す, 背後へ深く沈む,
  1小節で1周, 拍で刻む, 実験:漂う中心): measured, never listened to.

## Signing, notarization, installers

- macOS: Developer ID Application signing, Hardened Runtime, notarization
  (`notarytool`), stapling, `codesign --verify --deep --strict`,
  `spctl --assess`. Requires an active Apple Developer Program membership and
  a macOS machine.
- Windows: code-signing certificate, `signtool`, installer signing,
  SmartScreen reputation (builds over time from real-world downloads).
- Installers: DMG/PKG for macOS, Inno Setup/WiX for Windows — not created.

## CI

Per explicit user decision (this session), **no GitHub Actions workflow has
been added**, despite the package requesting a Linux/macOS/Windows CI
matrix. What *has* been added locally, and does run in this environment, is
a local equivalent of the CI matrix's Linux lane:

```sh
./Tools/local_validate.sh
```

This runs, in order (see the script for details, and MANUAL_REQUIRED.md's
"clang-tidy / warnings-as-errors" section above for what it checks):
1. Static real-time-safety audit (`scripts/static-realtime-audit.sh`)
2. Release build + full CTest suite
3. ASan+UBSan Debug build + full CTest suite (GCC/Clang only)
4. This project's own sources rebuilt with `-Werror`
5. `clang-tidy` against this project's own `.cpp` files

Note on step 1 (see `docs/commercial-upgrade/decisions/ADR-011-parallel-branch-triage.md`):
the real-time audit is a **static token scan**, not proof of real-time
safety. It does not follow the call graph, so it cannot tell whether a
flagged construct is reachable from a callback, nor see a hazard behind a
function it does not scan. It was verified to catch deliberately-injected
allocation/locking/logging hazards (and then reverted), so it is known to
work rather than merely known to be quiet — but the actual guarantees still
come from design discipline, the sanitizer runs, and the tests.

Every build directory it creates (`build-validate-*`) is removed afterward
regardless of outcome, matching the existing throwaway-ASan-build
convention already used throughout this project's history. Each individual
step can also be run by hand - see the script's own commands, or the
equivalent commands used elsewhere in this file (e.g. the ASan/UBSan
commands under "Other platforms" above).

If GitHub Actions (or another CI provider) is wanted later, the sanitizer
option (`DNA_ORBIT_SANITIZERS`) and the warnings-as-errors option
(`DNA_ORBIT_WARNINGS_AS_ERRORS`) are already structured to drop straight
into a workflow matrix step without further CMake changes - `Tools/
local_validate.sh`'s four steps map directly onto four matrix jobs. The
macOS/Windows lanes (pluginval, `auval`, VST3 Validator, installer smoke
test) still need real machines with those toolchains - see "Other
platforms" and "Validators" above.

## clang-tidy / warnings-as-errors

Now run locally, on this project's own sources only (never JUCE's, which
this project does not control):

```sh
# -Werror, applied per-source-file to only Source/*.cpp and Tests/*.cpp:
cmake -S . -B build-werror -DCMAKE_BUILD_TYPE=Release -DDNA_ORBIT_WARNINGS_AS_ERRORS=ON
cmake --build build-werror --target DNAOrbit DNAOrbitTests -j

# clang-tidy (see .clang-tidy for the check list and HeaderFilterRegex):
clang-tidy -p build Source/PluginProcessor.cpp Source/PluginEditor.cpp \
    Source/dsp/HelixEngine.cpp Source/ui/HelixView3D.cpp Source/ui/DnaLookAndFeel.cpp Source/ui/ReadoutPanel.cpp
```

Both are clean as of this writing (0 warnings). `Tools/local_validate.sh`
runs both automatically as part of its local-CI-equivalent pass (see
below). Not covered: MSVC `/W4`/`/WX` (this container has no Windows
toolchain - see "Other platforms" above) and clang-tidy's `bugprone-`/
`performance-` families are enabled but not the more opinionated
`cppcoreguidelines-`/`llvm-`/`google-` families, which were judged too
style-prescriptive to be worth the noise for this project.

## Screenshot / audio regression artifacts

`Tools/RenderShots.cpp` (build with `-DDNA_ORBIT_BUILD_TOOLS=ON`) can
regenerate current-state screenshots on demand for manual before/after
comparison; PNGs are not committed to the repository to avoid binary bloat,
so there is no automated pixel-diff regression gate — only the numeric
`Tests/BaselineRegressionTests.cpp` fingerprints (RMS/peak/checksum of fixed
signals) serve as the audio regression baseline described in the QA spec §8.
