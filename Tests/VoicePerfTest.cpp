// SD-Voice CPU measurement (plain C++, no JUCE dependency).
//
// Measures VoiceEngine processing time at 48 kHz / 512-sample
// blocks for several stage configurations (stage-2 plan 4.1).
// The signal is deterministic noise plus 1.8 kHz / 6.5 kHz sines
// so every detector engages. Each configuration runs 5 times and
// the best time is reported, as processing time for 5 s of audio
// and as a percentage of real time (one core). These are VM
// numbers for relative comparison only; the acceptance values on
// the Ryzen 5 7430U are measured in REAPER (plan 4.2) and are
// not decided here, so this test always passes.
#include "VoiceEngine.h"
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 512;
constexpr int kSamples = 512 * 468; // 239,616 = 4.992 s at 48 kHz

void fillSignal(std::vector<float>& l, std::vector<float>& r)
{
    uint32_t state = 0x12345678u;
    auto noise = [&state] {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>((state >> 9) & 0x7FFFFFu) / 4194304.0f - 1.0f;
    };
    for (int i = 0; i < kSamples; ++i)
    {
        const double t = static_cast<double>(i) / kSampleRate;
        const float v = 0.15f * noise()
            + 0.10f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 55.0 * t))
            + 0.15f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 1800.0 * t))
            + 0.10f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 6500.0 * t));
        l[static_cast<size_t>(i)] = v;
        r[static_cast<size_t>(i)] = v;
    }
}

double benchMs(const sdvoice::VoiceSettings& settings,
               const std::vector<float>& inL, const std::vector<float>& inR)
{
    double best = 1e30;
    volatile double sink = 0.0;
    for (int run = 0; run < 5; ++run)
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        e.setSettings(settings);
        std::vector<float> l = inL;
        std::vector<float> r = inR;
        const auto t0 = std::chrono::steady_clock::now();
        for (int off = 0; off < kSamples; off += kBlock)
            e.process(l.data() + off, r.data() + off, kBlock);
        const auto t1 = std::chrono::steady_clock::now();
        sink += l[static_cast<size_t>(kSamples / 2)];
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        best = std::min(best, ms);
    }
    (void) sink;
    return best;
}

void report(const char* name, const sdvoice::VoiceSettings& s,
            const std::vector<float>& inL, const std::vector<float>& inR)
{
    const double ms = benchMs(s, inL, inR);
    const double seconds = static_cast<double>(kSamples) / kSampleRate;
    const double pct = ms / (seconds * 1000.0) * 100.0;
    std::cout << "perf " << name << ": " << ms << " ms for " << seconds
              << " s audio (" << pct << "% of one core, VM measurement)\n";
}
} // namespace

int main()
{
    std::vector<float> inL(kSamples), inR(kSamples);
    fillSignal(inL, inR);

    sdvoice::VoiceSettings allOff;
    allOff.deesserOn = false;
    allOff.resonanceOn = false;
    allOff.presenceOn = false;
    allOff.plosiveOn = false;
    allOff.breathOn = false;
    allOff.levelerOn = false;
    report("all-off", allOff, inL, inR);

    sdvoice::VoiceSettings deesserOnly;
    deesserOnly.resonanceOn = false;
    deesserOnly.presenceOn = false;
    deesserOnly.plosiveOn = false;
    deesserOnly.breathOn = false;
    deesserOnly.levelerOn = false;
    report("deesser-only", deesserOnly, inL, inR);

    sdvoice::VoiceSettings resonanceOnly;
    resonanceOnly.deesserOn = false;
    resonanceOnly.presenceOn = false;
    resonanceOnly.plosiveOn = false;
    resonanceOnly.breathOn = false;
    resonanceOnly.levelerOn = false;
    resonanceOnly.resonanceLowAmount = 100.0f;
    resonanceOnly.resonanceMidAmount = 100.0f;
    resonanceOnly.resonanceHighAmount = 100.0f;
    report("resonance-only", resonanceOnly, inL, inR);

    sdvoice::VoiceSettings presenceOnly;
    presenceOnly.deesserOn = false;
    presenceOnly.resonanceOn = false;
    presenceOnly.plosiveOn = false;
    presenceOnly.breathOn = false;
    presenceOnly.levelerOn = false;
    report("presence-only", presenceOnly, inL, inR);

    sdvoice::VoiceSettings all2a; // 2a: de-esser + resonance + presence
    all2a.plosiveOn = false;
    all2a.breathOn = false;
    all2a.levelerOn = false;
    report("all-2a-stages", all2a, inL, inR);

    sdvoice::VoiceSettings all2aLookahead = all2a;
    all2aLookahead.deesserLookaheadMs = 5;
    report("all-2a-stages-lookahead5ms", all2aLookahead, inL, inR);

    sdvoice::VoiceSettings transientOnly;
    transientOnly.deesserOn = false;
    transientOnly.resonanceOn = false;
    transientOnly.presenceOn = false;
    transientOnly.levelerOn = false;
    transientOnly.monoLowOn = true; // plosive / breath on by default
    report("transient-only (mono+plosive+breath)", transientOnly, inL, inR);

    sdvoice::VoiceSettings all2b; // 2b: all2a + transient + mono low
    all2b.monoLowOn = true;
    all2b.levelerOn = false;
    report("all-2b-stages", all2b, inL, inR);

    sdvoice::VoiceSettings all2bLookahead = all2b;
    all2bLookahead.deesserLookaheadMs = 5;
    report("all-2b-stages-lookahead5ms", all2bLookahead, inL, inR);

    // Stage 2c: leveler alone (both modes) and the full chain.
    sdvoice::VoiceSettings levelerOnly;
    levelerOnly.deesserOn = false;
    levelerOnly.resonanceOn = false;
    levelerOnly.presenceOn = false;
    levelerOnly.plosiveOn = false;
    levelerOnly.breathOn = false;
    levelerOnly.levelerStrength = 100.0f;
    report("leveler-only (Vocal)", levelerOnly, inL, inR);

    sdvoice::VoiceSettings levelerFast = levelerOnly;
    levelerFast.levelerMode = 1;
    report("leveler-only (Fast)", levelerFast, inL, inR);

    sdvoice::VoiceSettings all2c; // full chain, defaults + mono low
    all2c.monoLowOn = true;
    report("all-2c-stages (full chain)", all2c, inL, inR);

    sdvoice::VoiceSettings all2cLookahead = all2c;
    all2cLookahead.deesserLookaheadMs = 5;
    report("all-2c-stages-lookahead5ms", all2cLookahead, inL, inR);

    // Full chain on silence (detectors idle).
    std::vector<float> silL(kSamples, 0.0f), silR(kSamples, 0.0f);
    report("all-2c-stages (silence)", all2c, silL, silR);

    std::cout << "VoicePerfTest: DONE (VM measurement, no threshold)\n";
    return 0;
}
