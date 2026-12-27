// Plain-C++ tests for FractalEngine.h (no JUCE dependency).
#include "FractalEngine.h"
#include "SimpleSynth.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace fractal;

static int g_failures = 0;
static int g_checks = 0;
#define CHECK(cond)                                                                        \
    do {                                                                                   \
        ++g_checks;                                                                        \
        if (!(cond)) { ++g_failures; std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs(double(a) - double(b)) <= (eps))

struct TestCase { const char* name; std::function<void()> fn; };
static std::vector<TestCase>& registry() { static std::vector<TestCase> r; return r; }
struct Registrar { Registrar(const char* n, std::function<void()> f) { registry().push_back({n, std::move(f)}); } };
#define TEST(name) static void name(); static Registrar reg_##name(#name, name); static void name()

static const int kArp[5] = {50, 53, 57, 60, 64};

static NoteParams params(NoteMode m = NoteMode::Standard) {
    NoteParams p;
    p.arpNotes = kArp; p.arpLen = 5; p.mode = m;
    return p;
}

static LeafSchedule compileTree(const FractalTree& t, const NoteParams& p) {
    LeafSchedule s; t.compile(p, s); return s;
}

// ---- structure ----
TEST(depth_never_exceeds_four_and_bar_is_64_ticks) {
    for (uint64_t seed = 1; seed <= 300; ++seed) {
        for (float prob : {0.0f, 0.3f, 0.6f, 1.0f}) {
            for (float decay : {0.2f, 0.6f, 1.0f}) {
                FractalTree t; t.generate(seed, prob, decay);
                LeafSchedule s = compileTree(t, params());
                int expectStart = 0;
                for (int i = 0; i < s.count; ++i) {
                    const LeafEvent& l = s.leaves[i];
                    CHECK(l.depth >= 0 && l.depth <= kMaxDepth);
                    CHECK(l.durationTicks64 >= 1);
                    CHECK(l.startTick64 == expectStart);       // contiguous, ordered
                    expectStart += l.durationTicks64;
                }
                CHECK(expectStart == 64);
                CHECK(s.count >= 4 && s.count <= kMaxLeavesPerBar);
            }
        }
    }
}

TEST(zero_probability_gives_four_quarter_notes) {
    FractalTree t; t.generate(42, 0.0f, 1.0f);
    LeafSchedule s = compileTree(t, params());
    CHECK(s.count == 4);
    for (int i = 0; i < 4; ++i) { CHECK(s.leaves[i].depth == 0); CHECK(s.leaves[i].durationTicks64 == 16); }
}

TEST(full_probability_no_decay_gives_64_sixtyfourths) {
    FractalTree t; t.generate(7, 1.0f, 1.0f);
    LeafSchedule s = compileTree(t, params());
    CHECK(s.count == 64);
    for (int i = 0; i < s.count; ++i) { CHECK(s.leaves[i].depth == 4); CHECK(s.leaves[i].durationTicks64 == 1); }
}

TEST(decay_reduces_subdivision) {
    long dense = 0, damped = 0;
    for (uint64_t seed = 1; seed <= 100; ++seed) {
        FractalTree a; a.generate(seed, 0.9f, 1.0f);
        FractalTree b; b.generate(seed, 0.9f, 0.3f);
        dense += compileTree(a, params()).count;
        damped += compileTree(b, params()).count;
    }
    CHECK(damped < dense);
}

TEST(same_seed_is_deterministic_and_seeds_differ) {
    FractalTree a, b, c; a.generate(1234, 0.5f, 0.6f); b.generate(1234, 0.5f, 0.6f);
    LeafSchedule sa = compileTree(a, params()), sb = compileTree(b, params());
    CHECK(sa.count == sb.count);
    for (int i = 0; i < sa.count; ++i) {
        CHECK(sa.leaves[i].startTick64 == sb.leaves[i].startTick64);
        CHECK(sa.leaves[i].midiNote == sb.leaves[i].midiNote);
    }
    bool anyDiffer = false;
    for (uint64_t seed = 1; seed < 50 && !anyDiffer; ++seed) {
        c.generate(seed, 0.5f, 0.6f);
        anyDiffer = compileTree(c, params()).count != sa.count;
    }
    CHECK(anyDiffer);
}

TEST(prng_handles_zero_seed_and_is_in_unit_range) {
    Xorshift64Star r(0);
    CHECK(r.next() != 0 || r.next() != 0);
    for (int i = 0; i < 1000; ++i) { float f = r.nextFloat(); CHECK(f >= 0.0f && f < 1.0f); }
}

// ---- manual edits ----
TEST(force_split_survives_reroll_and_stops_at_max_depth) {
    FractalTree t; t.generate(5, 0.0f, 1.0f);
    t.forceSplit(1, 0);                          // beat 1 root -> two 1/8
    t.generate(99, 0.0f, 1.0f);                  // reroll with zero probability
    LeafSchedule s = compileTree(t, params());
    CHECK(s.count == 5);
    CHECK(s.leaves[1].durationTicks64 == 8 && s.leaves[2].durationTicks64 == 8);
    // keep splitting the left-most leaf down to 1/64, then one more is a no-op
    int idx = 0;
    for (int d = 0; d < 6; ++d) { t.forceSplit(0, idx); idx = t.leftChild(0, idx) >= 0 ? t.leftChild(0, idx) : idx; }
    s = compileTree(t, params());
    CHECK(s.leaves[0].depth == kMaxDepth && s.leaves[0].durationTicks64 == 1);
    for (int i = 0; i < s.count; ++i) CHECK(s.leaves[i].depth <= kMaxDepth);
}

TEST(collapse_keeps_node_collapsed_across_reroll) {
    FractalTree t; t.generate(5, 1.0f, 1.0f);    // everything split
    t.collapse(2, 0);
    t.generate(6, 1.0f, 1.0f);
    LeafSchedule s = compileTree(t, params());
    CHECK(s.count == 64 - 16 + 1);
    t.resetBeat(2);
    t.generate(6, 1.0f, 1.0f);
    CHECK(compileTree(t, params()).count == 64);
}

// ---- note modes ----
// Beat0: root split, left child split -> leaves A,B (1/16) C (1/8). Beat1: split -> D,E. Beats 2,3 unsplit -> F,G.
static FractalTree modeTree() {
    FractalTree t; t.generate(1, 0.0f, 1.0f);
    t.forceSplit(0, 0); t.forceSplit(0, t.leftChild(0, 0));
    t.forceSplit(1, 0);
    return t;
}

TEST(standard_mode_uses_one_global_cursor) {
    LeafSchedule s = compileTree(modeTree(), params(NoteMode::Standard));
    CHECK(s.count == 7);
    for (int i = 0; i < s.count; ++i) CHECK(s.leaves[i].midiNote == kArp[i % 5]);
}

TEST(restart_mode_resets_cursor_on_every_split) {
    LeafSchedule s = compileTree(modeTree(), params(NoteMode::Restart));
    CHECK(s.count == 7);
    const int expect[7] = {0, 1, 2, 0, 1, 2, 3};   // A B C | D E | F | G
    for (int i = 0; i < 7; ++i) CHECK(s.leaves[i].midiNote == kArp[expect[i] % 5]);
}

TEST(resume_mode_restores_parent_stream_after_nested_subdivision) {
    LeafSchedule s = compileTree(modeTree(), params(NoteMode::Resume));
    CHECK(s.count == 7);
    // Beat0 root spawns substream at 0 (nested left split spawns another at 0): A=0,B=1,C=1; parent
    // stream then resumes at 1. Beat1 split from 1: D=1,E=2; stream -> 2. F=2, G=3.
    const int real[7] = {0, 1, 1, 1, 2, 2, 3};
    for (int i = 0; i < 7; ++i) CHECK(s.leaves[i].midiNote == kArp[real[i] % 5]);
}

TEST(unsplit_tree_is_identical_in_all_modes) {
    FractalTree t; t.generate(1, 0.0f, 1.0f);
    for (NoteMode m : {NoteMode::Standard, NoteMode::Restart, NoteMode::Resume}) {
        LeafSchedule s = compileTree(t, params(m));
        for (int i = 0; i < 4; ++i) CHECK(s.leaves[i].midiNote == kArp[i]);
    }
}

TEST(mode_change_does_not_alter_rhythm) {
    FractalTree t; t.generate(77, 0.6f, 0.8f);
    LeafSchedule a = compileTree(t, params(NoteMode::Standard));
    LeafSchedule b = compileTree(t, params(NoteMode::Resume));
    CHECK(a.count == b.count);
    for (int i = 0; i < a.count; ++i) {
        CHECK(a.leaves[i].startTick64 == b.leaves[i].startTick64);
        CHECK(a.leaves[i].durationTicks64 == b.leaves[i].durationTicks64);
    }
}

// ---- taper / octave ----
TEST(velocity_and_gate_taper_with_depth_and_clamp) {
    FractalTree t; t.generate(1, 1.0f, 1.0f);
    NoteParams p = params(); p.baseVelocity = 0.85f; p.baseGate = 0.82f;
    LeafSchedule s = compileTree(t, p);
    CHECK_NEAR(s.leaves[0].velocity, 0.85 * std::pow(0.84, 4), 1e-5);
    CHECK_NEAR(s.leaves[0].gateRatio, 0.82 * std::pow(0.92, 4), 1e-5);
    p.baseVelocity = 0.2f; p.baseGate = 0.3f;
    s = compileTree(t, p);
    CHECK_NEAR(s.leaves[0].velocity, 0.15, 1e-6);
    CHECK_NEAR(s.leaves[0].gateRatio, 0.25, 1e-6);
    FractalTree flat; flat.generate(1, 0.0f, 1.0f);
    p.baseVelocity = 2.0f; p.baseGate = 2.0f;
    s = compileTree(flat, p);
    CHECK_NEAR(s.leaves[0].velocity, 1.0, 1e-6);
    CHECK_NEAR(s.leaves[0].gateRatio, 0.95, 1e-6);
}

TEST(octave_shift_applies_only_beyond_depth_one) {
    FractalTree t; t.generate(1, 1.0f, 1.0f);   // all depth 4
    NoteParams p = params(); p.octaveShift = true;
    CHECK(compileTree(t, p).leaves[0].midiNote > kArp[0]);
    p.octaveShift = false;
    CHECK(compileTree(t, p).leaves[0].midiNote == kArp[0]);
    FractalTree shallow; shallow.generate(1, 0.0f, 1.0f); shallow.forceSplit(0, 0);   // depth 1
    p.octaveShift = true;
    CHECK(compileTree(shallow, p).leaves[0].midiNote == kArp[0]);
    for (int i = 0; i < 64; ++i) CHECK(compileTree(t, p).leaves[i].midiNote <= 127);
}

TEST(empty_arp_gives_safe_default_note) {
    FractalTree t; t.generate(1, 0.5f, 0.6f);
    NoteParams p; p.arpNotes = nullptr; p.arpLen = 0;
    LeafSchedule s = compileTree(t, p);
    for (int i = 0; i < s.count; ++i) CHECK(s.leaves[i].midiNote >= 0 && s.leaves[i].midiNote <= 127);
}

// ---- arp sequence ----
TEST(arp_sequence_directions) {
    const int chord[4] = {60, 64, 67, 71};
    int out[kMaxArpNotes]; int n;
    n = buildArpSequence(chord, 4, ArpDir::Up, 1, out);
    CHECK(n == 4 && out[0] == 60 && out[3] == 71);
    n = buildArpSequence(chord, 4, ArpDir::Down, 1, out);
    CHECK(n == 4 && out[0] == 71 && out[3] == 60);
    n = buildArpSequence(chord, 4, ArpDir::UpDown, 1, out);
    const int ud[6] = {60, 64, 67, 71, 67, 64};
    CHECK(n == 6); for (int i = 0; i < 6; ++i) CHECK(out[i] == ud[i]);
    n = buildArpSequence(chord, 4, ArpDir::Random, 9, out);
    CHECK(n == 4);
    std::vector<int> sorted(out, out + n); std::sort(sorted.begin(), sorted.end());
    CHECK(sorted == std::vector<int>({60, 64, 67, 71}));
    int out2[kMaxArpNotes];
    buildArpSequence(chord, 4, ArpDir::Random, 9, out2);
    CHECK(std::equal(out, out + 4, out2));       // deterministic
    CHECK(buildArpSequence(chord, 1, ArpDir::UpDown, 1, out) == 1);
    CHECK(buildArpSequence(chord, 0, ArpDir::Up, 1, out) == 0);
}

TEST(random_direction_order_is_stable_when_pool_changes) {
    const int full[5] = {60, 64, 67, 71, 74};
    const int fewer[4] = {60, 67, 71, 74};   // 64 released
    for (uint64_t seed = 1; seed <= 50; ++seed) {
        int a[kMaxArpNotes], b[kMaxArpNotes];
        const int na = buildArpSequence(full, 5, ArpDir::Random, seed, a);
        const int nb = buildArpSequence(fewer, 4, ArpDir::Random, seed, b);
        CHECK(na == 5 && nb == 4);
        std::vector<int> expect;
        for (int i = 0; i < na; ++i) if (a[i] != 64) expect.push_back(a[i]);
        CHECK(std::equal(expect.begin(), expect.end(), b));   // relative order unchanged by removal
    }
    // different seeds still give different orders somewhere
    int x[kMaxArpNotes], y[kMaxArpNotes]; bool differ = false;
    for (uint64_t s = 2; s < 30 && !differ; ++s) {
        buildArpSequence(full, 5, ArpDir::Random, 1, x); buildArpSequence(full, 5, ArpDir::Random, s, y);
        differ = !std::equal(x, x + 5, y);
    }
    CHECK(differ);
}

TEST(chord_presets_are_sorted_and_in_range) {
    for (int i = 0; i < kNumChordPresets; ++i) {
        int len = 0; const int* notes = chordPreset(i, len);
        CHECK(len >= 4 && len <= kMaxArpNotes);
        for (int k = 0; k < len; ++k) CHECK(notes[k] >= 0 && notes[k] <= 127);
        CHECK(std::is_sorted(notes, notes + len));
    }
    int len = 0; const int* dm9 = chordPreset(0, len);
    CHECK(len == 5 && dm9[0] == 50);
}

// ---- timing ----
TEST(samples_per_tick_formula) {
    CHECK_NEAR(samplesPerTick64(48000.0, 120.0), 48000.0 * 60.0 / (120.0 * 16.0), 1e-9);
}

struct Ev { double tick; bool on; int note; };
static std::vector<Ev> runScheduler(NoteScheduler& s, const LeafSchedule& sch, double t0, double len) {
    std::vector<Ev> evs;
    s.process(t0, len, sch, [&](double off, bool on, int note, float) { evs.push_back({t0 + off, on, note}); });
    return evs;
}

TEST(scheduler_emits_note_on_at_leaf_start_and_off_at_gate) {
    FractalTree t; t.generate(1, 0.0f, 1.0f);
    NoteParams p = params(); p.baseGate = 0.5f;
    LeafSchedule sch = compileTree(t, p);
    NoteScheduler s;
    auto evs = runScheduler(s, sch, 0.0, 16.0);
    CHECK(evs.size() == 2);
    CHECK(evs[0].on && evs[0].tick == 0.0 && evs[0].note == kArp[0]);
    CHECK(!evs[1].on && evs[1].tick == 8.0 && evs[1].note == kArp[0]);
}

TEST(scheduler_is_block_size_independent_and_wraps_bars) {
    FractalTree t; t.generate(3, 0.6f, 0.8f);
    LeafSchedule sch = compileTree(t, params());
    NoteScheduler whole; auto a = runScheduler(whole, sch, 0.0, 192.0);           // 3 bars
    NoteScheduler split; std::vector<Ev> b;
    double pos = 0; const double steps[] = {0.37, 5.0, 1.0, 17.3, 64.0};
    int k = 0;
    while (pos < 192.0) { double l = std::min(steps[k++ % 5], 192.0 - pos);
        auto e = runScheduler(split, sch, pos, l); b.insert(b.end(), e.begin(), e.end()); pos += l; }
    auto key = [](const Ev& x, const Ev& y) { return x.tick != y.tick ? x.tick < y.tick : (x.on < y.on); };
    std::stable_sort(a.begin(), a.end(), key); std::stable_sort(b.begin(), b.end(), key);
    CHECK(a.size() == b.size());
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) CHECK(std::fabs(a[i].tick - b[i].tick) < 1e-9 && a[i].on == b[i].on && a[i].note == b[i].note);
    auto ons = std::count_if(a.begin(), a.end(), [](const Ev& e) { return e.on; });
    CHECK(ons == 3 * sch.count);
}

