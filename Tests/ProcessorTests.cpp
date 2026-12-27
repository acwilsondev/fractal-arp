// End-to-end tests of the shared processor, compiled once per build variant
// (FRACTAL_MIDI_FX=0 instrument, =1 MIDI effect). Requires JUCE.
#include <cstdio>
#include <vector>

#include "PluginProcessor.h"

static int g_failures = 0, g_checks = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_failures; std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void setParam(FractalArpProcessor& p, const char* id, float plain) {
    auto* prm = p.apvts.getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(plain));
}

struct NoteEv { long sample; bool on; int note; int vel; };

static std::vector<NoteEv> run(FractalArpProcessor& p, int channels, int block, int blocks) {
    std::vector<NoteEv> out;
    juce::AudioBuffer<float> buf(channels, block);
    for (int b = 0; b < blocks; ++b) {
        juce::MidiBuffer midi;
        buf.clear();
        p.processBlock(buf, midi);
        for (const auto m : midi) {
            const auto msg = m.getMessage();
            if (msg.isNoteOn()) out.push_back({long(b) * block + m.samplePosition, true, msg.getNoteNumber(), msg.getVelocity()});
            else if (msg.isNoteOff()) out.push_back({long(b) * block + m.samplePosition, false, msg.getNoteNumber(), 0});
        }
    }
    return out;
}

int main() {
    juce::ScopedJuceInitialiser_GUI init;
    FractalArpProcessor p;
    constexpr bool midiFx = FRACTAL_MIDI_FX != 0;

    // --- variant shape ---
    CHECK(p.isMidiEffect() == midiFx);
    CHECK(p.acceptsMidi() && p.producesMidi());
    CHECK((p.apvts.getParameter("synthEnable") == nullptr) == midiFx);
    CHECK(p.apvts.getParameter("shimmerOn") == nullptr);   // shimmer removed from both builds
    CHECK(p.getTailLengthSeconds() == 0.0 && p.getLatencySamples() == 0);   // no tail, no latency
    CHECK(p.apvts.getParameter("splitProb") != nullptr && p.apvts.getParameter("rerollTrigger") != nullptr);
    CHECK(p.apvts.getParameter("sidechainOn") == nullptr);   // no-sidechain rule
    if (midiFx) {
        CHECK(p.getBusCount(true) == 0 && p.getBusCount(false) == 0);
        CHECK(p.getTotalNumOutputChannels() == 0);
    } else {
        CHECK(p.getTotalNumOutputChannels() == 2);
    }
    const int channels = midiFx ? 0 : 2;

    // --- sample-accurate MIDI: 120 bpm, no splits => 4 quarter notes per 96000-sample bar @48k ---
    p.setPlayConfigDetails(0, channels, 48000.0, 512);
    p.prepareToPlay(48000.0, 512);
    setParam(p, "hostSync", 0.0f);
    setParam(p, "bpm", 120.0f);
    setParam(p, "splitProb", 0.0f);
    p.playing.store(true);
    auto ev = run(p, channels, 512, 400);   // 204800 samples ~ 2.1 bars
    std::vector<long> ons;
    for (auto& e : ev) if (e.on) ons.push_back(e.sample);
    CHECK(ons.size() >= 8);
    // quarter note = 24000 samples at 120 bpm / 48 kHz (allow 1 sample rounding)
    for (size_t i = 0; i < ons.size() && i < 8; ++i) CHECK(std::labs(ons[i] - long(i) * 24000) <= 1);
    CHECK(ev.size() > 1 && ev[0].on && ev[0].note == 50);   // D minor 9, first arp note D3
    bool offsMatch = true;
    int open = 0;
    for (auto& e : ev) { open += e.on ? 1 : -1; if (open < 0 || open > 1) offsMatch = false; }
    CHECK(offsMatch);

    // --- reroll via parameter keeps working and stopping releases notes ---
    setParam(p, "splitProb", 100.0f);
    setParam(p, "probDecay", 1.0f);
    auto ev2 = run(p, channels, 512, 200);
    CHECK(ev2.size() > 8);                  // far denser than quarter notes
    p.playing.store(false);
    auto ev3 = run(p, channels, 512, 4);
    int held = 0;
    for (auto& e : ev2) held += e.on ? 1 : -1;
    for (auto& e : ev3) held += e.on ? 1 : -1;
    CHECK(held == 0);                       // everything released after Stop

    // --- zero audio in the MIDI build ---
    if (midiFx) CHECK(!fractal::kHasAudio);

    std::printf("%s: %d checks, %d failures\n", midiFx ? "midi-fx" : "instrument", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
