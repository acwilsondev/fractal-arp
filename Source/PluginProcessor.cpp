#include "PluginProcessor.h"

#include "PluginEditor.h"

using namespace fractal;

#if defined(_MSC_VER)
#pragma warning(disable : 4127)  // constant conditions are expected: kHasAudio folds per build target
#endif

namespace {
const juce::StringArray kChordNames{"D Minor 9", "D Minor 7", "D Dorian", "F Major 9", "A Minor 7", "E Phrygian", "Custom MIDI In"};
const juce::StringArray kDirNames{"Up", "Down", "Up-Down", "Random"};
const juce::StringArray kModeNames{"Standard", "Restart", "Resume"};
}  // namespace

const juce::StringArray& fractalChordNames() { return kChordNames; }
const juce::StringArray& fractalDirNames() { return kDirNames; }
const juce::StringArray& fractalModeNames() { return kModeNames; }

juce::AudioProcessorValueTreeState::ParameterLayout FractalArpProcessor::createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto id = [](const char* s) { return ParameterID{s, 1}; };
    l.add(std::make_unique<AudioParameterFloat>(id("bpm"), "BPM", NormalisableRange<float>(40.0f, 200.0f, 0.1f), 90.0f));
    l.add(std::make_unique<AudioParameterBool>(id("hostSync"), "Host Sync", true));
    l.add(std::make_unique<AudioParameterFloat>(id("splitProb"), "Split %", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 45.0f));
    l.add(std::make_unique<AudioParameterFloat>(id("probDecay"), "Decay", NormalisableRange<float>(0.2f, 1.0f, 0.01f), 0.60f));
    l.add(std::make_unique<AudioParameterChoice>(id("chordPreset"), "Arp Chord", kChordNames, 0));
    l.add(std::make_unique<AudioParameterChoice>(id("arpDir"), "Direction", kDirNames, 0));
    l.add(std::make_unique<AudioParameterChoice>(id("noteMode"), "Note Mode", kModeNames, 0));
    l.add(std::make_unique<AudioParameterBool>(id("autoReroll"), "Auto-Reroll", false));
    l.add(std::make_unique<AudioParameterBool>(id("octaveShift"), "Octave Shift", false));
    l.add(std::make_unique<AudioParameterBool>(id("midiOutEnable"), "MIDI Out", true));
    if constexpr (kHasAudio) {
        l.add(std::make_unique<AudioParameterBool>(id("synthEnable"), "Synth", true));
    }
    l.add(std::make_unique<AudioParameterBool>(id("rerollTrigger"), "Reroll", false));
    return l;
}

juce::AudioProcessor::BusesProperties FractalArpProcessor::makeBuses() {
    if constexpr (kHasAudio) return BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true);
    else return BusesProperties();   // MIDI effect: no audio buses
}

FractalArpProcessor::FractalArpProcessor()
    : AudioProcessor(makeBuses()),
      apvts(*this, nullptr, "STATE", createLayout()) {}

bool FractalArpProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if constexpr (!kHasAudio) return layouts.getMainOutputChannelSet().isDisabled() && layouts.getMainInputChannelSet().isDisabled();
    else return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void FractalArpProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate;
    audio_.prepare(sampleRate, samplesPerBlock);
    scheduler_ = NoteScheduler{};
    dirtyArp_ = dirtyTree_ = true;
    expectedNextTick_ = -1.0;
    wasPlaying_ = false;
}

void FractalArpProcessor::postCommand(const Command& c) {
    int s1, n1, s2, n2;
    fifo_.prepareToWrite(1, s1, n1, s2, n2);
    if (n1 > 0) { fifoData_[s1] = c; fifo_.finishedWrite(1); }
}

