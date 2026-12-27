#include "PluginEditor.h"

using namespace fractalcolours;

FractalArpEditor::FractalArpEditor(FractalArpProcessor& p) : AudioProcessorEditor(&p), proc_(p), timeline_(p) {
    laf_.setColour(juce::ResizableWindow::backgroundColourId, bg);
    laf_.setColour(juce::Slider::rotarySliderFillColourId, amber);
    laf_.setColour(juce::Slider::rotarySliderOutlineColourId, hairline);
    laf_.setColour(juce::Slider::thumbColourId, text);
    laf_.setColour(juce::Slider::textBoxTextColourId, text);
    laf_.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    laf_.setColour(juce::Label::textColourId, label);
    laf_.setColour(juce::ToggleButton::textColourId, text);
    laf_.setColour(juce::ToggleButton::tickColourId, cyan);
    laf_.setColour(juce::TextButton::buttonColourId, panel);
    laf_.setColour(juce::TextButton::buttonOnColourId, cyan);
    laf_.setColour(juce::TextButton::textColourOffId, text);
    laf_.setColour(juce::TextButton::textColourOnId, bg);
    laf_.setColour(juce::ComboBox::backgroundColourId, panel);
    laf_.setColour(juce::ComboBox::textColourId, text);
    laf_.setColour(juce::ComboBox::outlineColourId, hairline);
    laf_.setColour(juce::ComboBox::arrowColourId, label);
    laf_.setColour(juce::PopupMenu::backgroundColourId, panel);
    laf_.setColour(juce::PopupMenu::textColourId, text);
    setLookAndFeel(&laf_);

    auto knob = [this](juce::Slider& s, const juce::String& suffix) {
        s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 16);
        s.setTextValueSuffix(suffix);
        addAndMakeVisible(s);
    };
    knob(split_, " %"); knob(decay_, "");
    bpm_.setSliderStyle(juce::Slider::LinearHorizontal);
    bpm_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, 20);
    addAndMakeVisible(bpm_);

    chord_.addItemList(fractalChordNames(), 1);
    dir_.addItemList(fractalDirNames(), 1);
    mode_.addItemList(fractalModeNames(), 1);
    for (auto* c : {&chord_, &dir_, &mode_}) addAndMakeVisible(*c);
    for (auto* b : {&autoReroll_, &hostSync_, &octave_, &midiOut_}) addAndMakeVisible(*b);
    if constexpr (fractal::kHasAudio) { addAndMakeVisible(synth_); addAndMakeVisible(shimmer_); }
    addAndMakeVisible(play_); addAndMakeVisible(reroll_);
    play_.setClickingTogglesState(false);
    addLabelled(split_, splitL_, "SPLIT"); addLabelled(decay_, decayL_, "DECAY");
    addLabelled(chord_, chordL_, "ARP CHORD"); addLabelled(dir_, dirL_, "DIRECTION"); addLabelled(mode_, modeL_, "NOTE MODE");
    addLabelled(bpm_, bpmL_, "BPM");
    addAndMakeVisible(timeline_);

    auto& v = proc_.apvts;
    bpmA_ = std::make_unique<SA>(v, "bpm", bpm_);
    splitA_ = std::make_unique<SA>(v, "splitProb", split_);
    decayA_ = std::make_unique<SA>(v, "probDecay", decay_);
    autoA_ = std::make_unique<BA>(v, "autoReroll", autoReroll_);
    hostA_ = std::make_unique<BA>(v, "hostSync", hostSync_);
    octA_ = std::make_unique<BA>(v, "octaveShift", octave_);
    midiA_ = std::make_unique<BA>(v, "midiOutEnable", midiOut_);
    if constexpr (fractal::kHasAudio) {
        synthA_ = std::make_unique<BA>(v, "synthEnable", synth_);
        shimA_ = std::make_unique<BA>(v, "shimmerOn", shimmer_);
    }
    chordA_ = std::make_unique<CA>(v, "chordPreset", chord_);
    dirA_ = std::make_unique<CA>(v, "arpDir", dir_);
    modeA_ = std::make_unique<CA>(v, "noteMode", mode_);

    play_.onClick = [this] { proc_.playing.store(!proc_.playing.load()); };
    reroll_.onClick = [this] {
        if (auto* prm = proc_.apvts.getParameter("rerollTrigger")) {
            prm->setValueNotifyingHost(1.0f);
            juce::Component::SafePointer<FractalArpEditor> safe(this);
            juce::Timer::callAfterDelay(80, [safe, prm] { prm->setValueNotifyingHost(0.0f); juce::ignoreUnused(safe); });
        }
    };

    setWantsKeyboardFocus(true);
    setResizable(true, true);
    setResizeLimits(620, 440, 1800, 1200);
    setSize(780, 520);
    startTimerHz(15);
}

