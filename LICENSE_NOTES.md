# Licensing Notes

DNA Orbit is built on top of the JUCE framework (https://juce.com), pinned to
tag `8.0.15` and fetched via CMake `FetchContent` (see `CMakeLists.txt`).

JUCE is dual-licensed:

- **JUCE AGPLv3 / Personal / Educational** tiers: free to use, but distributing
  a built plugin under these tiers carries specific obligations (e.g. AGPLv3
  requires releasing full corresponding source, including this project, under
  a compatible license).
- **JUCE Indie / Pro** commercial tiers: paid, remove the AGPLv3 / attribution
  obligations and the JUCE splash screen requirement, and are required once
  revenue/funding thresholds set by JUCE are exceeded.

**Before distributing a built copy of DNA Orbit (VST3/AU/Standalone) outside
of personal/internal testing, confirm which JUCE license tier applies to your
situation** at https://juce.com/get-juce and ensure the corresponding
obligations are met (attribution, splash screen, source availability, or a
paid license, as applicable). This project does not include a JUCE
commercial license and leaves JUCE's splash-screen requirement at its
default (enabled) so it stays compliant with the free tiers; only disable it
if you hold a paid JUCE license that permits doing so.

## Head measurements (KEMAR)

`Resources/kemar.bin` is derived from B. Gardner and K. Martin, "HRTF
Measurements of a KEMAR Dummy-Head Microphone", MIT Media Lab Perceptual
Computing Technical Report #280, 1994. Its terms: "This data is Copyright 1994
by the MIT Media Laboratory. It is provided free with no restrictions on use,
provided the authors are cited when the data is used in any research or
commercial application." The citation is shown in the plugin (tooltip of the
title); keep it there, and in the documentation of anything you distribute.

## DNA Orbit itself

DNA Orbit's own source code (everything under `Source/` and `Tests/`) is
provided as-is; add your preferred license text for that code separately
before distributing.