void FractalArpProcessor::applyPendingCommands() noexcept {
    int s1, n1, s2, n2;
    fifo_.prepareToRead(fifo_.getNumReady(), s1, n1, s2, n2);
    auto apply = [this](const Command& c) {
        switch (c.type) {
            case CmdType::ForceSplit: tree_.forceSplit(c.beat, c.idx); break;
            case CmdType::Collapse: tree_.collapse(c.beat, c.idx); break;
            case CmdType::ResetBeat: tree_.resetBeat(c.beat); break;
        }
        dirtyTree_ = true;
    };
    for (int i = 0; i < n1; ++i) apply(fifoData_[s1 + i]);
    for (int i = 0; i < n2; ++i) apply(fifoData_[s2 + i]);
    fifo_.finishedRead(n1 + n2);
}

void FractalArpProcessor::collectHeldChanges(const juce::MidiBuffer& in) noexcept {
    numChanges_ = 0;
    for (const auto meta : in) {
        if (numChanges_ >= kMaxChanges) break;
        const auto m = meta.getMessage();
        if (m.isNoteOn()) changes_[numChanges_++] = {meta.samplePosition, m.getNoteNumber(), true};
        else if (m.isNoteOff()) changes_[numChanges_++] = {meta.samplePosition, m.getNoteNumber(), false};
        else if (m.isAllNotesOff() || m.isAllSoundOff()) changes_[numChanges_++] = {meta.samplePosition, -1, false};
    }
}

// Applies one note-on/off to the held set. Pool = currently held keys; when everything is released the
// last non-empty pool is kept (latch). Marks the arp dirty only if the pool really changed.
void FractalArpProcessor::applyHeldChange(const HeldChange& c) noexcept {
    if (c.note < 0) std::fill(std::begin(held_), std::end(held_), false);
    else held_[c.note] = c.on;
    int n = 0, tmp[kMaxArpNotes / 2];
    for (int k = 0; k < 128 && n < kMaxArpNotes / 2; ++k) if (held_[k]) tmp[n++] = k;
    if (n == 0) return;
    if (n == customCount_ && std::equal(tmp, tmp + n, customNotes_)) return;
    std::copy(tmp, tmp + n, customNotes_);
    customCount_ = n;
    if (int(apvts.getRawParameterValue("chordPreset")->load()) >= kNumChordPresets) dirtyArp_ = true;
}

// Rebuild the arp pool and re-resolve every leaf's note. Tree and rhythm are not touched.
void FractalArpProcessor::refreshArpIfDirty() noexcept {
    if (!dirtyArp_) return;
    rebuildArp();
    recompile();
    dirtyArp_ = false;
}

void FractalArpProcessor::rebuildArp() noexcept {
    const int chord = int(apvts.getRawParameterValue("chordPreset")->load());
    const int dir = int(apvts.getRawParameterValue("arpDir")->load());
    const int* notes; int len;
    if (chord >= kNumChordPresets) { notes = customNotes_; len = customCount_; }
    else notes = chordPreset(chord, len);
    arpLen_ = buildArpSequence(notes, len, ArpDir(dir), barSeed_ ^ 0xA5A5u, arp_);
}

void FractalArpProcessor::recompile() noexcept {
    NoteParams p;
    p.arpNotes = arp_;
    p.arpLen = arpLen_;
    p.mode = NoteMode(int(apvts.getRawParameterValue("noteMode")->load()));
    p.octaveShift = apvts.getRawParameterValue("octaveShift")->load() > 0.5f;
    tree_.compile(p, schedule_);
    publish();
}

void FractalArpProcessor::publish() noexcept {
    const int next = 1 - displayActive_.load(std::memory_order_relaxed);
    displayVersion_.fetch_add(1, std::memory_order_acq_rel);   // odd = write in progress
    display_[next] = schedule_;
    displayActive_.store(next, std::memory_order_release);
    displayVersion_.fetch_add(1, std::memory_order_acq_rel);
}

bool FractalArpProcessor::getDisplaySchedule(LeafSchedule& out) const {
    for (int attempt = 0; attempt < 4; ++attempt) {
        const unsigned v0 = displayVersion_.load(std::memory_order_acquire);
        if (v0 & 1u) continue;
        out = display_[displayActive_.load(std::memory_order_acquire)];
        if (displayVersion_.load(std::memory_order_acquire) == v0) return true;
    }
    return false;
}

