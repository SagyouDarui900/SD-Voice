#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "VoiceEngine.h"
#include <array>
#include <atomic>
#include <vector>

// SD-Voice audio processor (stage 2c).
//
// All 45 parameters exist in the APVTS (spec 4.1: the 31 spec
// parameters, the 4 stage-2b extensions and the 10 Resonance
// Advanced fine-adjustment parameters) and are wired into the
// engine: input gain, mono low, plosive, breath, the de-esser
// parameters, the resonance parameters, the presence parameters,
// the leveler parameters, Mix and output gain.
//
// A/B comparison slots are held by the processor (SD-EQ
// pattern: toggleAB / copyCurrentToOtherAB), so they survive
// the editor being closed and reopened. A/B is not a host
// parameter. The slots cover every parameter except Deesser
// Lookahead, Deesser Delta, Deesser Listen and Resonance Delta,
// which keep their current values across a switch (a lookahead
// change would move the latency and destabilise PDC during
// playback). Slots and the active slot are part of the saved
// state (schemaVersion 2).
//
// Presets: the 7 spec presets (spec 7). Applying a preset sets
// every listed parameter to the preset value and every unlisted
// parameter to its default, so a preset is a complete,
// reproducible state. Deesser Lookahead and Deesser Delta are
// never overwritten by a preset (spec 7).
class SDVoiceAudioProcessor : public juce::AudioProcessor,
                               private juce::AudioProcessorValueTreeState::Listener
{
public:
    SDVoiceAudioProcessor();
    ~SDVoiceAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SD-Voice"; }

    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    // Factory programs (VST3 Program API): the 7 built-in presets.
    // Custom state (savedPresetIndex == -1) has no program number,
    // so getCurrentProgram() reports 0 there; setCurrentProgram()
    // guards the host echo after a Custom state restore (SD-Blast
    // pattern) so restoring Custom does not re-apply Default.
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }

    // Meter values for the editor (message thread reads only).
    float getInPeakDb() const noexcept { return inPeakDb.load(std::memory_order_relaxed); }
    float getOutPeakDb() const noexcept { return outPeakDb.load(std::memory_order_relaxed); }
    float getGainReductionDb() const noexcept { return grDb.load(std::memory_order_relaxed); }
    float getPlosiveGrDb() const noexcept { return plosiveGrDb.load(std::memory_order_relaxed); }
    float getBreathGrDb() const noexcept { return breathGrDb.load(std::memory_order_relaxed); }
    float getResonanceGrDb(int band) const noexcept
    {
        return (band >= 0 && band < 3) ? resGrDb[static_cast<size_t> (band)].load(std::memory_order_relaxed) : 0.0f;
    }
    // Individual resonance band GR (0..4) and per-band detector
    // level in dBFS (filter-bank display) for the editor.
    float getResonanceBandGrDb(int band) const noexcept
    {
        return (band >= 0 && band < 5) ? resBandGrDb[static_cast<size_t> (band)].load(std::memory_order_relaxed) : 0.0f;
    }
    float getResonanceBandLevelDb(int band) const noexcept
    {
        return (band >= 0 && band < 5) ? resBandLevelDb[static_cast<size_t> (band)].load(std::memory_order_relaxed) : -120.0f;
    }
    // Leveler correction gain in dB (bipolar, -6..+6 display).
    float getLevelerGainDb() const noexcept { return levelerGainDb.load(std::memory_order_relaxed); }

    // A/B slots (processor-held, SD-EQ pattern). Slot 0 = A,
    // slot 1 = B. Switching stores the current parameter state
    // into the active slot first, then applies the target slot;
    // a never-stored target slot is seeded with the current
    // state (first switch is a no-op sound-wise). Deesser
    // Lookahead and Deesser Delta keep their current values
    // across every switch and copy. Applying a preset never
    // rewrites the slots.
    void toggleAB();
    void selectABSlot(int slot);
    void copyCurrentToOtherAB();
    int getAbActiveSlot() const noexcept { return abActiveSlot; }
    bool isSlotBActive() const noexcept { return abActiveSlot == 1; }
    bool hasAbSlot(int slot) const noexcept;

    int getSavedPresetIndex() const noexcept { return savedPresetIndex.load(std::memory_order_relaxed); }

    void applyPresetByIndex(int presetIndex);
    static void applyPreset(juce::AudioProcessorValueTreeState& apvts, int presetIndex);
    static int getNumPresets() noexcept { return 7; }
    static juce::String getPresetName(int presetIndex);

    // Parameter IDs (spec 4.1; snake_case, as in README.md).
    static const juce::String paramInputGain;
    static const juce::String paramMonoLow;
    static const juce::String paramMonoLowFreq;
    static const juce::String paramPlosive;
    static const juce::String paramPlosiveAmount;
    static const juce::String paramBreath;
    static const juce::String paramBreathAmount;
    static const juce::String paramDeesser;
    static const juce::String paramDeesserFreq;
    static const juce::String paramDeesserSensitivity;
    static const juce::String paramDeesserMaxReduction;
    static const juce::String paramDeesserRelease;
    static const juce::String paramDeesserLookahead;
    static const juce::String paramDeesserMode;
    static const juce::String paramDeesserDelta;
    static const juce::String paramDeesserListen;
    static const juce::String paramResonance;
    static const juce::String paramResonanceLowAmount;
    static const juce::String paramResonanceMidAmount;
    static const juce::String paramResonanceHighAmount;
    static const juce::String paramResonanceSharpness;
    static const juce::String paramResonanceThreshold;
    static const juce::String paramResonanceMaxReduction;
    static const juce::String paramResonanceRelease;
    static const juce::String paramResonanceDelta;
    // Resonance Advanced fine adjustment (audit fix 2026-12-22):
    // per-band centre shift in semitones and per-band threshold
    // trim in dB. No editor knobs yet (layout has no free row);
    // adjustable from the host generic editor / automation.
    static const juce::String paramResBand1FreqSemitones;
    static const juce::String paramResBand1ThresholdTrim;
    static const juce::String paramResBand2FreqSemitones;
    static const juce::String paramResBand2ThresholdTrim;
    static const juce::String paramResBand3FreqSemitones;
    static const juce::String paramResBand3ThresholdTrim;
    static const juce::String paramResBand4FreqSemitones;
    static const juce::String paramResBand4ThresholdTrim;
    static const juce::String paramResBand5FreqSemitones;
    static const juce::String paramResBand5ThresholdTrim;
    static const juce::String paramPresence;
    static const juce::String paramPresenceFreq;
    static const juce::String paramPresenceGain;
    static const juce::String paramLeveler;
    static const juce::String paramLevelerMode;
    static const juce::String paramLevelerStrength;
    static const juce::String paramLevelerMaxCorrection;
    static const juce::String paramLevelerSpill;
    static const juce::String paramMix;
    static const juce::String paramOutputGain;

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void parameterChanged (const juce::String& parameterID, float newValue) override;

    // Builds the engine settings from the current parameter
    // values. Shared by processBlock and processBlockBypassed so
    // the engine tracks parameter changes while bypassed too.
    sdvoice::VoiceSettings buildSettings() const noexcept;

    // Feeds the bypass dry ring with the current input block.
    // Called from both processBlock and processBlockBypassed so
    // the ring always holds the last samples of actual input and
    // bypass entry/exit never emit stale audio.
    void feedBypassRing (const juce::AudioBuffer<float>& buffer) noexcept;

    // While a preset is being applied (or a state restored) the
    // APVTS listener must not mark the state Custom.
    std::atomic<int> suppressPresetWatch { 0 };

    juce::AudioProcessorValueTreeState apvts;
    sdvoice::VoiceEngine engine;

    // Raw parameter pointers cached once in the constructor so
    // processBlock does not repeat string-keyed APVTS lookups.
    // All 45 parameters are cached and wired into the engine.
    juce::RangedAudioParameter* pInputGain = nullptr;
    juce::RangedAudioParameter* pMonoLow = nullptr;
    juce::RangedAudioParameter* pMonoLowFreq = nullptr;
    juce::RangedAudioParameter* pPlosive = nullptr;
    juce::RangedAudioParameter* pPlosiveAmount = nullptr;
    juce::RangedAudioParameter* pBreath = nullptr;
    juce::RangedAudioParameter* pBreathAmount = nullptr;
    juce::RangedAudioParameter* pDeesser = nullptr;
    juce::RangedAudioParameter* pDeesserFreq = nullptr;
    juce::RangedAudioParameter* pDeesserSensitivity = nullptr;
    juce::RangedAudioParameter* pDeesserMaxReduction = nullptr;
    juce::RangedAudioParameter* pDeesserRelease = nullptr;
    juce::RangedAudioParameter* pDeesserLookahead = nullptr;
    juce::RangedAudioParameter* pDeesserMode = nullptr;
    juce::RangedAudioParameter* pDeesserDelta = nullptr;
    juce::RangedAudioParameter* pDeesserListen = nullptr;
    juce::RangedAudioParameter* pResonance = nullptr;
    juce::RangedAudioParameter* pResonanceLowAmount = nullptr;
    juce::RangedAudioParameter* pResonanceMidAmount = nullptr;
    juce::RangedAudioParameter* pResonanceHighAmount = nullptr;
    juce::RangedAudioParameter* pResonanceSharpness = nullptr;
    juce::RangedAudioParameter* pResonanceThreshold = nullptr;
    juce::RangedAudioParameter* pResonanceMaxReduction = nullptr;
    juce::RangedAudioParameter* pResonanceRelease = nullptr;
    juce::RangedAudioParameter* pResonanceDelta = nullptr;
    juce::RangedAudioParameter* pResBand1FreqSemitones = nullptr;
    juce::RangedAudioParameter* pResBand1ThresholdTrim = nullptr;
    juce::RangedAudioParameter* pResBand2FreqSemitones = nullptr;
    juce::RangedAudioParameter* pResBand2ThresholdTrim = nullptr;
    juce::RangedAudioParameter* pResBand3FreqSemitones = nullptr;
    juce::RangedAudioParameter* pResBand3ThresholdTrim = nullptr;
    juce::RangedAudioParameter* pResBand4FreqSemitones = nullptr;
    juce::RangedAudioParameter* pResBand4ThresholdTrim = nullptr;
    juce::RangedAudioParameter* pResBand5FreqSemitones = nullptr;
    juce::RangedAudioParameter* pResBand5ThresholdTrim = nullptr;
    juce::RangedAudioParameter* pPresence = nullptr;
    juce::RangedAudioParameter* pPresenceFreq = nullptr;
    juce::RangedAudioParameter* pPresenceGain = nullptr;
    juce::RangedAudioParameter* pLeveler = nullptr;
    juce::RangedAudioParameter* pLevelerMode = nullptr;
    juce::RangedAudioParameter* pLevelerStrength = nullptr;
    juce::RangedAudioParameter* pLevelerMaxCorrection = nullptr;
    juce::RangedAudioParameter* pLevelerSpill = nullptr;
    juce::RangedAudioParameter* pMix = nullptr;
    juce::RangedAudioParameter* pOutputGain = nullptr;

    float plainValue(juce::RangedAudioParameter* p) const noexcept
    {
        return p->convertFrom0to1(p->getValue());
    }

    // Host-bypass dry path: the input delayed by the current
    // lookahead latency (0 samples with lookahead Off), so the
    // bypassed output stays time-aligned with the wet path. The
    // ring is fed on every block (bypassed or not) and sized
    // from the engine's delay ring capacity, so it holds the
    // correct history at any sample rate.
    std::vector<float> bypassDryL_;
    std::vector<float> bypassDryR_;
    int bypassWritePos_ = 0;
    int bypassDelay_ = 0;
    int reportedLatency_ = -1;
    // True while the host is bypassing us. On the first bypassed
    // block the engine state is reset (SD-Verb pattern) so stale
    // GR / filter state does not resume on un-bypass; during
    // bypass the engine delay rings are fed via feedDelayOnly.
    bool wasBypassed_ = false;

    std::atomic<int> savedPresetIndex { 0 };
    bool ignoreNextProgramZeroAfterRestore = false;

    std::atomic<float> inPeakDb { -100.0f };
    std::atomic<float> outPeakDb { -100.0f };
    std::atomic<float> grDb { 0.0f };
    std::atomic<float> plosiveGrDb { 0.0f };
    std::atomic<float> breathGrDb { 0.0f };
    std::array<std::atomic<float>, 3> resGrDb { { 0.0f, 0.0f, 0.0f } };
    std::array<std::atomic<float>, 5> resBandGrDb { { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f } };
    std::array<std::atomic<float>, 5> resBandLevelDb { { -120.0f, -120.0f, -120.0f, -120.0f, -120.0f } };
    std::atomic<float> levelerGainDb { 0.0f };

    // A/B slot snapshots (APVTS state copies) and the active
    // slot. Message-thread only (editor buttons, state
    // save/restore); the audio thread never touches them.
    juce::ValueTree abSlotA;
    juce::ValueTree abSlotB;
    int abActiveSlot = 0;

    void storeCurrentToSlot (int slot);
    void applySlotState (const juce::ValueTree& slotState);
    void guardNonFiniteParameters();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SDVoiceAudioProcessor)
};
