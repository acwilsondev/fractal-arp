// FractalEngine.h - header-only, allocation-free fractal arpeggio engine.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fractal {

constexpr int kMaxDepth = 4;
constexpr int kBeatsPerBar = 4;
constexpr int kMaxNodesPerBeat = 31;
constexpr int kMaxLeavesPerBar = 64;
constexpr int kTicksPerBar = 64;
constexpr int kTicksPerBeat = 16;
constexpr int kMaxArpNotes = 32;

enum class NoteMode : uint8_t { Standard, Restart, Resume };
enum class ArpDir : uint8_t { Up, Down, UpDown, Random };

struct TreeNode {
    bool isSplit = false;
    bool manualOverride = false;
    int depth = 0;
    int startTick64 = 0;
    int durationTicks64 = 16;
    int leftChildIdx = -1;
    int rightChildIdx = -1;
};

struct LeafEvent {
    int startTick64 = 0;
    int durationTicks64 = 16;
    int depth = 0;
    int midiNote = 60;
    float velocity = 0.85f;
    float gateRatio = 0.82f;
};

struct LeafSchedule {
    LeafEvent leaves[kMaxLeavesPerBar];
    int count = 0;
};

struct NoteParams {
    const int* arpNotes = nullptr;
    int arpLen = 0;
    NoteMode mode = NoteMode::Standard;
    float baseVelocity = 0.85f;
    float baseGate = 0.82f;
    bool octaveShift = false;
};

// ---------------------------------------------------------------- PRNG
class Xorshift64Star {
public:
    explicit Xorshift64Star(uint64_t seed = 1) noexcept { reseed(seed); }
    void reseed(uint64_t seed) noexcept {
        // splitmix scramble so adjacent seeds diverge; state must be non-zero
        uint64_t z = seed + 0x9E3779B97F4A7C15ull;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        state_ = z != 0 ? z : 0x2545F4914F6CDD1Dull;
    }
    uint64_t next() noexcept {
        state_ ^= state_ >> 12;
        state_ ^= state_ << 25;
        state_ ^= state_ >> 27;
        return state_ * 0x2545F4914F6CDD1Dull;
    }
    float nextFloat() noexcept { return float(next() >> 40) * (1.0f / 16777216.0f); }  // [0,1)

private:
    uint64_t state_ = 1;
};

// ---------------------------------------------------------------- tree
// Four fixed full binary trees (one per beat), 31 nodes each, heap-indexed:
// children of i are 2i+1 / 2i+2. isSplit selects which part of the full tree is active.
class FractalTree {
public:
    FractalTree() noexcept {
        for (int b = 0; b < kBeatsPerBar; ++b) initBeat(b);
    }

    void generate(uint64_t barSeed, float splitProb01, float probDecay) noexcept {
        Xorshift64Star rng(barSeed);
        for (int b = 0; b < kBeatsPerBar; ++b) roll(b, 0, rng, splitProb01, probDecay);
    }

    // Force a split (down to 1/64). Sticky across generate().
    void forceSplit(int beat, int idx) noexcept {
        if (!valid(beat, idx)) return;
        TreeNode& n = nodes_[beat][idx];
        if (n.depth >= kMaxDepth) return;
        n.isSplit = true;
        n.manualOverride = true;
    }

    // Collapse a node into a single leaf; stays collapsed across generate().
    void collapse(int beat, int idx) noexcept {
        if (!valid(beat, idx)) return;
        clearSubtree(beat, idx);
        nodes_[beat][idx].manualOverride = true;
    }

    // Return a whole beat to unedited state (re-rolled by next generate()).
    void resetBeat(int beat) noexcept {
        if (beat < 0 || beat >= kBeatsPerBar) return;
        clearSubtree(beat, 0);
        nodes_[beat][0].manualOverride = false;
        for (int i = 0; i < kMaxNodesPerBeat; ++i) nodes_[beat][i].manualOverride = false;
    }

    int leftChild(int beat, int idx) const noexcept { return valid(beat, idx) ? nodes_[beat][idx].leftChildIdx : -1; }
    int rightChild(int beat, int idx) const noexcept { return valid(beat, idx) ? nodes_[beat][idx].rightChildIdx : -1; }
    const TreeNode& node(int beat, int idx) const noexcept { return nodes_[beat][idx]; }

    // Flatten to a time-ordered leaf schedule and assign notes per note mode.
    void compile(const NoteParams& p, LeafSchedule& out) const noexcept {
        out.count = 0;
        int cursor = 0;
        for (int b = 0; b < kBeatsPerBar; ++b) visit(b, 0, p, cursor, out);
    }

private:
    static bool valid(int beat, int idx) noexcept {
        return beat >= 0 && beat < kBeatsPerBar && idx >= 0 && idx < kMaxNodesPerBeat;
    }