void FractalArpProcessor::rerollTree() noexcept {
    barSeed_ = seedRng_.next();
    dirtyTree_ = true;
    dirtyArp_ = true;   // Random direction is seeded from the bar seed
    lastSplit_ = -1;    // force generate in the parameter check below
}

void FractalArpProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    auto param = [this](const char* id) { return apvts.getRawParameterValue(id)->load(); };

    // --- inputs ---
    collectHeldChanges(midi);   // always tracked, so keys already held when Custom is selected count
    applyPendingCommands();

    const bool rerollNow = param("rerollTrigger") > 0.5f;
    if (rerollNow && !lastRerollParam_) rerollTree();
    lastRerollParam_ = rerollNow;

    // --- transport ---
    double bpm = double(param("bpm"));
    bool isPlaying = playing.load(std::memory_order_relaxed);
    bool useHost = false;
    double startTick = internalTick_;
    if (param("hostSync") > 0.5f) {
        if (auto* ph = getPlayHead()) {
            if (auto pos = ph->getPosition()) {
                if (auto b = pos->getBpm()) bpm = *b;
                if (auto ppq = pos->getPpqPosition()) {
                    useHost = true;
                    isPlaying = pos->getIsPlaying();
                    startTick = *ppq * 16.0;   // 16 sixty-fourth ticks per quarter note
                }
            }
        }
    }
    hostDriving.store(useHost, std::memory_order_relaxed);
    bpm = std::clamp(bpm, 20.0, 400.0);

    if (!isPlaying) {   // nothing to be sample-accurate against: apply held-key changes now
        for (int i = 0; i < numChanges_; ++i) applyHeldChange(changes_[i]);
        numChanges_ = 0;
    }

    // --- parameters that change the tree / arp ---
    const float split = param("splitProb"), decay = param("probDecay");
    const int chord = int(param("chordPreset")), dir = int(param("arpDir")), mode = int(param("noteMode"));
    const bool oct = param("octaveShift") > 0.5f;
    const bool treeParamsChanged = split != lastSplit_ || decay != lastDecay_;
    if (treeParamsChanged || dirtyTree_) {
        tree_.generate(barSeed_, split / 100.0f, decay);
        lastSplit_ = split; lastDecay_ = decay; dirtyTree_ = true;
    }
    if (chord != lastChord_ || dir != lastDir_) { dirtyArp_ = true; lastChord_ = chord; lastDir_ = dir; }
    if (dirtyArp_) { rebuildArp(); dirtyTree_ = true; dirtyArp_ = false; }
    if (mode != lastMode_ || oct != lastOctave_) { dirtyTree_ = true; lastMode_ = mode; lastOctave_ = oct; }
    if (dirtyTree_) { recompile(); dirtyTree_ = false; }

    midi.clear();   // our own output replaces the incoming MIDI

    if (!isPlaying) {
        if (wasPlaying_) {
            scheduler_.flush([&](double, bool, int note, float) {
                if (param("midiOutEnable") > 0.5f) midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);
            });
            audio_.allNotesOff();
        }
        wasPlaying_ = false;
        expectedNextTick_ = -1.0;
        if constexpr (kHasAudio) { audio_.renderRange(buffer, 0, numSamples); audio_.finish(buffer); }
        return;
    }

    const double spt = samplesPerTick64(sampleRate_, bpm);   // samples per tick
    const double blockTicks = double(numSamples) / spt;

    // transport jump or (re)start: release held notes, restart scheduler
    if (!wasPlaying_ || (expectedNextTick_ >= 0.0 && std::fabs(startTick - expectedNextTick_) > 1.0)) {
        scheduler_.flush([&](double, bool, int note, float) {
            if (param("midiOutEnable") > 0.5f) midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);
        });
        audio_.allNotesOff();
    }
    wasPlaying_ = true;

    const bool autoReroll = param("autoReroll") > 0.5f;
    numEvents_ = 0;
    auto push = [this](int sample, bool on, int note, float vel) {
        if (numEvents_ < kMaxEvents) events_[numEvents_++] = {sample, on, note, vel};
    };

    double segStart = startTick;
    const double blockEnd = startTick + blockTicks;
    double lastBarSeen = std::floor(startTick / kTicksPerBar);
    int nextChange = 0;
    while (segStart < blockEnd - 1e-9) {
        // held-key changes take effect at their own sample position (leaves already started keep their note)
        while (nextChange < numChanges_ && startTick + double(changes_[nextChange].sample) / spt <= segStart + 1e-9) {
            applyHeldChange(changes_[nextChange++]);
            refreshArpIfDirty();
        }
        const double changeTick = nextChange < numChanges_ ? startTick + double(changes_[nextChange].sample) / spt : blockEnd;
        // split at bar boundaries so Auto-Reroll lands exactly on the bar line
        const double nextBar = (std::floor(segStart / kTicksPerBar) + 1.0) * kTicksPerBar;
        const double segEnd = std::min({blockEnd, nextBar, changeTick});
        const double barNow = std::floor(segStart / kTicksPerBar);
        if (autoReroll && barNow > lastBarSeen) {
            rerollTree();
            tree_.generate(barSeed_, split / 100.0f, decay);
            lastSplit_ = split; lastDecay_ = decay;
            rebuildArp();
            recompile();
            dirtyArp_ = dirtyTree_ = false;
        }
        lastBarSeen = barNow;
        const int baseSample = int(std::lround((segStart - startTick) * spt));
        scheduler_.process(segStart, segEnd - segStart, schedule_, [&](double off, bool on, int note, float vel) {
            push(std::clamp(baseSample + int(off * spt), 0, numSamples - 1), on, note, vel);
        });
        segStart = segEnd;
    }
    for (; nextChange < numChanges_; ++nextChange) applyHeldChange(changes_[nextChange]);
    refreshArpIfDirty();
    expectedNextTick_ = blockEnd;
    if (!useHost) internalTick_ = blockEnd;

    // sort events by sample (insertion sort, off before on at the same sample)
    for (int i = 1; i < numEvents_; ++i) {
        const PendingEvent e = events_[i];
        int j = i - 1;
        while (j >= 0 && (events_[j].sample > e.sample || (events_[j].sample == e.sample && events_[j].on && !e.on))) {
            events_[j + 1] = events_[j]; --j;
        }
        events_[j + 1] = e;
    }

    const bool midiOut = param("midiOutEnable") > 0.5f;
    const bool synthOn = kHasAudio && param("synthEnable") > 0.5f;
    int pos = 0;
    for (int i = 0; i < numEvents_; ++i) {
        const PendingEvent& e = events_[i];
        if (synthOn && e.sample > pos) { audio_.renderRange(buffer, pos, e.sample - pos); pos = e.sample; }
        if (e.on) {
            const auto v = juce::uint8(std::clamp(int(e.vel * 127.0f + 0.5f), 1, 127));
            if (midiOut) midi.addEvent(juce::MidiMessage::noteOn(1, e.note, v), e.sample);
            if (synthOn) audio_.noteOn(e.note, e.vel);
        } else {
            if (midiOut) midi.addEvent(juce::MidiMessage::noteOff(1, e.note), e.sample);
            if (synthOn) audio_.noteOff(e.note);
        }
    }
    if (synthOn && pos < numSamples) audio_.renderRange(buffer, pos, numSamples - pos);
    else if (!synthOn) audio_.allNotesOff();

    if constexpr (kHasAudio) audio_.finish(buffer);

    currentTick64.store(std::fmod(startTick, double(kTicksPerBar)), std::memory_order_relaxed);
}

void FractalArpProcessor::getStateInformation(juce::MemoryBlock& dest) {
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary(*xml, dest);
}

void FractalArpProcessor::setStateInformation(const void* data, int size) {
    if (auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(apvts.state.getType())) apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessorEditor* FractalArpProcessor::createEditor() { return new FractalArpEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FractalArpProcessor(); }
