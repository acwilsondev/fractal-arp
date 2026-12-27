# Fractal Arp

A probabilistic, fractal arpeggio sequencer plugin (JUCE 8, C++20). Each bar is four quarter-note slots that
recursively split in half by chance, down to 1/64 notes (depth 4). The notes you **hold on your MIDI keyboard are the
only chord source**: the arp plays them (Up / Down / Up-Down / Random) across the fractal rhythm.

- Nothing is played until you hold a key. Release some keys and the pool shrinks; release all and the last chord stays latched.
- Changes to the held keys apply live, at the exact sample, without re-rolling the rhythm.
- Note modes: Standard (one global cursor), Restart (arp restarts at every split), Resume (nested bursts return to the main melody).
- Click a block to split it, right-click or Shift-click to collapse it. Reroll / Auto-Reroll generate a new rhythm.
- **No sidechain** ducking and **no delay or reverb** of any kind: both plugins are dry.

## Plugins

| Target | What it is | Formats |
| --- | --- | --- |
| **Fractal Arp** | Instrument with a built-in 8-voice synth (dry, short envelopes, soft clipper) that also emits MIDI out | VST3, Standalone; AU on macOS |
| **Fractal Arp MIDI** | MIDI note effect: MIDI in, arpeggiated MIDI out, no audio buses, no synth | VST3; AU MIDI effect (`aumi`) on macOS |

## Build

Requirements: CMake 3.22+, a C++20 compiler (Visual Studio 2022 on Windows, Xcode on macOS). JUCE 8.0.8 is fetched
automatically with CMake `FetchContent` (needs network on the first configure).

```
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Artefacts land in `build/FractalArp_artefacts/Release/` and `build/FractalArpMidi_artefacts/Release/`.
macOS universal binary: add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`. Engine-only tests (no JUCE download):
`cmake -S . -B build -DFRACTAL_BUILD_PLUGIN=OFF`. On Windows the plugin targets build with `/W4 /WX`.

## Continuous integration

`.github/workflows/build.yml` builds both plugins on every push to `main`, on pull requests, and on manual dispatch
(Windows: VST3; macOS: VST3 + AU, universal arm64 + x86_64), runs `ctest` on both, and uploads zipped bundles as workflow
artifacts. Pushing a tag matching `v*` also creates a GitHub Release with those zips attached.

### Unsigned builds

CI uses **no signing or notarization secrets**. Windows binaries are unsigned (SmartScreen may warn). macOS bundles are
only **ad-hoc signed** (`codesign -s -`), not Developer-ID signed or notarized, so Gatekeeper will quarantine downloads.

## Install

1. Unzip the download.
2. Copy the bundle to a plugin folder:
   - Windows VST3: `C:\Program Files\Common Files\VST3\`
   - macOS VST3: `/Library/Audio/Plug-Ins/VST3/` (or `~/Library/Audio/Plug-Ins/VST3/`)
   - macOS AU: `/Library/Audio/Plug-Ins/Components/` (or `~/Library/Audio/Plug-Ins/Components/`)
3. **macOS only:** remove the quarantine flag the browser added, otherwise the host may refuse to load it:
   ```
   xattr -cr "/Library/Audio/Plug-Ins/VST3/Fractal Arp.vst3"
   xattr -cr "/Library/Audio/Plug-Ins/VST3/Fractal Arp MIDI.vst3"
   xattr -cr "/Library/Audio/Plug-Ins/Components/Fractal Arp.component"
   xattr -cr "/Library/Audio/Plug-Ins/Components/Fractal Arp MIDI.component"
   ```
4. Rescan plugins in your host. (For AU, a host restart or `killall -9 AudioComponentRegistrar` may be needed.)
