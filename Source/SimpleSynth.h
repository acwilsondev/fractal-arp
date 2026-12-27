// SimpleSynth.h - 8-voice poly synth and soft clipper. Dry only: no delay, reverb or tail. No JUCE dependency.
// All memory is allocated in prepare(); process/noteOn/noteOff never allocate.
#pragma once

#include <algorithm>
#include <cmath>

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
        const float releaseCoef = std::exp(-1.0f / (0.02f * sr_));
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

inline float softClip(float x) noexcept {
    return std::tanh(x);
}

}  // namespace fractal
