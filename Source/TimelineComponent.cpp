#include "TimelineComponent.h"

using namespace fractal;
using namespace fractalcolours;

TimelineComponent::TimelineComponent(FractalArpProcessor& p) : proc_(p) {
    startTimerHz(60);
    proc_.getDisplaySchedule(sched_);
}

juce::Rectangle<float> TimelineComponent::laneArea() const { return getLocalBounds().toFloat().reduced(6.0f); }

juce::Rectangle<float> TimelineComponent::leafBounds(const LeafEvent& l) const {
    const auto area = laneArea();
    const float laneW = area.getWidth() / 4.0f;
    const int beat = l.startTick64 / kTicksPerBeat;
    const float x0 = area.getX() + float(beat) * laneW + float(l.startTick64 % kTicksPerBeat) / 16.0f * laneW;
    const float w = float(l.durationTicks64) / 16.0f * laneW;
    const float laneH = area.getHeight();
    return {x0 + 1.0f, area.getY() + 18.0f, std::max(1.0f, w - 2.0f), laneH - 22.0f};
}

int TimelineComponent::leafAt(juce::Point<float> pt) const {
    for (int i = 0; i < sched_.count; ++i)
        if (leafBounds(sched_.leaves[i]).contains(pt)) return i;
    return -1;
}

static juce::Colour depthColour(int depth) {
    static const juce::Colour stops[5] = {juce::Colour(0xff334155), juce::Colour(0xff3b6a9a), juce::Colour(0xff2a9bbd),
                                          juce::Colour(0xff5fd0d8), juce::Colour(0xfff59e0b)};
    return stops[std::clamp(depth, 0, 4)];
}

void TimelineComponent::paint(juce::Graphics& g) {
    g.fillAll(panel);
    const auto area = laneArea();
    const float laneW = area.getWidth() / 4.0f;
    g.setFont(juce::FontOptions(11.0f));
    for (int b = 0; b < 4; ++b) {
        const float x = area.getX() + float(b) * laneW;
        g.setColour(label);
        g.drawText(juce::String(b + 1), juce::Rectangle<float>(x + 4, area.getY(), 30, 16), juce::Justification::left);
        g.setColour(hairline);
        g.drawLine(x, area.getY(), x, area.getBottom(), 1.0f);
    }
    g.drawLine(area.getRight(), area.getY(), area.getRight(), area.getBottom(), 1.0f);

    for (int i = 0; i < sched_.count; ++i) {
        const auto& l = sched_.leaves[i];
        const auto r = leafBounds(l);
        auto c = depthColour(l.depth).withAlpha(0.35f + 0.65f * l.velocity);
        if (i == hover_) c = c.brighter(0.3f);
        g.setColour(c);
        g.fillRoundedRectangle(r, 2.0f);
        g.setColour(depthColour(l.depth).brighter(0.4f));
        g.drawRoundedRectangle(r, 2.0f, 1.0f);
        if (l.midiNote >= 0 && l.durationTicks64 >= 4 && r.getWidth() > 22.0f) {
            g.setColour(text);
            g.drawText(juce::MidiMessage::getMidiNoteName(l.midiNote, true, true, 3), r, juce::Justification::centred);
        }
    }

    if (proc_.playing.load() || proc_.hostDriving.load()) {
        const float x = area.getX() + float(lastTick_ / 64.0) * area.getWidth();
        g.setColour(cyan);
        g.fillRect(x - 1.0f, area.getY(), 2.0f, area.getHeight());
    }

    if (hover_ >= 0 && hover_ < sched_.count) {
        const auto& l = sched_.leaves[hover_];
        static const char* const names[5] = {"1/4", "1/8", "1/16", "1/32", "1/64"};
        const juce::String s = (l.midiNote >= 0 ? juce::MidiMessage::getMidiNoteName(l.midiNote, true, true, 3) : juce::String("no note")) + "  " + names[l.depth] +
                               "  depth " + juce::String(l.depth) + "  vel " + juce::String(l.velocity, 2);
        const auto r = leafBounds(l);
        auto box = juce::Rectangle<float>(0, 0, 190.0f, 20.0f).withCentre({r.getCentreX(), r.getY() - 2.0f});
        box = box.constrainedWithin(getLocalBounds().toFloat());
        g.setColour(bg); g.fillRoundedRectangle(box, 3.0f);
        g.setColour(amber); g.drawRoundedRectangle(box, 3.0f, 1.0f);
        g.setColour(text); g.drawText(s, box, juce::Justification::centred);
    }
}

void TimelineComponent::timerCallback() {
    LeafSchedule s;
    bool repaintNeeded = false;
    if (proc_.getDisplaySchedule(s)) {
        bool same = s.count == sched_.count;
        for (int i = 0; same && i < s.count; ++i)
            same = s.leaves[i].startTick64 == sched_.leaves[i].startTick64 && s.leaves[i].durationTicks64 == sched_.leaves[i].durationTicks64 &&
                   s.leaves[i].midiNote == sched_.leaves[i].midiNote;
        if (!same) { sched_ = s; repaintNeeded = true; hover_ = std::min(hover_, sched_.count - 1); }
    }
    const double t = proc_.currentTick64.load();
    const bool pl = proc_.playing.load() || proc_.hostDriving.load();
    if (t != lastTick_ || pl != lastPlaying_) { lastTick_ = t; lastPlaying_ = pl; repaintNeeded = true; }
    if (repaintNeeded) repaint();
}

void TimelineComponent::mouseMove(const juce::MouseEvent& e) {
    const int h = leafAt(e.position);
    if (h != hover_) { hover_ = h; repaint(); }
}

void TimelineComponent::mouseExit(const juce::MouseEvent&) { hover_ = -1; repaint(); }

void TimelineComponent::mouseDown(const juce::MouseEvent& e) {
    const int i = leafAt(e.position);
    if (i < 0) return;
    const auto& l = sched_.leaves[i];
    const int beat = l.startTick64 / kTicksPerBeat;
    const int idx = nodeIndexFor(l.startTick64, l.depth);
    if (e.mods.isPopupMenu() || e.mods.isShiftDown()) {
        if (l.depth == 0) proc_.postCommand({FractalArpProcessor::CmdType::ResetBeat, beat, 0});
        else proc_.postCommand({FractalArpProcessor::CmdType::Collapse, beat, parentIndex(idx)});
    } else if (l.depth < kMaxDepth) {
        proc_.postCommand({FractalArpProcessor::CmdType::ForceSplit, beat, idx});
    }
}