    void initBeat(int b) noexcept {
        // Iterative heap init: node i has depth floor(log2(i+1)).
        for (int i = 0; i < kMaxNodesPerBeat; ++i) {
            TreeNode& n = nodes_[b][i];
            int depth = 0;
            for (int v = i + 1; v > 1; v >>= 1) ++depth;
            n.depth = depth;
            n.durationTicks64 = kTicksPerBeat >> depth;
            n.isSplit = false;
            n.manualOverride = false;
            const bool canSplit = depth < kMaxDepth;
            n.leftChildIdx = canSplit ? 2 * i + 1 : -1;
            n.rightChildIdx = canSplit ? 2 * i + 2 : -1;
        }
        // start ticks: left child = parent start, right = parent start + child duration
        nodes_[b][0].startTick64 = b * kTicksPerBeat;
        for (int i = 0; i < kMaxNodesPerBeat; ++i) {
            const TreeNode& n = nodes_[b][i];
            if (n.leftChildIdx < 0) continue;
            nodes_[b][n.leftChildIdx].startTick64 = n.startTick64;
            nodes_[b][n.rightChildIdx].startTick64 = n.startTick64 + n.durationTicks64 / 2;
        }
    }

    void clearSubtree(int beat, int idx) noexcept {
        TreeNode& n = nodes_[beat][idx];
        n.isSplit = false;
        n.manualOverride = false;
        if (n.leftChildIdx >= 0) {
            clearSubtree(beat, n.leftChildIdx);
            clearSubtree(beat, n.rightChildIdx);
        }
    }

    // Recursion depth <= kMaxDepth, no allocation. Draws one random number per visited
    // node (even if overridden) so a node's roll depends only on its visit order.
    void roll(int beat, int idx, Xorshift64Star& rng, float p, float decay) noexcept {
        TreeNode& n = nodes_[beat][idx];
        const float r = rng.nextFloat();
        if (!n.manualOverride) {
            const float pEff = p * std::pow(decay, float(n.depth));
            n.isSplit = n.depth < kMaxDepth && r < pEff;
        }
        if (n.isSplit && n.depth < kMaxDepth) {
            roll(beat, n.leftChildIdx, rng, p, decay);
            roll(beat, n.rightChildIdx, rng, p, decay);
        }
    }

    static int arpNote(const NoteParams& p, int cursor) noexcept {
        if (p.arpNotes == nullptr || p.arpLen <= 0) return 60;
        return p.arpNotes[cursor % p.arpLen];
    }

    // cursor semantics per mode:
    //  Standard: one global cursor.
    //  Restart : cursor reset to 0 whenever an internal node is split, before its left child.
    //  Resume  : a split node spawns a substream starting at its stream position i; the
    //            parent's own stream advances to i+1 once the subdivision completes.
    void visit(int beat, int idx, const NoteParams& p, int& cursor, LeafSchedule& out) const noexcept {
        const TreeNode& n = nodes_[beat][idx];
        if (n.isSplit && n.depth < kMaxDepth) {
            if (p.mode == NoteMode::Restart) {
                cursor = 0;
                visit(beat, n.leftChildIdx, p, cursor, out);
                visit(beat, n.rightChildIdx, p, cursor, out);
            } else if (p.mode == NoteMode::Resume) {
                int local = cursor;
                visit(beat, n.leftChildIdx, p, local, out);
                visit(beat, n.rightChildIdx, p, local, out);
                cursor += 1;
            } else {
                visit(beat, n.leftChildIdx, p, cursor, out);
                visit(beat, n.rightChildIdx, p, cursor, out);
            }
            return;
        }
        if (out.count >= kMaxLeavesPerBar) return;
        LeafEvent& l = out.leaves[out.count++];
        l.startTick64 = n.startTick64;
        l.durationTicks64 = n.durationTicks64;
        l.depth = n.depth;
        int note = arpNote(p, cursor);
        ++cursor;
        if (p.octaveShift && n.depth > 1) note += 12 * std::min(n.depth - 1, 2);
        l.midiNote = std::clamp(note, 0, 127);
        l.velocity = std::clamp(p.baseVelocity * std::pow(0.84f, float(n.depth)), 0.15f, 1.0f);
        l.gateRatio = std::clamp(p.baseGate * std::pow(0.92f, float(n.depth)), 0.25f, 0.95f);
    }

    TreeNode nodes_[kBeatsPerBar][kMaxNodesPerBeat];
};

// Heap index (within its beat's tree) of the node that starts at startTick64 with the given depth.
inline int nodeIndexFor(int startTick64, int depth) noexcept {
    const int local = startTick64 % kTicksPerBeat;
    return ((1 << depth) - 1) + local / (kTicksPerBeat >> depth);
}
inline int parentIndex(int idx) noexcept { return idx <= 0 ? -1 : (idx - 1) / 2; }

// ---------------------------------------------------------------- arp patterns
constexpr int kNumChordPresets = 6;  // index 6 ("Custom MIDI In") is supplied by the host

