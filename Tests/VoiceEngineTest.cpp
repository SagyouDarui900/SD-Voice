// SD-Voice VoiceEngine tests (plain C++, no JUCE dependency).
// Covers the spec v2 section 8.1 test criteria for all stages
// (de-esser, resonance suppression, presence, mono low, plosive,
// breath, RMS leveler): bit identity, Delta residual (steady
// state, stage-internal definition), integer latency (incl.
// 192 kHz), relative-detection regression, resonance band
// attenuation / leakage / release / stereo link, presence
// leakage, leveler correction range / BPM response / Spill Hold
// / initialisation / stereo link, non-finite and DC input
// guards, silence, lookahead crossfade, engine reset /
// delay-ring feed.
#include "VoiceEngine.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

#define CHECK(cond)                                                                         \
    do                                                                                      \
    {                                                                                         \
        if (!(cond))                                                                        \
        {                                                                                     \
            std::cerr << "FAILED: " << #cond << " at line " << __LINE__ << std::endl;       \
            std::exit(1);                                                                   \
        }                                                                                     \
    } while (false)

namespace
{
constexpr double kSampleRate = 44100.0;
constexpr int kBlock = 512;
constexpr double kPi = 3.141592653589793;

float peakOf(const std::vector<float>& l, const std::vector<float>& r,
             size_t from = 0)
{
    float p = 0.0f;
    for (size_t i = from; i < l.size(); ++i)
        p = std::max(p, std::max(std::abs(l[i]), std::abs(r[i])));
    return p;
}

float maxAbsDiff(const std::vector<float>& a, const std::vector<float>& b,
                 size_t from = 0)
{
    float m = 0.0f;
    for (size_t i = from; i < a.size(); ++i)
        m = std::max(m, std::abs(a[i] - b[i]));
    return m;
}

// 3-group GR from the 5-band API: Low = max(bands 0, 1),
// Mid = band 2, High = max(bands 3, 4). The old 3-band
// getResonanceGrDb() was removed with review item 3.8-(6).
float resGroupGr(const sdvoice::VoiceEngine& e, int group)
{
    if (group == 0)
        return std::max(e.getResonanceBandGrDb(0), e.getResonanceBandGrDb(1));
    if (group == 1)
        return e.getResonanceBandGrDb(2);
    return std::max(e.getResonanceBandGrDb(3), e.getResonanceBandGrDb(4));
}

void fillSine(std::vector<float>& l, std::vector<float>& r, float amp,
              double freq, double sampleRate)
{
    for (size_t i = 0; i < l.size(); ++i)
    {
        const float v = amp * static_cast<float>(
            std::sin(2.0 * kPi * freq * static_cast<double>(i) / sampleRate));
        l[i] = v;
        r[i] = v;
    }
}

// Sum of sines (freq, amp) pairs, same on both channels.
void fillSineSum(std::vector<float>& l, std::vector<float>& r,
                 const std::vector<std::pair<double, float>>& comps,
                 double sampleRate)
{
    for (size_t i = 0; i < l.size(); ++i)
    {
        double v = 0.0;
        for (auto& c : comps)
            v += c.second * std::sin(2.0 * kPi * c.first
                                     * static_cast<double>(i) / sampleRate);
        l[i] = static_cast<float>(v);
        r[i] = static_cast<float>(v);
    }
}

// Vowel-like harmonic stack (220 Hz fundamental, 1/k amplitudes)
// plus a sibilant sine at 6.5 kHz. vowelRms / sibRms set the two
// component levels; the whole signal is then scaled to targetRms.
void fillVowelPlusSibilant(std::vector<float>& l, std::vector<float>& r,
                           float vowelRms, float sibRms, double sampleRate)
{
    const double f0 = 220.0;
    for (size_t i = 0; i < l.size(); ++i)
    {
        double v = 0.0;
        for (int k = 1; k <= 8; ++k)
            v += (1.0 / k) * std::sin(2.0 * kPi * f0 * k
                                      * static_cast<double>(i) / sampleRate);
        // Normalise the harmonic stack to unit RMS (sum 1/k^2 = 1.5274).
        v /= std::sqrt(1.5274);
        const double s = std::sin(2.0 * kPi * 6500.0
                                  * static_cast<double>(i) / sampleRate);
        const float x = static_cast<float>(v * vowelRms + s * sibRms);
        l[i] = x;
        r[i] = x;
    }
}

// Amplitude of one sinusoidal component (Goertzel). The window is
// one second (sampleRate samples) and all test frequencies are
// integer Hz, so components are orthogonal over the window.
double componentAmplitude(const std::vector<float>& x, double freq,
                          double sampleRate, size_t from)
{
    const size_t count = static_cast<size_t>(sampleRate);
    double re = 0.0, im = 0.0;
    for (size_t i = 0; i < count; ++i)
    {
        const double ph = 2.0 * kPi * freq * static_cast<double>(i) / sampleRate;
        re += x[from + i] * std::cos(ph);
        im -= x[from + i] * std::sin(ph);
    }
    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(count);
}

double componentGainDb(const std::vector<float>& out, double freq,
                       double inAmp, double sampleRate, size_t from)
{
    const double a = componentAmplitude(out, freq, sampleRate, from);
    return 20.0 * std::log10(std::max(a, 1e-12) / inAmp);
}

void processAll(sdvoice::VoiceEngine& e, std::vector<float>& l,
                std::vector<float>& r)
{
    for (size_t off = 0; off < l.size(); off += static_cast<size_t>(kBlock))
    {
        const int n = static_cast<int>(
            std::min(static_cast<size_t>(kBlock), l.size() - off));
        e.process(l.data() + off, r.data() + off, n);
    }
}

// Settings with only the de-esser stage active (stage-1 tests).
sdvoice::VoiceSettings deesserOnlySettings()
{
    sdvoice::VoiceSettings s;
    s.resonanceOn = false;
    s.presenceOn = false;
    s.levelerOn = false;
    return s;
}

// Settings with only the stage-2b stages active (mono low /
// plosive / breath at their defaults; mono low off by default).
sdvoice::VoiceSettings transientOnlySettings()
{
    sdvoice::VoiceSettings s;
    s.deesserOn = false;
    s.resonanceOn = false;
    s.presenceOn = false;
    s.levelerOn = false;
    return s;
}

// Harmonic vowel stack (1/k amplitudes), same on both channels.
void fillVowel(std::vector<float>& l, std::vector<float>& r, double f0,
               float rms, double sampleRate, int harmonics = 20)
{
    double norm = 0.0;
    for (int k = 1; k <= harmonics; ++k)
        norm += 1.0 / (k * k);
    norm = std::sqrt(norm);
    for (size_t i = 0; i < l.size(); ++i)
    {
        double v = 0.0;
        for (int k = 1; k <= harmonics; ++k)
            v += (1.0 / k) * std::sin(2.0 * kPi * f0 * k
                                      * static_cast<double>(i) / sampleRate);
        const float x = static_cast<float>(v / norm * rms * std::sqrt(2.0));
        l[i] = x;
        r[i] = x;
    }
}

// Deterministic white noise (LCG), shaped by a first difference
// so the spectrum rises with frequency (breath / sibilant like).
// The result is scaled to the requested RMS.
void fillHfNoise(std::vector<float>& l, std::vector<float>& r, float rms,
                 uint32_t seed = 0x12345678u)
{
    uint32_t state = seed;
    auto white = [&state] {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>((state >> 9) & 0x7FFFFFu) / 4194304.0f - 1.0f;
    };
    float prev = 0.0f;
    double sumSq = 0.0;
    for (size_t i = 0; i < l.size(); ++i)
    {
        const float w = white();
        const float v = w - prev;
        prev = w;
        l[i] = v;
        r[i] = v;
        sumSq += static_cast<double>(v) * v;
    }
    const float cur = static_cast<float>(std::sqrt(sumSq / static_cast<double>(l.size())));
    const float scale = (cur > 0.0f) ? rms / cur : 0.0f;
    for (size_t i = 0; i < l.size(); ++i)
    {
        l[i] *= scale;
        r[i] *= scale;
    }
}

// Multiply by an envelope: silence until startSec, attack with
// time constant attackTauSec to 1.0, hold until holdEndSec, then
// release with time constant releaseTauSec.
void applyEnvelope(std::vector<float>& l, std::vector<float>& r,
                   double startSec, double attackTauSec, double holdEndSec,
                   double releaseTauSec, double sampleRate)
{
    for (size_t i = 0; i < l.size(); ++i)
    {
        const double t = static_cast<double>(i) / sampleRate;
        double env = 0.0;
        if (t >= startSec && t < holdEndSec)
            env = 1.0 - std::exp(-(t - startSec) / attackTauSec);
        else if (t >= holdEndSec)
        {
            const double atHold = 1.0 - std::exp(-(holdEndSec - startSec) / attackTauSec);
            env = atHold * std::exp(-(t - holdEndSec) / releaseTauSec);
        }
        l[i] = static_cast<float>(l[i] * env);
        r[i] = static_cast<float>(r[i] * env);
    }
}

// Plosive burst train: 55 Hz decaying pulses (tau 25 ms),
// starting at startSec, repeated every intervalSec.
void fillBurstTrain(std::vector<float>& l, std::vector<float>& r,
                    double startSec, double intervalSec, float amp,
                    double sampleRate)
{
    std::fill(l.begin(), l.end(), 0.0f);
    std::fill(r.begin(), r.end(), 0.0f);
    for (size_t i = 0; i < l.size(); ++i)
    {
        const double t = static_cast<double>(i) / sampleRate;
        if (t < startSec)
            continue;
        const double tb = std::fmod(t - startSec, intervalSec);
        const float v = amp * static_cast<float>(
            std::sin(2.0 * kPi * 55.0 * tb) * std::exp(-tb / 0.025));
        l[i] = v;
        r[i] = v;
    }
}

// Process in small blocks, tracking the maximum of a GR getter.
template <typename Getter>
float maxGrOverRun(sdvoice::VoiceEngine& e, std::vector<float>& l,
                   std::vector<float>& r, Getter getter, int block = 64)
{
    float m = 0.0f;
    for (size_t off = 0; off < l.size(); off += static_cast<size_t>(block))
    {
        const int n = static_cast<int>(
            std::min(static_cast<size_t>(block), l.size() - off));
        e.process(l.data() + off, r.data() + off, n);
        m = std::max(m, getter(e));
    }
    return m;
}

double windowRms(const std::vector<float>& x, size_t from, size_t count)
{
    double sum = 0.0;
    for (size_t i = 0; i < count; ++i)
        sum += static_cast<double>(x[from + i]) * x[from + i];
    return std::sqrt(sum / static_cast<double>(count));
}

// Miniature replica of the engine's plosive feature extraction
// (LF LP4 120 Hz + HP 20 Hz, MF 300 Hz..3 kHz, 5 ms RMS, 25 ms
// crest RMS, peak follower), used to print and assert the
// LF-MF ratio / crest separation between vowel and burst with
// the engine's own definitions.
struct PlosiveFeatures
{
    double maxRatioDb = -120.0;
    double maxCrestDb = -120.0;
    double steadyRatioDb = -120.0;
    double steadyCrestDb = -120.0;
};

PlosiveFeatures measurePlosiveFeatures(const std::vector<float>& x,
                                       double sampleRate)
{
    struct Bq
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double process(double v)
        {
            const double y = b0 * v + z1;
            z1 = b1 * v - a1 * y + z2;
            z2 = b2 * v - a2 * y;
            return y;
        }
    };
    auto lp = [&](double f, double q) {
        Bq b;
        const double w = 2.0 * kPi * f / sampleRate;
        const double al = std::sin(w) / (2.0 * q);
        const double a0 = 1.0 + al;
        b.b0 = (1.0 - std::cos(w)) / 2.0 / a0;
        b.b1 = (1.0 - std::cos(w)) / a0;
        b.b2 = b.b0;
        b.a1 = -2.0 * std::cos(w) / a0;
        b.a2 = (1.0 - al) / a0;
        return b;
    };
    auto hp = [&](double f, double q) {
        Bq b;
        const double w = 2.0 * kPi * f / sampleRate;
        const double al = std::sin(w) / (2.0 * q);
        const double a0 = 1.0 + al;
        b.b0 = (1.0 + std::cos(w)) / 2.0 / a0;
        b.b1 = -(1.0 + std::cos(w)) / a0;
        b.b2 = b.b0;
        b.a1 = -2.0 * std::cos(w) / a0;
        b.a2 = (1.0 - al) / a0;
        return b;
    };
    Bq lp1 = lp(120.0, 0.541196100146447), lp2 = lp(120.0, 1.306562964876376);
    Bq hp20 = hp(20.0, 0.7071067811865476);
    Bq mfHp = hp(300.0, 0.7071067811865476), mfLp = lp(3000.0, 0.7071067811865476);
    const double aRms = 1.0 - std::exp(-1.0 / (sampleRate * 0.005));
    const double aCrest = 1.0 - std::exp(-1.0 / (sampleRate * 0.025));
    const double aPkA = 1.0 - std::exp(-1.0 / (sampleRate * 0.0005));
    const double aPkR = 1.0 - std::exp(-1.0 / (sampleRate * 0.080));
    double lfSq = 0, mfSq = 0, crestSq = 0, peak = 0;
    PlosiveFeatures out;
    const size_t steadyFrom = x.size() > static_cast<size_t>(sampleRate)
        ? x.size() - static_cast<size_t>(sampleRate) : 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double lf = hp20.process(lp2.process(lp1.process(x[i])));
        const double mf = mfLp.process(mfHp.process(x[i]));
        lfSq += (lf * lf - lfSq) * aRms;
        mfSq += (mf * mf - mfSq) * aRms;
        crestSq += (lf * lf - crestSq) * aCrest;
        const double a = std::abs(lf);
        peak += (a - peak) * ((a > peak) ? aPkA : aPkR);
        if (lfSq > 1e-12 && mfSq > 1e-20 && crestSq > 1e-20)
        {
            const double ratio = 10.0 * std::log10(lfSq / mfSq);
            const double crest = 20.0 * std::log10(std::max(peak, 1e-12))
                - 10.0 * std::log10(crestSq);
            out.maxRatioDb = std::max(out.maxRatioDb, ratio);
            out.maxCrestDb = std::max(out.maxCrestDb, crest);
            if (i >= steadyFrom)
            {
                out.steadyRatioDb = ratio;
                out.steadyCrestDb = crest;
            }
        }
    }
    return out;
}

