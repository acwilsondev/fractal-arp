#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "TimelineComponent.h"

const juce::StringArray& fractalChordNames();
const juce::StringArray& fractalDirNames();
const juce::StringArray& fractalModeNames();

class FractalArpEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit FractalArpEditor(FractalArpProcessor&);
    ~FractalArpEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void addLabelled(juce::Component& c, juce::Label& l, const juce::String& text);

    FractalArpProcessor& proc_;
    juce::LookAndFeel_V4 laf_;

    juce::TextButton play_{"Play"}, reroll_{"Reroll"};
    juce::ToggleButton autoReroll_{"Auto-Reroll"}, hostSync_{"Host Sync"}, octave_{"Octave+"}, midiOut_{"MIDI Out"},
        synth_{"Synth"}, shimmer_{"Shimmer"};
    juce::Slider bpm_, split_, decay_;
    juce::ComboBox chord_, dir_, mode_;
    juce::Label bpmL_, splitL_, decayL_, chordL_, dirL_, modeL_;
    TimelineComponent timeline_;

    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    std::unique_ptr<SA> bpmA_, splitA_, decayA_;
    std::unique_ptr<BA> autoA_, hostA_, octA_, midiA_, synthA_, shimA_;
    std::unique_ptr<CA> chordA_, dirA_, modeA_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FractalArpEditor)
};
