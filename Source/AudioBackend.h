// AudioBackend.h - the audio-producing half of the plugin. The instrument build wraps SimpleSynth +
// ShimmerDelay; the MIDI-effect build (FRACTAL_MIDI_FX=1) gets an empty stub with the same API,
// so PluginProcessor.cpp is shared and contains no audio DSP for the MIDI build.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#ifndef FRACTAL_MIDI_FX
#define FRACTAL_MIDI_FX 0
#endif

#if FRACTAL_MIDI_FX

namespace fractal {
constexpr bool kHasAudio = false;
struct AudioBackend {
    void prepare(double, int) noexcept {}
    void setTempo(double) noexcept {}
    void setShimmer(bool) noexcept {}
    void noteOn(int, float) noexcept {}
    void noteOff(int) noexcept {}
    void allNotesOff() noexcept {}
    void renderRange(juce::AudioBuffer<float>&, int, int) noexcept {}
    void finish(juce::AudioBuffer<float>&) noexcept {}
};
}  // namespace fractal

#else

#include "SimpleSynth.h"

namespace fractal {
constexpr bool kHasAudio = true;
class AudioBackend {
public:
    void prepare(double sr, int block) { synth_.prepare(sr); delay_.prepare(sr, block); }
    void setTempo(double bpm) noexcept { delay_.setTempo(bpm); }
    void setShimmer(bool on) noexcept { delay_.setShimmer(on); }
    void noteOn(int n, float v) noexcept { synth_.noteOn(n, v); }
    void noteOff(int n) noexcept { synth_.noteOff(n); }
    void allNotesOff() noexcept { synth_.allNotesOff(); }
    void renderRange(juce::AudioBuffer<float>& b, int start, int n) noexcept {
        synth_.render(b.getWritePointer(0) + start, b.getWritePointer(1) + start, n);
    }
    void finish(juce::AudioBuffer<float>& b) noexcept {
        const int n = b.getNumSamples();
        float* l = b.getWritePointer(0);
        float* r = b.getWritePointer(1);
        delay_.process(l, r, n);
        for (int i = 0; i < n; ++i) { l[i] = softClip(l[i]); r[i] = softClip(r[i]); }
    }
private:
    SimpleSynth synth_;
    ShimmerDelay delay_;
};
}  // namespace fractal

#endif