void testLookaheadSamples()
{
    CHECK(sdvoice::lookaheadSamplesFor(44100.0, 0) == 0);
    CHECK(sdvoice::lookaheadSamplesFor(44100.0, 3) == 132);
    CHECK(sdvoice::lookaheadSamplesFor(44100.0, 5) == 220);
    CHECK(sdvoice::lookaheadSamplesFor(48000.0, 3) == 144);
    CHECK(sdvoice::lookaheadSamplesFor(48000.0, 5) == 240);
    CHECK(sdvoice::lookaheadSamplesFor(96000.0, 3) == 288);
    CHECK(sdvoice::lookaheadSamplesFor(96000.0, 5) == 480);
    CHECK(sdvoice::lookaheadSamplesFor(176400.0, 3) == 529);
    CHECK(sdvoice::lookaheadSamplesFor(176400.0, 5) == 882);
    CHECK(sdvoice::lookaheadSamplesFor(192000.0, 3) == 576);
    CHECK(sdvoice::lookaheadSamplesFor(192000.0, 5) == 960);
    CHECK(sdvoice::delayRingCapacityFor(44100.0) == 512);
    CHECK(sdvoice::delayRingCapacityFor(96000.0) == 512);
    CHECK(sdvoice::delayRingCapacityFor(176400.0) == 1024);
    CHECK(sdvoice::delayRingCapacityFor(192000.0) == 1024);
    std::cout << "lookaheadSamples: 44.1k 5ms=220, 48k 5ms=240, 96k 5ms=480, "
                 "176.4k 5ms=882, 192k 5ms=960; ring 192k=1024\n";
}

void testBitIdentityAllOff()
{
    // All modules off: bit identity at Mix 0% and at Mix 100%
    // (every stage runs identity coefficients).
    for (float mix : { 0.0f, 100.0f })
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s;
        s.levelerOn = false;
        s.deesserOn = false;
        s.resonanceOn = false;
        s.presenceOn = false;
        s.plosiveOn = false;
        s.breathOn = false;
        s.mix = mix;
        e.setSettings(s);

        std::vector<float> l(88200), r(88200); // 2 s
        fillSine(l, r, 0.5f, 1000.0, kSampleRate);
        const std::vector<float> inL = l, inR = r;
        processAll(e, l, r);
        const float d = std::max(maxAbsDiff(l, inL), maxAbsDiff(r, inR));
        std::cout << "bitIdentityAllOff (mix " << mix << "%): max|out-in| = " << d << "\n";
        CHECK(d == 0.0f);
    }
}

void testBitIdentityDeesserOnSettled()
{
    // De-esser On, sub-threshold steady input: once the detector has
    // settled (GR = 0), the peaking filter is identity and the
    // output is bit-identical. The settled tail is measured because
    // the detector RMS starts at zero and can briefly engage on the
    // first milliseconds of any signal.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    e.setSettings(deesserOnlySettings()); // defaults: de-esser on, mix 100%

    std::vector<float> l(88200), r(88200);
    fillSine(l, r, 0.1f, 1000.0, kSampleRate); // -20 dBFS
    const std::vector<float> inL = l, inR = r;
    processAll(e, l, r);
    const size_t tail = 44100; // last 1 s
    const float d = std::max(maxAbsDiff(l, inL, tail), maxAbsDiff(r, inR, tail));
    std::cout << "bitIdentityDeesserOnSettled: max|out-in| (last 1s) = " << d
              << ", GR = " << e.getGainReductionDb() << " dB\n";
    CHECK(d == 0.0f);
    CHECK(e.getGainReductionDb() == 0.0f);
}

void testMixZero()
{
    // Mix 0% returns the raw input exactly, even with a sibilant
    // signal that engages the de-esser on the wet path and with
    // resonance / presence active.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s; // all stages on
    s.mix = 0.0f;
    e.setSettings(s);

    std::vector<float> l(88200), r(88200);
    fillSine(l, r, 0.25f, 6500.0, kSampleRate);
    const std::vector<float> inL = l, inR = r;
    processAll(e, l, r);
    const float d = std::max(maxAbsDiff(l, inL), maxAbsDiff(r, inR));
    std::cout << "mixZero: max|out-in| = " << d << "\n";
    CHECK(d == 0.0f);
}

void testDeltaResidual()
{
    // Spec 8.1: Deesser On, GR = 0 dB, steady sub-threshold input,
    // Delta On -> output peak below -100 dBFS. Steady state is
    // measured (the last 1 s of a 2 s run); the coefficient
    // smoothing transient at the start is excluded by the spec.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = deesserOnlySettings();
    s.deesserDelta = true;
    e.setSettings(s);

    std::vector<float> l(88200), r(88200);
    fillSine(l, r, 0.1f, 1000.0, kSampleRate); // -20 dBFS, sub-threshold
    processAll(e, l, r);
    const float p = peakOf(l, r, 44100);
    std::cout << "deltaResidual: peak (last 1s) = " << p
              << " (" << 20.0f * std::log10(std::max(p, 1e-9f)) << " dBFS)\n";
    CHECK(p < 1e-5f); // -100 dBFS
    CHECK(e.getGainReductionDb() == 0.0f);
}

void testDeltaResidualPresenceOn()
{
    // Delta is the de-esser stage-internal difference, so the
    // residual stays below -100 dBFS with presence (+4 dB) and
    // resonance active (stage-2 plan 3.1 test 9). The resonance
    // threshold is set to 0 dB so the 1 kHz test sine (mid-band
    // ratio about -4 dB) stays sub-threshold.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s; // all stages on
    s.deesserDelta = true;
    s.presenceGainDb = 4.0f;
    s.resonanceThresholdDb = 0.0f;
    e.setSettings(s);

    std::vector<float> l(88200), r(88200);
    fillSine(l, r, 0.1f, 1000.0, kSampleRate);
    processAll(e, l, r);
    const float p = peakOf(l, r, 44100);
    std::cout << "deltaResidualPresenceOn: peak (last 1s) = " << p
              << ", resGR mid = " << resGroupGr(e, 1) << " dB\n";
    CHECK(p < 1e-5f);
    CHECK(e.getGainReductionDb() == 0.0f);
    CHECK(resGroupGr(e, 1) == 0.0f);
}

void testDeltaStageInternal()
{
    // With GR engaged, the Delta output must be identical whether
    // presence is on (+4 dB) or off: presence and resonance never
    // enter the Delta path.
    auto runDelta = [](bool presenceOn) {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s;
        s.deesserDelta = true;
        s.presenceOn = presenceOn;
        s.presenceGainDb = 4.0f;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        fillVowelPlusSibilant(l, r, 0.1f, 0.1f / std::sqrt(3.0f), kSampleRate);
        processAll(e, l, r);
        return l;
    };
    const auto withPresence = runDelta(true);
    const auto withoutPresence = runDelta(false);
    const float d = maxAbsDiff(withPresence, withoutPresence);
    std::cout << "deltaStageInternal: max|delta(presence on) - delta(off)| = " << d
              << ", delta peak = " << peakOf(withPresence, withPresence) << "\n";
    CHECK(d == 0.0f);
    CHECK(peakOf(withPresence, withPresence) > 0.001f); // GR engaged, delta non-empty
}

void testDeltaOffWithDeesserOff()
{
    // Deesser Off disables Delta: the raw input comes out (spec 5.3).
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = deesserOnlySettings();
    s.deesserOn = false;
    s.deesserDelta = true;
    e.setSettings(s);

    std::vector<float> l(88200), r(88200);
    fillSine(l, r, 0.25f, 1000.0, kSampleRate);
    const std::vector<float> inL = l, inR = r;
    processAll(e, l, r);
    const float d = std::max(maxAbsDiff(l, inL, 44100), maxAbsDiff(r, inR, 44100));
    std::cout << "deltaOffWithDeesserOff: max|out-in| (last 1s) = " << d << "\n";
    CHECK(d == 0.0f);
}

void testLatencyImpulse(double sampleRate, int lookaheadMs, int expected)
{
    sdvoice::VoiceEngine e;
    e.prepare(sampleRate, kBlock);
    sdvoice::VoiceSettings s = deesserOnlySettings();
    s.deesserOn = false; // identity filter: the impulse passes unchanged
    s.deesserLookaheadMs = lookaheadMs;
    e.setSettings(s);
    CHECK(e.getLatencySamples() == expected);

    // Pre-roll silence first: setSettings() starts the 5 ms
    // lookahead-change crossfade, and the impulse must be measured
    // after it completes. At 192 kHz the fade (960 samples) is
    // longer than a 3 ms delay (576), so without the pre-roll the
    // old (zero-delay) tap still carries ~0.89 of the impulse and
    // the peak lands at the un-delayed position.
    std::vector<float> silence(4096, 0.0f), silenceR(4096, 0.0f);
    processAll(e, silence, silenceR);

    std::vector<float> l(4096, 0.0f), r(4096, 0.0f);
    l[100] = 1.0f;
    r[100] = 1.0f;
    processAll(e, l, r);
    int peakPos = -1;
    float peak = 0.0f;
    for (size_t i = 0; i < l.size(); ++i)
    {
        if (std::abs(l[i]) > peak) { peak = std::abs(l[i]); peakPos = static_cast<int>(i); }
    }
    std::cout << "latencyImpulse: " << sampleRate << " Hz, " << lookaheadMs
              << " ms -> peak at " << peakPos << " (expected "
              << (100 + expected) << "), peak=" << peak << "\n";
    CHECK(peakPos == 100 + expected);
    CHECK(peak == 1.0f);
}

void testLatency()
{
    testLatencyImpulse(44100.0, 0, 0);
    testLatencyImpulse(44100.0, 3, 132);
    testLatencyImpulse(44100.0, 5, 220);
    testLatencyImpulse(48000.0, 3, 144);
    testLatencyImpulse(48000.0, 5, 240);
    testLatencyImpulse(96000.0, 5, 480);
    testLatencyImpulse(176400.0, 5, 882);
    testLatencyImpulse(192000.0, 3, 576);
    testLatencyImpulse(192000.0, 5, 960);
}

void testRelativeDetection()
{
    // Spec 8.1: the same HF-BB ratio at -32 dBFS (whisper) and
    // -6 dBFS (shout) must give GR within +/-1 dB, and a vowel alone
    // must not trigger the de-esser.
    auto grForLevel = [](float scale) {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        e.setSettings(deesserOnlySettings()); // sens 40% -> threshold -12 dB
        std::vector<float> l(88200), r(88200);
        fillVowelPlusSibilant(l, r, 0.1f, 0.1f / std::sqrt(3.0f), kSampleRate);
        for (auto& v : l) v *= scale;
        for (auto& v : r) v *= scale;
        processAll(e, l, r);
        return e.getGainReductionDb();
    };

    // Whisper: total RMS about -32 dBFS; shout: about -6 dBFS.
    // Base signal RMS is about sqrt(0.1^2 + 0.0577^2) = 0.1155.
    const float grWhisper = grForLevel(0.0251f / 0.1155f);
    const float grShout = grForLevel(0.5012f / 0.1155f);
    std::cout << "relativeDetection: GR whisper(-32dBFS)=" << grWhisper
              << " dB, GR shout(-6dBFS)=" << grShout
              << " dB, diff=" << std::abs(grWhisper - grShout) << " dB\n";
    CHECK(std::abs(grWhisper - grShout) <= 1.0f);
    CHECK(grWhisper > 1.0f); // it does detect the sibilant at both levels

    // Vowel alone (no sibilant component) must not trigger.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    e.setSettings(deesserOnlySettings());
    std::vector<float> l(88200), r(88200);
    fillVowelPlusSibilant(l, r, 0.25f, 0.0f, kSampleRate);
    processAll(e, l, r);
    std::cout << "relativeDetection: GR vowel-only=" << e.getGainReductionDb() << " dB\n";
    CHECK(e.getGainReductionDb() < 0.1f);
}

void testSibilantReduction()
{
    // A pure 6.5 kHz sine at -12 dBFS is (almost) pure HF: the
    // detector must engage strongly.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    e.setSettings(deesserOnlySettings());

    std::vector<float> l(88200), r(88200);
    fillSine(l, r, 0.25f, 6500.0, kSampleRate);
    processAll(e, l, r);
    const float gr = e.getGainReductionDb();
    std::cout << "sibilantReduction: GR=" << gr << " dB (expected ~6 dB max)\n";
    CHECK(gr > 3.0f);
    CHECK(gr <= 6.0f + 1e-4f);
}

void testResonanceBandAttenuation()
{
    // Stage-2 plan 3.1 test 1 / spec 8.1: a band driven to -8 dB
    // GR attenuates its centre by -8.0 +/- 0.5 dB. A pure sine at
    // the band centre gives a band/broadband ratio of about 0 dB,
    // i.e. 12 dB of excess over the -12 dB threshold, so with
    // Amount 100% and Max Reduction 8 dB the GR reaches the cap.
    struct Case { int band; double freq; const char* name; };
    for (auto c : { Case{ 0, 350.0, "low" }, Case{ 1, 1800.0, "mid" }, Case{ 2, 11000.0, "high" } })
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s;
        s.levelerOn = false;
        s.deesserOn = false;
        s.presenceOn = false;
        s.resonanceLowAmount = (c.band == 0) ? 100.0f : 0.0f;
        s.resonanceMidAmount = (c.band == 1) ? 100.0f : 0.0f;
        s.resonanceHighAmount = (c.band == 2) ? 100.0f : 0.0f;
        s.resonanceSharpness = 4.0f; // isolate the target band from adjacent interpolated bands
        e.setSettings(s);

        std::vector<float> l(88200), r(88200);
        fillSine(l, r, 0.25f, c.freq, kSampleRate);
        processAll(e, l, r);
        const double gainDb = componentGainDb(l, c.freq, 0.25, kSampleRate, 44100);
        const float gr = resGroupGr(e, c.band);
        std::cout << "resonanceAttenuation " << c.name << ": GR=" << gr
                  << " dB, centre gain=" << gainDb << " dB (expected -8.0 +/- 0.5)\n";
        CHECK(gr > 7.5f);
        CHECK(gainDb > -8.5 && gainDb < -7.5);
    }
}