TEST(scheduler_flush_releases_all_held_notes) {
    FractalTree t; t.generate(1, 0.0f, 1.0f);
    LeafSchedule sch = compileTree(t, params());
    NoteScheduler s;
    runScheduler(s, sch, 0.0, 1.0);              // note-on only, gate not reached
    int offs = 0;
    s.flush([&](double, bool on, int, float) { if (!on) ++offs; });
    CHECK(offs == 1);
    offs = 0; s.flush([&](double, bool on, int, float) { if (!on) ++offs; });
    CHECK(offs == 0);
}

TEST(node_index_for_maps_leaf_to_heap_index_and_parent) {
    FractalTree t; t.generate(1, 0.0f, 1.0f);
    t.forceSplit(2, 0); t.forceSplit(2, t.rightChild(2, 0));
    LeafSchedule s = compileTree(t, params());
    // beat 2: leaf at tick 32 (depth1, idx1), then tick 40 (d2,idx5), tick 44 (d2,idx6)
    CHECK(nodeIndexFor(0, 0) == 0);
    CHECK(nodeIndexFor(32, 1) == 1);
    CHECK(nodeIndexFor(40, 2) == 5);
    CHECK(nodeIndexFor(44, 2) == 6);
    CHECK(nodeIndexFor(63, 4) == 30);
    for (int i = 0; i < s.count; ++i) {
        const LeafEvent& l = s.leaves[i];
        const int beat = l.startTick64 / kTicksPerBeat;
        const int idx = nodeIndexFor(l.startTick64, l.depth);
        CHECK(t.node(beat, idx).startTick64 == l.startTick64 && t.node(beat, idx).depth == l.depth);
    }
    CHECK(parentIndex(6) == 2 && parentIndex(1) == 0 && parentIndex(0) == -1);
}

