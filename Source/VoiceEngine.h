// SD-Voice DSP core (header-only, std-only, no JUCE dependency).
//
// Clean-room implementation of the SD-Voice spec v2
// (SD-Voice-spec-v2.md). No code or algorithm from any existing
// plug-in or JSFX was used (in particular, nothing from DocShadrach's
// Spectral Harshness Control or The Best DeEsser). No FFT anywhere:
// all processing is time-domain.
//
// Implemented stages: input gain, mono low (stage 1), plosive
// suppression (stage 2), breath adjustment (stage 3), de-esser
// (stage 4), dynamic resonance suppression (stage 5), presence
// (stage 6), RMS leveler (stage 7), Dry/Wet mix and output gain.
// All 8 chain stages of spec v2 section 3 are present.
//
// Signal flow (per sample):
//   raw input (Dry tap, pre-input-gain)
//     -> input gain
//     -> mono low (Mid/Side; the Side signal is high-passed with
//        an LR4 crossover at Mono Low Freq so only low-frequency
//        Side content is removed; Off is a bit-exact bypass)
//     -> detector bank A (computed on the undelayed post-mono
//        signal: broadband RMS, de-esser HF sidechain, LF / MF /
//        voiced-band / HF-4kHz detectors for plosive and breath)
//     -> plosive gain (low band only, via a dynamic RBJ low-shelf
//        at 120 Hz; identity coefficients at 0 dB GR for bit
//        identity; unity above the band)
//     -> breath gain (broadband gain from the online state
//        machine, applied to the delayed tap so the de-esser
//        lookahead is shared; the first ~45 ms of a breath
//        segment are untreated — 45 ms candidate hold less
//        the lookahead — spec 5.4 as amended by the
//        2026-12-22 audit fix; the hold is provisional, to
//        be confirmed by listening)
//     -> lookahead delay line (discrete Off / 3 ms / 5 ms; the Dry
//        tap passes through the same integer-sample delay)
//     -> de-esser dynamic RBJ Peaking or High-Shelf EQ (gain = -GR)
//     -> detector bank B (resonance: 5 bandpass detectors at
//        350 Hz / 800 Hz / 1.8 kHz / 4 kHz / 11 kHz plus broadband
//        RMS, computed on the de-esser output so sibilance energy
//        does not leak into the high band)
//     -> 5 serial dynamic RBJ Peaking EQs (gain = -GR per band,
//        Q = resonanceSharpness)
//     -> presence Peaking EQ (static, Q = 1.2)
//     -> RMS leveler (stage 7, spec 5.6: stereo-linked RMS
//        (L^2 + R^2) / 2 measured on the presence output, one-pole
//        RMS smoothing, long-term target RMS, branching gain
//        smoothing; below Leveler Spill the target update stops
//        and the correction gain is held)
//     -> Dry/Wet mix -> output gain
//   Delta listen: output = (de-esser peaking input - de-esser
//   peaking output), i.e. the de-esser stage-internal difference.
//   Resonance and presence do not enter the Delta output, so the
//   Delta residual stays exactly 0 at GR = 0 dB even with presence
//   engaged (spec 8.1).
//
// Latency: 0 samples with lookahead Off; otherwise the integer
// delay from the spec rule
//   delaySamples = (llround(sampleRate) * lookaheadMs) / 1000
// (44.1 kHz, 5 ms -> 220 samples, not 221; 192 kHz, 5 ms -> 960).
// The delay is an integer sample count, so the Dry and Wet paths
// stay sample-aligned and Mix 50% has 0 samples of peak offset.
// The delay rings are sized in prepare() from the sample rate
// (next power of two above the 5 ms delay), so sample rates above
// 96 kHz keep the reported latency and the actual delay in sync.
//
// Bit identity: when a dynamic peaking filter's gain reduction is
// 0 dB (and for presence at 0.0 dB gain), the filter runs with
// identity coefficients (b0 = 1, the rest 0), so its state
// flushes to zero and the output equals the input exactly. The
// filter computation is not skipped (the spec asks for a bypass,
// but skipping would leave stale state for the next engagement);
// running it with identity coefficients gives the same bit-exact
// output at negligible cost. Input / output gains of 0 dB and
// Mix 100% / 0% are also exact (multiplication by 1.0f). The
// 2b stages keep the same guarantee: mono low off blends with
// factor exactly 0, the plosive low-shelf runs identity
// coefficients at GR 0, and the breath gain is exactly 1.0 at
// GR 0 (all GR envelopes snap sub-0.0001 dB values to 0). The
// leveler keeps it too: with Leveler Off or Strength 0% the
// correction gain is exactly 0 dB (gain 1.0), and settled
// sub-0.0001 dB corrections snap to exactly 0 dB.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sdvoice
{

// Integer-sample lookahead delay (spec 5.3). llround(sampleRate) is
// an integer, so (44100 * 5) / 1000 == 220 exactly (no 221 rounding).
inline int lookaheadSamplesFor(double sampleRate, int lookaheadMs) noexcept
{
    if (lookaheadMs <= 0)
        return 0;
    const long long sr = std::llround(sampleRate);
    return static_cast<int>((sr * static_cast<long long>(lookaheadMs)) / 1000);
}

// Delay ring capacity for a sample rate: the next power of two
// strictly above the maximum (5 ms) delay, with a 512-sample
// floor. At 192 kHz the 5 ms delay is 960 samples, so the ring is
// 1024 samples; a fixed 512-sample ring (the stage-1 size, from
// the spec's 96 kHz premise) would wrap the read tap and offset
// the PDC by 512 samples there.
inline int delayRingCapacityFor(double sampleRate) noexcept
{
    const int maxDelay = lookaheadSamplesFor(sampleRate, 5);
    int capacity = 512;
    while (capacity <= maxDelay)
        capacity <<= 1;
    return capacity;
}

// Provisional de-esser Q. Spec 10 leaves Q at 1.5..2.0 to be decided
// by listening; 1.75 is the midpoint and is a VoiceSettings field so
// it can be changed without touching the processing code.
inline constexpr float kDeesserQDefault = 1.75f;

// Resonance bands (spec 5.2, expanded to 5 bands for tighter
// vocal resonance coverage without gaps in 600-1000 Hz or
// 3-5 kHz). Band Q is user-controllable via resonanceSharpness
// (1.0..4.0, default 1.0).
inline constexpr size_t kResonanceBandCount = 5;
inline constexpr std::array<float, kResonanceBandCount> kResonanceCentersHz {
    350.0f, 800.0f, 1800.0f, 4000.0f, 11000.0f
};
inline constexpr float kResonanceQ = 1.0f;

// Presence Q (spec 5.7).
inline constexpr float kPresenceQ = 1.2f;

// RMS leveler (spec 5.6, stage-2 plan 2.1.8 / 2.2). The RMS
// window, the gain attack / release and the target-RMS time
// constant are provisional central values from the spec ranges
// (Vocal: window 400 ms, attack 200..500 ms, release 1..2 s;
// Fast: window 120 ms, attack 50..100 ms, release 250..500 ms),
// to be tuned by listening (spec 10). The target RMS follows the
// current RMS with a time constant of 10x the window (Vocal 4 s,
// Fast 1.2 s) and only while the current RMS is at or above
// Leveler Spill; below Spill the target update stops and the
// correction gain is held, so the first phrase after a pause
// does not jump up by the full correction range.
//
// RMS measurement uses one-pole smoothing of the instantaneous
// power (L^2 + R^2) / 2, not a moving-average ring buffer. The
// spec 5.1 note "maximum RMS window buffer 500 ms @ 96 kHz =
// 48,000 samples/ch" is therefore an upper bound for a
// moving-average implementation only; the one-pole form needs
// no buffer (stage-2 plan 4.1.6). The window length is the
// one-pole time constant.
//
// Initialisation (spec 5.6: "initialise the target at the first
// active window"): when the RMS first reaches Spill, the target
// tracks the current RMS exactly while the RMS settles and the
// correction gain stays at 0 dB, so the target becomes the
// first window's RMS instead of the still-rising value at the
// Spill crossing. A one-pole RMS needs about 3 time constants
// to settle to within 0.25 dB of the window RMS, so the
// tracking lasts 3 window lengths; slow target tracking starts
// after that.
inline constexpr double kLevelerVocalWindowSec = 0.400;
inline constexpr double kLevelerVocalAttackSec = 0.350;
inline constexpr double kLevelerVocalReleaseSec = 1.500;
inline constexpr double kLevelerFastWindowSec = 0.120;
inline constexpr double kLevelerFastAttackSec = 0.075;
inline constexpr double kLevelerFastReleaseSec = 0.375;
inline constexpr double kLevelerTargetTauWindows = 10.0;

// Plosive suppression (spec 5.5). The composite gate combines the
// LF (20..120 Hz) energy rise, the LF-MF energy ratio (MF =
// 300 Hz..3 kHz, the voiced main band) and the LF crest factor.
// Thresholds are provisional values from the stage-2 plan 2.2,
// placed between the review's synthetic vowel / burst feature
// values (LF-MF ratio vowel +1.9 dB vs burst +25.9 dB; crest
// 4.6 vs 11.2 dB); to be tuned by listening (spec 10). The
// reduction band upper edge is 120 Hz (spec 5.5 default; whether
// to widen to 150 Hz is a listening decision). The maximum
// reduction is not in the spec; 12 dB (the breath cap) is the
// provisional value, scaled by Plosive Amount.
inline constexpr float kPlosiveMaxReductionDb = 12.0f;
inline constexpr float kPlosiveRatioThresholdDb = 12.0f;
inline constexpr float kPlosiveCrestThresholdDb = 8.0f;
inline constexpr float kPlosiveRiseThresholdDb = 3.0f;
inline constexpr float kPlosiveCutoffHz = 120.0f;
// Confirmation time: the gate must hold continuously for this
// long before the target is raised. A male vowel onset
// transiently satisfies all three gate conditions: measured
// with the engine's own detector definitions, a 100 Hz vowel
// with a 15 ms attack reaches ratio 12.25 dB, crest 14 dB and
// rise 12 dB, but only for a single 34-sample (0.77 ms) run,
// which alone would drive the GR to 6.4 dB. A real plosive
// burst sustains the gate for 10 ms or more (its LF energy
// decays with a 25 ms time constant), so 2 ms separates the
// onset transient from a burst without delaying the reduction
// materially (GR then attacks in ~1 ms).
inline constexpr float kPlosiveConfirmMs = 2.0f;

// Breath adjustment (spec 5.4). Detection is a heuristic over
// four conditions (non-voiced gate 150..1000 Hz, HF >= 4 kHz
// energy ratio, level relative to the recent voiced peak, gentle
// rise) plus an online state machine: attenuation starts after
// the conditions hold for kBreathCandidateMs and auto-recovers
// after 500 ms so continuous whisper is not held down.
// Thresholds are provisional (stage-2 plan 2.2), to be tuned by
// listening.
// Candidate hold before attenuation starts (audit fix
// 2026-12-22: was 50 ms; 45 ms is provisional, to be confirmed
// by listening). The lookahead delay line is shared with breath
// gain (see process()), so the untreated interval is this hold
// less the lookahead: 45 ms at Off, 42 ms at 3 ms, 40 ms at 5 ms.
inline constexpr float kBreathCandidateMs = 45.0f;
// The reduction cap is 12 dB at Amount 100% (spec 4.1); breath
// is never silenced.
inline constexpr float kBreathMaxReductionDb = 12.0f;
inline constexpr float kBreathHfRatioThreshold = 0.5f;
inline constexpr float kBreathNonVoicedDb = -10.0f;
inline constexpr float kBreathRelLevelDb = 12.0f;
// Envelope-crest bounds for the gentle-rise condition (fast vs
// slow broadband power, dB). The upper bound rejects abrupt
// consonant attacks; the lower bound rejects the decaying tail
// of a short segment, whose fast envelope falls away from the
// slow one and would otherwise keep the candidate state alive
// after the segment has ended.
inline constexpr float kBreathRiseThresholdDb = 5.0f;
inline constexpr float kBreathFallThresholdDb = -3.0f;

// Threshold mapping for the relative (HF-BB) detector. Sensitivity
// 0% -> 0 dB (only a pure-HF signal, ratio 0 dB, can trigger);
// 100% -> -30 dB. At the default 40% the threshold is -12 dB:
// a sibilant (HF-BB about -3 dB in the review's synthetic model)
// triggers, a vowel (about -21 dB) does not. The mapping is
// provisional and is to be tuned by listening (spec 10).
inline float deesserThresholdDb(float sensitivityPercent) noexcept
{
    return -30.0f * (std::clamp(sensitivityPercent, 0.0f, 100.0f) / 100.0f);
}

struct VoiceSettings
{
    float inputGainDb = 0.0f;          // -24 .. +24 dB
    // Mono low (chain stage 1, with the input gain).
    bool  monoLowOn = false;
    float monoLowFreqHz = 120.0f;      // 40 .. 200 Hz
    // Plosive suppression (chain stage 2).
    bool  plosiveOn = true;
    float plosiveAmount = 30.0f;       // 0 .. 100 %
    // Breath adjustment (chain stage 3).
    bool  breathOn = true;
    float breathAmount = 20.0f;        // 0 .. 100 % (100% = -12 dB max)
    // De-esser (chain stage 4).
    bool  deesserOn = true;
    float deesserFreqHz = 6500.0f;     // 3.0 .. 12.0 kHz
    float deesserSensitivity = 40.0f;  // 0 .. 100 %
    float deesserMaxReductionDb = 6.0f; // 0 .. 12 dB
    float deesserReleaseMs = 80.0f;    // 20 .. 200 ms
    int   deesserLookaheadMs = 0;      // 0, 3 or 5 (discrete)
    int   deesserMode = 0;             // 0 = Peak (dynamic RBJ peaking), 1 = Shelf (high-shelf)
    bool  deesserDelta = false;        // Delta listen (stage-internal difference)
    bool  deesserListen = false;       // Sidechain trigger listen (HPF output)
    float deesserQ = kDeesserQDefault; // 1.5 .. 2.0 (provisional)
    // Dynamic resonance suppression (chain stage 5, 5 bands).
    bool  resonanceOn = true;
    float resonanceLowAmount = 30.0f;  // 0 .. 100 %
    float resonanceMidAmount = 30.0f;  // 0 .. 100 %
    float resonanceHighAmount = 30.0f; // 0 .. 100 %
    float resonanceSharpness = kResonanceQ; // 1.0 .. 4.0 (Q for detector & EQ)
    float resonanceThresholdDb = -12.0f; // -30 .. 0 dB (band/broadband ratio)
    float resonanceMaxReductionDb = 8.0f; // 0 .. 12 dB
    float resonanceReleaseMs = 150.0f;   // 30 .. 400 ms
    bool  resonanceDelta = false;      // Resonance delta listen (de - res)
    // Resonance Advanced fine adjustment (audit fix 2026-12-22):
    // per-band centre-frequency shift in semitones (-12..+12,
    // 0 = the 350 / 800 / 1800 / 4000 / 11000 Hz defaults) and
    // per-band threshold trim in dB (-12..+12, 0 = the shared
    // Resonance Threshold). Both default to no change, so
    // existing presets and saved states sound identical.
    std::array<float, kResonanceBandCount> resonanceFreqSemitones { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, kResonanceBandCount> resonanceThresholdTrimDb { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    // Presence (chain stage 6).
    bool  presenceOn = true;
    float presenceFreqHz = 3500.0f;    // 2.0 .. 5.0 kHz
    float presenceGainDb = 2.0f;       // -6 .. +6 dB
    // RMS leveler (chain stage 7).
    bool  levelerOn = true;
    int   levelerMode = 0;             // 0 = Vocal (400 ms), 1 = Fast (120 ms)
    float levelerStrength = 30.0f;     // 0 .. 100 %
    float levelerMaxCorrectionDb = 4.0f; // 0 .. 6 dB (never above 6)
    float levelerSpillDb = -42.0f;     // -60 .. -18 dBFS
    float mix = 100.0f;                // 0 .. 100 %
    float outputGainDb = 0.0f;         // -24 .. +12 dB
};

class VoiceEngine
{
public:
    void prepare(double sampleRate, int maxBlockSize)
    {
        sampleRate_ = std::max(8000.0, sampleRate);
        maxBlockSize_ = std::max(1, maxBlockSize);
        ringSize_ = delayRingCapacityFor(sampleRate_);
        ringMask_ = ringSize_ - 1;
        delayL_.assign(static_cast<size_t>(ringSize_), 0.0f);
        delayR_.assign(static_cast<size_t>(ringSize_), 0.0f);
        dryL_.assign(static_cast<size_t>(ringSize_), 0.0f);
        dryR_.assign(static_cast<size_t>(ringSize_), 0.0f);
        reset();
        updateSampleRateCoefficients();
        recomputeTargets();
    }

    void setSampleRate(double sampleRate) noexcept
    {
        const double clamped = std::max(8000.0, sampleRate);
        if (clamped != sampleRate_)
        {
            sampleRate_ = clamped;
            updateSampleRateCoefficients();
            recomputeTargets();
            // The rings are sized in prepare(); if the new rate's
            // delay would exceed the ring, clamp the delay so the
            // read tap stays valid. Hosts call prepareToPlay on a
            // rate change, so this is only a defensive path.
            const int maxUsable = std::max(0, ringSize_ - 1);
            targetDelay_ = std::min(targetDelay_, maxUsable);
            currentDelay_ = std::min(currentDelay_, maxUsable);
            prevDelay_ = std::min(prevDelay_, maxUsable);
        }
    }

    void setSettings(const VoiceSettings& s) noexcept
    {
        auto clampFinite = [](float v, float lo, float hi, float def) noexcept {
            if (!std::isfinite(v)) return def;
            return std::clamp(v, lo, hi);
        };
        VoiceSettings next = s;
        next.inputGainDb = clampFinite(s.inputGainDb, -24.0f, 24.0f, 0.0f);
        next.monoLowFreqHz = clampFinite(s.monoLowFreqHz, 40.0f, 200.0f, 120.0f);
        next.plosiveAmount = clampFinite(s.plosiveAmount, 0.0f, 100.0f, 30.0f);
        next.breathAmount = clampFinite(s.breathAmount, 0.0f, 100.0f, 20.0f);
        next.deesserFreqHz = clampFinite(s.deesserFreqHz, 3000.0f, 12000.0f, 6500.0f);
        next.deesserSensitivity = clampFinite(s.deesserSensitivity, 0.0f, 100.0f, 40.0f);
        next.deesserMaxReductionDb = clampFinite(s.deesserMaxReductionDb, 0.0f, 12.0f, 6.0f);
        next.deesserReleaseMs = clampFinite(s.deesserReleaseMs, 20.0f, 200.0f, 80.0f);
        next.deesserLookaheadMs = (s.deesserLookaheadMs == 3 || s.deesserLookaheadMs == 5)
            ? s.deesserLookaheadMs : 0;
        next.deesserMode = (s.deesserMode == 1) ? 1 : 0;
        next.deesserQ = clampFinite(s.deesserQ, 1.0f, 4.0f, kDeesserQDefault);
        next.resonanceLowAmount = clampFinite(s.resonanceLowAmount, 0.0f, 100.0f, 30.0f);
        next.resonanceMidAmount = clampFinite(s.resonanceMidAmount, 0.0f, 100.0f, 30.0f);
        next.resonanceHighAmount = clampFinite(s.resonanceHighAmount, 0.0f, 100.0f, 30.0f);
        next.resonanceSharpness = clampFinite(s.resonanceSharpness, 1.0f, 4.0f, kResonanceQ);
        next.resonanceThresholdDb = clampFinite(s.resonanceThresholdDb, -30.0f, 0.0f, -12.0f);
        next.resonanceMaxReductionDb = clampFinite(s.resonanceMaxReductionDb, 0.0f, 12.0f, 8.0f);
        next.resonanceReleaseMs = clampFinite(s.resonanceReleaseMs, 30.0f, 400.0f, 150.0f);
        for (size_t b = 0; b < kResonanceBandCount; ++b)
        {
            next.resonanceFreqSemitones[b] = clampFinite(s.resonanceFreqSemitones[b], -12.0f, 12.0f, 0.0f);
            next.resonanceThresholdTrimDb[b] = clampFinite(s.resonanceThresholdTrimDb[b], -12.0f, 12.0f, 0.0f);
        }
        next.presenceFreqHz = clampFinite(s.presenceFreqHz, 2000.0f, 5000.0f, 3500.0f);
        next.presenceGainDb = clampFinite(s.presenceGainDb, -6.0f, 6.0f, 2.0f);
        next.levelerMode = (s.levelerMode == 1) ? 1 : 0;
        next.levelerStrength = clampFinite(s.levelerStrength, 0.0f, 100.0f, 30.0f);
        next.levelerMaxCorrectionDb = clampFinite(s.levelerMaxCorrectionDb, 0.0f, 6.0f, 4.0f);
        next.levelerSpillDb = clampFinite(s.levelerSpillDb, -60.0f, -18.0f, -42.0f);
        next.mix = clampFinite(s.mix, 0.0f, 100.0f, 100.0f);
        next.outputGainDb = clampFinite(s.outputGainDb, -24.0f, 12.0f, 0.0f);

        const bool freqDirty = !coeffsValid_
            || next.deesserFreqHz != settings_.deesserFreqHz
            || next.deesserQ != settings_.deesserQ;
        const bool resQDirty = !coeffsValid_
            || next.resonanceSharpness != settings_.resonanceSharpness
            || next.resonanceFreqSemitones != settings_.resonanceFreqSemitones;
        const bool targetsDirty = !targetsValid_
            || next.inputGainDb != settings_.inputGainDb
            || next.outputGainDb != settings_.outputGainDb
            || next.mix != settings_.mix
            || next.monoLowOn != settings_.monoLowOn
            || next.monoLowFreqHz != settings_.monoLowFreqHz
            || next.plosiveAmount != settings_.plosiveAmount
            || next.breathAmount != settings_.breathAmount
            || next.deesserSensitivity != settings_.deesserSensitivity
            || next.deesserMaxReductionDb != settings_.deesserMaxReductionDb
            || next.deesserReleaseMs != settings_.deesserReleaseMs
            || next.resonanceLowAmount != settings_.resonanceLowAmount
            || next.resonanceMidAmount != settings_.resonanceMidAmount
            || next.resonanceHighAmount != settings_.resonanceHighAmount
            || next.resonanceThresholdDb != settings_.resonanceThresholdDb
            || next.resonanceThresholdTrimDb != settings_.resonanceThresholdTrimDb
            || next.resonanceMaxReductionDb != settings_.resonanceMaxReductionDb
            || next.resonanceReleaseMs != settings_.resonanceReleaseMs
            || next.presenceOn != settings_.presenceOn
            || next.presenceFreqHz != settings_.presenceFreqHz
            || next.presenceGainDb != settings_.presenceGainDb
            || next.levelerOn != settings_.levelerOn
            || next.levelerMode != settings_.levelerMode
            || next.levelerStrength != settings_.levelerStrength
            || next.levelerMaxCorrectionDb != settings_.levelerMaxCorrectionDb
            || next.levelerSpillDb != settings_.levelerSpillDb;
        const bool delayDirty = next.deesserLookaheadMs != settings_.deesserLookaheadMs;

        settings_ = next;
        if (freqDirty)
            updateDetectionCoefficients();
        if (resQDirty)
            updateResonanceDetectionCoefficients();
        if (targetsDirty)
            recomputeTargets();
        if (delayDirty)
        {
            // A lookahead change moves the latency: crossfade the
            // delay tap over 5 ms (spec 5.3) instead of stepping it.
            // If a previous crossfade is still in progress, anchor
            // from its dominant tap instead of reverting to an older
            // currentDelay_.
            prevDelay_ = delayFading_
                ? ((delayFadePos_ >= 0.5f) ? targetDelay_ : prevDelay_)
                : currentDelay_;
            targetDelay_ = std::min(
                lookaheadSamplesFor(sampleRate_, settings_.deesserLookaheadMs),
                std::max(0, ringSize_ - 1));
            delayFadePos_ = 0.0f;
            delayFading_ = (prevDelay_ != targetDelay_);
            if (!delayFading_)
                currentDelay_ = targetDelay_;
        }
    }

    void reset() noexcept
    {
        for (auto& b : monoHp_) b.reset();
        for (auto& b : plosiveShelf_) b.reset();
        for (auto& ch : lfLp_)
            for (auto& b : ch) b.reset();
        for (auto& b : lfHp20_) b.reset();
        for (auto& ch : mfBp_)
            for (auto& b : ch) b.reset();
        for (auto& ch : voicedBp_)
            for (auto& b : ch) b.reset();
        for (auto& b : hf4Hp_) b.reset();
        monoCoeffsValid_ = false;
        bbSlowSq_ = 0.0f;
        lfSq_ = 0.0f;
        lfSlowSq_ = 0.0f;
        lfCrestSq_ = 0.0f;
        lfPeak_ = 0.0f;
        mfSq_ = 0.0f;
        voicedSq_ = 0.0f;
        hf4Sq_ = 0.0f;
        plosiveGrDb_ = 0.0f;
        plosiveSmoothedGrDb_ = 0.0f;
        plosiveConfirm_ = 0;
        breathGrDb_ = 0.0f;
        breathSmoothedGrDb_ = 0.0f;
        breathState_ = BreathState::Idle;
        breathCandSamples_ = 0;
        breathAttenSamples_ = 0;
        breathDropSamples_ = 0;
        voicedPeakDb_ = 0.0f; // full-scale reference until voiced material is seen
        for (auto& b : hp_) b.reset();
        for (auto& b : peak_) b.reset();
        for (auto& band : resBp_)
            for (auto& b : band) b.reset();
        for (auto& band : resPeak_)
            for (auto& b : band) b.reset();
        for (auto& b : presPeak_) b.reset();
        levRmsSq_ = 0.0f;
        levTargetDb_ = -120.0f;
        levGainDb_ = 0.0f;
        levSmoothedGainDb_ = 0.0f;
        levInitialized_ = false;
        levInitRemaining_ = 0;
        bbSq_ = 0.0f;
        hfSq_ = 0.0f;
        grDb_ = 0.0f;
        smoothedGrDb_ = 0.0f;
        resBbSq_ = 0.0f;
        resBandSq_.fill(0.0f);
        resGrDb_.fill(0.0f);
        resSmoothedGrDb_.fill(0.0f);
        resSmoothedBandLevelDb_.fill(-120.0f);
        presCoeffsValid_ = false;
        writePos_ = 0;
        currentDelay_ = std::min(
            lookaheadSamplesFor(sampleRate_, settings_.deesserLookaheadMs),
            std::max(0, ringSize_ - 1));
        targetDelay_ = currentDelay_;
        prevDelay_ = currentDelay_;
        delayFadePos_ = 0.0f;
        delayFading_ = false;
        std::fill(delayL_.begin(), delayL_.end(), 0.0f);
        std::fill(delayR_.begin(), delayR_.end(), 0.0f);
        std::fill(dryL_.begin(), dryL_.end(), 0.0f);
        std::fill(dryR_.begin(), dryR_.end(), 0.0f);
        smoothersPrimed_ = false;
    }

    // Feed only the delay rings (host-bypass path). The processor
    // resets the engine when bypass starts, then calls this for
    // every bypassed block so the rings hold current audio when
    // bypass ends: no stale audio and no silence hole, while the
    // GR envelopes and filter states stay reset until processing
    // resumes. The static gain smoothers are primed and advanced
    // so the input gain written into the rings matches the gain
    // process() will use. The mono-low stage (a static stage
    // before the delay line) is also run, so the ring content
    // matches the wet path's pre-delay signal and un-bypass does
    // not emit a few milliseconds of un-monoed audio; the
    // plosive / breath detectors and GRs stay reset, so those
    // gains re-engage from 0 dB with their attack smoothing.
    void feedDelayOnly(const float* left, const float* right, int numSamples) noexcept
    {
        if (left == nullptr || right == nullptr || numSamples <= 0)
            return;
        if (delayL_.empty())
            return;

        primeSmoothers();
        for (int n = 0; n < numSamples; ++n)
        {
            float inL = left[n];
            float inR = right[n];
            if (!std::isfinite(inL)) inL = 0.0f;
            if (!std::isfinite(inR)) inR = 0.0f;
            if (std::abs(inL) < 1e-18f) inL = 0.0f;
            if (std::abs(inR) < 1e-18f) inR = 0.0f;

            if (smoothersMoving_)
            {
                bool allConverged = true;
                allConverged &= advanceSmoother(smInGain_, tInGain_);
                allConverged &= advanceSmoother(smOutGain_, tOutGain_);
                allConverged &= advanceSmoother(smMix_, tMix_);
                smoothersMoving_ = !allConverged;
            }
            advanceMonoSmoothers();

            const float xL = inL * smInGain_;
            const float xR = inR * smInGain_;
            float yL, yR;
            processMonoLow(xL, xR, yL, yR);

            delayL_[static_cast<size_t>(writePos_)] = yL;
            delayR_[static_cast<size_t>(writePos_)] = yR;
            dryL_[static_cast<size_t>(writePos_)] = inL;
            dryR_[static_cast<size_t>(writePos_)] = inR;
            writePos_ = (writePos_ + 1) & ringMask_;
        }
    }

    // In-place stereo processing. left/right must hold numSamples
    // each. No allocation, no locks.
    void process(float* left, float* right, int numSamples) noexcept
    {
        if (left == nullptr || right == nullptr || numSamples <= 0)
            return;
        if (delayL_.empty())
            return; // prepare() not called yet; never touch the rings

        primeSmoothers();

        for (int n = 0; n < numSamples; ++n)
        {
            float inL = left[n];
            float inR = right[n];
            if (!std::isfinite(inL)) inL = 0.0f;
            if (!std::isfinite(inR)) inR = 0.0f;
            if (std::abs(inL) < 1e-18f) inL = 0.0f;
            if (std::abs(inR) < 1e-18f) inR = 0.0f;

            // Smooth the static gains (10 ms one-pole, SD-Blast
            // pattern) so automation / knob moves do not step.
            if (smoothersMoving_)
            {
                bool allConverged = true;
                allConverged &= advanceSmoother(smInGain_, tInGain_);
                allConverged &= advanceSmoother(smOutGain_, tOutGain_);
                allConverged &= advanceSmoother(smMix_, tMix_);
                smoothersMoving_ = !allConverged;
            }
            if (presMoving_)
            {
                bool converged = advanceSmoother(smPresGainDb_, tPresGainDb_);
                converged &= advanceSmoother(smPresFreq_, tPresFreq_);
                presMoving_ = !converged;
            }
            updatePresenceCoefficients();

            const float dryL = inL;
            const float dryR = inR;
            const float xL = inL * smInGain_;
            const float xR = inR * smInGain_;

            // --- Mono low (stage 1) ---
            advanceMonoSmoothers();
            float yL, yR;
            processMonoLow(xL, xR, yL, yR);

            // --- Detector bank A (undelayed post-mono signal).
            // Stereo-linked RMS: (L^2 + R^2) / 2 (spec 5.1).
            // Broadband (fast 5 ms and slow 100 ms), de-esser HF
            // sidechain, LF 20..120 Hz, MF 300 Hz..3 kHz, voiced
            // band 150..1000 Hz and HF >= 4 kHz. All detection in
            // this engine reads bank A (or bank B after the
            // de-esser); the plosive / breath gains below apply
            // to yL/yR after detection, so detection never sees
            // its own gain.
            const float bbInstant = 0.5f * (yL * yL + yR * yR);
            bbSq_ += (bbInstant - bbSq_) * rmsAlpha_;
            bbSlowSq_ += (bbInstant - bbSlowSq_) * bbSlowAlpha_;
            const float hpL = hp_[0].process(yL);
            const float hpR = hp_[1].process(yR);
            hfSq_ += (0.5f * (hpL * hpL + hpR * hpR) - hfSq_) * rmsAlpha_;

            // LF band: 4th-order Butterworth low-pass at the
            // plosive cutoff (also the plosive reduction band),
            // plus a 20 Hz high-pass for the detection signal so
            // DC and sub-sonic rumble do not count as LF energy.
            const float lfRawL = static_cast<float>(lfLp_[0][1].process(lfLp_[0][0].process(static_cast<double>(yL))));
            const float lfRawR = static_cast<float>(lfLp_[1][1].process(lfLp_[1][0].process(static_cast<double>(yR))));
            const float lfDetL = static_cast<float>(lfHp20_[0].process(static_cast<double>(lfRawL)));
            const float lfDetR = static_cast<float>(lfHp20_[1].process(static_cast<double>(lfRawR)));
            const float lfInstant = 0.5f * (lfDetL * lfDetL + lfDetR * lfDetR);
            lfSq_ += (lfInstant - lfSq_) * rmsAlpha_;
            lfSlowSq_ += (lfInstant - lfSlowSq_) * lfSlowAlpha_;
            lfCrestSq_ += (lfInstant - lfCrestSq_) * lfCrestAlpha_;
            const float lfAbs = std::max(std::abs(lfDetL), std::abs(lfDetR));
            const float lfPeakCoeff = (lfAbs > lfPeak_) ? lfPeakAttackCoeff_ : lfPeakReleaseCoeff_;
            lfPeak_ += (lfAbs - lfPeak_) * (1.0f - lfPeakCoeff);

            const float mfL = mfBp_[0][1].process(mfBp_[0][0].process(yL));
            const float mfR = mfBp_[1][1].process(mfBp_[1][0].process(yR));
            mfSq_ += (0.5f * (mfL * mfL + mfR * mfR) - mfSq_) * rmsAlpha_;

            const float vL = static_cast<float>(voicedBp_[0][1].process(voicedBp_[0][0].process(static_cast<double>(yL))));
            const float vR = static_cast<float>(voicedBp_[1][1].process(voicedBp_[1][0].process(static_cast<double>(yR))));
            voicedSq_ += (0.5f * (vL * vL + vR * vR) - voicedSq_) * rmsAlpha_;

            const float h4L = hf4Hp_[0].process(yL);
            const float h4R = hf4Hp_[1].process(yR);
            hf4Sq_ += (0.5f * (h4L * h4L + h4R * h4R) - hf4Sq_) * rmsAlpha_;

            // --- Plosive suppression (stage 2, spec 5.5) ---
            // Composite gate: LF energy rise (fast vs slow LF
            // RMS), LF-MF energy ratio and LF crest factor (LF
            // peak against a 25 ms LF RMS; a 5 ms RMS follows a
            // burst too closely and compresses the crest
            // separation between a decaying burst and a steady
            // vowel). The gate must hold for 2 ms (see
            // kPlosiveConfirmMs note at the constants): a male
            // vowel onset satisfies all three conditions for
            // only 0.77 ms, while a burst sustains them.
            float plosiveTarget = 0.0f;
            if (settings_.plosiveOn && plosiveCapDb_ > 0.0f && lfSq_ >= kGateMinPower)
            {
                // Compare in the power domain to avoid 5 log10() calls per sample.
                const bool ratioOk = lfSq_ >= mfSq_ * kPlosiveRatioPow;
                const bool crestOk = (lfPeak_ * lfPeak_) >= lfCrestSq_ * kPlosiveCrestPow;
                const bool riseOk = lfSq_ >= lfSlowSq_ * kPlosiveRisePow;
                if (ratioOk && crestOk && riseOk)
                {
                    if (plosiveConfirm_ < plosiveConfirmSamples_)
                        ++plosiveConfirm_;
                }
                else
                    plosiveConfirm_ = 0;
                if (plosiveConfirm_ >= plosiveConfirmSamples_)
                    plosiveTarget = plosiveCapDb_;
            }
            else
                plosiveConfirm_ = 0;
            // Branching dB-domain envelope: ~1 ms attack, 50 ms
            // release (stage-2 plan 2.2). Sub-0.0001 dB values
            // snap to exactly 0 so the settled path is bit-exact.
            const float plosiveCoeff = (plosiveTarget > plosiveGrDb_)
                ? attackCoeff_ : plosiveReleaseCoeff_;
            plosiveGrDb_ += (plosiveTarget - plosiveGrDb_) * (1.0f - plosiveCoeff);
            if (std::abs(plosiveGrDb_) < 1e-4f) plosiveGrDb_ = 0.0f;
            // Reduction: dynamic RBJ low-shelf at 120 Hz (slope 1.0).
            // Unlike subtracting an uncompensated 4th-order low-pass
            // (whose -180 deg phase shift at the cutoff boosts 120 Hz
            // by +3.7 dB and 55 Hz by +0.3 dB), a low-shelf reliably
            // attenuates the plosive band while keeping the mid burst
            // band untouched. At 0 dB GR the filter runs identity
            // coefficients so the output stays bit-identical.
            applyLowShelfCoefficients(plosiveShelf_[0], plosiveShelf_[1],
                                      plosiveShelfSinW_, plosiveShelfCosW_,
                                      -plosiveGrDb_);
            yL = static_cast<float>(plosiveShelf_[0].process(static_cast<double>(yL)));
            yR = static_cast<float>(plosiveShelf_[1].process(static_cast<double>(yR)));

            // --- Breath adjustment (stage 3, spec 5.4) ---
            // Voiced-peak reference for the relative-level
            // condition: the broadband level of recent voiced
            // material (voiced band within 10 dB of broadband),
            // tracked with instant attack and a 2 s decay while
            // voiced material continues. It starts at 0 dBFS (a
            // full-scale reference) so breath material at the
            // start of a stream can still be detected, and it
            // does not decay during non-voiced material, so the
            // reference stays stable across a breath segment.
            const bool bbAboveGate = bbSq_ >= kGateMinPower;
            const bool isVoiced = bbAboveGate && (voicedSq_ >= bbSq_ * kBreathNonVoicedPow);
            float bbDb = -120.0f;
            if (isVoiced)
            {
                bbDb = 10.0f * std::log10(bbSq_);
                if (bbDb > voicedPeakDb_)
                    voicedPeakDb_ = bbDb;
                else
                    voicedPeakDb_ += (bbDb - voicedPeakDb_) * voicedDecayAlpha_;
            }

            bool breathCandidate = false;
            if (settings_.breathOn && bbAboveGate)
            {
                const bool nonVoiced = !isVoiced;
                if (nonVoiced)
                {
                    const bool hfOk = (hf4Sq_ >= bbSq_ * kBreathHfRatioThreshold);
                    // Envelope crest in the power domain (avoids log10 per sample).
                    const bool riseOk = (bbSq_ < bbSlowSq_ * kBreathRisePow)
                        && (bbSq_ > bbSlowSq_ * kBreathFallPow);
                    if (hfOk && riseOk)
                    {
                        bbDb = 10.0f * std::log10(bbSq_);
                        const bool relOk = bbDb < voicedPeakDb_ - kBreathRelLevelDb;
                        breathCandidate = relOk;
                    }
                }
            }

            // Online state machine (spec 5.4 as amended by the
            // 2026-12-22 audit fix): attenuation starts after
            // the conditions hold for 45 ms (was 50 ms; the
            // 45 ms hold is provisional, to be confirmed by
            // listening), and auto-recovers after 500 ms of
            // continuous candidate state so whisper is not held
            // down. The breath gain is applied to the delayed
            // tap below, so the de-esser lookahead is shared and
            // the untreated interval is the 45 ms hold less the
            // lookahead (45 / 42 / 40 ms at Off / 3 ms / 5 ms).
            // 45 ms is the shortest hold that keeps the
            // no-false-trigger guard, measured with the
            // consecutive-candidate rule below: an 80 ms sibilant
            // is a candidate for ~40 ms of its burst plus a
            // decaying tail, so a shorter hold falsely
            // attenuates it. Candidate requires consecutive
            // candidate samples: a dropout hold here would let
            // the count survive the gaps and the tail after a
            // short burst ends, so Candidate resets to Idle on
            // the first non-candidate sample. The dropout hold
            // (~15 ms) still applies in Attenuating / Recovered,
            // where flicker must not cut an ongoing attenuation
            // short.
            switch (breathState_)
            {
                case BreathState::Idle:
                    if (breathCandidate)
                    {
                        breathState_ = BreathState::Candidate;
                        breathCandSamples_ = 0;
                        breathDropSamples_ = 0;
                    }
                    break;
                case BreathState::Candidate:
                    if (!breathCandidate)
                    {
                        breathState_ = BreathState::Idle;
                        breathCandSamples_ = 0;
                        breathDropSamples_ = 0;
                    }
                    else if (++breathCandSamples_ >= breathCandThresholdSamples_)
                    {
                        breathState_ = BreathState::Attenuating;
                        breathAttenSamples_ = 0;
                        breathDropSamples_ = 0;
                    }
                    break;
                case BreathState::Attenuating:
                    if (!breathCandidate)
                    {
                        if (++breathDropSamples_ >= breathDropThresholdSamples_)
                        {
                            breathState_ = BreathState::Idle;
                            breathDropSamples_ = 0;
                        }
                    }
                    else
                    {
                        breathDropSamples_ = 0;
                        if (++breathAttenSamples_ >= breathMaxSamples_)
                            breathState_ = BreathState::Recovered;
                    }
                    break;
                case BreathState::Recovered:
                    if (!breathCandidate)
                    {
                        if (++breathDropSamples_ >= breathDropThresholdSamples_)
                        {
                            breathState_ = BreathState::Idle;
                            breathDropSamples_ = 0;
                        }
                    }
                    else
                        breathDropSamples_ = 0;
                    break;
            }
            const float breathTarget = (breathState_ == BreathState::Attenuating)
                ? breathCapDb_ : 0.0f;
            const float breathCoeff = (breathTarget > breathGrDb_)
                ? breathAttackCoeff_ : breathReleaseCoeff_;
            breathGrDb_ += (breathTarget - breathGrDb_) * (1.0f - breathCoeff);
            if (std::abs(breathGrDb_) < 1e-4f) breathGrDb_ = 0.0f;
            // The gain value is computed here (undelayed
            // detector timeline) but applied to the delayed tap
            // below, so the lookahead delay is shared with
            // breath gain (audit fix 2026-12-22).
            const float breathGain = std::exp(-breathGrDb_ * kLn10Over20);

            // --- De-esser detection (bank A values) ---

            float grTarget = 0.0f;
            if (settings_.deesserOn && bbSq_ >= kGateMinPower)
            {
                // Lower gate: below -60 dBFS broadband RMS the
                // detector stops, so hiss on the noise floor cannot
                // trigger it (spec 5.3). Pre-check in power domain
                // to skip log10() on sub-threshold frames.
                if (hfSq_ > bbSq_ * thresholdPow_)
                {
                    const float ratioDb = 10.0f * std::log10(std::max(hfSq_, 1e-20f) / bbSq_);
                    const float excess = ratioDb - thresholdDb_;
                    if (excess > 0.0f)
                        grTarget = std::min(excess, settings_.deesserMaxReductionDb);
                }
            }

            // Branching envelope detector in the log (dB) domain
            // (spec 5.1, Giannoulis/Massberg/Reiss 2012): fast
            // attack (~1 ms) when the target rises, the Deesser
            // Release time constant when it falls. Reductions
            // below 0.0001 dB are inaudible; snapping them to
            // exactly 0 keeps the bit-identity guarantee (the
            // peaking filter goes identity) instead of leaving an
            // asymptotic tail of microscopic gain.
            const float envCoeff = (grTarget > grDb_) ? attackCoeff_ : releaseCoeff_;
            grDb_ += (grTarget - grDb_) * (1.0f - envCoeff);
            if (std::abs(grDb_) < 1e-4f) grDb_ = 0.0f;

            // --- Lookahead delay (audio path + Dry tap) ---
            delayL_[static_cast<size_t>(writePos_)] = yL;
            delayR_[static_cast<size_t>(writePos_)] = yR;
            dryL_[static_cast<size_t>(writePos_)] = dryL;
            dryR_[static_cast<size_t>(writePos_)] = dryR;

            // During a delay change the primary tap is the NEW
            // delay; the crossfade below blends from the old tap.
            const int readDelay = delayFading_ ? targetDelay_ : currentDelay_;
            float xdL = readTap(delayL_, readDelay);
            float xdR = readTap(delayR_, readDelay);
            float ddL = readTap(dryL_, readDelay);
            float ddR = readTap(dryR_, readDelay);
            if (delayFading_)
            {
                // Crossfade from the previous delay tap to the new
                // one over 5 ms (spec 5.3).
                delayFadePos_ += 1.0f / delayFadeLenSamples_;
                const float t = std::min(delayFadePos_, 1.0f);
                const float oL = readTap(delayL_, prevDelay_);
                const float oR = readTap(delayR_, prevDelay_);
                const float odL = readTap(dryL_, prevDelay_);
                const float odR = readTap(dryR_, prevDelay_);
                xdL = oL + (xdL - oL) * t;
                xdR = oR + (xdR - oR) * t;
                ddL = odL + (ddL - odL) * t;
                ddR = odR + (ddR - odR) * t;
                if (t >= 1.0f)
                {
                    currentDelay_ = targetDelay_;
                    delayFading_ = false;
                }
            }
            writePos_ = (writePos_ + 1) & ringMask_;

            // --- Breath gain (stage 3), applied to the delayed
            // tap: the detector already ran on the undelayed
            // signal above, so applying the gain here moves the
            // attenuation earlier relative to the audio by the
            // lookahead (up to 5 ms) without changing what the
            // detector sees. With lookahead Off this is a no-op
            // move (delay 0: the tap holds the sample just
            // written). The Dry tap is unaffected either way.
            xdL *= breathGain;
            xdR *= breathGain;

            // --- De-esser dynamic RBJ Peaking EQ (attenuation) ---
            // Coefficients follow the GR every sample (one shared
            // computation for both channels). At 0 dB the filter
            // runs with identity coefficients, so the output is
            // bit-identical to the input (see the header comment)
            // and the Delta residual is exactly 0. Recomputing
            // every sample (instead of only on a > 1e-4 dB change)
            // matters: a change-threshold cache would freeze the
            // coefficients at the last significant GR value and
            // leave a microscopic gain in the settled tail.
            // Apply smoothed GR directly so toggling de-esser off
            // ramps smoothly to 0 dB via grTarget = 0 instead of
            // flushing filter state abruptly (click-free).
            const float gainDb = -grDb_;
            if (settings_.deesserMode == 1)
                applyHighShelfCoefficients(peak_[0], peak_[1], peakSinW_, peakCosW_, gainDb);
            else
                applyPeakCoefficients(peak_[0], peak_[1], peakSinW_, peakCosW_,
                                      settings_.deesserQ, gainDb);
            const float deL = peak_[0].process(xdL);
            const float deR = peak_[1].process(xdR);

            // --- Detector bank B + 5-band resonance suppression ---
            // Detection runs on the de-esser output: detecting on
            // the pre-de-esser signal would let sibilance energy
            // trigger the high band and double-process it (spec
            // 5.2). Each band's GR target is
            //   min(max(bandRatioDb - thresholdDb[b], 0), capDb)
            // with thresholdDb[b] = shared Resonance Threshold +
            // the Advanced per-band trim, and capDb =
            // MaxReduction * Amount / 100.
            const float resBbInstant = 0.5f * (deL * deL + deR * deR);
            resBbSq_ += (resBbInstant - resBbSq_) * rmsAlpha_;
            const bool resGateOpen = settings_.resonanceOn && resBbSq_ >= kGateMinPower;
            for (size_t b = 0; b < kResonanceBandCount; ++b)
            {
                const float bpL = resBp_[b][0].process(deL);
                const float bpR = resBp_[b][1].process(deR);
                const float bandInstant = 0.5f * (bpL * bpL + bpR * bpR);
                resBandSq_[b] += (bandInstant - resBandSq_[b]) * rmsAlpha_;

                float target = 0.0f;
                if (resGateOpen && resBandSq_[b] > resBbSq_ * resThresholdPow_[b])
                {
                    const float ratioDb = std::max(
                        10.0f * std::log10(resBandSq_[b] / resBbSq_), -120.0f);
                    const float excess = ratioDb - resThresholdDb_[b];
                    if (excess > 0.0f)
                        target = std::min(excess, resCapDb_[b]);
                }
                const float coeff = (target > resGrDb_[b]) ? attackCoeff_ : resReleaseCoeff_;
                resGrDb_[b] += (target - resGrDb_[b]) * (1.0f - coeff);
                if (std::abs(resGrDb_[b]) < 1e-4f) resGrDb_[b] = 0.0f;
            }

            // 5 serial dynamic peaking filters. At 0 dB GR each
            // band runs identity coefficients, so the serial
            // chain stays bit-identical.
            float resL = deL;
            float resR = deR;
            const float resQ = settings_.resonanceSharpness;
            for (size_t b = 0; b < kResonanceBandCount; ++b)
            {
                const float bandGainDb = -resGrDb_[b];
                applyPeakCoefficients(resPeak_[b][0], resPeak_[b][1],
                                      resSinW_[b], resCosW_[b], resQ,
                                      bandGainDb);
                resL = resPeak_[b][0].process(resL);
                resR = resPeak_[b][1].process(resR);
            }

            // --- Presence (static peaking) ---
            float wetL = presPeak_[0].process(resL);
            float wetR = presPeak_[1].process(resR);

            // --- RMS leveler (stage 7, spec 5.6) ---
            // Measured on the presence output (the final level
            // before Mix), stereo-linked: (L^2 + R^2) / 2 with
            // one-pole smoothing (see the constants note: no
            // moving-average buffer). The same correction gain
            // applies to both channels.
            const float levInstant = 0.5f * (wetL * wetL + wetR * wetR);
            levRmsSq_ += (levInstant - levRmsSq_) * levRmsAlpha_;
            if (settings_.levelerOn && settings_.levelerStrength > 0.0f)
            {
                const float curDb = 10.0f * std::log10(std::max(levRmsSq_, 1e-20f));
                if (curDb >= settings_.levelerSpillDb)
                {
                    if (!levInitialized_)
                    {
                        // First active window: the target becomes
                        // this window's RMS and the gain starts at
                        // 0 dB (spec 5.6). The target tracks the
                        // current RMS for 3 window lengths (the
                        // one-pole settling time) so it is not
                        // frozen at the still-rising value seen at
                        // the Spill crossing.
                        levInitialized_ = true;
                        levInitRemaining_ = 3 * levWindowSamples_;
                        levTargetDb_ = curDb;
                        levGainDb_ = 0.0f;
                    }
                    if (levInitRemaining_ > 0)
                    {
                        levTargetDb_ = curDb;
                        levGainDb_ = 0.0f;
                        --levInitRemaining_;
                    }
                    else
                    {
                        // Long-term target: 10x-window time
                        // constant, updated only at/above Spill.
                        levTargetDb_ += (curDb - levTargetDb_) * levTargetAlpha_;
                        const float desiredDb = std::clamp(
                            (levTargetDb_ - curDb) * (settings_.levelerStrength * 0.01f),
                            -settings_.levelerMaxCorrectionDb,
                            settings_.levelerMaxCorrectionDb);
                        // Branching smoothing: reducing the gain
                        // (a louder segment) uses the attack time,
                        // raising it back uses the release time, so
                        // the correction applies quickly and returns
                        // slowly (spec 5.6).
                        const float coeff = (desiredDb < levGainDb_)
                            ? levAttackCoeff_ : levReleaseCoeff_;
                        levGainDb_ += (desiredDb - levGainDb_) * (1.0f - coeff);
                        // Snap to exactly 0 dB only when settled
                        // there (desired also ~0). An unconditional
                        // sub-0.0001 dB snap would re-zero the gain
                        // every sample: with a 1.5 s release the
                        // per-sample step away from 0 is below
                        // 0.0001 dB, so the gain could never leave 0.
                        if (std::abs(levGainDb_) < 1e-4f
                            && std::abs(desiredDb) < 1e-4f)
                            levGainDb_ = 0.0f;
                    }
                }
                // Below Spill: Hold. Neither the target nor the
                // gain moves, so a pause cannot wind the gain up
                // and the first phrase after the pause does not
                // jump (spec 5.6).
            }
            else
            {
                // Off / Strength 0%: ramp smoothly to unity gain
                // when disengaging while active (click-free), and
                // snap to exactly 0 dB (unity) once settled so the
                // settled path stays bit-identical.
                if (levGainDb_ != 0.0f)
                {
                    levGainDb_ += (0.0f - levGainDb_) * smoothAlpha_;
                    if (std::abs(levGainDb_) < 1e-4f)
                        levGainDb_ = 0.0f;
                }
                if (levGainDb_ == 0.0f)
                {
                    levInitialized_ = false;
                    levInitRemaining_ = 0;
                }
            }
            if (levGainDb_ != 0.0f)
            {
                const float levGain = std::exp(levGainDb_ * kLn10Over20);
                wetL *= levGain;
                wetR *= levGain;
            }

            float outL, outR;
            if (settings_.deesserListen && settings_.deesserOn)
            {
                // Sidechain trigger listen: monitor the de-esser
                // HPF output directly to dial in Deesser Freq.
                outL = hpL * smOutGain_;
                outR = hpR * smOutGain_;
            }
            else if (settings_.deesserDelta)
            {
                if (settings_.deesserOn)
                {
                    // Delta listen: the de-esser stage-internal
                    // removed component only (filter input -
                    // output). With GR = 0 dB the filter is
                    // identity, so this is exactly 0.
                    outL = (xdL - deL) * smOutGain_;
                    outR = (xdR - deR) * smOutGain_;
                }
                else
                {
                    // Deesser Off disables Delta: the raw input
                    // (spec 5.3).
                    outL = ddL * smOutGain_;
                    outR = ddR * smOutGain_;
                }
            }
            else if (settings_.resonanceDelta)
            {
                if (settings_.resonanceOn)
                {
                    // Resonance Delta listen: removed resonances
                    // only (de-esser output - resonance output).
                    outL = (deL - resL) * smOutGain_;
                    outR = (deR - resR) * smOutGain_;
                }
                else
                {
                    outL = ddL * smOutGain_;
                    outR = ddR * smOutGain_;
                }
            }
            else
            {
                const float effMix = smMix_;
                outL = (ddL * (1.0f - effMix) + wetL * effMix) * smOutGain_;
                outR = (ddR * (1.0f - effMix) + wetR * effMix) * smOutGain_;
            }

            if (!std::isfinite(outL)) outL = 0.0f;
            if (!std::isfinite(outR)) outR = 0.0f;
            left[n] = outL;
            right[n] = outR;
        }

        smoothedGrDb_ = grDb_;
        resSmoothedGrDb_ = resGrDb_;
        for (size_t b = 0; b < kResonanceBandCount; ++b)
            resSmoothedBandLevelDb_[b] = 10.0f * std::log10(std::max(resBandSq_[b], 1e-12f));
        plosiveSmoothedGrDb_ = plosiveGrDb_;
        breathSmoothedGrDb_ = breathGrDb_;
        levSmoothedGainDb_ = levGainDb_;
    }

    float getGainReductionDb() const noexcept { return smoothedGrDb_; }
    float getPlosiveGrDb() const noexcept { return plosiveSmoothedGrDb_; }
    float getBreathGrDb() const noexcept { return breathSmoothedGrDb_; }
    // 3-group summary for the existing 3 sidebar meters:
    // 0 = low (max of 350 / 800 Hz), 1 = mid (1.8 kHz),
    // 2 = high (max of 4 / 11 kHz).
    float getResonanceGrDb(int band) const noexcept
    {
        if (band == 0) return std::max(resSmoothedGrDb_[0], resSmoothedGrDb_[1]);
        if (band == 1) return resSmoothedGrDb_[2];
        if (band == 2) return std::max(resSmoothedGrDb_[3], resSmoothedGrDb_[4]);
        return 0.0f;
    }
    // Individual band GR for all 5 bands (0..4).
    float getResonanceBandGrDb(int band) const noexcept
    {
        return (band >= 0 && band < static_cast<int>(kResonanceBandCount))
            ? resSmoothedGrDb_[static_cast<size_t>(band)] : 0.0f;
    }
    // Per-band detector level in dBFS (smoothed band power, for
    // the filter-bank level display; not a GR value). -120 dB
    // when the band is silent.
    float getResonanceBandLevelDb(int band) const noexcept
    {
        return (band >= 0 && band < static_cast<int>(kResonanceBandCount))
            ? resSmoothedBandLevelDb_[static_cast<size_t>(band)] : -120.0f;
    }
    // Leveler correction gain in dB (bipolar, -6..+6 display range).
    float getLevelerGainDb() const noexcept { return levSmoothedGainDb_; }
    float getLevelerTargetDb() const noexcept { return levTargetDb_; }
    float getLevelerRmsDb() const noexcept
    {
        return 10.0f * std::log10(std::max(levRmsSq_, 1e-20f));
    }
    int getLatencySamples() const noexcept { return targetDelay_; }
    int getDelayRingCapacity() const noexcept { return ringSize_; }
    double getSampleRate() const noexcept { return sampleRate_; }

private:
    // ln(10)/20: gain = exp(-GR * kLn10Over20) == 10^(-GR/20).
    static constexpr float kLn10Over20 = 0.1151292546497023f;
    // Power-domain constants matching the dB thresholds (avoids per-sample log10).
    static constexpr float kGateMinPower = 1e-6f;            // -60 dBFS
    static constexpr float kPlosiveRatioPow = 15.8489319f;   // 10^(12 / 10)
    static constexpr float kPlosiveCrestPow = 6.3095734f;    // 10^(8 / 10)
    static constexpr float kPlosiveRisePow = 1.9952623f;     // 10^(3 / 10)
    static constexpr float kBreathNonVoicedPow = 0.1f;       // 10^(-10 / 10)
    static constexpr float kBreathRisePow = 3.1622777f;      // 10^(5 / 10)
    static constexpr float kBreathFallPow = 0.5011872f;      // 10^(-3 / 10)

    // Direct-form-II transposed biquad (float).
    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1 = 0.0f, z2 = 0.0f;

        void reset() noexcept { z1 = z2 = 0.0f; }

        void setIdentity() noexcept
        {
            b0 = 1.0f; b1 = 0.0f; b2 = 0.0f; a1 = 0.0f; a2 = 0.0f;
        }

        float process(float x) noexcept
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            if (std::abs(z1) < 1e-18f) z1 = 0.0f;
            if (std::abs(z2) < 1e-18f) z2 = 0.0f;
            return y;
        }
    };

    // Double-precision biquad for low-frequency filters (20..120 Hz,
    // mono low at 40 Hz) so coefficient quantization stays negligible
    // even at 192 kHz.
    struct BiquadD
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        double z1 = 0.0, z2 = 0.0;

        void reset() noexcept { z1 = z2 = 0.0; }

        void setIdentity() noexcept
        {
            b0 = 1.0; b1 = 0.0; b2 = 0.0; a1 = 0.0; a2 = 0.0;
        }

        double process(double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            if (std::abs(z1) < 1e-18) z1 = 0.0;
            if (std::abs(z2) < 1e-18) z2 = 0.0;
            return y;
        }
    };

    static float onePoleCoeff(double tauSeconds, double sampleRate) noexcept
    {
        return static_cast<float>(std::exp(-1.0 / (sampleRate * std::max(0.0001, tauSeconds))));
    }

    static double safeW0(float freqHz, double sampleRate) noexcept
    {
        const double safeFreq = std::clamp(static_cast<double>(freqHz), 1.0, sampleRate * 0.49);
        return 2.0 * 3.141592653589793 * safeFreq / sampleRate;
    }

    float readTap(const std::vector<float>& ring, int delay) const noexcept
    {
        const int idx = (writePos_ - delay) & ringMask_;
        return ring[static_cast<size_t>(idx)];
    }

    bool advanceSmoother(float& value, float target) noexcept
    {
        const float eps = 1e-6f * std::max(1.0f, std::abs(target));
        if (std::abs(target - value) <= eps)
        {
            value = target;
            return true;
        }
        value += (target - value) * smoothAlpha_;
        if (std::abs(target - value) <= eps)
        {
            value = target;
            return true;
        }
        return false;
    }

    void primeSmoothers() noexcept
    {
        if (!smoothersPrimed_)
        {
            smInGain_ = tInGain_;
            smOutGain_ = tOutGain_;
            smMix_ = tMix_;
            smPresGainDb_ = tPresGainDb_;
            smPresFreq_ = tPresFreq_;
            presCoeffsValid_ = false;
            smMonoMix_ = tMonoMix_;
            smMonoFreq_ = tMonoFreq_;
            monoCoeffsValid_ = false;
            smoothersPrimed_ = true;
        }
    }

    // Mono-low smoothers: the On/Off blend (a short crossfade so
    // switching does not click, spec 5.1) and the crossover
    // frequency. Both use the shared 10 ms one-pole with snap.
    void advanceMonoSmoothers() noexcept
    {
        if (monoMoving_)
        {
            bool converged = advanceSmoother(smMonoMix_, tMonoMix_);
            converged &= advanceSmoother(smMonoFreq_, tMonoFreq_);
            monoMoving_ = !converged;
        }
        updateMonoCoefficients();
    }

    // Mono low (spec 3): Mid/Side decomposition; the Side signal
    // is high-passed with an LR4 crossover (two cascaded 2nd-order
    // Butterworth sections) at Mono Low Freq, removing only the
    // low-frequency Side content. Removing it as S - LP4(S)
    // instead would bump the Side magnitude by about +3.5 dB at
    // the crossover (the LR4 low-pass output is -0.5 there); the
    // high-pass form gives the standard LR magnitude response
    // (flat above the crossover, -6 dB at it, rolling off
    // below). The filters run even when the stage is off so
    // their state is warm on switch-on; the blend factor snaps
    // to exactly 0 when off, keeping the output bit-identical.
    // A plain (L+R)/2 sum is never used: it would attenuate
    // stereo material by the inter-channel phase difference.
    void processMonoLow(float xL, float xR, float& yL, float& yR) noexcept
    {
        const double mid = 0.5 * (static_cast<double>(xL) + static_cast<double>(xR));
        const double side = 0.5 * (static_cast<double>(xL) - static_cast<double>(xR));
        const double sideHp = monoHp_[1].process(monoHp_[0].process(side));
        if (smMonoMix_ <= 0.0f)
        {
            yL = xL;
            yR = xR;
            return;
        }
        const float m = smMonoMix_;
        yL = xL * (1.0f - m) + static_cast<float>(mid + sideHp) * m;
        yR = xR * (1.0f - m) + static_cast<float>(mid - sideHp) * m;
    }

    static void setLowpassD(BiquadD& b, double freq, double sr, double q) noexcept
    {
        const double w0 = safeW0(static_cast<float>(freq), sr);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double cosw = std::cos(w0);
        const double a0 = 1.0 + alpha;
        b.b0 = (1.0 - cosw) / 2.0 / a0;
        b.b1 = (1.0 - cosw) / a0;
        b.b2 = b.b0;
        b.a1 = -2.0 * cosw / a0;
        b.a2 = (1.0 - alpha) / a0;
    }

    static void setHighpassD(BiquadD& b, double freq, double sr, double q) noexcept
    {
        const double w0 = safeW0(static_cast<float>(freq), sr);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double cosw = std::cos(w0);
        const double a0 = 1.0 + alpha;
        b.b0 = (1.0 + cosw) / 2.0 / a0;
        b.b1 = -(1.0 + cosw) / a0;
        b.b2 = b.b0;
        b.a1 = -2.0 * cosw / a0;
        b.a2 = (1.0 - alpha) / a0;
    }

    // RBJ low-shelf coefficients (slope S = 1.0) in double precision.
    // Identity at 0 dB for bit-exact bypass.
    static void applyLowShelfCoefficients(BiquadD& bl, BiquadD& br,
                                          double sinW, double cosW,
                                          float gainDb) noexcept
    {
        if (std::abs(gainDb) < 1e-5f)
        {
            bl.setIdentity();
            br.setIdentity();
            return;
        }
        const double A = std::exp(static_cast<double>(gainDb) * (2.302585092994046 / 40.0));
        const double alpha = sinW * 0.7071067811865476; // S = 1.0 -> sin(w0) / sqrt(2)
        const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;
        const double ap1 = A + 1.0;
        const double am1 = A - 1.0;
        const double a0 = ap1 + am1 * cosW + twoSqrtAAlpha;
        const double b0 = A * (ap1 - am1 * cosW + twoSqrtAAlpha) / a0;
        const double b1 = 2.0 * A * (am1 - ap1 * cosW) / a0;
        const double b2 = A * (ap1 - am1 * cosW - twoSqrtAAlpha) / a0;
        const double a1 = -2.0 * (am1 + ap1 * cosW) / a0;
        const double a2 = (ap1 + am1 * cosW - twoSqrtAAlpha) / a0;
        for (auto* b : { &bl, &br })
        {
            b->b0 = b0; b->b1 = b1; b->b2 = b2; b->a1 = a1; b->a2 = a2;
        }
    }

    void updateMonoCoefficients() noexcept
    {
        if (monoCoeffsValid_ && std::abs(smMonoFreq_ - lastMonoFreq_) <= 0.01f)
            return;
        setHighpassD(monoHp_[0], static_cast<double>(smMonoFreq_), sampleRate_, 0.7071067811865476);
        setHighpassD(monoHp_[1], static_cast<double>(smMonoFreq_), sampleRate_, 0.7071067811865476);
        lastMonoFreq_ = smMonoFreq_;
        monoCoeffsValid_ = true;
    }

    static void setLowpass(Biquad& b, double freq, double sr, double q) noexcept
    {
        const double w0 = safeW0(static_cast<float>(freq), sr);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double cosw = std::cos(w0);
        const double a0 = 1.0 + alpha;
        b.b0 = static_cast<float>((1.0 - cosw) / 2.0 / a0);
        b.b1 = static_cast<float>((1.0 - cosw) / a0);
        b.b2 = b.b0;
        b.a1 = static_cast<float>(-2.0 * cosw / a0);
        b.a2 = static_cast<float>((1.0 - alpha) / a0);
    }

    static void setHighpass(Biquad& b, double freq, double sr, double q) noexcept
    {
        const double w0 = safeW0(static_cast<float>(freq), sr);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double cosw = std::cos(w0);
        const double a0 = 1.0 + alpha;
        b.b0 = static_cast<float>((1.0 + cosw) / 2.0 / a0);
        b.b1 = static_cast<float>(-(1.0 + cosw) / a0);
        b.b2 = b.b0;
        b.a1 = static_cast<float>(-2.0 * cosw / a0);
        b.a2 = static_cast<float>((1.0 - alpha) / a0);
    }

    // Fixed detector-bank-A band filters (plosive / breath).
    // Sidechain only, so coefficients snap on sample-rate change.
    void updateTransientDetectionCoefficients() noexcept
    {
        const double sr = sampleRate_;
        const double bwQ = 0.7071067811865476;
        const double plosiveW0 = safeW0(kPlosiveCutoffHz, sr);
        plosiveShelfSinW_ = std::sin(plosiveW0);
        plosiveShelfCosW_ = std::cos(plosiveW0);
        for (size_t ch = 0; ch < 2; ++ch)
        {
            // LF: 4th-order Butterworth low-pass at the plosive
            // cutoff (section Qs of the 4th-order Butterworth),
            // then a 20 Hz high-pass for the detection signal.
            setLowpassD(lfLp_[ch][0], static_cast<double>(kPlosiveCutoffHz), sr, 0.541196100146447);
            setLowpassD(lfLp_[ch][1], static_cast<double>(kPlosiveCutoffHz), sr, 1.306562964876376);
            setHighpassD(lfHp20_[ch], 20.0, sr, bwQ);
            // MF: 300 Hz..3 kHz (stage-2 plan 2.1.5).
            setHighpass(mfBp_[ch][0], 300.0, sr, bwQ);
            setLowpass(mfBp_[ch][1], 3000.0, sr, bwQ);
            // Voiced band: 150..1000 Hz (spec 5.4).
            setHighpassD(voicedBp_[ch][0], 150.0, sr, bwQ);
            setLowpassD(voicedBp_[ch][1], 1000.0, sr, bwQ);
            // HF: 4 kHz high-pass (spec 5.4).
            setHighpass(hf4Hp_[ch], 4000.0, sr, bwQ);
        }
    }

    void updateSampleRateCoefficients() noexcept
    {
        const double sr = sampleRate_;
        rmsAlpha_ = 1.0f - onePoleCoeff(0.005, sr);   // 5 ms RMS window
        attackCoeff_ = onePoleCoeff(0.001, sr);       // ~1 ms attack
        smoothAlpha_ = 1.0f - onePoleCoeff(0.010, sr); // 10 ms gain smoothing
        delayFadeLenSamples_ = std::max(1.0f, static_cast<float>(sr * 0.005));
        releaseCoeff_ = onePoleCoeff(settings_.deesserReleaseMs * 0.001, sr);
        resReleaseCoeff_ = onePoleCoeff(settings_.resonanceReleaseMs * 0.001, sr);
        bbSlowAlpha_ = 1.0f - onePoleCoeff(0.100, sr);   // breath rise reference
        lfSlowAlpha_ = 1.0f - onePoleCoeff(0.120, sr);   // plosive rise reference
        lfCrestAlpha_ = 1.0f - onePoleCoeff(0.025, sr);  // plosive crest RMS
        lfPeakAttackCoeff_ = onePoleCoeff(0.0005, sr);
        lfPeakReleaseCoeff_ = onePoleCoeff(0.080, sr);
        voicedDecayAlpha_ = 1.0f - onePoleCoeff(2.0, sr);
        plosiveReleaseCoeff_ = onePoleCoeff(0.050, sr);
        plosiveConfirmSamples_ = std::max(1, static_cast<int>(
            std::llround(sr * kPlosiveConfirmMs * 0.001)));
        breathAttackCoeff_ = onePoleCoeff(0.020, sr);
        breathReleaseCoeff_ = onePoleCoeff(0.100, sr);
        breathCandThresholdSamples_ = std::max(1, static_cast<int>(std::llround(sr * kBreathCandidateMs * 0.001)));
        breathMaxSamples_ = std::max(1, static_cast<int>(std::llround(sr * 0.500)));
        breathDropThresholdSamples_ = std::max(1, static_cast<int>(std::llround(sr * 0.015)));
        updateLevelerCoefficients();
        updateDetectionCoefficients();
        updateResonanceDetectionCoefficients();
        updateTransientDetectionCoefficients();
        monoCoeffsValid_ = false;
        presCoeffsValid_ = false;
    }

    // Detection high-pass (2nd-order Butterworth) at Deesser Freq.
    // Sidechain only, so coefficients snap on change.
    void updateDetectionCoefficients() noexcept
    {
        const double sr = sampleRate_;
        const double w0 = safeW0(settings_.deesserFreqHz, sr);
        const double alpha = std::sin(w0) / (2.0 * 0.7071067811865476);
        const double cosw = std::cos(w0);
        const double a0 = 1.0 + alpha;
        const float b0 = static_cast<float>((1.0 + cosw) / 2.0 / a0);
        const float b1 = static_cast<float>(-(1.0 + cosw) / a0);
        const float b2 = b0;
        const float a1 = static_cast<float>(-2.0 * cosw / a0);
        const float a2 = static_cast<float>((1.0 - alpha) / a0);
        for (auto& b : hp_)
        {
            b.b0 = b0; b.b1 = b1; b.b2 = b2; b.a1 = a1; b.a2 = a2;
        }
        // Cache the peaking filter's w0 trigonometry (same centre
        // frequency); the per-sample coefficient update only needs
        // the gain-dependent A term.
        peakSinW_ = std::sin(w0);
        peakCosW_ = std::cos(w0);
        coeffsValid_ = true;
    }

    // Resonance detection bandpasses (RBJ constant-0dB-peak-gain)
    // at the 5 band centres using resonanceSharpness as Q. The
    // Advanced per-band semitone shift moves the centre (0 = the
    // default centre); safeW0 clamps to just below Nyquist, so
    // +12 st on the 11 kHz band stays valid at 44.1 kHz.
    void updateResonanceDetectionCoefficients() noexcept
    {
        const double sr = sampleRate_;
        const double q = static_cast<double>(settings_.resonanceSharpness);
        for (size_t b = 0; b < kResonanceBandCount; ++b)
        {
            const double shiftedHz = static_cast<double>(kResonanceCentersHz[b])
                * std::pow(2.0, static_cast<double>(settings_.resonanceFreqSemitones[b]) / 12.0);
            const double w0 = safeW0(static_cast<float>(shiftedHz), sr);
            const double alpha = std::sin(w0) / (2.0 * q);
            const double cosw = std::cos(w0);
            const double a0 = 1.0 + alpha;
            const float b0 = static_cast<float>(alpha / a0);
            const float b2 = static_cast<float>(-alpha / a0);
            const float a1 = static_cast<float>(-2.0 * cosw / a0);
            const float a2 = static_cast<float>((1.0 - alpha) / a0);
            for (auto& f : resBp_[b])
            {
                f.b0 = b0; f.b1 = 0.0f; f.b2 = b2; f.a1 = a1; f.a2 = a2;
            }
            resSinW_[b] = std::sin(w0);
            resCosW_[b] = std::cos(w0);
        }
    }

    // RBJ high-shelf coefficients (slope S = 1.0) for Shelf de-esser mode.
    // Identity at 0 dB for bit-exact bypass.
    static void applyHighShelfCoefficients(Biquad& bl, Biquad& br,
                                           double sinW, double cosW,
                                           float gainDb) noexcept
    {
        if (std::abs(gainDb) < 1e-5f)
        {
            bl.setIdentity();
            br.setIdentity();
            return;
        }
        const double A = std::exp(static_cast<double>(gainDb) * (2.302585092994046 / 40.0));
        const double alpha = sinW * 0.7071067811865476;
        const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;
        const double ap1 = A + 1.0;
        const double am1 = A - 1.0;
        const double a0 = ap1 - am1 * cosW + twoSqrtAAlpha;
        const float b0 = static_cast<float>(A * (ap1 + am1 * cosW + twoSqrtAAlpha) / a0);
        const float b1 = static_cast<float>(-2.0 * A * (am1 + ap1 * cosW) / a0);
        const float b2 = static_cast<float>(A * (ap1 + am1 * cosW - twoSqrtAAlpha) / a0);
        const float a1 = static_cast<float>(2.0 * (am1 - ap1 * cosW) / a0);
        const float a2 = static_cast<float>((ap1 - am1 * cosW - twoSqrtAAlpha) / a0);
        for (auto* b : { &bl, &br })
        {
            b->b0 = b0; b->b1 = b1; b->b2 = b2; b->a1 = a1; b->a2 = a2;
        }
    }

    // RBJ peaking coefficients for a stereo pair. At gainDb == 0
    // the coefficients are identity (see header comment). Called
    // every sample from process(); the only per-sample math is one
    // exp for A, the w0 terms are cached by the caller.
    static void applyPeakCoefficients(Biquad& bl, Biquad& br,
                                      double sinW, double cosW,
                                      float q, float gainDb) noexcept
    {
        if (std::abs(gainDb) < 1e-5f)
        {
            bl.setIdentity();
            br.setIdentity();
            return;
        }
        // A = 10^(gainDb/40), via exp (SD-EQ pattern; cheaper than
        // pow and equal to within rounding).
        const double A = std::exp(static_cast<double>(gainDb) * (2.302585092994046 / 40.0));
        const double alpha = sinW / (2.0 * static_cast<double>(q));
        const double a0 = 1.0 + alpha / A;
        const float b0 = static_cast<float>((1.0 + alpha * A) / a0);
        const float b1 = static_cast<float>(-2.0 * cosW / a0);
        const float b2 = static_cast<float>((1.0 - alpha * A) / a0);
        const float a1 = static_cast<float>(-2.0 * cosW / a0);
        const float a2 = static_cast<float>((1.0 - alpha / A) / a0);
        for (auto* b : { &bl, &br })
        {
            b->b0 = b0; b->b1 = b1; b->b2 = b2; b->a1 = a1; b->a2 = a2;
        }
    }

    // Presence coefficients follow the smoothed gain/frequency.
    // Recomputed only when the smoothed values moved (the smoother
    // snaps to its target, so a settled presence costs nothing).
    // At 0 dB the coefficients are identity, keeping bit identity.
    void updatePresenceCoefficients() noexcept
    {
        if (presCoeffsValid_
            && std::abs(smPresGainDb_ - lastPresGainDb_) <= 1e-4f
            && std::abs(smPresFreq_ - lastPresFreq_) <= 0.01f)
            return;
        const double w0 = safeW0(smPresFreq_, sampleRate_);
        applyPeakCoefficients(presPeak_[0], presPeak_[1],
                              std::sin(w0), std::cos(w0), kPresenceQ,
                              smPresGainDb_);
        lastPresGainDb_ = smPresGainDb_;
        lastPresFreq_ = smPresFreq_;
        presCoeffsValid_ = true;
    }

    // Leveler time constants for the selected mode (spec 5.6 /
    // stage-2 plan 2.2). Called on sample-rate and mode changes;
    // the RMS / target / gain state is kept across a mode change.
    void updateLevelerCoefficients() noexcept
    {
        const bool fast = settings_.levelerMode == 1;
        const double windowSec = fast ? kLevelerFastWindowSec : kLevelerVocalWindowSec;
        const double attackSec = fast ? kLevelerFastAttackSec : kLevelerVocalAttackSec;
        const double releaseSec = fast ? kLevelerFastReleaseSec : kLevelerVocalReleaseSec;
        levRmsAlpha_ = 1.0f - onePoleCoeff(windowSec, sampleRate_);
        levAttackCoeff_ = onePoleCoeff(attackSec, sampleRate_);
        levReleaseCoeff_ = onePoleCoeff(releaseSec, sampleRate_);
        levTargetAlpha_ = 1.0f - onePoleCoeff(windowSec * kLevelerTargetTauWindows,
                                              sampleRate_);
        levWindowSamples_ = std::max(1, static_cast<int>(
            std::llround(sampleRate_ * windowSec)));
    }

    void recomputeTargets() noexcept
    {
        tInGain_ = std::pow(10.0f, settings_.inputGainDb / 20.0f);
        tOutGain_ = std::pow(10.0f, settings_.outputGainDb / 20.0f);
        tMix_ = settings_.mix * 0.01f;
        thresholdDb_ = deesserThresholdDb(settings_.deesserSensitivity);
        thresholdPow_ = std::pow(10.0f, thresholdDb_ / 10.0f);
        releaseCoeff_ = onePoleCoeff(settings_.deesserReleaseMs * 0.001, sampleRate_);
        resReleaseCoeff_ = onePoleCoeff(settings_.resonanceReleaseMs * 0.001, sampleRate_);
        // Per-band thresholds: the shared threshold plus the
        // Advanced per-band trim (0 dB at default, so existing
        // behaviour is unchanged).
        for (size_t b = 0; b < kResonanceBandCount; ++b)
        {
            resThresholdDb_[b] = settings_.resonanceThresholdDb
                + settings_.resonanceThresholdTrimDb[b];
            resThresholdPow_[b] = std::pow(10.0f, resThresholdDb_[b] / 10.0f);
        }
        // 5-band caps derived from the 3 user amount controls so
        // the 600-1000 Hz (800 Hz) and 3-5 kHz (4 kHz) regions are
        // covered without breaking existing 3-amount presets. Using
        // min() ensures the bridge bands stay off when an adjacent
        // control is set to 0%, preventing cross-band bleed during
        // soloed adjustments.
        const float lowAmt = settings_.resonanceLowAmount;
        const float midAmt = settings_.resonanceMidAmount;
        const float highAmt = settings_.resonanceHighAmount;
        const float maxRed = settings_.resonanceMaxReductionDb * 0.01f;
        resCapDb_[0] = maxRed * lowAmt;
        resCapDb_[1] = maxRed * std::min(lowAmt, midAmt);
        resCapDb_[2] = maxRed * midAmt;
        resCapDb_[3] = maxRed * std::min(midAmt, highAmt);
        resCapDb_[4] = maxRed * highAmt;
        tPresGainDb_ = settings_.presenceOn ? settings_.presenceGainDb : 0.0f;
        tPresFreq_ = settings_.presenceFreqHz;
        tMonoMix_ = settings_.monoLowOn ? 1.0f : 0.0f;
        tMonoFreq_ = settings_.monoLowFreqHz;
        plosiveCapDb_ = kPlosiveMaxReductionDb * settings_.plosiveAmount * 0.01f;
        breathCapDb_ = kBreathMaxReductionDb * settings_.breathAmount * 0.01f;
        updateLevelerCoefficients();
        targetsValid_ = true;
        smoothersMoving_ = true;
        presMoving_ = true;
        monoMoving_ = true;
    }

    VoiceSettings settings_;
    double sampleRate_ = 44100.0;
    int maxBlockSize_ = 512;
    int ringSize_ = 512;
    int ringMask_ = 511;
    bool coeffsValid_ = false;
    bool targetsValid_ = false;
    double peakSinW_ = 0.0;
    double peakCosW_ = 1.0;
    std::array<double, kResonanceBandCount> resSinW_ { 0.0, 0.0, 0.0, 0.0, 0.0 };
    std::array<double, kResonanceBandCount> resCosW_ { 1.0, 1.0, 1.0, 1.0, 1.0 };

    float tInGain_ = 1.0f;
    float tOutGain_ = 1.0f;
    float tMix_ = 1.0f;
    float thresholdDb_ = -12.0f;
    float thresholdPow_ = 0.063095734f; // 10^(-12 / 10)
    // Per-band resonance thresholds: shared threshold plus the
    // Advanced per-band trim (0 dB at default).
    std::array<float, kResonanceBandCount> resThresholdDb_ { -12.0f, -12.0f, -12.0f, -12.0f, -12.0f };
    std::array<float, kResonanceBandCount> resThresholdPow_ { 0.063095734f, 0.063095734f, 0.063095734f, 0.063095734f, 0.063095734f };
    std::array<float, kResonanceBandCount> resCapDb_ { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    float tPresGainDb_ = 0.0f;
    float tPresFreq_ = 3500.0f;

    float smoothAlpha_ = 0.0f;
    float rmsAlpha_ = 0.0f;
    float attackCoeff_ = 0.0f;
    float releaseCoeff_ = 0.0f;
    float resReleaseCoeff_ = 0.0f;
    float delayFadeLenSamples_ = 240.0f;

    bool smoothersPrimed_ = false;
    bool smoothersMoving_ = true;
    float smInGain_ = 1.0f;
    float smOutGain_ = 1.0f;
    float smMix_ = 1.0f;

    bool presMoving_ = true;
    bool presCoeffsValid_ = false;
    float smPresGainDb_ = 0.0f;
    float smPresFreq_ = 3500.0f;
    float lastPresGainDb_ = 0.0f;
    float lastPresFreq_ = 3500.0f;

    std::array<Biquad, 2> hp_;   // de-esser detection high-pass [L, R]
    std::array<Biquad, 2> peak_; // de-esser attenuation peaking EQ [L, R]
    float bbSq_ = 0.0f;
    float hfSq_ = 0.0f;
    float grDb_ = 0.0f;
    float smoothedGrDb_ = 0.0f;

    std::array<std::array<Biquad, 2>, kResonanceBandCount> resBp_;   // resonance detection bandpasses
    std::array<std::array<Biquad, 2>, kResonanceBandCount> resPeak_; // resonance peaking EQs
    float resBbSq_ = 0.0f;
    std::array<float, kResonanceBandCount> resBandSq_ { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, kResonanceBandCount> resGrDb_ { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, kResonanceBandCount> resSmoothedGrDb_ { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    // Smoothed per-band detector levels in dBFS (filter-bank
    // level display); -120 dB when silent.
    std::array<float, kResonanceBandCount> resSmoothedBandLevelDb_ { -120.0f, -120.0f, -120.0f, -120.0f, -120.0f };

    std::array<Biquad, 2> presPeak_; // presence peaking EQ [L, R]

    // RMS leveler state (stage 7). Reset by reset() (and thus at
    // host-bypass start, where the processor calls reset()).
    float levRmsSq_ = 0.0f;
    float levTargetDb_ = -120.0f;
    float levGainDb_ = 0.0f;
    float levSmoothedGainDb_ = 0.0f;
    bool levInitialized_ = false;
    int levInitRemaining_ = 0;
    int levWindowSamples_ = 17640;
    float levRmsAlpha_ = 0.0f;
    float levAttackCoeff_ = 0.0f;
    float levReleaseCoeff_ = 0.0f;
    float levTargetAlpha_ = 0.0f;

    // Mono low: LR4 high-pass on the Side signal (2 sections, double precision).
    std::array<BiquadD, 2> monoHp_;
    bool monoMoving_ = true;
    bool monoCoeffsValid_ = false;
    float smMonoMix_ = 0.0f;
    float tMonoMix_ = 0.0f;
    float smMonoFreq_ = 120.0f;
    float tMonoFreq_ = 120.0f;
    float lastMonoFreq_ = 120.0f;

    // Detector bank A additions (plosive / breath).
    std::array<BiquadD, 2> plosiveShelf_;            // dynamic low-shelf reduction [L, R]
    double plosiveShelfSinW_ = 0.0;
    double plosiveShelfCosW_ = 1.0;
    std::array<std::array<BiquadD, 2>, 2> lfLp_;     // [ch][section] LF low-pass
    std::array<BiquadD, 2> lfHp20_;                  // LF detection 20 Hz HP
    std::array<std::array<Biquad, 2>, 2> mfBp_;      // [ch][HP300, LP3000]
    std::array<std::array<BiquadD, 2>, 2> voicedBp_; // [ch][HP150, LP1000]
    std::array<Biquad, 2> hf4Hp_;                    // HF 4 kHz HP
    float bbSlowSq_ = 0.0f;
    float lfSq_ = 0.0f;
    float lfSlowSq_ = 0.0f;
    float lfCrestSq_ = 0.0f;
    float lfPeak_ = 0.0f;
    float mfSq_ = 0.0f;
    float voicedSq_ = 0.0f;
    float hf4Sq_ = 0.0f;
    float bbSlowAlpha_ = 0.0f;
    float lfSlowAlpha_ = 0.0f;
    float lfCrestAlpha_ = 0.0f;
    float lfPeakAttackCoeff_ = 0.0f;
    float lfPeakReleaseCoeff_ = 0.0f;
    float voicedDecayAlpha_ = 0.0f;
    float plosiveReleaseCoeff_ = 0.0f;
    float breathAttackCoeff_ = 0.0f;
    float breathReleaseCoeff_ = 0.0f;
    float plosiveCapDb_ = 0.0f;
    float breathCapDb_ = 0.0f;
    float plosiveGrDb_ = 0.0f;
    float plosiveSmoothedGrDb_ = 0.0f;
    int plosiveConfirm_ = 0;
    int plosiveConfirmSamples_ = 1;
    float breathGrDb_ = 0.0f;
    float breathSmoothedGrDb_ = 0.0f;
    float voicedPeakDb_ = 0.0f;
    enum class BreathState { Idle, Candidate, Attenuating, Recovered };
    BreathState breathState_ = BreathState::Idle;
    int breathCandSamples_ = 0;
    int breathAttenSamples_ = 0;
    int breathDropSamples_ = 0;
    // 44.1 kHz values: 45 ms candidate hold, 500 ms auto-recovery,
    // 15 ms dropout hold (llround(44100 * 0.015) = 662).
    int breathCandThresholdSamples_ = 1985;
    int breathMaxSamples_ = 22050;
    int breathDropThresholdSamples_ = 662;

    std::vector<float> delayL_;
    std::vector<float> delayR_;
    std::vector<float> dryL_;
    std::vector<float> dryR_;
    int writePos_ = 0;
    int currentDelay_ = 0;
    int targetDelay_ = 0;
    int prevDelay_ = 0;
    float delayFadePos_ = 0.0f;
    bool delayFading_ = false;
};

} // namespace sdvoice