void testResonanceLeakage()
{
    // Stage-2 plan 3.1 test 2: with the mid band at about -8 dB
    // GR, the 350 Hz and 11 kHz components attenuate by less than
    // 1 dB (Q = 1.0 provisional value; RBJ response at the band
    // edges is about -0.35 dB / -0.16 dB at -8 dB centre gain).
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s;
        s.levelerOn = false;
    s.deesserOn = false;
    s.presenceOn = false;
    s.resonanceLowAmount = 0.0f;
    s.resonanceMidAmount = 100.0f;
    s.resonanceHighAmount = 0.0f;
    e.setSettings(s);

    std::vector<float> l(88200), r(88200);
    fillSineSum(l, r, { { 350.0, 0.15f }, { 1800.0, 0.15f }, { 11000.0, 0.15f } },
                kSampleRate);
    processAll(e, l, r);
    const double g350 = componentGainDb(l, 350.0, 0.15, kSampleRate, 44100);
    const double g1800 = componentGainDb(l, 1800.0, 0.15, kSampleRate, 44100);
    const double g11000 = componentGainDb(l, 11000.0, 0.15, kSampleRate, 44100);
    std::cout << "resonanceLeakage: GRmid=" << resGroupGr(e, 1)
              << " dB, gains 350Hz=" << g350 << " 1800Hz=" << g1800
              << " 11000Hz=" << g11000 << " dB\n";
    CHECK(resGroupGr(e, 1) > 6.0f);
    CHECK(g1800 < -6.0);
    CHECK(g350 > -1.0);
    CHECK(g11000 > -1.0);
}

void testResonanceBitIdentity()
{
    // Amount 0 on every band: identity even for an in-band signal.
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s;
        s.levelerOn = false;
        s.deesserOn = false;
        s.presenceOn = false;
        s.resonanceLowAmount = 0.0f;
        s.resonanceMidAmount = 0.0f;
        s.resonanceHighAmount = 0.0f;
        e.setSettings(s);

        std::vector<float> l(88200), r(88200);
        fillSine(l, r, 0.25f, 1800.0, kSampleRate);
        const std::vector<float> inL = l, inR = r;
        processAll(e, l, r);
        const float d = std::max(maxAbsDiff(l, inL), maxAbsDiff(r, inR));
        std::cout << "resonanceBitIdentity (amount 0): max|out-in| = " << d << "\n";
        CHECK(d == 0.0f);
    }
    // Default amounts with a sub-threshold steady input: settled
    // tail identity. Threshold 0 dB puts the 1 kHz sine (mid-band
    // ratio about -4 dB) below threshold.
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s;
        s.levelerOn = false;
        s.deesserOn = false;
        s.presenceOn = false;
        s.resonanceThresholdDb = 0.0f;
        e.setSettings(s);

        std::vector<float> l(88200), r(88200);
        fillSine(l, r, 0.1f, 1000.0, kSampleRate);
        const std::vector<float> inL = l, inR = r;
        processAll(e, l, r);
        const float d = std::max(maxAbsDiff(l, inL, 44100), maxAbsDiff(r, inR, 44100));
        std::cout << "resonanceBitIdentity (sub-threshold): max|out-in| (last 1s) = " << d
                  << ", GRs=" << resGroupGr(e, 0) << "/" << resGroupGr(e, 1)
                  << "/" << resGroupGr(e, 2) << "\n";
        CHECK(d == 0.0f);
        CHECK(resGroupGr(e, 0) == 0.0f);
        CHECK(resGroupGr(e, 1) == 0.0f);
        CHECK(resGroupGr(e, 2) == 0.0f);
    }
}

void testResonanceRelative()
{
    // Stage-2 plan 3.1 test 4: the same band/broadband ratio at
    // -32 dBFS and -6 dBFS gives GR within +/-1 dB. Signal: 300 Hz
    // (broadband filler) + 1.8 kHz (mid band); base ratio about
    // -8.3 dB, i.e. about 3.7 dB of excess over the -12 dB
    // threshold (below the 8 dB cap at Amount 100%).
    auto grForScale = [](float scale) {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s;
        s.levelerOn = false;
        s.deesserOn = false;
        s.presenceOn = false;
        s.resonanceLowAmount = 0.0f;
        s.resonanceMidAmount = 100.0f;
        s.resonanceHighAmount = 0.0f;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        fillSineSum(l, r, { { 300.0, 0.4f }, { 1800.0, 0.15f } }, kSampleRate);
        for (auto& v : l) v *= scale;
        for (auto& v : r) v *= scale;
        processAll(e, l, r);
        return resGroupGr(e, 1);
    };
    const float baseRms = std::sqrt((0.4f * 0.4f + 0.15f * 0.15f) / 2.0f); // 0.3021
    const float grWhisper = grForScale(0.0251f / baseRms);
    const float grShout = grForScale(0.5012f / baseRms);
    std::cout << "resonanceRelative: GR whisper=" << grWhisper
              << " dB, GR shout=" << grShout
              << " dB, diff=" << std::abs(grWhisper - grShout) << " dB\n";
    CHECK(std::abs(grWhisper - grShout) <= 1.0f);
    CHECK(grWhisper > 2.0f);
}

void testResonanceRelease()
{
    // Stage-2 plan 3.1 test 5: after the input drops below
    // threshold, GR falls to 37% (one time constant) within
    // Resonance Release +/-20%. The switch target is a 300 Hz
    // sine at the same RMS (mid-band ratio about -15.5 dB), so
    // the detection target drops to 0 without the -60 dBFS gate
    // delaying the release.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s;
        s.levelerOn = false;
    s.deesserOn = false;
    s.presenceOn = false;
    s.resonanceLowAmount = 0.0f;
    s.resonanceMidAmount = 100.0f;
    s.resonanceHighAmount = 0.0f;
    s.resonanceReleaseMs = 150.0f;
    e.setSettings(s);

    std::vector<float> l(44100), r(44100);
    fillSine(l, r, 0.25f, 1800.0, kSampleRate);
    processAll(e, l, r);
    const float gr0 = resGroupGr(e, 1);
    CHECK(gr0 > 7.5f);

    std::vector<float> l2(44100), r2(44100);
    fillSine(l2, r2, 0.25f, 300.0, kSampleRate);
    const float target = gr0 * 0.3679f;
    double crossMs = -1.0;
    for (size_t off = 0; off < l2.size(); off += 64)
    {
        e.process(l2.data() + off, r2.data() + off, 64);
        if (resGroupGr(e, 1) <= target)
        {
            crossMs = static_cast<double>(off + 64) / kSampleRate * 1000.0;
            break;
        }
    }
    std::cout << "resonanceRelease: GR0=" << gr0 << " dB, 37% crossing at "
              << crossMs << " ms (expected 150 +/-20%)\n";
    CHECK(crossMs >= 120.0 && crossMs <= 180.0);
}

void testResonanceStereoLink()
{
    // Stage-2 plan 3.1 test 6: detection is stereo-linked. The
    // right channel alone (300 Hz loud + 1.8 kHz quiet, ratio
    // about -20 dB) would not trigger; with the left channel's
    // 1.8 kHz signal the linked detector engages (ratio about
    // -6.4 dB) and the right channel's 1.8 kHz component is
    // attenuated by the same GR.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s;
        s.levelerOn = false;
    s.deesserOn = false;
    s.presenceOn = false;
    s.resonanceLowAmount = 0.0f;
    s.resonanceMidAmount = 100.0f;
    s.resonanceHighAmount = 0.0f;
    e.setSettings(s);

    std::vector<float> l(88200), r(88200);
    for (size_t i = 0; i < l.size(); ++i)
    {
        const double t = static_cast<double>(i) / kSampleRate;
        l[i] = 0.25f * static_cast<float>(std::sin(2.0 * kPi * 1800.0 * t));
        r[i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * 300.0 * t)
                                  + 0.05 * std::sin(2.0 * kPi * 1800.0 * t));
    }
    processAll(e, l, r);
    const float gr = resGroupGr(e, 1);
    const double rGain = componentGainDb(r, 1800.0, 0.05, kSampleRate, 44100);
    std::cout << "resonanceStereoLink: GR=" << gr << " dB, R 1800Hz gain="
              << rGain << " dB\n";
    CHECK(gr > 3.0f);
    CHECK(std::abs(rGain + gr) < 1.0);
}

void testPresenceLeakage()
{
    // Spec 8.1: Presence +4.0 dB (fc 3.5 kHz, Q 1.2) gives
    // +4.0 +/-0.3 dB at 3.5 kHz, < +1.5 dB at 7 kHz and
    // < +0.5 dB at 12 kHz (RBJ values: +0.81 / +0.15 dB).
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s;
        s.levelerOn = false;
    s.deesserOn = false;
    s.resonanceOn = false;
    s.presenceOn = true;
    s.presenceFreqHz = 3500.0f;
    s.presenceGainDb = 4.0f;
    e.setSettings(s);

    auto gainAt = [&](double freq) {
        std::vector<float> l(88200), r(88200);
        fillSine(l, r, 0.25f, freq, kSampleRate);
        processAll(e, l, r);
        return componentGainDb(l, freq, 0.25, kSampleRate, 44100);
    };
    const double g3500 = gainAt(3500.0);
    const double g7000 = gainAt(7000.0);
    const double g12000 = gainAt(12000.0);
    std::cout << "presenceLeakage: 3500Hz=" << g3500 << " dB, 7000Hz=" << g7000
              << " dB, 12000Hz=" << g12000 << " dB\n";
    CHECK(g3500 > 3.7 && g3500 < 4.3);
    CHECK(g7000 < 1.5);
    CHECK(g12000 < 0.5);
}

void testPresenceBitIdentity()
{
    // Gain 0.0 dB and Presence Off both give bit identity.
    for (int variant = 0; variant < 2; ++variant)
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s;
        s.levelerOn = false;
        s.deesserOn = false;
        s.resonanceOn = false;
        s.presenceOn = (variant == 0);
        s.presenceGainDb = (variant == 0) ? 0.0f : 4.0f;
        e.setSettings(s);

        std::vector<float> l(88200), r(88200);
        fillSine(l, r, 0.25f, 3500.0, kSampleRate);
        const std::vector<float> inL = l, inR = r;
        processAll(e, l, r);
        const float d = std::max(maxAbsDiff(l, inL), maxAbsDiff(r, inR));
        std::cout << "presenceBitIdentity (variant " << variant << "): max|out-in| = " << d << "\n";
        CHECK(d == 0.0f);
    }
}

void testAllZeroBitIdentity()
{
    // Stage-2 plan 3.4 integrated condition: every module On with
    // every correction at zero (de-esser sub-threshold steady
    // input, resonance amounts 0, presence gain 0) gives settled
    // bit identity.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s; // all on
    s.resonanceLowAmount = 0.0f;
    s.resonanceMidAmount = 0.0f;
    s.resonanceHighAmount = 0.0f;
    s.presenceGainDb = 0.0f;
    s.plosiveAmount = 0.0f;
    s.breathAmount = 0.0f;
    s.levelerStrength = 0.0f;
    e.setSettings(s);

    std::vector<float> l(88200), r(88200);
    fillSine(l, r, 0.1f, 1000.0, kSampleRate);
    const std::vector<float> inL = l, inR = r;
    processAll(e, l, r);
    const float d = std::max(maxAbsDiff(l, inL, 44100), maxAbsDiff(r, inR, 44100));
    std::cout << "allZeroBitIdentity: max|out-in| (last 1s) = " << d << "\n";
    CHECK(d == 0.0f);
    CHECK(e.getGainReductionDb() == 0.0f);
    CHECK(resGroupGr(e, 0) == 0.0f);
    CHECK(resGroupGr(e, 1) == 0.0f);
    CHECK(resGroupGr(e, 2) == 0.0f);
    CHECK(e.getPlosiveGrDb() == 0.0f);
    CHECK(e.getBreathGrDb() == 0.0f);
    CHECK(e.getLevelerGainDb() == 0.0f);
}

void testNonFiniteGuard()
{
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s;
    e.setSettings(s);

    std::vector<float> l(kBlock, 0.0f), r(kBlock, 0.0f);
    l[10] = std::numeric_limits<float>::quiet_NaN();
    r[20] = std::numeric_limits<float>::infinity();
    l[30] = -std::numeric_limits<float>::infinity();
    e.process(l.data(), r.data(), kBlock);
    for (int i = 0; i < kBlock; ++i)
    {
        CHECK(std::isfinite(l[i]));
        CHECK(std::isfinite(r[i]));
    }
    // The engine must still work afterwards.
    fillSine(l, r, 0.1f, 1000.0, kSampleRate);
    e.process(l.data(), r.data(), kBlock);
    for (int i = 0; i < kBlock; ++i)
    {
        CHECK(std::isfinite(l[i]));
        CHECK(std::isfinite(r[i]));
    }
    std::cout << "nonFiniteGuard: NaN/Inf in -> finite out, engine alive\n";
}

void testDcInput()
{
    // Spec 8.1 tolerance: DC input must not oscillate or blow up.
    // Peaking filters have unity DC gain, so the settled output
    // returns to the DC level.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s; // all stages on
    e.setSettings(s);

    std::vector<float> l(88200, 0.5f), r(88200, 0.5f);
    processAll(e, l, r);
    for (size_t i = 0; i < l.size(); ++i)
    {
        CHECK(std::isfinite(l[i]));
        CHECK(std::isfinite(r[i]));
    }
    float tailDev = 0.0f;
    for (size_t i = 87100; i < l.size(); ++i)
        tailDev = std::max(tailDev, std::abs(l[i] - 0.5f));
    std::cout << "dcInput: peak=" << peakOf(l, r) << ", settled deviation from 0.5 = "
              << tailDev << ", GR=" << e.getGainReductionDb() << " dB\n";
    CHECK(peakOf(l, r) < 1.0f);
    CHECK(tailDev < 0.01f);
}

void testSilence()
{
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s;
    s.deesserLookaheadMs = 5;
    e.setSettings(s);
    std::vector<float> l(88200, 0.0f), r(88200, 0.0f);
    processAll(e, l, r);
    CHECK(peakOf(l, r) == 0.0f);
    CHECK(e.getGainReductionDb() == 0.0f);
    CHECK(resGroupGr(e, 1) == 0.0f);
    CHECK(e.getPlosiveGrDb() == 0.0f);
    CHECK(e.getBreathGrDb() == 0.0f);
    std::cout << "silence: zeros in -> zeros out\n";
}