inline const int* chordPreset(int index, int& len) noexcept {
    static const int dm9[] = {50, 53, 57, 60, 64};
    static const int dm7[] = {50, 53, 57, 60};
    static const int dDorian[] = {50, 52, 53, 55, 57, 59, 60, 62};
    static const int fmaj9[] = {53, 57, 60, 64, 67};
    static const int am7[] = {57, 60, 64, 67};
    static const int ePhrygian[] = {52, 53, 55, 57, 59, 60, 62, 64};
    struct P { const int* n; int len; };
    static const P presets[kNumChordPresets] = {
        {dm9, 5}, {dm7, 4}, {dDorian, 8}, {fmaj9, 5}, {am7, 4}, {ePhrygian, 8}};
    index = std::clamp(index, 0, kNumChordPresets - 1);
    len = presets[index].len;
    return presets[index].n;
}

// chord must be ascending. Returns the number of notes written to out (<= kMaxArpNotes).
inline int buildArpSequence(const int* chord, int n, ArpDir dir, uint64_t seed, int* out) noexcept {
    n = std::clamp(n, 0, kMaxArpNotes / 2);
    if (n == 0) return 0;
    int len = 0;
    switch (dir) {
        case ArpDir::Up:
            for (int i = 0; i < n; ++i) out[len++] = chord[i];
            break;
        case ArpDir::Down:
            for (int i = n - 1; i >= 0; --i) out[len++] = chord[i];
            break;
        case ArpDir::UpDown:
            for (int i = 0; i < n; ++i) out[len++] = chord[i];
            for (int i = n - 2; i >= 1; --i) out[len++] = chord[i];
            break;
        case ArpDir::Random: {
            // Order by a per-note hash of the seed only, so adding/removing a note never reshuffles the others.
            uint64_t keys[kMaxArpNotes];
            for (int i = 0; i < n; ++i) {
                Xorshift64Star h(seed * 0x9E3779B97F4A7C15ull + uint64_t(chord[i]) + 1u);
                keys[len] = h.next();
                out[len++] = chord[i];
            }
            for (int i = 1; i < len; ++i) {   // insertion sort by key
                const uint64_t k = keys[i]; const int v = out[i]; int j = i - 1;
                while (j >= 0 && keys[j] > k) { keys[j + 1] = keys[j]; out[j + 1] = out[j]; --j; }
                keys[j + 1] = k; out[j + 1] = v;
            }
            break;
        }
    }
    return len;
}

// ---------------------------------------------------------------- timing
inline double samplesPerTick64(double sampleRate, double bpm) noexcept {
    return sampleRate * 60.0 / (bpm * 16.0);
}

// Emits note-on/off for a stream of monotonic tick windows (absolute ticks; bar = 64 ticks).
// emit(double tickOffsetFromWindowStart, bool isOn, int note, float velocity)
class NoteScheduler {
public:
    template <typename Emit>
    void process(double startTick, double lenTicks, const LeafSchedule& sch, Emit&& emit) noexcept {
        const double end = startTick + lenTicks;
        // note-offs due in this window
        for (int i = 0; i < kMaxPending; ++i) {
            Pending& p = pending_[i];
            if (p.active && p.offTick < end) {
                emit(std::max(0.0, p.offTick - startTick), false, p.note, 0.0f);
                p.active = false;
            }
        }
        const long firstBar = long(std::floor(startTick / kTicksPerBar));
        const long lastBar = long(std::floor((end - 1e-9) / kTicksPerBar));
        for (long bar = firstBar; bar <= lastBar; ++bar) {
            for (int i = 0; i < sch.count; ++i) {
                const LeafEvent& l = sch.leaves[i];
                const double t = double(bar) * kTicksPerBar + l.startTick64;
                if (t < startTick || t >= end) continue;
                for (auto& p : pending_)
                    if (p.active && p.offTick <= t) {
                        emit(std::max(0.0, p.offTick - startTick), false, p.note, 0.0f);
                        p.active = false;
                    }
                // retrigger of a still-held same note: release first
                for (auto& p : pending_)
                    if (p.active && p.note == l.midiNote) {
                        emit(t - startTick, false, p.note, 0.0f);
                        p.active = false;
                    }
                emit(t - startTick, true, l.midiNote, l.velocity);
                const double off = t + std::max(0.05, double(l.durationTicks64) * double(l.gateRatio));
                store(l.midiNote, off);
            }
        }
        // offs that fall inside this same window (short notes)
        for (auto& p : pending_) {
            if (p.active && p.offTick < end) {
                emit(std::max(0.0, p.offTick - startTick), false, p.note, 0.0f);
                p.active = false;
            }
        }
    }

    // Release everything currently held (transport stop / jump). Offsets are 0.
    template <typename Emit>
    void flush(Emit&& emit) noexcept {
        for (auto& p : pending_)
            if (p.active) { emit(0.0, false, p.note, 0.0f); p.active = false; }
    }

private:
    static constexpr int kMaxPending = 128;
    struct Pending { bool active = false; int note = 0; double offTick = 0.0; };

    void store(int note, double off) noexcept {
        for (auto& p : pending_)
            if (!p.active) { p = {true, note, off}; return; }
        pending_[0] = {true, note, off};  // pool exhausted (cannot happen: <=64 leaves/bar)
    }

    Pending pending_[kMaxPending];
};

}  // namespace fractal
