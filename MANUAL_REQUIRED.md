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
  its own constant instead, `dna::pi`) was made specifically to reduce risk on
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

One offline-bounce case is worth checking: with 鎖での残り at 6 the reported
tail is about 0.7 s and changes with the shape. Confirm the host does not cut
the end of a bounce.

## Manual listening

No one who worked on the code could listen to it; everything about the sound is
measured, not heard. The user approved the direction from prototype samples
(ADR-021). Still to be judged by ear, on headphones and with real recordings:

- Whether the plugin matches the approved samples. It is their mirror image:
  they were left-handed by mistake, and left and right are now swapped.
- Whether the peaks and dips in the tone (about 5 dB) ever sound metallic, and
  whether the lift of about 5 dB below 80 Hz suits bass-heavy material.
- Every preset and every control in the foldout, none of which was heard.
- 頭の影響 and 頭の大きさ: the measured head is a dummy, not the listener's.
- Speakers, and the mono fold-down.
- Changing the shape while playing: 40 ms crossfades are free of clicks and
  pitch sweeps by measurement.

- **CPU on real hardware, with several instances.** `DNAOrbitBenchmarkDSP` on
  this shared container only allows comparisons. Cost grows with 鎖での残り.

- **Host Phase Lock behaviour in a real DAW** (see
  `docs/commercial-upgrade/decisions/ADR-007-host-phase-lock.md`): the PPQ
  math, the 30ms error decay, accuracy at any block size, the crossfade across
  jumps, and offline-bounce determinism are all verified numerically in
  `Tests/EngineTests.cpp` against a synthetic playhead, but none of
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
  3. **Offline bounce reproducibility end-to-end.** `Tests/EngineTests.cpp`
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

- **The "what is driving the movement" status line, with a real host tempo**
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

- **Undo/Redo end-to-end in a real host** (see
  `docs/commercial-upgrade/decisions/ADR-020-edit-history-and-review.md` and
  `ADR-012-editor-keyboard-focus.md`): recording, merging and the separation
  from automation are unit-tested, and dragging knobs and the 3D view followed
  by Ctrl+Z / Ctrl+Shift+Z was exercised with a simulated mouse on the built
  VST3 in a minimal JUCE-based host under Xvfb. No DAW was involved. Also check
  that picking a preset is recorded in touch/latch automation mode.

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

- **The editor** (ADR-019, ADR-022): checked by screenshot and with a simulated
  mouse on Linux only. Still to check:
  1. macOS and Windows: fonts (Hiragino W3/W6, Yu Gothic UI), HiDPI scaling,
     smoothness of the 3D view, and that nothing is clipped.
  2. **くわしく調整 resizes the plugin window.** Hosts differ in how they honour
     that; check that the window grows, shrinks, and never cuts off controls.
  3. The right-click menu shows the host's own entries in hosts that offer them.
  4. After clicking a control, the host's space bar still starts playback.
  5. VoiceOver / Narrator read the controls sensibly.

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
    Source/dsp/HelixEngine.cpp Source/dsp/HelixPropagation.cpp Source/dsp/HeadModel.cpp \
    Source/ui/HelixView3D.cpp Source/ui/DnaLookAndFeel.cpp Source/ui/ReadoutPanel.cpp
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
so there is no automated pixel-diff regression gate. For the sound, the tests
compare the output with the theory directly instead of with stored fingerprints.