void testLookaheadChangeCrossfade()
{
    // Switching the lookahead during processing must not click or
    // blow up: the output peak stays within the input peak.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = deesserOnlySettings();
    s.deesserOn = false;
    e.setSettings(s);

    std::vector<float> l(88200), r(88200);
    fillSine(l, r, 0.5f, 1000.0, kSampleRate);
    processAll(e, l, r);
    CHECK(peakOf(l, r) <= 0.5f + 1e-6f);

    s.deesserLookaheadMs = 5;
    e.setSettings(s);
    processAll(e, l, r);
    const float p = peakOf(l, r);
    std::cout << "lookaheadChangeCrossfade: peak after 0->5ms switch = " << p << "\n";
    CHECK(p <= 0.5f + 1e-6f);
    CHECK(e.getLatencySamples() == 220);
}

void testResetClearsState()
{
    // reset() clears GR and delay-line audio: after engaging the
    // de-esser, a reset followed by silence gives exact silence
    // and GR 0 (the processor calls reset() at bypass start).
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = deesserOnlySettings();
    s.deesserLookaheadMs = 5;
    e.setSettings(s);

    std::vector<float> l(44100), r(44100);
    fillSine(l, r, 0.25f, 6500.0, kSampleRate);
    processAll(e, l, r);
    CHECK(e.getGainReductionDb() > 3.0f);

    e.reset();
    std::vector<float> zl(4096, 0.0f), zr(4096, 0.0f);
    processAll(e, zl, zr);
    std::cout << "resetClearsState: peak after reset+silence = " << peakOf(zl, zr)
              << ", GR=" << e.getGainReductionDb() << " dB\n";
    CHECK(peakOf(zl, zr) == 0.0f);
    CHECK(e.getGainReductionDb() == 0.0f);
}

void testFeedDelayOnly()
{
    // feedDelayOnly fills the delay rings without running the
    // detectors: audio fed during bypass emerges after un-bypass
    // (no silence hole), then drains to silence; GR stays 0.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = deesserOnlySettings();
    s.deesserOn = false;
    s.deesserLookaheadMs = 5; // 220 samples
    e.setSettings(s);
    e.reset();

    std::vector<float> l(512), r(512);
    fillSine(l, r, 0.5f, 1000.0, kSampleRate);
    e.feedDelayOnly(l.data(), r.data(), 512);

    std::vector<float> zl(512, 0.0f), zr(512, 0.0f);
    e.process(zl.data(), zr.data(), 512);
    const float headPeak = peakOf(zl, zr, 0);
    float tailPeak = 0.0f;
    for (size_t i = 220; i < zl.size(); ++i)
        tailPeak = std::max(tailPeak, std::abs(zl[i]));
    std::cout << "feedDelayOnly: head peak=" << headPeak
              << ", tail(from 220) peak=" << tailPeak
              << ", GR=" << e.getGainReductionDb() << " dB\n";
    CHECK(headPeak > 0.4f);
    CHECK(tailPeak == 0.0f);
    CHECK(e.getGainReductionDb() == 0.0f);
}

// ---------------------------------------------------------------------------
// Stage 2b: mono low
// ---------------------------------------------------------------------------

void testMonoLowBitIdentityOff()
{
    // Mono Low Off is a complete bypass, also with stereo content.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = transientOnlySettings();
    s.plosiveOn = false;
    s.breathOn = false;
    e.setSettings(s); // monoLowOn defaults to false

    std::vector<float> l(88200), r(88200);
    for (size_t i = 0; i < l.size(); ++i)
    {
        const double t = static_cast<double>(i) / kSampleRate;
        l[i] = 0.3f * static_cast<float>(std::sin(2.0 * kPi * 60.0 * t));
        r[i] = -l[i]; // pure Side at 60 Hz
    }
    const std::vector<float> inL = l, inR = r;
    processAll(e, l, r);
    const float d = std::max(maxAbsDiff(l, inL), maxAbsDiff(r, inR));
    std::cout << "monoLowBitIdentityOff: max|out-in| = " << d << "\n";
    CHECK(d == 0.0f);
}

void testMonoLowSideRemoval()
{
    // Plan 3.2 test 11: 60 Hz pure Side (L = -R) at fc 120 Hz is
    // removed by more than 20 dB (LR4 HP magnitude at 60 Hz is
    // about -24 dB).
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = transientOnlySettings();
    s.plosiveOn = false;
    s.breathOn = false;
    s.monoLowOn = true;
    s.monoLowFreqHz = 120.0f;
    e.setSettings(s);

    std::vector<float> l(88200), r(88200);
    for (size_t i = 0; i < l.size(); ++i)
    {
        const double t = static_cast<double>(i) / kSampleRate;
        l[i] = 0.3f * static_cast<float>(std::sin(2.0 * kPi * 60.0 * t));
        r[i] = -l[i];
    }
    processAll(e, l, r);
    const double gainDb = componentGainDb(l, 60.0, 0.3, kSampleRate, 44100);
    std::cout << "monoLowSideRemoval: 60Hz Side gain=" << gainDb << " dB (expected < -20)\n";
    CHECK(gainDb < -20.0);
}

void testMonoLowFlatness()
{
    // Plan 3.2 test 12: mono input (L = R) keeps its amplitude
    // within +/-0.5 dB across the band with Mono Low On (the
    // Mid path is untouched; Side is zero).
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = transientOnlySettings();
    s.plosiveOn = false;
    s.breathOn = false;
    s.monoLowOn = true;
    e.setSettings(s);

    double worst = 0.0;
    for (double f : { 20.0, 40.0, 60.0, 120.0, 250.0, 1000.0, 5000.0, 12000.0, 20000.0 })
    {
        std::vector<float> l(88200), r(88200);
        fillSine(l, r, 0.25f, f, kSampleRate);
        processAll(e, l, r);
        const double g = componentGainDb(l, f, 0.25, kSampleRate, 44100);
        worst = std::max(worst, std::abs(g));
        std::cout << "monoLowFlatness: " << f << " Hz gain=" << g << " dB\n";
        CHECK(std::abs(g) < 0.5);
    }
    std::cout << "monoLowFlatness: worst |gain| = " << worst << " dB\n";
}

void testMonoLowHighKeep()
{
    // Plan 3.2 test 13: Side content above the crossover (5 kHz)
    // is preserved within +/-0.5 dB.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = transientOnlySettings();
    s.plosiveOn = false;
    s.breathOn = false;
    s.monoLowOn = true;
    e.setSettings(s);

    std::vector<float> l(88200), r(88200);
    for (size_t i = 0; i < l.size(); ++i)
    {
        const double t = static_cast<double>(i) / kSampleRate;
        l[i] = 0.3f * static_cast<float>(std::sin(2.0 * kPi * 5000.0 * t));
        r[i] = -l[i];
    }
    processAll(e, l, r);
    const double gainDb = componentGainDb(l, 5000.0, 0.3, kSampleRate, 44100);
    std::cout << "monoLowHighKeep: 5kHz Side gain=" << gainDb << " dB (expected +/-0.5)\n";
    CHECK(std::abs(gainDb) < 0.5);
}

void testMonoLowFreqEffect()
{
    // Plan 3.2 test 14: 100 Hz Side is kept at fc 40 Hz and
    // removed at fc 200 Hz.
    auto gainAt = [](float fc) {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = transientOnlySettings();
        s.plosiveOn = false;
        s.breathOn = false;
        s.monoLowOn = true;
        s.monoLowFreqHz = fc;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        for (size_t i = 0; i < l.size(); ++i)
        {
            const double t = static_cast<double>(i) / kSampleRate;
            l[i] = 0.3f * static_cast<float>(std::sin(2.0 * kPi * 100.0 * t));
            r[i] = -l[i];
        }
        processAll(e, l, r);
        return componentGainDb(l, 100.0, 0.3, kSampleRate, 44100);
    };
    const double g40 = gainAt(40.0f);
    const double g200 = gainAt(200.0f);
    std::cout << "monoLowFreqEffect: 100Hz Side gain fc40=" << g40
              << " dB, fc200=" << g200 << " dB\n";
    CHECK(g40 > -0.5);
    CHECK(g200 < -20.0);
}

// ---------------------------------------------------------------------------
// Stage 2b: plosive
// ---------------------------------------------------------------------------

void testPlosiveFeatures()
{
    // Feature separation with the engine's own definitions
    // (plan 2.2 provisional thresholds: ratio 12 dB, crest 8 dB).
    // The review's synthetic values were vowel ratio +1.9 dB /
    // crest 4.6 dB and burst +25.9 dB / 11.2 dB; the absolute
    // numbers depend on the measurement windows, the separation
    // is what the gate relies on.
    std::vector<float> vowel(88200), vr(88200);
    fillVowel(vowel, vr, 100.0, 0.2f, kSampleRate);
    const auto vf = measurePlosiveFeatures(vowel, kSampleRate);

    std::vector<float> burst(88200), br(88200);
    fillBurstTrain(burst, br, 0.2, 0.4, 0.9f, kSampleRate);
    const auto bf = measurePlosiveFeatures(burst, kSampleRate);

    std::cout << "plosiveFeatures: vowel steady ratio=" << vf.steadyRatioDb
              << " dB crest=" << vf.steadyCrestDb << " dB; burst max ratio="
              << bf.maxRatioDb << " dB max crest=" << bf.maxCrestDb << " dB\n";
    CHECK(vf.steadyRatioDb < 12.0);
    CHECK(vf.steadyCrestDb < 8.0);
    CHECK(bf.maxRatioDb > 12.0);
    CHECK(bf.maxCrestDb > 8.0);
}

void testPlosiveDetection()
{
    // Plan 3.2 test 1: a low-frequency burst train engages the
    // plosive GR (cap 12 dB at Amount 100%, 3.6 dB at the
    // default 30%).
    for (float amount : { 100.0f, 30.0f })
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = transientOnlySettings();
        s.plosiveAmount = amount;
        e.setSettings(s);

        std::vector<float> l(88200), r(88200);
        fillBurstTrain(l, r, 0.2, 0.4, 0.9f, kSampleRate);
        const float maxGr = maxGrOverRun(e, l, r,
            [](sdvoice::VoiceEngine& eng) { return eng.getPlosiveGrDb(); });
        std::cout << "plosiveDetection (amount " << amount << "%): max GR="
                  << maxGr << " dB\n";
        CHECK(maxGr > (amount >= 100.0f ? 6.0f : 3.0f));
    }
}

void testPlosiveNoFalseTrigger()
{
    // Plan 3.2 test 2 / spec 8.1: male 100 Hz and 220 Hz vowels
    // (steady and with an onset from silence) never engage the
    // plosive GR beyond 0.1 dB.
    struct Case { double f0; bool onset; const char* name; };
    for (auto c : { Case{ 100.0, false, "100Hz steady" },
                    Case{ 220.0, false, "220Hz steady" },
                    Case{ 100.0, true, "100Hz onset" } })
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = transientOnlySettings();
        s.plosiveAmount = 100.0f; // worst case for false triggering
        e.setSettings(s);

        std::vector<float> l(88200), r(88200);
        fillVowel(l, r, c.f0, 0.2f, kSampleRate);
        if (c.onset)
            applyEnvelope(l, r, 0.3, 0.015, 2.0, 0.05, kSampleRate);
        const float maxGr = maxGrOverRun(e, l, r,
            [](sdvoice::VoiceEngine& eng) { return eng.getPlosiveGrDb(); });
        std::cout << "plosiveNoFalseTrigger (" << c.name << "): max GR="
                  << maxGr << " dB (expected < 0.1)\n";
        CHECK(maxGr < 0.1f);
    }
}

void testPlosiveBandLimit()
{
    // Plan 3.2 test 3: with the plosive GR engaged by bursts, a
    // 2.5 kHz component changes by less than 0.5 dB (the
    // reduction is confined to the low band).
    auto gain25k = [](bool plosiveOn) {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = transientOnlySettings();
        s.plosiveOn = plosiveOn;
        s.plosiveAmount = 100.0f;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        fillBurstTrain(l, r, 0.2, 0.4, 0.9f, kSampleRate);
        for (size_t i = 0; i < l.size(); ++i)
        {
            const float v = 0.15f * static_cast<float>(
                std::sin(2.0 * kPi * 2500.0 * static_cast<double>(i) / kSampleRate));
            l[i] += v;
            r[i] += v;
        }
        processAll(e, l, r);
        return componentGainDb(l, 2500.0, 0.15, kSampleRate, 44100);
    };
    const double gOn = gain25k(true);
    const double gOff = gain25k(false);
    std::cout << "plosiveBandLimit: 2.5kHz gain on=" << gOn << " dB, off=" << gOff
              << " dB, diff=" << std::abs(gOn - gOff) << " dB\n";
    CHECK(std::abs(gOn - gOff) < 0.5);
}

void testPlosiveLowAttenuation()
{
    // Verify that the low-shelf actually attenuates the 55 Hz
    // burst energy (an uncompensated LP4 subtraction would boost
    // 55 Hz / 120 Hz due to phase rotation). Because detection is
    // undelayed (5 ms RMS + 2 ms confirm + 1 ms attack), the first
    // ~7 ms of a decaying 25 ms burst carries substantial energy
    // before full GR arrives; check both the full burst (< -1.5 dB)
    // and the post-attack window (+15..+65 ms, < -6 dB).
    auto runBurstRms = [](bool plosiveOn, double startSec, double durSec) {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = transientOnlySettings();
        s.plosiveOn = plosiveOn;
        s.plosiveAmount = 100.0f;
        s.breathOn = false;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        fillBurstTrain(l, r, 0.2, 0.4, 0.9f, kSampleRate);
        for (size_t off = 0; off < l.size(); off += 64)
        {
            const int n = static_cast<int>(
                std::min(static_cast<size_t>(64), l.size() - off));
            e.process(l.data() + off, r.data() + off, n);
        }
        const size_t from = static_cast<size_t>(startSec * kSampleRate);
        const size_t count = static_cast<size_t>(durSec * kSampleRate);
        return windowRms(l, from, count);
    };
    const double fullOff = runBurstRms(false, 1.4, 0.1);
    const double fullOn = runBurstRms(true, 1.4, 0.1);
    const double fullDiffDb = 20.0 * std::log10(std::max(fullOn, 1e-12) / std::max(fullOff, 1e-12));
    const double bodyOff = runBurstRms(false, 1.415, 0.05);
    const double bodyOn = runBurstRms(true, 1.415, 0.05);
    const double bodyDiffDb = 20.0 * std::log10(std::max(bodyOn, 1e-12) / std::max(bodyOff, 1e-12));
    std::cout << "plosiveLowAttenuation: full burst=" << fullDiffDb
              << " dB (expected < -1.5), post-attack=" << bodyDiffDb
              << " dB (expected < -6.0)\n";
    CHECK(fullDiffDb < -1.5);
    CHECK(bodyDiffDb < -6.0);
}

