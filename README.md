# Fractal Arp

![Fractal Arp demo](docs/demo.gif)

A fractal arpeggiator. Each bar is four quarter-note slots, and every slot can randomly split in half, again and
again, down to 1/64 notes. The notes you hold on a MIDI keyboard are played across that rhythm.

Two plugins, built from the same code:

- **Fractal Arp**: an instrument with a small built-in synth. It also sends the notes out as MIDI.
- **Fractal Arp MIDI**: a MIDI note effect. MIDI in, arpeggio out, no audio.

Both are dry: no sidechain, no delay, no reverb.

## Controls

- **Held MIDI notes** are the only chord source. Nothing plays until you hold a key. Let go of some keys and the arp
  shrinks to the rest. Let go of all of them and the last chord stays latched.
- **Play / Stop** (or Space): starts and stops the sequence when it isn't following a host.
- **Reroll**: new random rhythm. **Auto-Reroll**: new rhythm every bar.
- **Host Sync**: follow the host's tempo and position. Off, or with no host (Standalone), it uses **BPM** and Play/Stop.
- **Split**: chance that a slot splits in two (0 to 100 %).
- **Decay**: how much less likely deeper splits are. Lower values keep the rhythm calmer.
- **Direction**: Up, Down, Up-Down or Random order through the held notes.
- **Note Mode**:
  - *Standard*: one running cursor through the notes.
  - *Restart*: every split starts the notes again from the first.
  - *Resume*: a split plays its burst, then the melody carries on where it left off.
- **Octave+**: faster notes jump up an octave (up to two).
- **MIDI Out**: send MIDI. **Synth** (instrument only): turn the built-in sound on or off.
- **Click a block** in the timeline to split it. **Right-click or Shift-click** to collapse it. Edited blocks stay as
  you set them when you reroll.

## Install

Download the zip for your system from the latest release (or a build's artifacts), unzip, and copy the plugin to:

- Windows VST3: `C:\Program Files\Common Files\VST3\`
- macOS VST3: `~/Library/Audio/Plug-Ins/VST3/`, AU: `~/Library/Audio/Plug-Ins/Components/`

Builds are unsigned (macOS: ad-hoc signed only). On macOS, clear the download quarantine, e.g.
`xattr -cr ~/Library/Audio/Plug-Ins/VST3/"Fractal Arp.vst3"`, and do the same for the other three bundles.

## Build

Needs CMake 3.22+ and Visual Studio 2022 (Windows) or Xcode (macOS). JUCE is downloaded automatically.

```
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Plugins end up in `build/FractalArp_artefacts/` and `build/FractalArpMidi_artefacts/`. GitHub Actions builds both
plugins for Windows and macOS on every push to `main` and on pull requests, and attaches the zips to a release when
a `v*` tag is pushed.

## Versions

Releases use CalVer. A tag is `vYYYY.M.D` (no leading zeros), plus `.N` for another release on the same day:
`v2026.12.28`, then `v2026.12.28.1`, up to `.7`. CI stamps the tag's version on every plugin and format, and a
malformed tag fails the build. All other builds report `0.1.0`; to stamp a version yourself, configure with
`-DFRACTAL_RELEASE_TAG=v2026.12.28`.

AU hosts compare a single integer with only three parts, so the AU version packs the revision into the last one as
`day * 8 + N`: `2026.12.28.1` shows as `2026.12.225` in Logic and `auval`. VST3, Standalone and file properties
show `2026.12.28.1`.
