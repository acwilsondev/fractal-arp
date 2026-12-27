// End-to-end tests of the shared processor, compiled once per build variant
// (FRACTAL_MIDI_FX=0 instrument, =1 MIDI effect). Requires JUCE.
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>

#include "PluginProcessor.h"

static int g_failures = 0, g_checks = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_failures; std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void setParam(FractalArpProcessor& p, const char* id, float plain) {
    auto* prm = p.apvts.getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(plain));
}

struct NoteEv { long sample; bool on; int note; int vel; };

static std::vector<NoteEv> run(FractalArpProcessor& p, int channels, int block, int blocks, const std::vector<int>& holdAtStart = {}) {
    std::vector<NoteEv> out;
    juce::AudioBuffer<float> buf(channels, block);
    for (int b = 0; b < blocks; ++b) {
        juce::MidiBuffer midi;
        if (b == 0) for (int n : holdAtStart) midi.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(100)), 0);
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


// ======================= Custom MIDI In: live pool changes =======================
struct HeldChange { long sample; int note; bool on; };   // absolute sample, note, on/off

struct Take { std::vector<NoteEv> ev; };

static Take runCustom(const std::vector<HeldChange>& changes, int channels, long totalSamples, int block = 512) {
    FractalArpProcessor p;
    p.setPlayConfigDetails(0, channels, 48000.0, block);
    p.prepareToPlay(48000.0, block);
    setParam(p, "hostSync", 0.0f);
    setParam(p, "bpm", 120.0f);
    setParam(p, "splitProb", 55.0f);
    p.playing.store(true);
    Take t;
    juce::AudioBuffer<float> buf(channels, block);
    for (long b = 0; b * block < totalSamples; ++b) {
        juce::MidiBuffer midi;
        for (auto& c : changes)
            if (c.sample >= b * block && c.sample < (b + 1) * block) {
                const int off = int(c.sample - b * block);
                midi.addEvent(c.on ? juce::MidiMessage::noteOn(1, c.note, juce::uint8(100)) : juce::MidiMessage::noteOff(1, c.note), off);
            }
        buf.clear();
        p.processBlock(buf, midi);
        for (const auto m : midi) {
            const auto msg = m.getMessage();
            if (msg.isNoteOn()) t.ev.push_back({b * block + m.samplePosition, true, msg.getNoteNumber(), msg.getVelocity()});
            else if (msg.isNoteOff()) t.ev.push_back({b * block + m.samplePosition, false, msg.getNoteNumber(), 0});
        }
    }
    return t;
}

static std::vector<NoteEv> onsOf(const Take& t) { std::vector<NoteEv> o; for (auto& e : t.ev) if (e.on) o.push_back(e); return o; }

// Expected notes: Standard/Up, leaf k of the bar takes pool[k % len]; pool = most recent non-empty held set
// as of the leaf's onset (changes at/before the onset apply first). `control` supplies rhythm.
static std::vector<int> expectedNotes(const std::vector<NoteEv>& controlOns, const std::vector<HeldChange>& changes) {
    int perBar = 0;
    for (auto& o : controlOns) if (o.sample < 96000 - 2) ++perBar;
    std::vector<int> out;
    for (size_t i = 0; i < controlOns.size(); ++i) {
        bool held[128] = {}; std::vector<int> pool;
        for (auto& c : changes) {
            if (c.sample > controlOns[i].sample) continue;
            held[c.note] = c.on;
            std::vector<int> now; for (int n = 0; n < 128; ++n) if (held[n]) now.push_back(n);
            if (!now.empty()) pool = now;
        }
        out.push_back(pool.empty() ? 60 : pool[size_t(int(i) % perBar) % pool.size()]);
    }
    return out;
}

static void checkScenario(const char* name, const std::vector<HeldChange>& changes, int channels) {
    std::printf("  scenario: %s\n", name);
    std::vector<HeldChange> initialOnly;   // control: same initial holds (sample 0), nothing later
    for (auto& c : changes) if (c.sample == 0) initialOnly.push_back(c);
    const long total = 48000L * 4 + 512;   // two bars
    Take control = runCustom(initialOnly, channels, total);
    Take live = runCustom(changes, channels, total);
    auto cons = onsOf(control), lons = onsOf(live);
    CHECK(!cons.empty() && cons.size() == lons.size());           // rhythm / tree untouched
    for (size_t i = 0; i < std::min(cons.size(), lons.size()); ++i) CHECK(std::labs(cons[i].sample - lons[i].sample) <= 1);
    const auto expect = expectedNotes(cons, changes);
    for (size_t i = 0; i < std::min(expect.size(), lons.size()); ++i) {
        CHECK(lons[i].note == expect[i]);
        if (lons[i].note != expect[i]) std::printf("    leaf %zu @%ld: got %d want %d\n", i, lons[i].sample, lons[i].note, expect[i]);
    }
    // note-offs: every off matches a sounding note (the note it started with); never a hung or foreign note
    int open[128] = {}; bool foreign = false;
    for (auto& e : live.ev) {
        if (e.on) ++open[e.note];
        else { if (open[e.note] <= 0) foreign = true; else --open[e.note]; }
    }
    CHECK(!foreign);
    int stillOpen = 0; for (int n = 0; n < 128; ++n) stillOpen += open[n];
    CHECK(stillOpen <= 1);   // at most the final note sounding at the end of the take
}