void testPlosiveBitIdentity()
{
    // Plan 3.2 test 4: Plosive Off and Amount 0 are bit-exact
    // even on burst material, except for the engine's denormal
    // flush: inputs below 1e-18 (-360 dBFS) are flushed to 0 by
    // design (stage 1), and a sine zero crossing can land there
    // (the 55 Hz burst crosses sin(pi) with a residue of ~8e-20).
    // Any difference is therefore at most 1e-18.
    for (int variant = 0; variant < 2; ++variant)
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = transientOnlySettings();
        s.plosiveOn = (variant == 1);
        s.plosiveAmount = (variant == 1) ? 0.0f : 100.0f;
        s.breathOn = false;
        e.setSettings(s);

        std::vector<float> l(88200), r(88200);
        fillBurstTrain(l, r, 0.2, 0.4, 0.9f, kSampleRate);
        const std::vector<float> inL = l, inR = r;
        processAll(e, l, r);
        const float d = std::max(maxAbsDiff(l, inL), maxAbsDiff(r, inR));
        std::cout << "plosiveBitIdentity (variant " << variant << "): max|out-in| = " << d << "\n";
        CHECK(d <= 1e-18f);
    }
}

// ---------------------------------------------------------------------------
// Stage 2b: breath
// ---------------------------------------------------------------------------

// Breath test signal: HF noise with a gentle envelope, starting
// at 0.2 s. The attack time constant matters: the breath rise
// condition (fast vs slow broadband RMS) stays above its 5 dB
// bound while the envelope is still rising steeply, so a 40 ms
// attack delays the candidate start to ~75 ms and attenuation
// to ~125 ms; a 10 ms attack (still 20x slower than a 0.5 ms
// sibilant onset) starts the candidate at ~43 ms.
void fillBreathSegment(std::vector<float>& l, std::vector<float>& r,
                       double holdEndSec, float rms = 0.01f,
                       double attackTauSec = 0.040)
{
    fillHfNoise(l, r, rms);
    applyEnvelope(l, r, 0.2, attackTauSec, holdEndSec, 0.030, kSampleRate);
}

void testBreathDetection()
{
    // Plan 3.2 test 5: a 200 ms synthetic breath (HF-dominant,
    // low level, 10 ms attack) is untreated for the first ~45 ms
    // of the candidate hold (gain exactly 0 dB at 25 ms) and
    // attenuated once the state machine engages. Timing budget,
    // measured with the engine's own detector: the fast/slow rise
    // ratio starts at ~12 dB (the slow envelope starts from zero)
    // and falls below the 5 dB bound at ~52 ms into the segment,
    // the 45 ms candidate timer then runs (audit fix 2026-12-22:
    // was 50 ms), and the 20 ms attack brings the GR up, so the
    // GR passes 3 dB at ~100 ms and is ~11 dB at 150 ms. A 100 ms
    // breath with a slow attack is therefore barely attenuated;
    // that is a property of the spec's rise condition, to be
    // checked by listening.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = transientOnlySettings();
    s.breathAmount = 100.0f;
    e.setSettings(s);

    std::vector<float> l(44100), r(44100); // 1 s
    fillBreathSegment(l, r, 0.4, 0.01f, 0.010); // breath 0.2..0.4 s, 10 ms attack
    const std::vector<float> inL = l;

    const size_t start = static_cast<size_t>(0.2 * kSampleRate);
    const size_t at25 = start + static_cast<size_t>(0.025 * kSampleRate);
    const size_t at150 = start + static_cast<size_t>(0.150 * kSampleRate);
    float grAt150 = 0.0f;
    bool grCaptured = false;
    for (size_t off = 0; off < l.size(); off += 64)
    {
        const int n = static_cast<int>(
            std::min(static_cast<size_t>(64), l.size() - off));
        e.process(l.data() + off, r.data() + off, n);
        if (!grCaptured && off + 64 >= at150)
        {
            grAt150 = e.getBreathGrDb();
            grCaptured = true;
        }
    }
    float earlyDiff = 0.0f;
    for (size_t i = start; i < at25; ++i)
        earlyDiff = std::max(earlyDiff, std::abs(l[i] - inL[i]));
    const double inRms = windowRms(inL, at150 - 220, 441);
    const double outRms = windowRms(l, at150 - 220, 441);
    const double gainDb = 20.0 * std::log10(std::max(outRms, 1e-12) / inRms);
    std::cout << "breathDetection: max|out-in| in first 25ms=" << earlyDiff
              << ", GR at 150ms=" << grAt150 << " dB, window gain=" << gainDb << " dB\n";
    CHECK(earlyDiff == 0.0f);       // first 45 ms untreated (25 ms inside it)
    CHECK(grAt150 > 3.0f);          // attenuated by 150 ms
    CHECK(gainDb < -3.0);
}

void testBreathLeadingEdge()
{
    // Audit fix 2026-12-22 (P0): the candidate hold is 45 ms
    // (was 50 ms) and the breath gain is applied to the delayed
    // tap, so the de-esser lookahead is shared. With 5 ms
    // lookahead the attenuation reaches the output ~40 ms after
    // the candidate starts. Regression: on the old code the GR
    // is still exactly 0 dB at 100 ms into the segment (candidate
    // ~52 ms + 50 ms hold = ~102 ms); on the fixed code it is
    // already several dB. The 25 ms check keeps the early
    // untreated interval (the rise condition itself takes
    // ~52 ms for this signal). 45 ms is the shortest hold that
    // keeps the no-false-trigger guard: an 80 ms sibilant is a
    // candidate for ~40 ms (its rise condition takes ~40 ms,
    // measured with debug prints), so a 35 ms hold would falsely
    // attenuate it (verified by testBreathNoFalseTrigger failing
    // with 20 ms and 35 ms holds and passing with 45 ms).
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = transientOnlySettings();
    s.breathAmount = 100.0f;
    s.deesserLookaheadMs = 5;
    e.setSettings(s);

    std::vector<float> l(44100), r(44100); // 1 s
    fillBreathSegment(l, r, 0.4, 0.01f, 0.010); // breath 0.2..0.4 s, 10 ms attack
    const std::vector<float> inL = l;

    const size_t start = static_cast<size_t>(0.2 * kSampleRate);
    const size_t at25 = start + static_cast<size_t>(0.025 * kSampleRate);
    const size_t at80 = start + static_cast<size_t>(0.080 * kSampleRate);
    const size_t at100 = start + static_cast<size_t>(0.100 * kSampleRate);
    float grAt25 = 0.0f, grAt80 = 0.0f, grAt100 = 0.0f;
    bool cap25 = false, cap80 = false, cap100 = false;
    for (size_t off = 0; off < l.size(); off += 64)
    {
        const int n = static_cast<int>(
            std::min(static_cast<size_t>(64), l.size() - off));
        e.process(l.data() + off, r.data() + off, n);
        if (!cap25 && off + 64 >= at25)
        {
            grAt25 = e.getBreathGrDb();
            cap25 = true;
        }
        if (!cap80 && off + 64 >= at80)
        {
            grAt80 = e.getBreathGrDb();
            cap80 = true;
        }
        if (!cap100 && off + 64 >= at100)
        {
            grAt100 = e.getBreathGrDb();
            cap100 = true;
        }
    }
    // Output check (lookahead-aware): the output sample at T is
    // the input sample at T-220 (5 ms lookahead at 44.1 kHz)
    // times the breath gain at T. In the 88..100 ms window (T
    // relative to the segment start) the fixed code already
    // attenuates (gain < 1 from ~87 ms); the old code has gain
    // exactly 1.0 until ~102 ms, so the difference is exactly 0.
    const size_t delay = 220; // lookaheadSamplesFor(44100, 5)
    float winDiff = 0.0f;
    const size_t w0 = start + static_cast<size_t>(0.083 * kSampleRate) + delay;
    const size_t w1 = start + static_cast<size_t>(0.095 * kSampleRate) + delay;
    for (size_t i = w0; i < w1; ++i)
        winDiff = std::max(winDiff, std::abs(l[i] - inL[i - delay]));
    std::cout << "breathLeadingEdge: GR at 25ms=" << grAt25
              << " dB, GR at 80ms=" << grAt80
              << " dB, GR at 100ms=" << grAt100
              << " dB, output diff 88..100ms=" << winDiff << "\n";
    CHECK(grAt25 == 0.0f); // still untreated 25 ms in
    CHECK(grAt80 == 0.0f); // still untreated 80 ms in (hold is 45 ms)
    CHECK(grAt100 > 1.0f); // engaged well before the old ~102 ms
    CHECK(winDiff > 1e-4f); // attenuation reaches the output early
}

void testBreathAutoRecovery()
{
    // Plan 3.2 test 6: a 1 s breath segment engages, then
    // auto-recovers after 500 ms of continuous candidate state
    // (GR back below 1 dB by 900 ms into the segment; the
    // release is a 100 ms exponential, so 850 ms is still ~1.3 dB).
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = transientOnlySettings();
    s.breathAmount = 100.0f;
    e.setSettings(s);

    std::vector<float> l(66150), r(66150); // 1.5 s
    fillBreathSegment(l, r, 1.2);          // breath 0.2..1.2 s

    const size_t start = static_cast<size_t>(0.2 * kSampleRate);
    float grAt300 = 0.0f, grAt900 = 0.0f, maxGr = 0.0f;
    bool cap300 = false, cap900 = false;
    for (size_t off = 0; off < l.size(); off += 64)
    {
        const int n = static_cast<int>(
            std::min(static_cast<size_t>(64), l.size() - off));
        e.process(l.data() + off, r.data() + off, n);
        maxGr = std::max(maxGr, e.getBreathGrDb());
        if (!cap300 && off + 64 >= start + static_cast<size_t>(0.300 * kSampleRate))
        {
            grAt300 = e.getBreathGrDb();
            cap300 = true;
        }
        if (!cap900 && off + 64 >= start + static_cast<size_t>(0.900 * kSampleRate))
        {
            grAt900 = e.getBreathGrDb();
            cap900 = true;
        }
    }
    std::cout << "breathAutoRecovery: max GR=" << maxGr << " dB, GR at 300ms="
              << grAt300 << " dB, GR at 900ms=" << grAt900 << " dB\n";
    CHECK(grAt300 > 6.0f);
    CHECK(grAt900 < 1.0f);
    CHECK(maxGr <= 12.0f + 1e-4f);
}

void testBreathNoFalseTrigger()
{
    // Plan 3.2 test 7: breath must not engage on (a) an abrupt
    // 80 ms sibilant-like burst, (b) a vowel alone, (c) loud HF
    // noise that fails the relative-level condition, and (d) a
    // weak [sh]-like signal (HF noise + harmonics) whose voiced
    // band energy breaks the non-voiced gate.
    auto runMax = [](std::vector<float>& l, std::vector<float>& r) {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = transientOnlySettings();
        s.breathAmount = 100.0f;
        e.setSettings(s);
        return maxGrOverRun(e, l, r,
            [](sdvoice::VoiceEngine& eng) { return eng.getBreathGrDb(); });
    };

    // (a) Abrupt sibilant: rectangular 80 ms HF noise at -20 dBFS.
    {
        std::vector<float> l(44100), r(44100);
        fillHfNoise(l, r, 0.1f);
        applyEnvelope(l, r, 0.2, 0.0005, 0.28, 0.0005, kSampleRate);
        const float m = runMax(l, r);
        std::cout << "breathNoFalseTrigger (80ms sibilant): max GR=" << m << " dB\n";
        CHECK(m < 0.1f);
    }
    // (b) Vowel alone.
    {
        std::vector<float> l(88200), r(88200);
        fillVowel(l, r, 220.0, 0.2f, kSampleRate);
        const float m = runMax(l, r);
        std::cout << "breathNoFalseTrigger (vowel): max GR=" << m << " dB\n";
        CHECK(m < 0.1f);
    }
    // (c) Loud HF noise after a vowel (relative level fails:
    // noise at -14 dBFS vs voiced peak -20 dBFS).
    {
        std::vector<float> l(88200), r(88200);
        fillVowel(l, r, 220.0, 0.1f, kSampleRate);
        std::vector<float> nl(88200), nr(88200);
        fillHfNoise(nl, nr, 0.2f);
        const size_t split = static_cast<size_t>(0.5 * kSampleRate);
        for (size_t i = split; i < l.size(); ++i)
        {
            l[i] = nl[i];
            r[i] = nr[i];
        }
        const float m = runMax(l, r);
        std::cout << "breathNoFalseTrigger (loud HF after vowel): max GR=" << m << " dB\n";
        CHECK(m < 0.1f);
    }
    // (d) Weak [sh]-like: HF noise + harmonic stack (voiced band
    // energy present), 150 ms, gentle rise so only the
    // non-voiced gate can block it.
    {
        std::vector<float> l(44100), r(44100);
        fillHfNoise(l, r, 0.05f);
        std::vector<float> hl(44100), hr(44100);
        fillVowel(hl, hr, 200.0, 0.025f, kSampleRate);
        for (size_t i = 0; i < l.size(); ++i)
        {
            l[i] += hl[i];
            r[i] += hr[i];
        }
        applyEnvelope(l, r, 0.2, 0.040, 0.35, 0.030, kSampleRate);
        const float m = runMax(l, r);
        std::cout << "breathNoFalseTrigger (weak sh-like): max GR=" << m << " dB\n";
        CHECK(m < 0.5f);
    }
}