// ---- synth / delay (written after SimpleSynth.h; sanity checks, not strict TDD) ----
TEST(synth_note_makes_finite_sound_then_decays_to_silence) {
    SimpleSynth s; s.prepare(48000.0);
    std::vector<float> l(4800, 0.f), r(4800, 0.f);
    s.noteOn(60, 0.9f);
    s.render(l.data(), r.data(), 4800);
    float peak = 0; bool finite = true;
    for (float v : l) { peak = std::max(peak, std::fabs(v)); finite = finite && std::isfinite(v); }
    CHECK(finite); CHECK(peak > 0.01f); CHECK(peak < 1.0f);
    s.noteOff(60);
    for (int i = 0; i < 20; ++i) { std::fill(l.begin(), l.end(), 0.f); std::fill(r.begin(), r.end(), 0.f); s.render(l.data(), r.data(), 4800); }
    float tail = 0; for (float v : l) tail = std::max(tail, std::fabs(v));
    CHECK(tail == 0.0f);
}

TEST(synth_release_is_clean_and_short) {
    SimpleSynth s; s.prepare(48000.0);
    std::vector<float> l(4800, 0.f), r(4800, 0.f);
    s.noteOn(60, 1.0f);
    s.render(l.data(), r.data(), 4800);          // 100 ms held
    s.noteOff(60);
    std::fill(l.begin(), l.end(), 0.f); std::fill(r.begin(), r.end(), 0.f);
    s.render(l.data(), r.data(), 4800);          // first 100 ms after release
    std::fill(l.begin(), l.end(), 0.f); std::fill(r.begin(), r.end(), 0.f);
    s.render(l.data(), r.data(), 4800);          // 100..200 ms after release
    float tail = 0; for (float v : l) tail = std::max(tail, std::fabs(v));
    CHECK(tail < 0.002f);                        // essentially silent 100 ms after note-off
    std::fill(l.begin(), l.end(), 0.f); std::fill(r.begin(), r.end(), 0.f);
    s.render(l.data(), r.data(), 4800);          // 200..300 ms
    tail = 0; for (float v : l) tail = std::max(tail, std::fabs(v));
    CHECK(tail == 0.0f);                         // voice fully freed by 300 ms
}

TEST(synth_output_stays_dry_and_instant) {
    // No tail without a note: nothing is produced after all voices are idle (no delay/reverb state).
    SimpleSynth s; s.prepare(48000.0);
    std::vector<float> l(512, 0.f), r(512, 0.f);
    s.render(l.data(), r.data(), 512);
    for (float v : l) CHECK(v == 0.0f);
    // attack begins in the first sample: no lookahead / latency
    s.noteOn(69, 1.0f);
    s.render(l.data(), r.data(), 64);
    float early = 0; for (int i = 0; i < 64; ++i) early = std::max(early, std::fabs(l[size_t(i)]));
    CHECK(early > 0.0f);
}

TEST(synth_steals_voices_beyond_eight) {
    SimpleSynth s; s.prepare(48000.0);
    std::vector<float> l(256, 0.f), r(256, 0.f);
    for (int n = 0; n < 12; ++n) s.noteOn(48 + n, 0.8f);
    s.render(l.data(), r.data(), 256);
    for (float v : l) CHECK(std::isfinite(v));
}

int main() {
    for (auto& t : registry()) {
        int before = g_failures;
        t.fn();
        std::printf("[%s] %s\n", g_failures == before ? " ok " : "FAIL", t.name);
    }
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