FractalArpEditor::~FractalArpEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void FractalArpEditor::addLabelled(juce::Component& c, juce::Label& l, const juce::String& t) {
    l.setText(t, juce::dontSendNotification);
    l.setJustificationType(juce::Justification::centred);
    l.setFont(juce::FontOptions(10.5f));
    addAndMakeVisible(l);
    juce::ignoreUnused(c);
}

void FractalArpEditor::timerCallback() {
    const bool on = proc_.playing.load();
    play_.setButtonText(on ? "Stop" : "Play");
    play_.setToggleState(on, juce::dontSendNotification);
    const bool host = hostSync_.getToggleState();
    bpm_.setEnabled(!host || !proc_.hostDriving.load());
}

bool FractalArpEditor::keyPressed(const juce::KeyPress& k) {
    if (k == juce::KeyPress::spaceKey) { proc_.playing.store(!proc_.playing.load()); return true; }
    return false;
}

void FractalArpEditor::paint(juce::Graphics& g) {
    g.fillAll(bg);
    g.setColour(hairline);
    g.drawHorizontalLine(46, 0.0f, float(getWidth()));
    g.setColour(panel);
    g.fillRect(0, 47, getWidth(), 156);
    g.setColour(hairline);
    g.drawHorizontalLine(203, 0.0f, float(getWidth()));
}

void FractalArpEditor::resized() {
    auto r = getLocalBounds();
    auto top = r.removeFromTop(46).reduced(8, 7);
    play_.setBounds(top.removeFromLeft(64)); top.removeFromLeft(6);
    reroll_.setBounds(top.removeFromLeft(70)); top.removeFromLeft(10);
    autoReroll_.setBounds(top.removeFromLeft(104));
    hostSync_.setBounds(top.removeFromLeft(96));
    bpmL_.setBounds(top.removeFromLeft(34));
    bpm_.setBounds(top);

    auto grid = r.removeFromTop(156).reduced(10, 6);
    const int colW = grid.getWidth() / 6;
    auto cell = [&](juce::Component& c, juce::Label& l, bool combo) {
        auto a = grid.removeFromLeft(colW).reduced(6, 0);
        l.setBounds(a.removeFromTop(16));
        if (combo) c.setBounds(a.removeFromTop(26).withTrimmedTop(0)); else c.setBounds(a.removeFromTop(104));
    };
    cell(split_, splitL_, false); cell(decay_, decayL_, false);
    cell(chord_, chordL_, true); cell(dir_, dirL_, true); cell(mode_, modeL_, true);
    auto last = grid.reduced(6, 0).withTrimmedTop(16);
    if constexpr (fractal::kHasAudio) shimmer_.setBounds(last.removeFromTop(26));
    octave_.setBounds(last.removeFromTop(26));
    midiOut_.setBounds(last.removeFromTop(26));
    if constexpr (fractal::kHasAudio) synth_.setBounds(last.removeFromTop(26));

    timeline_.setBounds(r.reduced(6));
}