void testBreathCap()
{
    // Plan 3.2 test 8: Amount 100% caps at -12 dB and never
    // silences the segment.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = transientOnlySettings();
    s.breathAmount = 100.0f;
    e.setSettings(s);

    std::vector<float> l(44100), r(44100);
    fillBreathSegment(l, r, 0.5);
    const size_t start = static_cast<size_t>(0.2 * kSampleRate);
    float grAt300 = 0.0f;
    bool cap300 = false;
    for (size_t off = 0; off < l.size(); off += 64)
    {
        const int n = static_cast<int>(
            std::min(static_cast<size_t>(64), l.size() - off));
        e.process(l.data() + off, r.data() + off, n);
        if (!cap300 && off + 64 >= start + static_cast<size_t>(0.300 * kSampleRate))
        {
            grAt300 = e.getBreathGrDb();
            cap300 = true;
        }
    }
    const float outPeak = peakOf(l, r, start);
    std::cout << "breathCap: GR at 300ms=" << grAt300 << " dB, output peak=" << outPeak << "\n";
    CHECK(grAt300 > 11.0f && grAt300 <= 12.0f + 1e-4f);
    CHECK(outPeak > 0.001f);
}

void testBreathWhisperBehavior()
{
    // Whisper-like material (continuous HF noise, no voiced
    // content): the breath stage engages, then the 500 ms
    // auto-recovery returns the gain to 0 dB and keeps it there
    // (the Whisper preset also defaults Breath Off). With
    // syllable-like amplitude swells the GR is recorded; the
    // state machine may re-engage per swell, which is a
    // listening-check item.
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = transientOnlySettings();
        s.breathAmount = 100.0f;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        fillHfNoise(l, r, 0.018f); // about -35 dBFS RMS
        applyEnvelope(l, r, 0.1, 0.040, 2.0, 0.05, kSampleRate);
        float maxGr = 0.0f;
        for (size_t off = 0; off < l.size(); off += 64)
        {
            const int n = static_cast<int>(
                std::min(static_cast<size_t>(64), l.size() - off));
            e.process(l.data() + off, r.data() + off, n);
            maxGr = std::max(maxGr, e.getBreathGrDb());
        }
        std::cout << "breathWhisper (steady): max GR=" << maxGr
                  << " dB, final GR=" << e.getBreathGrDb() << " dB\n";
        CHECK(maxGr > 6.0f);                    // it did engage
        CHECK(e.getBreathGrDb() < 1.0f);        // and recovered
    }
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = transientOnlySettings();
        s.breathAmount = 100.0f;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        fillHfNoise(l, r, 0.018f);
        for (size_t i = 0; i < l.size(); ++i)
        {
            const double t = static_cast<double>(i) / kSampleRate;
            const double env = 0.6 + 0.4 * std::sin(2.0 * kPi * 2.7 * t);
            l[i] = static_cast<float>(l[i] * env);
            r[i] = static_cast<float>(r[i] * env);
        }
        const float maxGr = maxGrOverRun(e, l, r,
            [](sdvoice::VoiceEngine& eng) { return eng.getBreathGrDb(); });
        std::cout << "breathWhisper (swells): max GR=" << maxGr
                  << " dB, final GR=" << e.getBreathGrDb() << " dB (recorded)\n";
        CHECK(maxGr <= 12.0f + 1e-4f);
    }
}

void testBreathBitIdentity()
{
    // Plan 3.2 test 9: Breath Off and Amount 0 are bit-exact
    // even on breath material, except for the engine's denormal
    // flush below 1e-18 (see testPlosiveBitIdentity).
    for (int variant = 0; variant < 2; ++variant)
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = transientOnlySettings();
        s.breathOn = (variant == 1);
        s.breathAmount = (variant == 1) ? 0.0f : 100.0f;
        s.plosiveOn = false;
        e.setSettings(s);

        std::vector<float> l(44100), r(44100);
        fillBreathSegment(l, r, 0.5);
        const std::vector<float> inL = l, inR = r;
        processAll(e, l, r);
        const float d = std::max(maxAbsDiff(l, inL), maxAbsDiff(r, inR));
        std::cout << "breathBitIdentity (variant " << variant << "): max|out-in| = " << d << "\n";
        CHECK(d <= 1e-18f);
    }
}

// ---------------------------------------------------------------------------
// Stage 2b: integrated criteria
// ---------------------------------------------------------------------------

void testBlockSizeIndependence()
{
    // Plan 3.4: the engine is sample-based; block sizes 64 / 512
    // / 1024 give bit-identical output with all 2b stages on.
    auto run = [](int block) {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, 1024);
        sdvoice::VoiceSettings s; // all stages on
        s.monoLowOn = true;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        fillVowel(l, r, 180.0, 0.15f, kSampleRate);
        std::vector<float> bl(88200), br(88200);
        fillBurstTrain(bl, br, 0.6, 0.5, 0.7f, kSampleRate);
        std::vector<float> nl(88200), nr(88200);
        fillHfNoise(nl, nr, 0.02f);
        applyEnvelope(nl, nr, 1.2, 0.040, 1.6, 0.03, kSampleRate);
        for (size_t i = 0; i < l.size(); ++i)
        {
            l[i] += bl[i] + nl[i];
            r[i] += br[i] + nr[i];
        }
        for (size_t off = 0; off < l.size(); off += static_cast<size_t>(block))
        {
            const int n = static_cast<int>(
                std::min(static_cast<size_t>(block), l.size() - off));
            e.process(l.data() + off, r.data() + off, n);
        }
        return l;
    };
    const auto a = run(64);
    const auto b = run(512);
    const auto c = run(1024);
    const float d1 = maxAbsDiff(a, b);
    const float d2 = maxAbsDiff(a, c);
    std::cout << "blockSizeIndependence: |64-512|=" << d1 << ", |64-1024|=" << d2 << "\n";
    CHECK(d1 == 0.0f);
    CHECK(d2 == 0.0f);
}

void testSampleRates2b()
{
    // Plan 3.4: representative 2b checks at 48 / 96 kHz.
    // All-off bit identity at 48 kHz.
    {
        sdvoice::VoiceEngine e;
        e.prepare(48000.0, kBlock);
        sdvoice::VoiceSettings s;
        s.deesserOn = false;
        s.resonanceOn = false;
        s.presenceOn = false;
        s.plosiveOn = false;
        s.breathOn = false;
        s.levelerOn = false;
        e.setSettings(s);
        std::vector<float> l(96000), r(96000);
        fillSine(l, r, 0.5f, 1000.0, 48000.0);
        const std::vector<float> inL = l, inR = r;
        processAll(e, l, r);
        const float d = std::max(maxAbsDiff(l, inL), maxAbsDiff(r, inR));
        std::cout << "sampleRates2b: 48k all-off max|out-in| = " << d << "\n";
        CHECK(d == 0.0f);
    }
    // Mono Low side removal at 96 kHz.
    {
        sdvoice::VoiceEngine e;
        e.prepare(96000.0, kBlock);
        sdvoice::VoiceSettings s = transientOnlySettings();
        s.plosiveOn = false;
        s.breathOn = false;
        s.monoLowOn = true;
        e.setSettings(s);
        std::vector<float> l(192000), r(192000);
        for (size_t i = 0; i < l.size(); ++i)
        {
            const double t = static_cast<double>(i) / 96000.0;
            l[i] = 0.3f * static_cast<float>(std::sin(2.0 * kPi * 60.0 * t));
            r[i] = -l[i];
        }
        processAll(e, l, r);
        const double gainDb = componentGainDb(l, 60.0, 0.3, 96000.0, 96000);
        std::cout << "sampleRates2b: 96k mono 60Hz Side gain=" << gainDb << " dB\n";
        CHECK(gainDb < -20.0);
    }
    // Plosive detection at 48 kHz.
    {
        sdvoice::VoiceEngine e;
        e.prepare(48000.0, kBlock);
        sdvoice::VoiceSettings s = transientOnlySettings();
        s.plosiveAmount = 100.0f;
        e.setSettings(s);
        std::vector<float> l(96000), r(96000);
        fillBurstTrain(l, r, 0.2, 0.4, 0.9f, 48000.0);
        const float maxGr = maxGrOverRun(e, l, r,
            [](sdvoice::VoiceEngine& eng) { return eng.getPlosiveGrDb(); });
        std::cout << "sampleRates2b: 48k plosive max GR=" << maxGr << " dB\n";
        CHECK(maxGr > 6.0f);
    }
}

void testLatency192kAllStages()
{
    // 192 kHz latency is maintained with the 2b stages on: an
    // L=R impulse passes mono low (Side is zero), does not
    // trigger plosive / breath, and lands 960 samples late.
    sdvoice::VoiceEngine e;
    e.prepare(192000.0, kBlock);
    sdvoice::VoiceSettings s;
    s.deesserOn = false;
    s.resonanceOn = false;
    s.presenceOn = false;
    s.monoLowOn = true;
    s.deesserLookaheadMs = 5;
    e.setSettings(s);
    CHECK(e.getLatencySamples() == 960);

    std::vector<float> silence(4096, 0.0f), silenceR(4096, 0.0f);
    processAll(e, silence, silenceR);

    std::vector<float> l(4096, 0.0f), r(4096, 0.0f);
    l[100] = 1.0f;
    r[100] = 1.0f;
    processAll(e, l, r);
    int peakPos = -1;
    float peak = 0.0f;
    for (size_t i = 0; i < l.size(); ++i)
    {
        if (std::abs(l[i]) > peak) { peak = std::abs(l[i]); peakPos = static_cast<int>(i); }
    }
    std::cout << "latency192kAllStages: peak at " << peakPos
              << " (expected 1060), peak=" << peak
              << ", plosiveGR=" << e.getPlosiveGrDb()
              << ", breathGR=" << e.getBreathGrDb() << "\n";
    CHECK(peakPos == 1060);
    CHECK(peak == 1.0f);
    CHECK(e.getPlosiveGrDb() == 0.0f);
    CHECK(e.getBreathGrDb() == 0.0f);
}

// ---------------------------------------------------------------------------
// Stage 2c: RMS leveler
// ---------------------------------------------------------------------------

// Settings with only the leveler active (all other stages off).
sdvoice::VoiceSettings levelerOnlySettings()
{
    sdvoice::VoiceSettings s;
    s.deesserOn = false;
    s.resonanceOn = false;
    s.presenceOn = false;
    s.plosiveOn = false;
    s.breathOn = false;
    s.levelerOn = true;
    return s;
}

float rmsDbToSineAmp(float rmsDb)
{
    return std::pow(10.0f, rmsDb / 20.0f) * std::sqrt(2.0f);
}

// Continuous-phase sine whose RMS level steps through the given
// segments: (durationSec, rmsDb) pairs; rmsDb < -100 means silence.
void fillLevelSegments(std::vector<float>& l, std::vector<float>& r,
                       const std::vector<std::pair<double, float>>& segments,
                       double freq, double sampleRate)
{
    size_t pos = 0;
    for (auto& seg : segments)
    {
        const size_t count = static_cast<size_t>(std::llround(seg.first * sampleRate));
        const float amp = (seg.second < -100.0f) ? 0.0f : rmsDbToSineAmp(seg.second);
        for (size_t i = 0; i < count && pos < l.size(); ++i, ++pos)
        {
            const float v = amp * static_cast<float>(
                std::sin(2.0 * kPi * freq * static_cast<double>(pos) / sampleRate));
            l[pos] = v;
            r[pos] = v;
        }
    }
}

// Process in 64-sample blocks, recording the leveler gain at the
// requested sample positions (first block end at/after each).
std::vector<float> levelerGainTrace(sdvoice::VoiceEngine& e,
                                    std::vector<float>& l, std::vector<float>& r,
                                    const std::vector<size_t>& atSamples)
{
    std::vector<float> out(atSamples.size(), 0.0f);
    size_t next = 0;
    for (size_t off = 0; off < l.size(); off += 64)
    {
        const int n = static_cast<int>(std::min(static_cast<size_t>(64), l.size() - off));
        e.process(l.data() + off, r.data() + off, n);
        while (next < atSamples.size() && off + static_cast<size_t>(n) >= atSamples[next])
            out[next++] = e.getLevelerGainDb();
    }
    return out;
}

double segmentRmsDb(const std::vector<float>& x, double fromSec, double toSec,
                    double sampleRate)
{
    const size_t from = static_cast<size_t>(fromSec * sampleRate);
    const size_t count = static_cast<size_t>((toSec - fromSec) * sampleRate);
    return 20.0 * std::log10(std::max(windowRms(x, from, count), 1e-12));
}

void testLevelerCorrectionRange()
{
    // Plan 3.3 test 1: -20 / -12 dBFS RMS segments alternate.
    // The correction gain never exceeds Max Correction (4 dB)
    // and the output segment RMS difference is smaller than the
    // input difference (8 dB).
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = levelerOnlySettings();
    s.levelerMode = 0; // Vocal
    s.levelerStrength = 100.0f;
    s.levelerMaxCorrectionDb = 4.0f;
    e.setSettings(s);

    const size_t total = static_cast<size_t>(8.0 * kSampleRate);
    std::vector<float> l(total), r(total);
    fillLevelSegments(l, r, { { 2.0, -20.0f }, { 2.0, -12.0f },
                               { 2.0, -20.0f }, { 2.0, -12.0f } },
                      1000.0, kSampleRate);
    float maxAbsGain = 0.0f;
    for (size_t off = 0; off < l.size(); off += 64)
    {
        const int n = static_cast<int>(std::min(static_cast<size_t>(64), l.size() - off));
        e.process(l.data() + off, r.data() + off, n);
        maxAbsGain = std::max(maxAbsGain, std::abs(e.getLevelerGainDb()));
    }
    // Late-window RMS of segment 2 (-12 in) and segment 3 (-20 in).
    const double out2 = segmentRmsDb(l, 3.5, 4.0, kSampleRate);
    const double out3 = segmentRmsDb(l, 5.5, 6.0, kSampleRate);
    const double outDiff = std::abs(out2 - out3);
    std::cout << "levelerCorrectionRange: max|gain|=" << maxAbsGain
              << " dB, out RMS seg2=" << out2 << " seg3=" << out3
              << " dBFS, diff=" << outDiff << " dB (input diff 8 dB)\n";
    CHECK(maxAbsGain <= 4.0f + 1e-4f);
    CHECK(maxAbsGain > 2.0f); // it does correct
    CHECK(outDiff < 6.0);     // clearly smaller than the 8 dB input diff
}

