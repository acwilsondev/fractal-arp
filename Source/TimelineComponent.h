#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

class TimelineComponent : public juce::Component, private juce::Timer {
public:
    explicit TimelineComponent(FractalArpProcessor& p);
    ~TimelineComponent() override { stopTimer(); }

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    juce::Rectangle<float> leafBounds(const fractal::LeafEvent&) const;
    int leafAt(juce::Point<float>) const;
    juce::Rectangle<float> laneArea() const;

    FractalArpProcessor& proc_;
    fractal::LeafSchedule sched_;
    int hover_ = -1;
    double lastTick_ = 0.0;
    bool lastPlaying_ = false;
};

namespace fractalcolours {
const juce::Colour bg{0xff0a0f14}, panel{0xff111922}, hairline{0xff1f2d3d}, cyan{0xff00d2ff}, amber{0xfff59e0b},
    text{0xffe2e8f0}, label{0xff64748b};
}