static void customMidiTests(int channels) {
    // release one key while others stay held, mid-note, mid-bar
    checkScenario("release one of three", {{0, 60, true}, {0, 64, true}, {0, 67, true}, {30001, 64, false}}, channels);
    // add a key mid-bar
    checkScenario("add a key", {{0, 60, true}, {0, 64, true}, {40001, 67, true}}, channels);
    // shrink step by step, then release everything: latch keeps the last non-empty pool
    checkScenario("shrink then latch", {{0, 60, true}, {0, 64, true}, {0, 67, true},
                                        {20001, 67, false}, {50001, 64, false}, {80001, 60, false}}, channels);
    // release all then press a new chord: new chord replaces the latched one
    checkScenario("latch then new chord", {{0, 60, true}, {0, 64, true}, {30001, 60, false}, {30001, 64, false},
                                           {100001, 62, true}, {100001, 69, true}}, channels);
}
static void silenceAndStateTests(int channels) {
    {   // before any key has been played the arp is silent (no default chord)
        FractalArpProcessor p;
        p.setPlayConfigDetails(0, channels, 48000.0, 512);
        p.prepareToPlay(48000.0, 512);
        setParam(p, "hostSync", 0.0f);
        setParam(p, "bpm", 120.0f);
        p.playing.store(true);
        CHECK(run(p, channels, 512, 400).empty());
    }
    {   // first key pressed mid-stream: silent before it, playing after
        Take t = runCustom({{20001, 60, true}}, channels, 96000);
        auto o = onsOf(t);
        CHECK(!o.empty());
        for (auto& e : o) { CHECK(e.sample >= 20001); CHECK(e.note == 60); }
        // release: latch keeps playing 60
        Take t2 = runCustom({{0, 60, true}, {10001, 60, false}}, channels, 96000);
        auto o2 = onsOf(t2);
        CHECK(o2.size() >= 4);
        for (auto& e : o2) CHECK(e.note == 60);
    }
    {   // state saved by an older build (with chordPreset / shimmerOn) still loads
        FractalArpProcessor p;
        const char* xml = "<STATE><PARAM id=\"chordPreset\" value=\"3\"/><PARAM id=\"shimmerOn\" value=\"0\"/>"
                          "<PARAM id=\"splitProb\" value=\"80\"/><PARAM id=\"bpm\" value=\"133\"/></STATE>";
        juce::XmlDocument doc(xml);
        auto parsed = doc.getDocumentElement();
        CHECK(parsed != nullptr);
        juce::MemoryBlock mb;
        if (parsed) juce::AudioProcessor::copyXmlToBinary(*parsed, mb);
        p.setStateInformation(mb.getData(), int(mb.getSize()));
        CHECK(std::fabs(p.apvts.getRawParameterValue("splitProb")->load() - 80.0f) < 0.2f);
        CHECK(std::fabs(p.apvts.getRawParameterValue("bpm")->load() - 133.0f) < 0.2f);
        CHECK(p.apvts.getParameter("chordPreset") == nullptr);
        juce::MemoryBlock out; p.getStateInformation(out);   // saving again must not crash
        CHECK(out.getSize() > 0);
        std::vector<NoteEv> ev = run(p, channels, 512, 10);   // processing after load is fine
        CHECK(ev.empty());
    }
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
    CHECK(p.apvts.getParameter("chordPreset") == nullptr);   // Custom MIDI In is the only chord source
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
    auto ev = run(p, channels, 512, 400, {50, 53, 57});   // held notes D3 F3 A3; 2.1 bars
    std::vector<long> ons;
    for (auto& e : ev) if (e.on) ons.push_back(e.sample);
    CHECK(ons.size() >= 8);
    // quarter note = 24000 samples at 120 bpm / 48 kHz (allow 1 sample rounding)
    for (size_t i = 0; i < ons.size() && i < 8; ++i) CHECK(std::labs(ons[i] - long(i) * 24000) <= 1);
    CHECK(ev.size() > 1 && ev[0].on && ev[0].note == 50);   // first arp note is the lowest held note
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

    customMidiTests(channels);
    silenceAndStateTests(channels);

    // --- zero audio in the MIDI build ---
    if (midiFx) CHECK(!fractal::kHasAudio);

    std::printf("%s: %d checks, %d failures\n", midiFx ? "midi-fx" : "instrument", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