void testLevelerBpmResponse()
{
    // BPM-equivalent test: after a 2 s steady segment at
    // -15 dBFS RMS (target initialisation), the level steps to
    // -9 dBFS. Fast must approach the correction target sooner
    // than Vocal at both 120 BPM (16th = 125 ms) and 200 BPM
    // (16th = 75 ms) sampling points. Then, alternating
    // 16th-note segments at -21 / -9 dBFS (+/-6 dB around -15)
    // must leave a smaller output level spread in Fast mode.
    auto stepGain = [](int mode, double atSec) {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = levelerOnlySettings();
        s.levelerMode = mode;
        s.levelerStrength = 100.0f;
        s.levelerMaxCorrectionDb = 6.0f;
        e.setSettings(s);
        const size_t total = static_cast<size_t>(3.0 * kSampleRate);
        std::vector<float> l(total), r(total);
        fillLevelSegments(l, r, { { 2.0, -15.0f }, { 1.0, -9.0f } },
                          1000.0, kSampleRate);
        const size_t at = static_cast<size_t>((2.0 + atSec) * kSampleRate);
        return levelerGainTrace(e, l, r, { at })[0];
    };
    for (double atSec : { 0.075, 0.125, 0.375 })
    {
        const float gVocal = stepGain(0, atSec);
        const float gFast = stepGain(1, atSec);
        std::cout << "levelerBpm step: at +" << (atSec * 1000.0)
                  << " ms Vocal gain=" << gVocal << " dB, Fast gain=" << gFast << " dB\n";
        CHECK(gFast < gVocal - 0.3f); // Fast corrects further (more negative)
        CHECK(gVocal < 0.0f);
    }

    // Alternating segments at -21 / -9 dBFS (+/-6 dB). Returns
    // the output segment RMS spread (mean absolute deviation
    // from the segments' own mean; the input spread is 6 dB)
    // and the correction-gain swing over the alternating part.
    auto spreadAndSwing = [](int mode, double segSec) {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = levelerOnlySettings();
        s.levelerMode = mode;
        s.levelerStrength = 100.0f;
        s.levelerMaxCorrectionDb = 6.0f;
        e.setSettings(s);
        std::vector<std::pair<double, float>> segs = { { 2.0, -15.0f } };
        for (int i = 0; i < 32; ++i)
            segs.push_back({ segSec, (i % 2 == 0) ? -21.0f : -9.0f });
        const double totalSec = 2.0 + 32.0 * segSec;
        const size_t total = static_cast<size_t>(totalSec * kSampleRate);
        std::vector<float> l(total), r(total);
        fillLevelSegments(l, r, segs, 1000.0, kSampleRate);
        float gMin = 1e30f, gMax = -1e30f;
        const size_t altStart = static_cast<size_t>(2.0 * kSampleRate);
        for (size_t off = 0; off < l.size(); off += 64)
        {
            const int n = static_cast<int>(std::min(static_cast<size_t>(64), l.size() - off));
            e.process(l.data() + off, r.data() + off, n);
            if (off >= altStart + static_cast<size_t>(16.0 * segSec * kSampleRate))
            {
                gMin = std::min(gMin, e.getLevelerGainDb());
                gMax = std::max(gMax, e.getLevelerGainDb());
            }
        }
        std::vector<double> segDb;
        for (int i = 16; i < 32; ++i)
        {
            const double from = 2.0 + i * segSec + segSec * 0.5;
            const double to = 2.0 + (i + 1) * segSec;
            segDb.push_back(segmentRmsDb(l, from, to, kSampleRate));
        }
        double mean = 0.0;
        for (double v : segDb) mean += v;
        mean /= static_cast<double>(segDb.size());
        double dev = 0.0;
        for (double v : segDb) dev += std::abs(v - mean);
        return std::pair<double, float>{ dev / static_cast<double>(segDb.size()),
                                          gMax - gMin };
    };
    // 16th-note alternation (125 ms at 120 BPM, 75 ms at
    // 200 BPM): a leveler is not a compressor, so at this scale
    // the correction can only start to follow. What must hold
    // is that Fast's gain actually moves per segment (Vocal's
    // barely does) and neither mode pumps the spread beyond
    // the input's 6 dB by more than a small margin.
    for (auto bpm : { std::pair<const char*, double>{ "120BPM 16th", 0.125 },
                      std::pair<const char*, double>{ "200BPM 16th", 0.075 } })
    {
        const auto v = spreadAndSwing(0, bpm.second);
        const auto f = spreadAndSwing(1, bpm.second);
        std::cout << "levelerBpm " << bpm.first << ": spread Vocal=" << v.first
                  << " dB (gain swing " << v.second << " dB), Fast=" << f.first
                  << " dB (gain swing " << f.second << " dB), input spread 6 dB\n";
        CHECK(f.second > v.second + 0.2f); // Fast reacts per segment
        CHECK(f.first < 6.5 && v.first < 6.5); // no pumping blow-up
    }
    // Phrase-scale alternation (4 sixteenths: 500 ms at
    // 120 BPM, 300 ms at 200 BPM): Fast's release (375 ms) can
    // move inside a segment while Vocal's (1.5 s) cannot, so
    // Fast leaves the smaller segment RMS spread.
    for (auto bpm : { std::pair<const char*, double>{ "120BPM phrase", 0.500 },
                      std::pair<const char*, double>{ "200BPM phrase", 0.300 } })
    {
        const auto v = spreadAndSwing(0, bpm.second);
        const auto f = spreadAndSwing(1, bpm.second);
        std::cout << "levelerBpm " << bpm.first << ": spread Vocal=" << v.first
                  << " dB (gain swing " << v.second << " dB), Fast=" << f.first
                  << " dB (gain swing " << f.second << " dB), input spread 6 dB\n";
        CHECK(f.first < v.first - 0.3);
        CHECK(f.first < 6.0);
    }
}

void testLevelerBitIdentity()
{
    // Plan 3.3 test 2: Leveler Off and Strength 0% are strictly
    // bit-identical (gain exactly 1.0, not an asymptotic tail),
    // also on level-stepping material.
    for (int variant = 0; variant < 2; ++variant)
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = levelerOnlySettings();
        s.levelerOn = (variant == 1);
        s.levelerStrength = (variant == 1) ? 0.0f : 100.0f;
        e.setSettings(s);

        const size_t total = static_cast<size_t>(4.0 * kSampleRate);
        std::vector<float> l(total), r(total);
        fillLevelSegments(l, r, { { 2.0, -20.0f }, { 2.0, -12.0f } },
                          1000.0, kSampleRate);
        const std::vector<float> inL = l, inR = r;
        processAll(e, l, r);
        const float d = std::max(maxAbsDiff(l, inL), maxAbsDiff(r, inR));
        std::cout << "levelerBitIdentity (variant " << variant << "): max|out-in| = "
                  << d << ", gain=" << e.getLevelerGainDb() << " dB\n";
        CHECK(d == 0.0f);
        CHECK(e.getLevelerGainDb() == 0.0f);
    }
}

void testLevelerSpillHold()
{
    // Plan 3.3 test 3: below Spill the gain holds exactly, and
    // the first segment after the pause does not jump.
    // Vocal: -12 (init) -> -20 (gain rises) -> 4 s silence ->
    // -20. The 400 ms RMS needs ~1.7 s to decay from -20 to the
    // -42 dBFS Spill, so the hold is checked at 3 s and 4 s into
    // the silence (both past the crossing).
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = levelerOnlySettings();
        s.levelerMode = 0;
        s.levelerStrength = 100.0f;
        s.levelerMaxCorrectionDb = 6.0f;
        e.setSettings(s);

        const size_t total = static_cast<size_t>(11.0 * kSampleRate);
        std::vector<float> l(total), r(total);
        fillLevelSegments(l, r, { { 2.0, -12.0f }, { 3.0, -20.0f },
                                   { 4.0, -200.0f }, { 2.0, -20.0f } },
                          1000.0, kSampleRate);
        auto at = [](double sec) { return static_cast<size_t>(sec * kSampleRate); };
        const auto g = levelerGainTrace(e, l, r,
            { at(5.0), at(8.0), at(9.0), at(9.1), at(9.5) });
        std::cout << "levelerSpillHold Vocal: gain before pause=" << g[0]
                  << " dB, silence+3s=" << g[1] << " dB, silence+4s=" << g[2]
                  << " dB, resume+100ms=" << g[3] << " dB, resume+500ms=" << g[4] << " dB\n";
        CHECK(g[0] > 1.0f);            // correction engaged on the quiet segment
        CHECK(g[1] == g[2]);           // exact hold below Spill
        CHECK(g[2] <= 6.0f);
        CHECK(std::abs(g[3] - g[2]) < 1.0f); // no jump at the pause end
        CHECK(g[4] < 6.0f);            // and it does not wind up to +6
    }
    // Fast: the same shape with a 2 s pause (120 ms RMS crosses
    // Spill after ~0.5 s).
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = levelerOnlySettings();
        s.levelerMode = 1;
        s.levelerStrength = 100.0f;
        s.levelerMaxCorrectionDb = 6.0f;
        e.setSettings(s);

        const size_t total = static_cast<size_t>(7.0 * kSampleRate);
        std::vector<float> l(total), r(total);
        fillLevelSegments(l, r, { { 2.0, -12.0f }, { 2.0, -20.0f },
                                   { 2.0, -200.0f }, { 1.0, -20.0f } },
                          1000.0, kSampleRate);
        auto at = [](double sec) { return static_cast<size_t>(sec * kSampleRate); };
        const auto g = levelerGainTrace(e, l, r,
            { at(4.0), at(5.5), at(5.9), at(6.002), at(6.1) });
        std::cout << "levelerSpillHold Fast: gain before pause=" << g[0]
                  << " dB, silence+1.5s=" << g[1] << " dB, silence+1.9s=" << g[2]
                  << " dB, resume+2ms=" << g[3] << " dB, resume+100ms=" << g[4] << " dB\n";
        CHECK(g[0] > 1.0f);
        CHECK(g[1] == g[2]);
        // No instantaneous jump at the pause end: 2 ms after the
        // resume the gain is still the held value (Fast's 75 ms
        // attack then pulls it down toward the new desired
        // value, which is the correction working, not a jump).
        CHECK(std::abs(g[3] - g[2]) < 0.5f);
        CHECK(g[3] < 6.0f);
        CHECK(g[4] < g[2]); // correcting down, never up past the held gain
    }
}

void testLevelerInitialisation()
{
    // Plan 3.3 test 4: silence, then a -12 dBFS segment. The
    // first active window's gain is exactly 0 dB (the target is
    // initialised to that window's RMS), and the settled gain
    // on the steady segment stays near 0 dB.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = levelerOnlySettings();
    s.levelerStrength = 100.0f;
    s.levelerMaxCorrectionDb = 6.0f;
    e.setSettings(s);

    const size_t total = static_cast<size_t>(3.0 * kSampleRate);
    std::vector<float> l(total), r(total);
    fillLevelSegments(l, r, { { 0.5, -200.0f }, { 2.5, -12.0f } },
                      1000.0, kSampleRate);
    auto at = [](double sec) { return static_cast<size_t>(sec * kSampleRate); };
    const auto g = levelerGainTrace(e, l, r, { at(0.7), at(1.5), at(3.0) });
    std::cout << "levelerInitialisation: gain at +200ms=" << g[0]
              << " dB, +1s=" << g[1] << " dB, +2.5s=" << g[2]
              << " dB, target=" << e.getLevelerTargetDb() << " dBFS\n";
    CHECK(g[0] == 0.0f);
    CHECK(std::abs(g[1]) < 1.0f);
    CHECK(std::abs(g[2]) < 1.0f);
}

void testLevelerStereoLink()
{
    // Plan 3.3 test 6: detection is stereo-linked and one gain
    // applies to both channels. Phase 1: both channels -12 dBFS
    // (target initialisation). Phase 2: L drops to -24 dBFS, R
    // stays at -12 dBFS. The linked RMS is about -14.7 dBFS, so
    // the gain rises; R's measured gain must equal the engine
    // gain (R alone would not move at all).
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s = levelerOnlySettings();
    s.levelerStrength = 100.0f;
    s.levelerMaxCorrectionDb = 6.0f;
    e.setSettings(s);

    const size_t total = static_cast<size_t>(5.0 * kSampleRate);
    std::vector<float> l(total), r(total);
    const size_t split = static_cast<size_t>(2.0 * kSampleRate);
    for (size_t i = 0; i < total; ++i)
    {
        const double ph = 2.0 * kPi * 1000.0 * static_cast<double>(i) / kSampleRate;
        const float ampR = rmsDbToSineAmp(-12.0f);
        const float ampL = rmsDbToSineAmp(i < split ? -12.0f : -24.0f);
        l[i] = ampL * static_cast<float>(std::sin(ph));
        r[i] = ampR * static_cast<float>(std::sin(ph));
    }
    processAll(e, l, r);
    const float gainDb = e.getLevelerGainDb();
    const double rGain = segmentRmsDb(r, 4.5, 5.0, kSampleRate) + 12.0;
    const double lGain = segmentRmsDb(l, 4.5, 5.0, kSampleRate) + 24.0;
    std::cout << "levelerStereoLink: engine gain=" << gainDb
              << " dB, measured R gain=" << rGain << " dB, L gain=" << lGain << " dB\n";
    CHECK(gainDb > 1.0f);
    CHECK(std::abs(rGain - gainDb) < 0.3);
    CHECK(std::abs(lGain - gainDb) < 0.3);
}

