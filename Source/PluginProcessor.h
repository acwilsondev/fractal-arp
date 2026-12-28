#pragma once

#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>

#include "FractalEngine.h"
#include "AudioBackend.h"

const juce::StringArray& fractalDirNames();
const juce::StringArray& fractalModeNames();

class FractalArpProcessor : public juce::AudioProcessor {
public:
    FractalArpProcessor();
    ~FractalArpProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
#ifndef FRACTAL_NO_EDITOR
    bool hasEditor() const override { return true; }
#else
    bool hasEditor() const override { return false; }
#endif
    const juce::String getName() const override { return FRACTAL_MIDI_FX ? "Fractal Arp MIDI" : "Fractal Arp"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return FRACTAL_MIDI_FX != 0; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    // ---- UI-thread API (all lock-free) ----
    enum class CmdType : int { ForceSplit, Collapse, ResetBeat };
    struct Command { CmdType type = CmdType::ForceSplit; int beat = 0; int idx = 0; };
    void postCommand(const Command& c);
    // Copies the latest compiled schedule; returns false if it could not get a consistent copy.
    bool getDisplaySchedule(fractal::LeafSchedule& out) const;

    std::atomic<double> currentTick64{0.0};
    std::atomic<bool> playing{false};
    std::atomic<bool> hostDriving{false};

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static BusesProperties makeBuses();

    void applyPendingCommands() noexcept;
    void rebuildArp() noexcept;
    void recompile() noexcept;
    void publish() noexcept;
    void rerollTree() noexcept;
    struct HeldChange { int sample; int note; bool on; };
    void collectHeldChanges(const juce::MidiBuffer& in) noexcept;
    void applyHeldChange(const HeldChange& c) noexcept;
    void refreshArpIfDirty() noexcept;

    // ---- audio-thread-owned state ----
    fractal::FractalTree tree_;
    fractal::LeafSchedule schedule_;
    fractal::NoteScheduler scheduler_;
    fractal::AudioBackend audio_;
    fractal::Xorshift64Star seedRng_{0xF4AC7A1u};
    uint64_t barSeed_ = 0xF4AC7A1u;
    int arp_[fractal::kMaxArpNotes] = {};
    int arpLen_ = 0;
    bool held_[128] = {};
    int customNotes_[fractal::kMaxArpNotes / 2] = {};
    int customCount_ = 0;
    static constexpr int kMaxChanges = 64;
    HeldChange changes_[kMaxChanges];
    int numChanges_ = 0;
    bool dirtyArp_ = true, dirtyTree_ = true;
    float lastSplit_ = -1, lastDecay_ = -1;
    int lastDir_ = -1, lastMode_ = -1;
    bool lastOctave_ = false, lastRerollParam_ = false;
    double sampleRate_ = 44100.0;
    double internalTick_ = 0.0;     // absolute 64th-note position when running on the internal clock
    double expectedNextTick_ = -1.0;
    bool wasPlaying_ = false;

    struct PendingEvent { int sample; bool on; int note; float vel; };
    static constexpr int kMaxEvents = 1024;
    PendingEvent events_[kMaxEvents];
    int numEvents_ = 0;

    // ---- command FIFO (UI -> audio) ----
    static constexpr int kFifoSize = 128;
    juce::AbstractFifo fifo_{kFifoSize};
    Command fifoData_[kFifoSize];

    // ---- display double buffer (audio -> UI) ----
    fractal::LeafSchedule display_[2];
    std::atomic<int> displayActive_{0};
    std::atomic<unsigned> displayVersion_{0};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FractalArpProcessor)
};
