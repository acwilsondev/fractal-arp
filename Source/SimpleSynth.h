// SimpleSynth.h - 8-voice poly synth, ping-pong shimmer delay, soft clipper. No JUCE dependency.
// All memory is allocated in prepare(); process/noteOn/noteOff never allocate.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace fractal {

class SimpleSynth {
public:
    static constexpr int kVoices = 8;

    void prepare(double sampleRate) {
        sr_ = float(sampleRate);
        for (auto& v : voices_) v = Voice{};
        age_ = 0;
    }

    void noteOn(int note, float velocity) noexcept {
        Voice* v = nullptr;
        for (auto& c : voices_) if (c.stage == Stage::Idle) { v = &c; break; }
        if (!v) {  // steal oldest
            v = &voices_[0];
            for (auto& c : voices_) if (c.age < v->age) v = &c;
        }
        v->note = note;
        v->vel = std::clamp(velocity, 0.0f, 1.0f);
        v->freq = 440.0f * std::pow(2.0f, float(note - 69) / 12.0f);
        v->phTri = 0.0f; v->phSaw = 0.25f;
        v->stage = Stage::Attack;
        v->age = ++age_;
        v->lp = 0.0f;
    }

    void noteOff(int note) noexcept {
        for (auto& v : voices_)
            if (v.note == note && v.stage != Stage::Idle && v.stage != Stage::Release) v.stage = Stage::Release;
    }

    void allNotesOff() noexcept {
        for (auto& v : voices_) if (v.stage != Stage::Idle) v.stage = Stage::Release;
    }

    // Adds mono voice output into left/right.
    void render(float* left, float* right, int numSamples) noexcept {
        const float attackInc = 1.0f / (0.003f * sr_);
        const float decayCoef = std::exp(-1.0f / (0.35f * sr_));
        const float releaseCoef = std::exp(-1.0f / (0.12f * sr_));
        for (auto& v : voices_) {
            if (v.stage == Stage::Idle) continue;
            const float incTri = v.freq / sr_;
            const float incSaw = v.freq * 1.007f / sr_;
            for (int i = 0; i < numSamples; ++i) {
                switch (v.stage) {
                    case Stage::Attack:
                        v.env += attackInc;
                        if (v.env >= 1.0f) { v.env = 1.0f; v.stage = Stage::Decay; }
                        break;
                    case Stage::Decay: v.env = v.env * decayCoef + 0.0f; v.env = std::max(v.env, 0.0f);
                        if (v.env < 0.0005f) v.stage = Stage::Release; break;
                    case Stage::Release:
                        v.env *= releaseCoef;
                        if (v.env < 0.0001f) { v.env = 0.0f; v.stage = Stage::Idle; }
                        break;
                    case Stage::Idle: break;
                }
                if (v.stage == Stage::Idle) break;
                v.phTri += incTri; if (v.phTri >= 1.0f) v.phTri -= 1.0f;
                v.phSaw += incSaw; if (v.phSaw >= 1.0f) v.phSaw -= 1.0f;
                const float tri = 4.0f * std::fabs(v.phTri - 0.5f) - 1.0f;
                const float saw = 2.0f * v.phSaw - 1.0f;
                const float osc = 0.6f * tri + 0.35f * saw;
                // velocity-sensitive LPF whose cutoff follows the envelope
                const float cutoff = std::min(sr_ * 0.45f, 300.0f + v.vel * 5000.0f * v.env + 800.0f * v.env);
                const float g = 1.0f - std::exp(-6.2831853f * cutoff / sr_);
                v.lp += g * (osc - v.lp);
                const float s = v.lp * v.env * (0.25f + 0.55f * v.vel) * 0.35f;
                left[i] += s; right[i] += s;
            }
        }
    }

private:
    enum class Stage { Idle, Attack, Decay, Release };
    struct Voice {
        Stage stage = Stage::Idle;
        int note = -1;
        unsigned long long age = 0;
        float vel = 0, freq = 440, env = 0, phTri = 0, phSaw = 0, lp = 0;
    };
    Voice voices_[kVoices];
    float sr_ = 44100.0f;
    unsigned long long age_ = 0;
};

// Ping-pong delay: left tap at dotted eighth, right tap at quarter, damped feedback,
// with a +12 st pitch-shifted (two crossfading grains) component fed into the feedback path.
class ShimmerDelay {
public:
    void prepare(double sampleRate, int /*maxBlock*/) {
        sr_ = float(sampleRate);
        maxDelay_ = int(sr_ * 2.5f) + 8;   // up to quarter note at 40 BPM = 1.5 s
        bufL_.assign(size_t(maxDelay_), 0.0f);
        bufR_.assign(size_t(maxDelay_), 0.0f);
        grainLen_ = int(sr_ * 0.08f);
        shiftBuf_.assign(size_t(grainLen_ * 2), 0.0f);
        reset();
    }