void testLevelerLatency192kAllOn()
{
    // 192 kHz: with every stage on (leveler included) the
    // reported latency stays 960 samples at 5 ms lookahead and
    // the impulse peak lands 960 samples late. The leveler
    // gain stays 0 dB for a single impulse (its RMS stays below
    // Spill), so the peak position is the wet path's.
    sdvoice::VoiceEngine e;
    e.prepare(192000.0, kBlock);
    sdvoice::VoiceSettings s; // all stages on, leveler included
    s.levelerStrength = 100.0f;
    s.monoLowOn = true;
    s.deesserLookaheadMs = 5;
    e.setSettings(s);
    CHECK(e.getLatencySamples() == 960);

    std::vector<float> silence(8192, 0.0f), silenceR(8192, 0.0f);
    processAll(e, silence, silenceR);

    std::vector<float> l(4096, 0.0f), r(4096, 0.0f);
    l[100] = 1.0f;
    r[100] = 1.0f;
    processAll(e, l, r);
    int peakPos = -1;
    float peak = 0.0f;
    for (size_t i = 0; i < l.size(); ++i)
    {
        if (std::abs(l[i]) > peak) { peak = std::abs(l[i]); peakPos = static_cast<int>(i); }
    }
    std::cout << "levelerLatency192kAllOn: latency=" << e.getLatencySamples()
              << ", impulse peak at " << peakPos << " (expected 1060), peak=" << peak
              << ", leveler gain=" << e.getLevelerGainDb() << " dB\n";
    CHECK(peakPos == 1060);
    CHECK(e.getLevelerGainDb() == 0.0f);
}

void testDeesserShelfAndListen()
{
    // Shelf mode attenuates broadband highs well above Deesser Freq (6.5 kHz).
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s = deesserOnlySettings();
        s.deesserMode = 1; // Shelf
        s.deesserFreqHz = 6500.0f;
        s.deesserMaxReductionDb = 6.0f;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        fillSine(l, r, 0.25f, 12000.0, kSampleRate);
        processAll(e, l, r);
        const double gainDb = componentGainDb(l, 12000.0, 0.25, kSampleRate, 44100);
        std::cout << "deesserShelf: 12kHz gain=" << gainDb << " dB (expected < -3 dB)\n";
        CHECK(gainDb < -3.0);
    }
    // Sidechain listen passes high sibilant energy and attenuates low energy.
    {
        auto scGain = [](double freq) {
            sdvoice::VoiceEngine e;
            e.prepare(kSampleRate, kBlock);
            sdvoice::VoiceSettings s = deesserOnlySettings();
            s.deesserListen = true;
            s.deesserFreqHz = 6500.0f;
            e.setSettings(s);
            std::vector<float> l(44100), r(44100);
            fillSine(l, r, 0.25f, freq, kSampleRate);
            processAll(e, l, r);
            return 20.0 * std::log10(std::max(windowRms(l, 22050, 22050), 1e-12) / (0.25 / std::sqrt(2.0)));
        };
        const double gLow = scGain(300.0);
        const double gHigh = scGain(10000.0);
        std::cout << "deesserListen: 300Hz=" << gLow << " dB, 10kHz=" << gHigh << " dB\n";
        CHECK(gLow < -20.0);
        CHECK(gHigh > -3.0);
    }
}

void testResonance5BandSharpnessAndDelta()
{
    // Interpolated bands (800 Hz = band 1, 4 kHz = band 3) engage with Low/Mid/High amounts.
    // With the serial sum-cap (review 3.5-(1)) a single sine at
    // Q = 1.0 also drives the neighbouring bands through
    // detector leakage, so the driven band's GR is scaled below
    // the 8 dB cap (measured 6.08 dB at 800 Hz, 6.78 dB at
    // 4 kHz); the centre attenuation stays at the cap.
    for (auto c : { std::pair<int, double>{ 1, 800.0 }, std::pair<int, double>{ 3, 4000.0 } })
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s;
        s.levelerOn = false;
        s.deesserOn = false;
        s.presenceOn = false;
        s.resonanceLowAmount = 100.0f;
        s.resonanceMidAmount = 100.0f;
        s.resonanceHighAmount = 100.0f;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        fillSine(l, r, 0.25f, c.second, kSampleRate);
        processAll(e, l, r);
        const float gr = e.getResonanceBandGrDb(c.first);
        const double gainDb = componentGainDb(l, c.second, 0.25, kSampleRate, 44100);
        std::cout << "resonance5Band band " << c.first << " (" << c.second << "Hz): GR=" << gr
                  << " dB, centre gain=" << gainDb << " dB (cap 8.0)\n";
        CHECK(gr > 5.5f);
        CHECK(gainDb > -8.5 && gainDb < -7.5);
    }
    // Resonance Delta outputs non-zero when engaged and exact silence at 0 GR.
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s;
        s.levelerOn = false;
        s.deesserOn = false;
        s.presenceOn = false;
        s.resonanceMidAmount = 100.0f;
        s.resonanceDelta = true;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        fillSine(l, r, 0.25f, 1800.0, kSampleRate);
        processAll(e, l, r);
        CHECK(peakOf(l, r, 44100) > 0.05f);
    }
    {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s;
        s.levelerOn = false;
        s.deesserOn = false;
        s.presenceOn = false;
        s.resonanceLowAmount = 0.0f;
        s.resonanceMidAmount = 0.0f;
        s.resonanceHighAmount = 0.0f;
        s.resonanceDelta = true;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        fillSine(l, r, 0.25f, 1800.0, kSampleRate);
        processAll(e, l, r);
        CHECK(peakOf(l, r, 44100) < 1e-5f);
    }
    std::cout << "resonanceDelta: PASS\n";
}

void testResonanceAdvanced()
{
    // Audit fix 2026-12-22 (P2): per-band centre shift
    // (semitones) and per-band threshold trim (dB). Sharpness 4.0
    // narrows the bands so an octave shift moves the GR from the
    // 8 dB cap to ~0 dB (at Q = 1.0 the wide bandpass would only
    // move it by ~1 dB). Defaults (0 st / 0 dB) leave the
    // behaviour unchanged: shift 0 multiplies the centre by
    // exactly 1.0 and trim 0 adds exactly 0.0 dB.
    struct ShiftCase { int band; double freq; float shiftSt; float amountBand; };
    // amountBand: 0 = Low, 1 = Mid, 2 = High amount control.
    for (auto c : { ShiftCase{ 0, 350.0, -12.0f, 0.0f },
                    ShiftCase{ 2, 3500.0, 12.0f, 1.0f },
                    ShiftCase{ 4, 11000.0, -12.0f, 2.0f } })
    {
        auto runGr = [&] (float shiftSt) {
            sdvoice::VoiceEngine e;
            e.prepare(kSampleRate, kBlock);
            sdvoice::VoiceSettings s;
            s.levelerOn = false;
            s.deesserOn = false;
            s.presenceOn = false;
            s.resonanceLowAmount = (c.amountBand == 0.0f) ? 100.0f : 0.0f;
            s.resonanceMidAmount = (c.amountBand == 1.0f) ? 100.0f : 0.0f;
            s.resonanceHighAmount = (c.amountBand == 2.0f) ? 100.0f : 0.0f;
            s.resonanceSharpness = 4.0f;
            s.resonanceFreqSemitones[static_cast<size_t>(c.band)] = shiftSt;
            e.setSettings(s);
            std::vector<float> l(88200), r(88200);
            fillSine(l, r, 0.25f, c.freq, kSampleRate);
            processAll(e, l, r);
            return e.getResonanceBandGrDb(c.band);
        };
        const float grDefault = runGr(0.0f);
        const float grShifted = runGr(c.shiftSt);
        std::cout << "resonanceAdvanced shift band " << c.band << " (" << c.freq
                  << "Hz, " << c.shiftSt << " st): GR default=" << grDefault
                  << " dB, shifted=" << grShifted << " dB\n";
        if (c.band == 2)
        {
            // Shift moves the 1800 Hz band onto the 3500 Hz sine.
            CHECK(grDefault < 1.0f);
            CHECK(grShifted > 7.0f);
        }
        else
        {
            // Shift moves the band off its centre sine.
            CHECK(grDefault > 7.0f);
            CHECK(grShifted < 1.0f);
        }
    }
    // Threshold trim on band 2 (1800 Hz) with a mixed signal
    // (300 Hz 0.4 + 1800 Hz 0.15): band/broadband ratio about
    // -8 dB, so the -12 dB default threshold gives ~4 dB GR,
    // a -12 dB trim gives the 8 dB cap, and a +12 dB trim gives 0.
    auto runTrimGr = [] (float trimDb) {
        sdvoice::VoiceEngine e;
        e.prepare(kSampleRate, kBlock);
        sdvoice::VoiceSettings s;
        s.levelerOn = false;
        s.deesserOn = false;
        s.presenceOn = false;
        s.resonanceLowAmount = 0.0f;
        s.resonanceMidAmount = 100.0f;
        s.resonanceHighAmount = 0.0f;
        s.resonanceThresholdTrimDb[2] = trimDb;
        e.setSettings(s);
        std::vector<float> l(88200), r(88200);
        fillSineSum(l, r, { { 300.0, 0.4f }, { 1800.0, 0.15f } }, kSampleRate);
        processAll(e, l, r);
        return e.getResonanceBandGrDb(2);
    };
    const float grTrim0 = runTrimGr(0.0f);
    const float grTrimMinus = runTrimGr(-12.0f);
    const float grTrimPlus = runTrimGr(12.0f);
    std::cout << "resonanceAdvanced trim band 2: GR trim 0=" << grTrim0
              << " dB, -12dB=" << grTrimMinus << " dB, +12dB=" << grTrimPlus << " dB\n";
    CHECK(grTrim0 > 1.0f && grTrim0 < 6.0f);
    CHECK(grTrimMinus > 7.0f);
    CHECK(grTrimPlus < 0.5f);
}

void testResonanceSumCap()
{
    // Review 3.5-(1): with all 5 bands driven to the cap, the
    // serial sum at a band centre must not exceed the cap. The
    // old code summed the 5 peaking shapes: at Q = 1.0 the
    // exact serial sum at the 800 / 1800 Hz centres was about
    // -12.3 / -12.4 dB for an 8 dB cap (measured in Python from
    // the RBJ shapes). The fix scales all targets by a
    // precomputed overlap matrix so the total stays at the cap.
    // Each band is driven to its cap with threshold trims of
    // -12 dB (effective threshold -24 dB, ratio about -7 dB, so
    // the excess is ~17 dB and the target is capped at 8 dB).
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s;
    s.levelerOn = false;
    s.deesserOn = false;
    s.presenceOn = false;
    s.resonanceLowAmount = 100.0f;
    s.resonanceMidAmount = 100.0f;
    s.resonanceHighAmount = 100.0f;
    s.resonanceMaxReductionDb = 8.0f;
    s.resonanceThresholdDb = -12.0f;
    for (size_t b = 0; b < 5; ++b)
        s.resonanceThresholdTrimDb[b] = -12.0f;
    e.setSettings(s);

    std::vector<float> l(88200), r(88200);
    fillSineSum(l, r, { { 350.0, 0.15f }, { 800.0, 0.15f }, { 1800.0, 0.15f },
                        { 4000.0, 0.15f }, { 11000.0, 0.15f } }, kSampleRate);
    processAll(e, l, r);
    // Engagement: every band must actually be at GR, otherwise
    // the cap assertion below would pass vacuously.
    for (int b = 0; b < 5; ++b)
    {
        const float gr = e.getResonanceBandGrDb(b);
        std::cout << "resonanceSumCap: band " << b << " GR=" << gr << " dB\n";
        CHECK(gr > 4.0f);
    }
    for (auto c : { 350.0, 800.0, 1800.0, 4000.0, 11000.0 })
    {
        const double gainDb = componentGainDb(l, c, 0.15, kSampleRate, 44100);
        std::cout << "resonanceSumCap: centre " << c << " Hz gain=" << gainDb
                  << " dB (cap 8.0 + 0.5 tolerance)\n";
        CHECK(gainDb > -8.5);
    }
}

void testOutputLimiterCeiling()
{
    // Review 3.7-(2): the output limiter is always on with a
    // 0 dBFS threshold. Input +24 dB and output +12 dB on a
    // 0.5 sine would peak at ~31.5 without it.
    sdvoice::VoiceEngine e;
    e.prepare(kSampleRate, kBlock);
    sdvoice::VoiceSettings s;
    s.inputGainDb = 24.0f;
    s.outputGainDb = 12.0f;
    e.setSettings(s);

    std::vector<float> l(88200), r(88200);
    fillSine(l, r, 0.5f, 1000.0, kSampleRate);
    processAll(e, l, r);
    const float p = peakOf(l, r);
    std::cout << "outputLimiterCeiling: peak=" << p << " (must be <= 1.0, > 0.9)\n";
    CHECK(p <= 1.0f + 1e-6f);
    CHECK(p > 0.9f);
}

} // namespace

int main()
{
    testLookaheadSamples();
    testBitIdentityAllOff();
    testBitIdentityDeesserOnSettled();
    testMixZero();
    testDeltaResidual();
    testDeltaResidualPresenceOn();
    testDeltaStageInternal();
    testDeltaOffWithDeesserOff();
    testLatency();
    testRelativeDetection();
    testSibilantReduction();
    testResonanceBandAttenuation();
    testResonanceLeakage();
    testResonanceBitIdentity();
    testResonanceRelative();
    testResonanceRelease();
    testResonanceStereoLink();
    testPresenceLeakage();
    testPresenceBitIdentity();
    testAllZeroBitIdentity();
    testNonFiniteGuard();
    testDcInput();
    testSilence();
    testLookaheadChangeCrossfade();
    testResetClearsState();
    testFeedDelayOnly();
    testMonoLowBitIdentityOff();
    testMonoLowSideRemoval();
    testMonoLowFlatness();
    testMonoLowHighKeep();
    testMonoLowFreqEffect();
    testPlosiveFeatures();
    testPlosiveDetection();
    testPlosiveNoFalseTrigger();
    testPlosiveBandLimit();
    testPlosiveLowAttenuation();
    testPlosiveBitIdentity();
    testBreathDetection();
    testBreathLeadingEdge();
    testBreathAutoRecovery();
    testBreathNoFalseTrigger();
    testBreathCap();
    testBreathWhisperBehavior();
    testBreathBitIdentity();
    testBlockSizeIndependence();
    testSampleRates2b();
    testLatency192kAllStages();
    testLevelerCorrectionRange();
    testLevelerBpmResponse();
    testLevelerBitIdentity();
    testLevelerSpillHold();
    testLevelerInitialisation();
    testLevelerStereoLink();
    testLevelerLatency192kAllOn();
    testDeesserShelfAndListen();
    testResonance5BandSharpnessAndDelta();
    testResonanceAdvanced();
    testResonanceSumCap();
    testOutputLimiterCeiling();
    std::cout << "VoiceEngineTest: ALL CHECKS PASSED\n";
    return 0;
}