    void reset() noexcept {
        std::fill(bufL_.begin(), bufL_.end(), 0.0f);
        std::fill(bufR_.begin(), bufR_.end(), 0.0f);
        std::fill(shiftBuf_.begin(), shiftBuf_.end(), 0.0f);
        w_ = 0; sw_ = 0; grainPhase_ = 0.0f; dampL_ = dampR_ = 0.0f;
    }

    void setTempo(double bpm) noexcept {
        const float beat = float(60.0 / std::max(bpm, 1.0)) * sr_;
        delayL_ = std::min(beat * 0.75f, float(maxDelay_ - 4));  // 3/16 note
        delayR_ = std::min(beat, float(maxDelay_ - 4));          // quarter
    }

    void setShimmer(bool on) noexcept { shimmer_ = on; }

    void process(float* left, float* right, int numSamples) noexcept {
        const float feedback = 0.45f, wet = 0.35f, shimmerAmt = shimmer_ ? 0.3f : 0.0f;
        const float dampG = 1.0f - std::exp(-6.2831853f * 4500.0f / sr_);
        for (int i = 0; i < numSamples; ++i) {
            const float tapL = read(bufL_, delayL_);
            const float tapR = read(bufR_, delayR_);
            dampL_ += dampG * (tapL - dampL_);
            dampR_ += dampG * (tapR - dampR_);
            const float up = shimmerAmt > 0.0f ? shiftUp(0.5f * (dampL_ + dampR_)) : 0.0f;
            const float inL = left[i], inR = right[i];
            // ping-pong: feed mono-ish input to L line, cross-feed taps
            bufL_[size_t(w_)] = softLimit(0.5f * (inL + inR) + feedback * dampR_ + shimmerAmt * up);
            bufR_[size_t(w_)] = softLimit(0.5f * (inL + inR) + feedback * dampL_ + shimmerAmt * up * 0.5f);
            left[i] = inL + wet * tapL;
            right[i] = inR + wet * tapR;
            if (++w_ >= maxDelay_) w_ = 0;
        }
    }

private:
    static float softLimit(float x) noexcept { return std::tanh(x); }

    float read(const std::vector<float>& b, float delay) const noexcept {
        float pos = float(w_) - delay;
        while (pos < 0.0f) pos += float(maxDelay_);
        const int i0 = int(pos);
        const int i1 = (i0 + 1) % maxDelay_;
        const float f = pos - float(i0);
        return b[size_t(i0)] * (1.0f - f) + b[size_t(i1)] * f;
    }

    // Octave-up via two read heads moving at 2x through a short ring, triangular crossfade.
    float shiftUp(float in) noexcept {
        const int n = grainLen_;
        shiftBuf_[size_t(sw_)] = in;
        grainPhase_ += 1.0f;                       // head advances 2 per sample, write 1 => delay shrinks by 1
        if (grainPhase_ >= float(n)) grainPhase_ -= float(n);
        const float d0 = float(n) - grainPhase_;   // delay in samples, 0..n
        float d1 = d0 + float(n) * 0.5f;
        if (d1 > float(n)) d1 -= float(n);
        const float w0 = 1.0f - std::fabs(2.0f * d0 / float(n) - 1.0f);
        const float w1 = 1.0f - std::fabs(2.0f * d1 / float(n) - 1.0f);
        const float out = tap(d0) * w0 + tap(d1) * w1;
        if (++sw_ >= n * 2) sw_ = 0;
        return out;
    }

    float tap(float delay) const noexcept {
        const int size = grainLen_ * 2;
        float pos = float(sw_) - delay;
        while (pos < 0.0f) pos += float(size);
        const int i0 = int(pos) % size;
        const int i1 = (i0 + 1) % size;
        const float f = pos - std::floor(pos);
        return shiftBuf_[size_t(i0)] * (1.0f - f) + shiftBuf_[size_t(i1)] * f;
    }

    std::vector<float> bufL_, bufR_, shiftBuf_;
    float sr_ = 44100.0f, delayL_ = 1000.0f, delayR_ = 1500.0f, dampL_ = 0, dampR_ = 0, grainPhase_ = 0;
    int maxDelay_ = 1, w_ = 0, sw_ = 0, grainLen_ = 1;
    bool shimmer_ = true;
};

inline float softClip(float x) noexcept {
    return std::tanh(x);
}

}  // namespace fractal
