#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <cstdlib>

const juce::String SDVoiceAudioProcessor::paramInputGain = "input_gain";
const juce::String SDVoiceAudioProcessor::paramMonoLow = "mono_low";
const juce::String SDVoiceAudioProcessor::paramMonoLowFreq = "mono_low_freq";
const juce::String SDVoiceAudioProcessor::paramPlosive = "plosive";
const juce::String SDVoiceAudioProcessor::paramPlosiveAmount = "plosive_amount";
const juce::String SDVoiceAudioProcessor::paramBreath = "breath";
const juce::String SDVoiceAudioProcessor::paramBreathAmount = "breath_amount";
const juce::String SDVoiceAudioProcessor::paramDeesser = "deesser";
const juce::String SDVoiceAudioProcessor::paramDeesserFreq = "deesser_freq";
const juce::String SDVoiceAudioProcessor::paramDeesserSensitivity = "deesser_sensitivity";
const juce::String SDVoiceAudioProcessor::paramDeesserMaxReduction = "deesser_max_reduction";
const juce::String SDVoiceAudioProcessor::paramDeesserRelease = "deesser_release";
const juce::String SDVoiceAudioProcessor::paramDeesserLookahead = "deesser_lookahead";
const juce::String SDVoiceAudioProcessor::paramDeesserMode = "deesser_mode";
const juce::String SDVoiceAudioProcessor::paramDeesserDelta = "deesser_delta";
const juce::String SDVoiceAudioProcessor::paramDeesserListen = "deesser_listen";
const juce::String SDVoiceAudioProcessor::paramResonance = "resonance";
const juce::String SDVoiceAudioProcessor::paramResonanceLowAmount = "resonance_low_amount";
const juce::String SDVoiceAudioProcessor::paramResonanceMidAmount = "resonance_mid_amount";
const juce::String SDVoiceAudioProcessor::paramResonanceHighAmount = "resonance_high_amount";
const juce::String SDVoiceAudioProcessor::paramResonanceSharpness = "resonance_sharpness";
const juce::String SDVoiceAudioProcessor::paramResonanceThreshold = "resonance_threshold";
const juce::String SDVoiceAudioProcessor::paramResonanceMaxReduction = "resonance_max_reduction";
const juce::String SDVoiceAudioProcessor::paramResonanceRelease = "resonance_release";
const juce::String SDVoiceAudioProcessor::paramResonanceDelta = "resonance_delta";
const juce::String SDVoiceAudioProcessor::paramResBand1FreqSemitones = "resonance_band1_freq_semitones";
const juce::String SDVoiceAudioProcessor::paramResBand1ThresholdTrim = "resonance_band1_threshold_trim";
const juce::String SDVoiceAudioProcessor::paramResBand2FreqSemitones = "resonance_band2_freq_semitones";
const juce::String SDVoiceAudioProcessor::paramResBand2ThresholdTrim = "resonance_band2_threshold_trim";
const juce::String SDVoiceAudioProcessor::paramResBand3FreqSemitones = "resonance_band3_freq_semitones";
const juce::String SDVoiceAudioProcessor::paramResBand3ThresholdTrim = "resonance_band3_threshold_trim";
const juce::String SDVoiceAudioProcessor::paramResBand4FreqSemitones = "resonance_band4_freq_semitones";
const juce::String SDVoiceAudioProcessor::paramResBand4ThresholdTrim = "resonance_band4_threshold_trim";
const juce::String SDVoiceAudioProcessor::paramResBand5FreqSemitones = "resonance_band5_freq_semitones";
const juce::String SDVoiceAudioProcessor::paramResBand5ThresholdTrim = "resonance_band5_threshold_trim";
const juce::String SDVoiceAudioProcessor::paramPresence = "presence";
const juce::String SDVoiceAudioProcessor::paramPresenceFreq = "presence_freq";
const juce::String SDVoiceAudioProcessor::paramPresenceGain = "presence_gain";
const juce::String SDVoiceAudioProcessor::paramLeveler = "leveler";
const juce::String SDVoiceAudioProcessor::paramLevelerMode = "leveler_mode";
const juce::String SDVoiceAudioProcessor::paramLevelerStrength = "leveler_strength";
const juce::String SDVoiceAudioProcessor::paramLevelerMaxCorrection = "leveler_max_correction";
const juce::String SDVoiceAudioProcessor::paramLevelerSpill = "leveler_spill";
const juce::String SDVoiceAudioProcessor::paramMix = "mix";
const juce::String SDVoiceAudioProcessor::paramOutputGain = "output_gain";

namespace
{
using FloatAttr = juce::AudioParameterFloatAttributes;
using ChoiceAttr = juce::AudioParameterChoiceAttributes;
using BoolAttr = juce::AudioParameterBoolAttributes;

// Strict compact-value parsing for host generic-editor text entry
// (review P1-2): "6.5k" / "6.5 kHz" -> 6500, "-12.0dB" -> -12.
// This intentionally duplicates sd::bga::tryParseCompactValue
// (Source/ui/SDBgaUI.h) instead of including that GUI header:
// VoiceEngine.h must stay std-only / JUCE-free, and the processor
// must not gain a direct dependency on the editor UI header.
// Keep the two in sync; the sync is covered by tests, not by
// sharing code -- testHostValueFromText() in Tests/ProcessorTest.cpp
// checks this copy with the same invalid inputs as
// testStrictCompactParse() checks sd::bga::tryParseCompactValue().
// No noexcept: trim()/toLowerCase()/substring() allocate via
// juce::String, and noexcept would turn an allocation failure into
// std::terminate instead of letting the exception propagate to a
// caller that already allocates (the host text callback runs
// through JUCE text paths).
bool tryParseCompactValue (const juce::String& raw, double& outValue)
{
    juce::String s = raw.trim().toLowerCase();

    // Strip at most one trailing unit suffix (longest first).
    static const char* kUnits[] = { "dbfs", "db", "hz", "ms", "st", "q", "%" };
    for (const char* u : kUnits)
    {
        const juce::String unit (u);
        if (s.endsWith (unit))
        {
            s = s.dropLastCharacters (unit.length()).trim();
            break;
        }
    }

    // At most one trailing 'k' / 'K' multiplier (1000x).
    double mult = 1.0;
    if (s.endsWithChar ('k'))
    {
        mult = 1000.0;
        s = s.dropLastCharacters (1).trim();
        if (s.endsWithChar ('k'))
            return false;
    }

    // At most one leading sign; a second sign fails the digit
    // check below.
    double sign = 1.0;
    if (s.startsWithChar ('+') || s.startsWithChar ('-'))
    {
        sign = s.startsWithChar ('-') ? -1.0 : 1.0;
        s = s.substring (1);
    }

    // The rest must be digits with at most one decimal point,
    // containing at least one digit.
    bool seenDigit = false;
    bool seenDot = false;
    for (const char* p = s.toRawUTF8(); *p != '\0'; ++p)
    {
        if (*p >= '0' && *p <= '9')
        {
            seenDigit = true;
            continue;
        }
        if (*p == '.' && ! seenDot)
        {
            seenDot = true;
            continue;
        }
        return false;
    }
    if (! seenDigit)
        return false;

    const double v = sign * s.getDoubleValue() * mult;
    if (! std::isfinite (v))
        return false;
    outValue = v;
    return true;
}

// Host text entry has no access to the parameter's current value,
// so an invalid entry cannot "keep the current value" the way the
// editor knob does. It falls back to the parameter default instead:
// deterministic, always in range, and never the old silent 0 /
// range-minimum rewrite (review P1-1).
float valueFromCompactText (const juce::String& text, float defaultValue)
{
    double v = 0.0;
    return tryParseCompactValue (text, v) ? static_cast<float> (v) : defaultValue;
}

// Float parameter with a range interval and a fixed-decimal text
// format. Without an interval JUCE derives the display precision
// from the range and prints values like "6500.0000000 Hz", which
// overflow the editor text boxes; SD-EQ sets intervals on its
// ranges for the same reason. The string-from-value function pins
// the decimals (0 for Hz/ms, 1 for dB/%) in both the host display
// and the editor text boxes (SliderAttachment uses the
// parameter's getText), and appends the unit (review 2.3):
// "6500 Hz", "-24.0 dB", "30.0 %". Keyboard entry parses through
// valueFromCompactText (review P1-2), so "6.5k" / "6.5 kHz"
// reach 6500 Hz instead of being read as 6.5 and clamped to the
// 3000 Hz range minimum; invalid input falls back to the
// parameter default.
std::unique_ptr<juce::AudioParameterFloat> makeFloat(
    const juce::String& id, const juce::String& name,
    float minV, float maxV, float defV, const juce::String& label,
    float interval, int decimals)
{
    return std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { id, 1 }, name,
        juce::NormalisableRange<float> { minV, maxV, interval }, defV,
        FloatAttr().withLabel (label)
            .withValueFromStringFunction (
                [defV] (const juce::String& text)
                {
                    return valueFromCompactText (text, defV);
                })
            .withStringFromValueFunction (
                [decimals, label] (float v, int)
                {
                    juce::String num;
                    if (decimals == 0)
                    {
                        const float rounded = std::abs (v) < 0.5f ? 0.0f : v;
                        num = juce::String::formatted ("%.0f", rounded);
                    }
                    else
                    {
                        const float rounded = std::abs (v) < 0.05f ? 0.0f : v;
                        num = juce::String::formatted ("%.1f", rounded);
                    }
                    return label.isEmpty() ? num : num + " " + label;
                }));
}

std::unique_ptr<juce::AudioParameterBool> makeBool(
    const juce::String& id, const juce::String& name, bool defV)
{
    return std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { id, 1 }, name, defV,
        BoolAttr().withStringFromValueFunction (
            [] (bool v, int) { return v ? "On" : "Off"; }));
}
} // namespace

SDVoiceAudioProcessor::SDVoiceAudioProcessor()
    : AudioProcessor (BusesProperties()
        .withInput ("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SDVoiceParameters", createParameterLayout())
{
    auto cache = [this] (const juce::String& id) {
        return apvts.getParameter (id);
    };
    pInputGain = cache (paramInputGain);
    pMonoLow = cache (paramMonoLow);
    pMonoLowFreq = cache (paramMonoLowFreq);
    pPlosive = cache (paramPlosive);
    pPlosiveAmount = cache (paramPlosiveAmount);
    pBreath = cache (paramBreath);
    pBreathAmount = cache (paramBreathAmount);
    pDeesser = cache (paramDeesser);
    pDeesserFreq = cache (paramDeesserFreq);
    pDeesserSensitivity = cache (paramDeesserSensitivity);
    pDeesserMaxReduction = cache (paramDeesserMaxReduction);
    pDeesserRelease = cache (paramDeesserRelease);
    pDeesserLookahead = cache (paramDeesserLookahead);
    pDeesserMode = cache (paramDeesserMode);
    pDeesserDelta = cache (paramDeesserDelta);
    pDeesserListen = cache (paramDeesserListen);
    pResonance = cache (paramResonance);
    pResonanceLowAmount = cache (paramResonanceLowAmount);
    pResonanceMidAmount = cache (paramResonanceMidAmount);
    pResonanceHighAmount = cache (paramResonanceHighAmount);
    pResonanceSharpness = cache (paramResonanceSharpness);
    pResonanceThreshold = cache (paramResonanceThreshold);
    pResonanceMaxReduction = cache (paramResonanceMaxReduction);
    pResonanceRelease = cache (paramResonanceRelease);
    pResonanceDelta = cache (paramResonanceDelta);
    pResBand1FreqSemitones = cache (paramResBand1FreqSemitones);
    pResBand1ThresholdTrim = cache (paramResBand1ThresholdTrim);
    pResBand2FreqSemitones = cache (paramResBand2FreqSemitones);
    pResBand2ThresholdTrim = cache (paramResBand2ThresholdTrim);
    pResBand3FreqSemitones = cache (paramResBand3FreqSemitones);
    pResBand3ThresholdTrim = cache (paramResBand3ThresholdTrim);
    pResBand4FreqSemitones = cache (paramResBand4FreqSemitones);
    pResBand4ThresholdTrim = cache (paramResBand4ThresholdTrim);
    pResBand5FreqSemitones = cache (paramResBand5FreqSemitones);
    pResBand5ThresholdTrim = cache (paramResBand5ThresholdTrim);
    pPresence = cache (paramPresence);
    pPresenceFreq = cache (paramPresenceFreq);
    pPresenceGain = cache (paramPresenceGain);
    pLeveler = cache (paramLeveler);
    pLevelerMode = cache (paramLevelerMode);
    pLevelerStrength = cache (paramLevelerStrength);
    pLevelerMaxCorrection = cache (paramLevelerMaxCorrection);
    pLevelerSpill = cache (paramLevelerSpill);
    pMix = cache (paramMix);
    pOutputGain = cache (paramOutputGain);
    // Per-parameter listeners (JUCE 8 has no whole-state listener):
    // any manual edit marks the state Custom.
    for (auto* p : apvts.processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
            apvts.addParameterListener (ranged->getParameterID(), this);
}

SDVoiceAudioProcessor::~SDVoiceAudioProcessor()
{
    for (auto* p : apvts.processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
            apvts.removeParameterListener (ranged->getParameterID(), this);
}

void SDVoiceAudioProcessor::parameterChanged (const juce::String& parameterID, float newValue)
{
    // Audition exclusivity (review 3.1): turning one audition
    // toggle on turns the other two off. Skipped while a preset
    // or state is being applied (suppressPresetWatch > 0); the
    // no-arg priority resolve runs there instead.
    if (suppressPresetWatch.load() == 0)
        enforceAuditionExclusivity (parameterID, newValue);

    // A genuine manual edit clears the restore-echo guard
    // (review 3.8-(2)): the next host setCurrentProgram(0) is a
    // real program change, not the restore echo. This applies to
    // every parameter, including the four excluded from presets
    // below.
    if (suppressPresetWatch.load() == 0)
        ignoreNextProgramZeroAfterRestore.store (false);

    // Lookahead and monitor toggles are outside presets, so editing
    // them should not mark the current preset as Custom.
    if (parameterID == paramDeesserLookahead
        || parameterID == paramDeesserDelta
        || parameterID == paramDeesserListen
        || parameterID == paramResonanceDelta)
        return;

    // Any manual edit (knob, automation, host) turns the state
    // Custom; preset application / state restore suppresses this.
    if (suppressPresetWatch.load() == 0)
        savedPresetIndex.store (-1);
}

void SDVoiceAudioProcessor::enforceAuditionExclusivity (const juce::String& changedID, float newValue)
{
    int winner = 0;
    if (changedID == paramDeesserListen)
        winner = 1;
    else if (changedID == paramDeesserDelta)
        winner = 2;
    else if (changedID == paramResonanceDelta)
        winner = 3;
    else
        return;

    // Only a turn-on enforces anything; a turn-off leaves the
    // other toggles alone.
    if (newValue <= 0.5f)
        return;

    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        mm != nullptr && mm->isThisTheMessageThread())
    {
        applyAuditionExclusivityForWinner (winner);
    }
    else
    {
        // Off the message thread (e.g. host automation playback):
        // defer setValueNotifyingHost() to handleAsyncUpdate().
        pendingAuditionWinner_.store (winner, std::memory_order_relaxed);
        triggerAsyncUpdate();
    }
}

void SDVoiceAudioProcessor::applyAuditionExclusivityForWinner (int winner)
{
    juce::RangedAudioParameter* others[2] = { nullptr, nullptr };
    if (winner == 1)
    {
        others[0] = pDeesserDelta;
        others[1] = pResonanceDelta;
    }
    else if (winner == 2)
    {
        others[0] = pDeesserListen;
        others[1] = pResonanceDelta;
    }
    else if (winner == 3)
    {
        others[0] = pDeesserListen;
        others[1] = pDeesserDelta;
    }
    else
    {
        return;
    }
    for (auto* other : others)
    {
        if (other != nullptr && plainValue (other) > 0.5f)
        {
            other->beginChangeGesture();
            other->setValueNotifyingHost (0.0f);
            other->endChangeGesture();
        }
    }
}

void SDVoiceAudioProcessor::resolveAuditionPriority()
{
    // Called only while suppressPresetWatch > 0 (state restore /
    // slot apply): if several audition toggles are on, keep only
    // the highest-priority one (listen > deesser delta >
    // resonance delta, matching the engine's output priority).
    // Plain setValue (no host notification): the listener's
    // exclusivity and Custom-marking must not run here, and the
    // turn-off notifications stay inside the suppressed region
    // so they cannot clear ignoreNextProgramZeroAfterRestore.
    const bool listen = plainValue (pDeesserListen) > 0.5f;
    const bool delta = plainValue (pDeesserDelta) > 0.5f;
    const bool resDelta = plainValue (pResonanceDelta) > 0.5f;
    if (listen)
    {
        if (delta)
            pDeesserDelta->setValue (0.0f);
        if (resDelta)
            pResonanceDelta->setValue (0.0f);
    }
    else if (delta)
    {
        if (resDelta)
            pResonanceDelta->setValue (0.0f);
    }
}

int SDVoiceAudioProcessor::lookaheadIndex() const noexcept
{
    return juce::jlimit (0, 2, static_cast<int> (std::round (plainValue (pDeesserLookahead))));
}

void SDVoiceAudioProcessor::handleAsyncUpdate()
{
    // Message thread only: apply any deferred latency and audition
    // exclusivity changes recorded off the message thread.
    const int latency = pendingLatency_.exchange (-1, std::memory_order_relaxed);
    if (latency >= 0)
        setLatencySamples (latency);

    const int winner = pendingAuditionWinner_.exchange (0, std::memory_order_relaxed);
    if (winner > 0)
        applyAuditionExclusivityForWinner (winner);
}

juce::AudioProcessorValueTreeState::ParameterLayout
SDVoiceAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    // 1 Input Gain
    params.push_back (makeFloat (paramInputGain, "Input Gain", -24.0f, 24.0f, 0.0f, "dB", 0.1f, 1));
    // 2-3 Mono Low
    params.push_back (makeBool (paramMonoLow, "Mono Low", false));
    params.push_back (makeFloat (paramMonoLowFreq, "Mono Low Freq", 40.0f, 200.0f, 120.0f, "Hz", 1.0f, 0));
    // 4-5 Plosive
    params.push_back (makeBool (paramPlosive, "Plosive", true));
    params.push_back (makeFloat (paramPlosiveAmount, "Plosive Amount", 0.0f, 100.0f, 30.0f, "%", 0.1f, 1));
    // 6-7 Breath
    params.push_back (makeBool (paramBreath, "Breath", true));
    params.push_back (makeFloat (paramBreathAmount, "Breath Amount", 0.0f, 100.0f, 20.0f, "%", 0.1f, 1));
    // 8-16 De-esser
    params.push_back (makeBool (paramDeesser, "Deesser", true));
    params.push_back (makeFloat (paramDeesserFreq, "Deesser Freq", 3000.0f, 12000.0f, 6500.0f, "Hz", 1.0f, 0));
    params.push_back (makeFloat (paramDeesserSensitivity, "Deesser Sensitivity", 0.0f, 100.0f, 40.0f, "%", 0.1f, 1));
    params.push_back (makeFloat (paramDeesserMaxReduction, "Deesser Max Reduction", 0.0f, 12.0f, 6.0f, "dB", 0.1f, 1));
    params.push_back (makeFloat (paramDeesserRelease, "Deesser Release", 20.0f, 200.0f, 80.0f, "ms", 1.0f, 0));
    params.push_back (std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { paramDeesserLookahead, 1 }, "Deesser Lookahead",
        juce::StringArray { "Off", "3 ms", "5 ms" }, 0,
        ChoiceAttr().withAutomatable (false)));
    params.push_back (std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { paramDeesserMode, 1 }, "Deesser Mode",
        juce::StringArray { "Peak", "Shelf" }, 0));
    params.push_back (makeBool (paramDeesserDelta, "Deesser Delta", false));
    params.push_back (makeBool (paramDeesserListen, "Deesser Listen", false));
    // 17-25 Resonance (5 bands internally)
    params.push_back (makeBool (paramResonance, "Resonance", true));
    params.push_back (makeFloat (paramResonanceLowAmount, "Resonance Low Amount", 0.0f, 100.0f, 30.0f, "%", 0.1f, 1));
    params.push_back (makeFloat (paramResonanceMidAmount, "Resonance Mid Amount", 0.0f, 100.0f, 30.0f, "%", 0.1f, 1));
    params.push_back (makeFloat (paramResonanceHighAmount, "Resonance High Amount", 0.0f, 100.0f, 30.0f, "%", 0.1f, 1));
    params.push_back (makeFloat (paramResonanceSharpness, "Resonance Sharpness", 1.0f, 4.0f, 1.0f, "Q", 0.1f, 1));
    params.push_back (makeFloat (paramResonanceThreshold, "Resonance Threshold", -30.0f, 0.0f, -12.0f, "dB", 0.1f, 1));
    params.push_back (makeFloat (paramResonanceMaxReduction, "Resonance Max Reduction", 0.0f, 12.0f, 8.0f, "dB", 0.1f, 1));
    params.push_back (makeFloat (paramResonanceRelease, "Resonance Release", 30.0f, 400.0f, 150.0f, "ms", 1.0f, 0));
    params.push_back (makeBool (paramResonanceDelta, "Resonance Delta", false));
    // 22-24 Presence
    params.push_back (makeBool (paramPresence, "Presence", true));
    params.push_back (makeFloat (paramPresenceFreq, "Presence Freq", 2000.0f, 5000.0f, 3500.0f, "Hz", 1.0f, 0));
    params.push_back (makeFloat (paramPresenceGain, "Presence Gain", -6.0f, 6.0f, 2.0f, "dB", 0.1f, 1));
    // 25-29 Leveler (stage 2c)
    params.push_back (makeBool (paramLeveler, "Leveler", true));
    params.push_back (std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { paramLevelerMode, 1 }, "Leveler Mode",
        juce::StringArray { "Vocal", "Fast" }, 0));
    params.push_back (makeFloat (paramLevelerStrength, "Leveler Strength", 0.0f, 100.0f, 30.0f, "%", 0.1f, 1));
    params.push_back (makeFloat (paramLevelerMaxCorrection, "Leveler Max Correction", 0.0f, 6.0f, 4.0f, "dB", 0.1f, 1));
    params.push_back (makeFloat (paramLevelerSpill, "Leveler Spill", -60.0f, -18.0f, -42.0f, "dBFS", 0.1f, 1));
    // 34-35 Mix / Output Gain
    params.push_back (makeFloat (paramMix, "Mix", 0.0f, 100.0f, 100.0f, "%", 0.1f, 1));
    params.push_back (makeFloat (paramOutputGain, "Output Gain", -24.0f, 12.0f, 0.0f, "dB", 0.1f, 1));
    // 36-45 Resonance Advanced (per-band fine adjustment, exposed
    // via the editor's ResonanceAdvancedPanel modal and the host
    // generic editor / automation). Appended after Output Gain so
    // the 1-35 order (and the README table) is unchanged.
    // Bands: 1 = 350 Hz, 2 = 800 Hz, 3 = 1800 Hz, 4 = 4000 Hz, 5 = 11000 Hz.
    params.push_back (makeFloat (paramResBand1FreqSemitones, "Res Band 1 Freq Shift", -12.0f, 12.0f, 0.0f, "st", 0.5f, 1));
    params.push_back (makeFloat (paramResBand1ThresholdTrim, "Res Band 1 Threshold Trim", -12.0f, 12.0f, 0.0f, "dB", 0.1f, 1));
    params.push_back (makeFloat (paramResBand2FreqSemitones, "Res Band 2 Freq Shift", -12.0f, 12.0f, 0.0f, "st", 0.5f, 1));
    params.push_back (makeFloat (paramResBand2ThresholdTrim, "Res Band 2 Threshold Trim", -12.0f, 12.0f, 0.0f, "dB", 0.1f, 1));
    params.push_back (makeFloat (paramResBand3FreqSemitones, "Res Band 3 Freq Shift", -12.0f, 12.0f, 0.0f, "st", 0.5f, 1));
    params.push_back (makeFloat (paramResBand3ThresholdTrim, "Res Band 3 Threshold Trim", -12.0f, 12.0f, 0.0f, "dB", 0.1f, 1));
    params.push_back (makeFloat (paramResBand4FreqSemitones, "Res Band 4 Freq Shift", -12.0f, 12.0f, 0.0f, "st", 0.5f, 1));
    params.push_back (makeFloat (paramResBand4ThresholdTrim, "Res Band 4 Threshold Trim", -12.0f, 12.0f, 0.0f, "dB", 0.1f, 1));
    params.push_back (makeFloat (paramResBand5FreqSemitones, "Res Band 5 Freq Shift", -12.0f, 12.0f, 0.0f, "st", 0.5f, 1));
    params.push_back (makeFloat (paramResBand5ThresholdTrim, "Res Band 5 Threshold Trim", -12.0f, 12.0f, 0.0f, "dB", 0.1f, 1));
    return { params.begin(), params.end() };
}

void SDVoiceAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    // First-block latency crossfade (review 1.5): setSettings
    // alone does not fix it — the delay crossfade starts from
    // currentDelay_, which prepare() initialises from the old
    // (default) lookahead. Applying the settings first and then
    // resetting syncs currentDelay_ = targetDelay_, so the first
    // block starts at the correct latency with no crossfade.
    engine.setSettings (buildSettings());
    engine.reset();
    const int lookaheadIdx = lookaheadIndex();
    const int latency = sdvoice::lookaheadSamplesFor (
        sampleRate, lookaheadIdx == 1 ? 3 : (lookaheadIdx == 2 ? 5 : 0));
    // prepareToPlay runs on the message thread, so the direct
    // setLatencySamples() call stays here (review 1.6); the
    // audio thread uses the async path instead.
    setLatencySamples (latency);
    reportedLatency_ = latency;
    bypassDelay_ = latency;
    bypassDelayFrom_ = latency;
    bypassDelayFadePos_ = 1.0f;
    bypassDelayFadeLen_ = std::max (1.0f, static_cast<float> (sampleRate * 0.005));
    bypassDelayFading_ = false;
    monoScratch_.assign (static_cast<size_t> (std::max (4096, samplesPerBlock * 2)), 0.0f);
    // The bypass ring shares the engine's sample-rate-derived
    // capacity (1024 samples at 192 kHz), so the 960-sample
    // bypass delay fits at any rate.
    const int ringCapacity = engine.getDelayRingCapacity();
    bypassDryL_.assign (static_cast<size_t> (ringCapacity), 0.0f);
    bypassDryR_.assign (static_cast<size_t> (ringCapacity), 0.0f);
    bypassWritePos_ = 0;
    inPeakDb.store (-100.0f);
    outPeakDb.store (-100.0f);
    inPeakHoldDb.store (-100.0f);
    outPeakHoldDb.store (-100.0f);
    grDb.store (0.0f);
    plosiveGrDb.store (0.0f);
    breathGrDb.store (0.0f);
    for (auto& g : resBandGrDb)
        g.store (0.0f);
    for (auto& g : resBandLevelDb)
        g.store (-120.0f);
    levelerGainDb.store (0.0f);
    waveFifo.reset();
    waveSamplesPerCol_ = std::max (1, static_cast<int> (std::round (sampleRate * (2.4 / 163.0))));
    waveSampleAccum_ = 0;
    wavePrePeakAccum_ = 0.0f;
    wavePostPeakAccum_ = 0.0f;
    waveAudPeakAccum_ = 0.0f;
}

void SDVoiceAudioProcessor::pushWaveFrame (const WaveFrame& frame) noexcept
{
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    waveFifo.prepareToWrite (1, start1, size1, start2, size2);
    if (size1 > 0)
    {
        waveBuffer[static_cast<size_t> (start1)] = frame;
        waveFifo.finishedWrite (1);
    }
    else if (size2 > 0)
    {
        waveBuffer[static_cast<size_t> (start2)] = frame;
        waveFifo.finishedWrite (1);
    }
}

void SDVoiceAudioProcessor::releaseResources() {}

bool SDVoiceAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    // Mono and stereo only, as matched pairs (review 3.4): a
    // mono bus is processed as dual-mono through the stereo
    // engine (L == R in produces identical channels out).
    if (in == juce::AudioChannelSet::mono() && out == juce::AudioChannelSet::mono())
        return true;
    if (in == juce::AudioChannelSet::stereo() && out == juce::AudioChannelSet::stereo())
        return true;
    return false;
}

sdvoice::VoiceSettings SDVoiceAudioProcessor::buildSettings() const noexcept
{
    const int lookaheadIdx = lookaheadIndex();
    const int lookaheadMs = lookaheadIdx == 1 ? 3 : (lookaheadIdx == 2 ? 5 : 0);

    sdvoice::VoiceSettings s;
    s.inputGainDb = plainValue (pInputGain);
    s.monoLowOn = plainValue (pMonoLow) > 0.5f;
    s.monoLowFreqHz = plainValue (pMonoLowFreq);
    s.plosiveOn = plainValue (pPlosive) > 0.5f;
    s.plosiveAmount = plainValue (pPlosiveAmount);
    s.breathOn = plainValue (pBreath) > 0.5f;
    s.breathAmount = plainValue (pBreathAmount);
    s.deesserOn = plainValue (pDeesser) > 0.5f;
    s.deesserFreqHz = plainValue (pDeesserFreq);
    s.deesserSensitivity = plainValue (pDeesserSensitivity);
    s.deesserMaxReductionDb = plainValue (pDeesserMaxReduction);
    s.deesserReleaseMs = plainValue (pDeesserRelease);
    s.deesserLookaheadMs = lookaheadMs;
    s.deesserMode = plainValue (pDeesserMode) > 0.5f ? 1 : 0;
    s.deesserDelta = plainValue (pDeesserDelta) > 0.5f;
    s.deesserListen = plainValue (pDeesserListen) > 0.5f;
    s.resonanceOn = plainValue (pResonance) > 0.5f;
    s.resonanceLowAmount = plainValue (pResonanceLowAmount);
    s.resonanceMidAmount = plainValue (pResonanceMidAmount);
    s.resonanceHighAmount = plainValue (pResonanceHighAmount);
    s.resonanceSharpness = plainValue (pResonanceSharpness);
    s.resonanceThresholdDb = plainValue (pResonanceThreshold);
    s.resonanceMaxReductionDb = plainValue (pResonanceMaxReduction);
    s.resonanceReleaseMs = plainValue (pResonanceRelease);
    s.resonanceDelta = plainValue (pResonanceDelta) > 0.5f;
    s.resonanceFreqSemitones[0] = plainValue (pResBand1FreqSemitones);
    s.resonanceThresholdTrimDb[0] = plainValue (pResBand1ThresholdTrim);
    s.resonanceFreqSemitones[1] = plainValue (pResBand2FreqSemitones);
    s.resonanceThresholdTrimDb[1] = plainValue (pResBand2ThresholdTrim);
    s.resonanceFreqSemitones[2] = plainValue (pResBand3FreqSemitones);
    s.resonanceThresholdTrimDb[2] = plainValue (pResBand3ThresholdTrim);
    s.resonanceFreqSemitones[3] = plainValue (pResBand4FreqSemitones);
    s.resonanceThresholdTrimDb[3] = plainValue (pResBand4ThresholdTrim);
    s.resonanceFreqSemitones[4] = plainValue (pResBand5FreqSemitones);
    s.resonanceThresholdTrimDb[4] = plainValue (pResBand5ThresholdTrim);
    s.presenceOn = plainValue (pPresence) > 0.5f;
    s.presenceFreqHz = plainValue (pPresenceFreq);
    s.presenceGainDb = plainValue (pPresenceGain);
    s.levelerOn = plainValue (pLeveler) > 0.5f;
    s.levelerMode = plainValue (pLevelerMode) > 0.5f ? 1 : 0;
    s.levelerStrength = plainValue (pLevelerStrength);
    s.levelerMaxCorrectionDb = plainValue (pLevelerMaxCorrection);
    s.levelerSpillDb = plainValue (pLevelerSpill);
    s.mix = plainValue (pMix);
    s.outputGainDb = plainValue (pOutputGain);
    return s;
}

void SDVoiceAudioProcessor::feedBypassRing (const juce::AudioBuffer<float>& buffer) noexcept
{
    const int ringSize = static_cast<int> (bypassDryL_.size());
    if (ringSize <= 0 || buffer.getNumChannels() < 1)
        return;
    const int ringMask = ringSize - 1;
    const float* inL = buffer.getReadPointer (0);
    // Mono input mirrors channel 0 to R (review 3.4).
    const float* inR = buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : inL;
    for (int n = 0; n < buffer.getNumSamples(); ++n)
    {
        bypassDryL_[static_cast<size_t> (bypassWritePos_)] = std::isfinite (inL[n]) ? inL[n] : 0.0f;
        bypassDryR_[static_cast<size_t> (bypassWritePos_)] = std::isfinite (inR[n]) ? inR[n] : 0.0f;
        bypassWritePos_ = (bypassWritePos_ + 1) & ringMask;
    }
}

void SDVoiceAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                          juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int totalNumInputChannels = getTotalNumInputChannels();
    const int totalNumOutputChannels = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    for (int i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, numSamples);

    if (totalNumInputChannels < 1 || totalNumOutputChannels < 1)
        return;

    // Keep the bypass ring fed with the current input so a later
    // bypass entry emits the correctly delayed dry signal instead
    // of silence or a previous bypass episode's audio.
    feedBypassRing (buffer);

    // Input peak (pre-processing), over the actual input channels.
    const int inChannels = std::min (totalNumInputChannels, buffer.getNumChannels());
    float inPeak = 0.0f;
    for (int ch = 0; ch < inChannels; ++ch)
    {
        const float* ptr = buffer.getReadPointer (ch);
        for (int n = 0; n < numSamples; ++n)
        {
            const float v = ptr[n];
            if (std::isfinite (v))
                inPeak = std::max (inPeak, std::abs (v));
        }
    }
    const float inPeakDbVal = inPeak > 0.0f ? 20.0f * std::log10 (inPeak) : -100.0f;
    inPeakDb.store (inPeakDbVal, std::memory_order_relaxed);
    atomicMax (inPeakHoldDb, inPeakDbVal);

    engine.setSettings (buildSettings());

    const int latency = engine.getLatencySamples();
    if (latency != reportedLatency_)
    {
        // Message-thread only (review 1.6): reportLatency()
        // applies directly on the message thread and defers via
        // AsyncUpdater from the audio thread.
        reportedLatency_ = latency;
        bypassDelay_ = latency;
        // The bypass ring is not read while processing, so a
        // latency change here takes effect directly with no fade
        // (review 3.3-(a)).
        bypassDelayFading_ = false;
        reportLatency (latency);
    }

    if (totalNumInputChannels == 1)
    {
        // Mono bus (review 3.4): dual-mono through the stereo
        // engine. The scratch holds the second (identical)
        // channel; its output is discarded.
        if (static_cast<int> (monoScratch_.size()) < numSamples)
            monoScratch_.assign (static_cast<size_t> (numSamples), 0.0f);
        const float* in = buffer.getReadPointer (0);
        std::copy (in, in + numSamples, monoScratch_.data());
        engine.process (buffer.getWritePointer (0), monoScratch_.data(), numSamples);
    }
    else
    {
        engine.process (buffer.getWritePointer (0), buffer.getWritePointer (1), numSamples);
    }

    const int outChannels = std::min (totalNumOutputChannels, buffer.getNumChannels());
    float outPeak = 0.0f;
    for (int ch = 0; ch < outChannels; ++ch)
    {
        const float* ptr = buffer.getReadPointer (ch);
        for (int n = 0; n < numSamples; ++n)
        {
            const float v = ptr[n];
            if (std::isfinite (v))
                outPeak = std::max (outPeak, std::abs (v));
        }
    }
    const float outPeakDbVal = outPeak > 0.0f ? 20.0f * std::log10 (outPeak) : -100.0f;
    outPeakDb.store (outPeakDbVal, std::memory_order_relaxed);
    atomicMax (outPeakHoldDb, outPeakDbVal);
    const float curDeessGr = engine.getGainReductionDb();
    const float curPlosGr = engine.getPlosiveGrDb();
    const float curBreathGr = engine.getBreathGrDb();
    grDb.store (curDeessGr, std::memory_order_relaxed);
    plosiveGrDb.store (curPlosGr, std::memory_order_relaxed);
    breathGrDb.store (curBreathGr, std::memory_order_relaxed);
    float maxResGr = 0.0f;
    for (int b = 0; b < 5; ++b)
    {
        const float rgr = engine.getResonanceBandGrDb (b);
        resBandGrDb[static_cast<size_t> (b)].store (rgr, std::memory_order_relaxed);
        resBandLevelDb[static_cast<size_t> (b)].store (engine.getResonanceBandLevelDb (b), std::memory_order_relaxed);
        maxResGr = std::max (maxResGr, rgr);
    }
    const float curLevDb = engine.getLevelerGainDb();
    levelerGainDb.store (curLevDb, std::memory_order_relaxed);

    // Accumulate peaks for the lock-free waveform history monitor.
    wavePrePeakAccum_ = std::max (wavePrePeakAccum_, inPeak);
    wavePostPeakAccum_ = std::max (wavePostPeakAccum_, outPeak);
    const bool deessOn = plainValue (pDeesser) > 0.5f;
    const bool resOn = plainValue (pResonance) > 0.5f;
    const bool anyAud = (deessOn && (plainValue (pDeesserListen) > 0.5f || plainValue (pDeesserDelta) > 0.5f))
                     || (resOn && plainValue (pResonanceDelta) > 0.5f);
    if (anyAud)
        waveAudPeakAccum_ = std::max (waveAudPeakAccum_, outPeak);
    waveSampleAccum_ += numSamples;
    if (waveSampleAccum_ >= waveSamplesPerCol_)
    {
        WaveFrame wf;
        wf.prePeak = wavePrePeakAccum_;
        wf.postPeak = wavePostPeakAccum_;
        wf.deessGr = deessOn ? curDeessGr : 0.0f;
        wf.resMaxGr = resOn ? maxResGr : 0.0f;
        wf.pbGr = std::max (plainValue (pPlosive) > 0.5f ? curPlosGr : 0.0f,
                            plainValue (pBreath) > 0.5f ? curBreathGr : 0.0f);
        wf.levDb = plainValue (pLeveler) > 0.5f ? curLevDb : 0.0f;
        wf.auditionAmp = anyAud ? waveAudPeakAccum_ : 0.0f;
        pushWaveFrame (wf);
        waveSampleAccum_ -= waveSamplesPerCol_;
        if (waveSampleAccum_ >= waveSamplesPerCol_)
            waveSampleAccum_ = 0;
        wavePrePeakAccum_ = 0.0f;
        wavePostPeakAccum_ = 0.0f;
        waveAudPeakAccum_ = 0.0f;
    }
}

void SDVoiceAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer,
                                                  juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (buffer.getNumChannels() < 1)
        return;

    // No engine reset on bypass start (review 3.3-(b)): resetting
    // flushed the GR envelopes and filter states, so un-bypass
    // re-engaged from 0 dB with a transient. The state now
    // persists across bypass; the delay rings are kept fed below,
    // so un-bypass has neither stale audio nor a silence hole.
    // Track parameter changes (incl. lookahead) while bypassed,
    // and keep the engine delay rings fed with current audio.
    // The GR envelopes and filters are simply not advanced during
    // bypass and resume from their frozen state.
    engine.setSettings (buildSettings());
    const int latency = engine.getLatencySamples();
    if (latency != reportedLatency_)
    {
        reportedLatency_ = latency;
        // Bypass delay crossfade (review 3.3-(a)): anchor from
        // the dominant tap when a fade is already in progress
        // (mirrors the engine's delayDirty anchoring), then blend
        // from the old delay to the new one over 5 ms below.
        bypassDelayFrom_ = bypassDelayFading_
            ? ((bypassDelayFadePos_ >= 0.5f) ? bypassDelay_ : bypassDelayFrom_)
            : bypassDelay_;
        bypassDelay_ = latency;
        bypassDelayFadePos_ = 0.0f;
        bypassDelayFading_ = (bypassDelayFrom_ != bypassDelay_);
        if (! bypassDelayFading_)
            bypassDelayFadePos_ = 1.0f;
        // Message-thread only (review 1.6): reportLatency()
        // applies directly on the message thread and defers via
        // AsyncUpdater from the audio thread.
        reportLatency (latency);
    }
    const float* feedR = buffer.getNumChannels() > 1
        ? buffer.getReadPointer (1) : buffer.getReadPointer (0);
    engine.feedDelayOnly (buffer.getReadPointer (0), feedR, numSamples);

    float* outL = buffer.getWritePointer (0);
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    const int ringSize = static_cast<int> (bypassDryL_.size());
    if (ringSize <= 0)
        return;

    float inPeak = 0.0f;
    const int ringMask = ringSize - 1;
    const int clampedDelay = std::min (std::max (0, bypassDelay_), ringMask);
    const int clampedDelayFrom = std::min (std::max (0, bypassDelayFrom_), ringMask);
    for (int n = 0; n < numSamples; ++n)
    {
        const float inL = outL[n];
        const float inR = outR != nullptr ? outR[n] : inL;
        if (std::isfinite (inL)) inPeak = std::max (inPeak, std::abs (inL));
        if (std::isfinite (inR)) inPeak = std::max (inPeak, std::abs (inR));
        bypassDryL_[static_cast<size_t> (bypassWritePos_)] = std::isfinite (inL) ? inL : 0.0f;
        bypassDryR_[static_cast<size_t> (bypassWritePos_)] = std::isfinite (inR) ? inR : 0.0f;
        float t = 1.0f;
        if (bypassDelayFading_)
        {
            bypassDelayFadePos_ += 1.0f / bypassDelayFadeLen_;
            t = std::min (bypassDelayFadePos_, 1.0f);
            if (t >= 1.0f)
                bypassDelayFading_ = false;
        }
        const int readPos = (bypassWritePos_ - clampedDelay) & ringMask;
        float oL = bypassDryL_[static_cast<size_t> (readPos)];
        float oR = bypassDryR_[static_cast<size_t> (readPos)];
        if (t < 1.0f)
        {
            const int readPosFrom = (bypassWritePos_ - clampedDelayFrom) & ringMask;
            const float fL = bypassDryL_[static_cast<size_t> (readPosFrom)];
            const float fR = bypassDryR_[static_cast<size_t> (readPosFrom)];
            oL = fL + (oL - fL) * t;
            oR = fR + (oR - fR) * t;
        }
        outL[n] = oL;
        if (outR != nullptr)
            outR[n] = oR;
        bypassWritePos_ = (bypassWritePos_ + 1) & ringMask;
    }
    const float peakDbVal = inPeak > 0.0f ? 20.0f * std::log10 (inPeak) : -100.0f;
    inPeakDb.store (peakDbVal, std::memory_order_relaxed);
    outPeakDb.store (peakDbVal, std::memory_order_relaxed);
    atomicMax (inPeakHoldDb, peakDbVal);
    atomicMax (outPeakHoldDb, peakDbVal);
    grDb.store (0.0f);
    plosiveGrDb.store (0.0f);
    breathGrDb.store (0.0f);
    for (auto& g : resBandGrDb)
        g.store (0.0f);
    for (auto& g : resBandLevelDb)
        g.store (-120.0f);
    levelerGainDb.store (0.0f);
}

juce::AudioProcessorEditor* SDVoiceAudioProcessor::createEditor()
{
    return new SDVoiceAudioProcessorEditor (*this);
}

// ---------------------------------------------------------------------------
// Presets (spec 7). Listed parameters take the preset value; unlisted
// parameters return to their default. Deesser Lookahead, Deesser
// Delta, Deesser Listen, and Resonance Delta are never overwritten
// by a preset.
// ---------------------------------------------------------------------------
namespace
{
void sanitizeStateTree (juce::ValueTree& state)
{
    // Remove non-finite parameter entries before replaceState so
    // JUCE falls back to parameter defaults instead of clamping
    // +/-Inf to range edges. String values must parse fully to a
    // finite number (review 1.7): "1e999" (inf), "abc", "12abc"
    // and empty strings are all removed. strtod accepts the
    // "nan"/"inf" spellings, so the finite check covers those
    // too; a value with trailing characters ("12abc") fails the
    // full-consumption check.
    for (int i = state.getNumChildren() - 1; i >= 0; --i)
    {
        auto child = state.getChild (i);
        const auto v = child.getProperty ("value");
        if (v.isDouble() || v.isInt() || v.isInt64())
        {
            const double d = static_cast<double> (v);
            if (! std::isfinite (d))
                state.removeChild (i, nullptr);
        }
        else if (v.isString())
        {
            const auto s = v.toString().trim();
            if (s.isEmpty())
            {
                state.removeChild (i, nullptr);
                continue;
            }
            char* end = nullptr;
            const double d = std::strtod (s.toRawUTF8(), &end);
            if (end == nullptr || *end != '\0' || ! std::isfinite (d))
                state.removeChild (i, nullptr);
        }
    }
}

// Applies a batch of normalised parameter values in one gesture
// block (audit fix 2026-12-22): begin a change gesture on every
// changed parameter first, set all values, then end all
// gestures. Hosts that group simultaneous gestures (REAPER)
// record the whole preset as a single Undo step; previously each
// parameter was its own begin/end pair and one preset was N Undo
// steps. Hosts that do not group gestures may still show several
// steps; verify in REAPER on the real machine.
void applyParamsInOneGesture (juce::AudioProcessorValueTreeState& apvts,
                              const std::vector<std::pair<juce::String, float>>& targets)
{
    std::vector<std::pair<juce::RangedAudioParameter*, float>> changed;
    changed.reserve (targets.size());
    for (const auto& kv : targets)
    {
        auto* p = apvts.getParameter (kv.first);
        if (p == nullptr)
            continue;
        const float norm = juce::jlimit (0.0f, 1.0f, kv.second);
        if (std::abs (p->getValue() - norm) <= 1e-7f)
            continue;
        changed.emplace_back (p, norm);
    }
    for (const auto& kv : changed)
        kv.first->beginChangeGesture();
    for (const auto& kv : changed)
        kv.first->setValueNotifyingHost (kv.second);
    for (const auto& kv : changed)
        kv.first->endChangeGesture();
}

void setPlain (juce::AudioProcessorValueTreeState& apvts,
               std::vector<std::pair<juce::String, float>>& targets,
               const juce::String& id, float plain)
{
    if (auto* p = apvts.getParameter (id))
    {
        // Snap the plain value to the range interval first
        // (review 3.8-(5)): an unsnapped value (e.g. 6500.4 Hz
        // from a state tree, or a preset value off the grid)
        // would otherwise convert to a normalised value the
        // range then snaps inconsistently. snapToLegalValue
        // clamps to [start, end] and snaps to start + interval *
        // floor((v - start) / interval + 0.5).
        const float snapped = p->getNormalisableRange().snapToLegalValue (plain);
        const float norm = p->convertTo0to1 (snapped);
        for (auto& kv : targets)
        {
            if (kv.first == id)
            {
                kv.second = norm;
                return;
            }
        }
        targets.emplace_back (id, norm);
    }
}

void setChoice (juce::AudioProcessorValueTreeState& apvts,
                std::vector<std::pair<juce::String, float>>& targets,
                const juce::String& id, int index)
{
    setPlain (apvts, targets, id, static_cast<float> (index));
}

void setBool (juce::AudioProcessorValueTreeState& apvts,
              std::vector<std::pair<juce::String, float>>& targets,
              const juce::String& id, bool v)
{
    setPlain (apvts, targets, id, v ? 1.0f : 0.0f);
}
} // namespace

juce::String SDVoiceAudioProcessor::getPresetName (int presetIndex)
{
    switch (presetIndex)
    {
        case 0: return "Default";
        case 1: return "Sibilance Strong";
        case 2: return "Breath Heavy";
        case 3: return "Whisper";
        case 4: return "Shout";
        case 5: return "YTPMV Fast";
        case 6: return "Dialogue Clean";
        default: return "Default";
    }
}

void SDVoiceAudioProcessor::applyPreset (juce::AudioProcessorValueTreeState& apvts, int presetIndex)
{
    // Build all target values first, then apply them in one
    // gesture block (see applyParamsInOneGesture) so a preset is
    // one host Undo step where the host groups simultaneous
    // gestures, and so host Undo does not see duplicate default
    // spikes. 45 parameters minus the 4 never overwritten by a
    // preset (Lookahead / Deesser Delta / Deesser Listen /
    // Resonance Delta) = 41 targets.
    std::vector<std::pair<juce::String, float>> targets;
    targets.reserve (41);
    for (auto* p : apvts.processor.getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const juce::String id = ranged->getParameterID();
            if (id == SDVoiceAudioProcessor::paramDeesserLookahead
                || id == SDVoiceAudioProcessor::paramDeesserDelta
                || id == SDVoiceAudioProcessor::paramDeesserListen
                || id == SDVoiceAudioProcessor::paramResonanceDelta)
                continue; // never overwritten by a preset
            targets.emplace_back (id, ranged->getDefaultValue());
        }
    }

    const int i = juce::jlimit (0, getNumPresets() - 1, presetIndex);
    switch (i)
    {
        case 0: // Default
            setPlain (apvts, targets, paramDeesserFreq, 6500.0f);
            setPlain (apvts, targets, paramDeesserSensitivity, 40.0f);
            setPlain (apvts, targets, paramDeesserMaxReduction, 6.0f);
            setPlain (apvts, targets, paramDeesserRelease, 80.0f);
            setPlain (apvts, targets, paramResonanceLowAmount, 30.0f);
            setPlain (apvts, targets, paramResonanceMidAmount, 30.0f);
            setPlain (apvts, targets, paramResonanceHighAmount, 30.0f);
            setPlain (apvts, targets, paramResonanceRelease, 150.0f);
            setPlain (apvts, targets, paramPresenceFreq, 3500.0f);
            setPlain (apvts, targets, paramPresenceGain, 2.0f);
            setChoice (apvts, targets, paramLevelerMode, 0);
            setPlain (apvts, targets, paramLevelerStrength, 30.0f);
            setPlain (apvts, targets, paramLevelerMaxCorrection, 4.0f);
            setPlain (apvts, targets, paramLevelerSpill, -42.0f);
            setPlain (apvts, targets, paramBreathAmount, 20.0f);
            setPlain (apvts, targets, paramPlosiveAmount, 30.0f);
            break;
        case 1: // Sibilance Strong
            setPlain (apvts, targets, paramDeesserFreq, 6500.0f);
            setPlain (apvts, targets, paramDeesserSensitivity, 70.0f);
            setPlain (apvts, targets, paramDeesserMaxReduction, 10.0f);
            setPlain (apvts, targets, paramDeesserRelease, 70.0f);
            setPlain (apvts, targets, paramResonanceHighAmount, 50.0f);
            setPlain (apvts, targets, paramResonanceLowAmount, 30.0f);
            setPlain (apvts, targets, paramResonanceMidAmount, 30.0f);
            setPlain (apvts, targets, paramPresenceFreq, 3500.0f);
            setPlain (apvts, targets, paramPresenceGain, 1.0f);
            break;
        case 2: // Breath Heavy
            setPlain (apvts, targets, paramBreathAmount, 60.0f);
            setPlain (apvts, targets, paramDeesserFreq, 6500.0f);
            setPlain (apvts, targets, paramDeesserSensitivity, 40.0f);
            setPlain (apvts, targets, paramDeesserRelease, 80.0f);
            setChoice (apvts, targets, paramLevelerMode, 0);
            setPlain (apvts, targets, paramLevelerStrength, 30.0f);
            setPlain (apvts, targets, paramPresenceFreq, 3500.0f);
            setPlain (apvts, targets, paramPresenceGain, 2.0f);
            break;
        case 3: // Whisper
            setBool (apvts, targets, paramBreath, false);
            setPlain (apvts, targets, paramBreathAmount, 10.0f);
            setPlain (apvts, targets, paramDeesserFreq, 6000.0f);
            setPlain (apvts, targets, paramDeesserSensitivity, 35.0f);
            setPlain (apvts, targets, paramResonanceLowAmount, 20.0f);
            setPlain (apvts, targets, paramResonanceMidAmount, 20.0f);
            setPlain (apvts, targets, paramResonanceHighAmount, 30.0f);
            setPlain (apvts, targets, paramPresenceFreq, 3500.0f);
            setPlain (apvts, targets, paramPresenceGain, 4.0f);
            setChoice (apvts, targets, paramLevelerMode, 0);
            setPlain (apvts, targets, paramLevelerStrength, 50.0f);
            setPlain (apvts, targets, paramLevelerSpill, -54.0f);
            break;
        case 4: // Shout
            setPlain (apvts, targets, paramResonanceLowAmount, 50.0f);
            setPlain (apvts, targets, paramResonanceMidAmount, 50.0f);
            setPlain (apvts, targets, paramResonanceHighAmount, 50.0f);
            setPlain (apvts, targets, paramResonanceThreshold, -14.0f);
            setPlain (apvts, targets, paramResonanceMaxReduction, 10.0f);
            setPlain (apvts, targets, paramResonanceRelease, 120.0f);
            setPlain (apvts, targets, paramPlosiveAmount, 60.0f);
            setPlain (apvts, targets, paramDeesserFreq, 7000.0f);
            setPlain (apvts, targets, paramDeesserSensitivity, 60.0f);
            setPlain (apvts, targets, paramDeesserMaxReduction, 8.0f);
            setPlain (apvts, targets, paramDeesserRelease, 70.0f);
            setPlain (apvts, targets, paramPresenceFreq, 3000.0f);
            setPlain (apvts, targets, paramPresenceGain, 1.0f);
            setChoice (apvts, targets, paramLevelerMode, 0);
            setPlain (apvts, targets, paramLevelerStrength, 60.0f);
            setPlain (apvts, targets, paramLevelerMaxCorrection, 6.0f);
            setPlain (apvts, targets, paramLevelerSpill, -36.0f);
            break;
        case 5: // YTPMV Fast
            setPlain (apvts, targets, paramDeesserFreq, 6500.0f);
            setPlain (apvts, targets, paramDeesserSensitivity, 50.0f);
            setPlain (apvts, targets, paramDeesserRelease, 45.0f);
            setPlain (apvts, targets, paramResonanceLowAmount, 40.0f);
            setPlain (apvts, targets, paramResonanceMidAmount, 40.0f);
            setPlain (apvts, targets, paramResonanceHighAmount, 40.0f);
            setPlain (apvts, targets, paramResonanceRelease, 80.0f);
            setChoice (apvts, targets, paramLevelerMode, 1);
            setPlain (apvts, targets, paramLevelerStrength, 50.0f);
            setPlain (apvts, targets, paramLevelerMaxCorrection, 5.0f);
            setPlain (apvts, targets, paramLevelerSpill, -40.0f);
            setPlain (apvts, targets, paramPlosiveAmount, 40.0f);
            setPlain (apvts, targets, paramBreathAmount, 30.0f);
            break;
        case 6: // Dialogue Clean
            setChoice (apvts, targets, paramLevelerMode, 1);
            setPlain (apvts, targets, paramDeesserFreq, 5500.0f);
            setPlain (apvts, targets, paramDeesserSensitivity, 40.0f);
            setPlain (apvts, targets, paramDeesserMaxReduction, 6.0f);
            setPlain (apvts, targets, paramDeesserRelease, 80.0f);
            setPlain (apvts, targets, paramPlosiveAmount, 50.0f);
            setPlain (apvts, targets, paramPresenceFreq, 3000.0f);
            setPlain (apvts, targets, paramPresenceGain, 1.5f);
            setPlain (apvts, targets, paramBreathAmount, 40.0f);
            setPlain (apvts, targets, paramResonanceLowAmount, 30.0f);
            setPlain (apvts, targets, paramResonanceMidAmount, 30.0f);
            setPlain (apvts, targets, paramResonanceHighAmount, 30.0f);
            setPlain (apvts, targets, paramResonanceRelease, 150.0f);
            setPlain (apvts, targets, paramLevelerStrength, 40.0f);
            setPlain (apvts, targets, paramLevelerMaxCorrection, 4.0f);
            setPlain (apvts, targets, paramLevelerSpill, -42.0f);
            break;
        default:
            break;
    }

    applyParamsInOneGesture (apvts, targets);
}

void SDVoiceAudioProcessor::applyPresetByIndex (int presetIndex)
{
    const int i = juce::jlimit (0, getNumPresets() - 1, presetIndex);
    suppressPresetWatch.fetch_add (1);
    applyPreset (apvts, i);
    savedPresetIndex.store (i);
    suppressPresetWatch.fetch_sub (1);
    ignoreNextProgramZeroAfterRestore.store (false);
}

int SDVoiceAudioProcessor::getNumPrograms()
{
    return getNumPresets();
}

int SDVoiceAudioProcessor::getCurrentProgram()
{
    const int idx = savedPresetIndex.load();
    return idx < 0 ? 0 : idx;
}

void SDVoiceAudioProcessor::setCurrentProgram (int index)
{
    if (ignoreNextProgramZeroAfterRestore.load() && index == 0)
    {
        ignoreNextProgramZeroAfterRestore.store (false);
        return;
    }
    applyPresetByIndex (index);
}

const juce::String SDVoiceAudioProcessor::getProgramName (int index)
{
    return getPresetName (index);
}

// ---------------------------------------------------------------------------
// A/B slots (processor-held, SD-EQ pattern). The slots cover every
// parameter except Deesser Lookahead, Deesser Delta, Deesser Listen,
// and Resonance Delta: those four keep their current values across a
// switch, so A/B comparison never moves latency or monitor state.
// ---------------------------------------------------------------------------
bool SDVoiceAudioProcessor::hasAbSlot (int slot) const noexcept
{
    const auto& tree = (slot == 1) ? abSlotB : abSlotA;
    return tree.isValid() && tree.hasType (apvts.state.getType());
}

void SDVoiceAudioProcessor::storeCurrentToSlot (int slot)
{
    if (slot == 1)
        abSlotB = apvts.copyState();
    else
        abSlotA = apvts.copyState();
}

void SDVoiceAudioProcessor::guardNonFiniteParameters()
{
    // Non-finite values in a damaged state fall back to the
    // parameter default (SD-Tune F-05 pattern). Parameters
    // missing from the tree need no handling here: JUCE 8's
    // AudioProcessorValueTreeState::replaceState already sets
    // them to their default values, so this sweep only has to
    // repair values that are present but non-finite.
    for (auto* p : getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const float normalised = ranged->getValue();
            const float plain = ranged->convertFrom0to1 (normalised);
            if (! std::isfinite (normalised) || ! std::isfinite (plain))
                ranged->setValueNotifyingHost (ranged->getDefaultValue());
        }
    }
}

void SDVoiceAudioProcessor::applySlotState (const juce::ValueTree& slotState)
{
    if (! slotState.isValid())
        return;
    // Per-parameter application (review 3.8-(4)): replaceState()
    // is no longer used here, so a slot apply cannot silently
    // rewrite parameters outside the slot's own values through
    // the APVTS state merge. Each parameter takes its plain value
    // from the slot tree (APVTS trees store plain values); a
    // parameter missing from the tree takes its default. The four
    // excluded parameters (Lookahead / Delta / Listen / Resonance
    // Delta) are skipped, so they keep their current values
    // across every switch. Applied in one gesture block, so a
    // slot switch is one host Undo step where the host groups
    // simultaneous gestures.
    juce::ValueTree copy = slotState.createCopy();
    sanitizeStateTree (copy);
    std::vector<std::pair<juce::String, float>> targets;
    targets.reserve (41);
    for (auto* p : getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        if (ranged == nullptr)
            continue;
        const juce::String id = ranged->getParameterID();
        if (id == paramDeesserLookahead
            || id == paramDeesserDelta
            || id == paramDeesserListen
            || id == paramResonanceDelta)
            continue; // keep the current value across a switch
        float plain = ranged->convertFrom0to1 (ranged->getDefaultValue());
        for (auto child : copy)
        {
            if (child.getProperty ("id").toString() == id)
            {
                const auto v = child.getProperty ("value");
                if (v.isDouble() || v.isInt() || v.isInt64())
                    plain = static_cast<float> (static_cast<double> (v));
                else if (v.isString())
                    plain = static_cast<float> (std::strtod (v.toString().toRawUTF8(), nullptr));
                break;
            }
        }
        setPlain (apvts, targets, id, plain);
    }
    suppressPresetWatch.fetch_add (1);
    applyParamsInOneGesture (apvts, targets);
    guardNonFiniteParameters();
    // Audition priority resolve runs inside the suppressed region
    // (review 3.1): its turn-off notifications must not clear
    // ignoreNextProgramZeroAfterRestore.
    resolveAuditionPriority();
    suppressPresetWatch.fetch_sub (1);
    savedPresetIndex.store (-1); // a recalled slot is a Custom state
    ignoreNextProgramZeroAfterRestore.store (false);
}

void SDVoiceAudioProcessor::seedSlotWithDefaults (int slot)
{
    // A never-stored slot starts as the Default preset (review
    // 3.8-(3)): all 45 parameters at their defaults, as plain
    // values in an APVTS state tree of the right type.
    juce::ValueTree tree (apvts.state.getType());
    for (auto* p : getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            juce::ValueTree paramTree ("PARAM");
            paramTree.setProperty ("id", ranged->getParameterID(), nullptr);
            paramTree.setProperty ("value",
                static_cast<double> (ranged->convertFrom0to1 (ranged->getDefaultValue())),
                nullptr);
            tree.addChild (paramTree, -1, nullptr);
        }
    }
    if (slot == 1)
        abSlotB = tree;
    else
        abSlotA = tree;
}

void SDVoiceAudioProcessor::selectABSlot (int slot)
{
    const int target = juce::jlimit (0, 1, slot);
    if (target == abActiveSlot)
        return;
    // Save the current state into the active slot first, then
    // apply the target slot (stage-2 plan 2.1.9).
    storeCurrentToSlot (abActiveSlot);
    if (! hasAbSlot (target))
        seedSlotWithDefaults (target); // first switch: compare against Default
    abActiveSlot = target;
    applySlotState (target == 1 ? abSlotB : abSlotA);
}

void SDVoiceAudioProcessor::toggleAB()
{
    selectABSlot (1 - abActiveSlot);
}

void SDVoiceAudioProcessor::copyCurrentToOtherAB()
{
    storeCurrentToSlot (1 - abActiveSlot);
}

// ---------------------------------------------------------------------------
// State (schemaVersion 2). Version 2 adds the A/B slots and the
// active slot as child trees / a property on the APVTS state.
// Version 1 (and property-less) states have no A/B data: they
// load with empty slots, slot A seeded from the restored
// parameters and slot B never-stored, active slot A.
// ---------------------------------------------------------------------------
void SDVoiceAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree state = apvts.copyState();
    state.setProperty ("presetIndex", savedPresetIndex.load(), nullptr);
    state.setProperty ("schemaVersion", 2, nullptr);
    state.setProperty ("abActiveSlot", abActiveSlot, nullptr);
    if (hasAbSlot (0))
    {
        juce::ValueTree holder ("ABSlotA");
        holder.addChild (abSlotA.createCopy(), -1, nullptr);
        state.addChild (holder, -1, nullptr);
    }
    if (hasAbSlot (1))
    {
        juce::ValueTree holder ("ABSlotB");
        holder.addChild (abSlotB.createCopy(), -1, nullptr);
        state.addChild (holder, -1, nullptr);
    }
    juce::MemoryOutputStream stream (destData, true);
    state.writeToStream (stream);
}

void SDVoiceAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;
    juce::MemoryInputStream stream (data, static_cast<size_t> (sizeInBytes), false);
    juce::ValueTree state = juce::ValueTree::readFromStream (stream);
    if (! state.isValid())
        return;
    // Root type check (review 1.7): a state whose root is not the
    // APVTS state type is not our state at all (e.g. a truncated
    // or foreign blob that still parses); ignore it instead of
    // applying parameters from a wrong-typed tree.
    if (! state.hasType (apvts.state.getType()))
        return;

    const int presetIndex = state.getProperty ("presetIndex", -1);
    // schemaVersion is absent in the oldest states and 1 in
    // stage-1/2a/2b states; both load through the same path
    // (missing A/B data means empty slots, below).
    const int schemaVersion = state.getProperty ("schemaVersion", 1);
    const int restoredActiveSlot = juce::jlimit (0, 1,
        static_cast<int> (state.getProperty ("abActiveSlot", 0)));

    juce::ValueTree restoredA, restoredB;
    if (schemaVersion >= 2)
    {
        if (auto holder = state.getChildWithName ("ABSlotA"); holder.isValid()
            && holder.getNumChildren() > 0)
        {
            restoredA = holder.getChild (0).createCopy();
            sanitizeStateTree (restoredA);
        }
        if (auto holder = state.getChildWithName ("ABSlotB"); holder.isValid()
            && holder.getNumChildren() > 0)
        {
            restoredB = holder.getChild (0).createCopy();
            sanitizeStateTree (restoredB);
        }
    }
    // Remove every holder of each name (a damaged state tree can
    // contain duplicates; `if` would remove only the first).
    for (auto holder = state.getChildWithName ("ABSlotA"); holder.isValid();
         holder = state.getChildWithName ("ABSlotA"))
        state.removeChild (holder, nullptr);
    for (auto holder = state.getChildWithName ("ABSlotB"); holder.isValid();
         holder = state.getChildWithName ("ABSlotB"))
        state.removeChild (holder, nullptr);
    state.removeProperty ("presetIndex", nullptr);
    state.removeProperty ("schemaVersion", nullptr);
    state.removeProperty ("abActiveSlot", nullptr);

    sanitizeStateTree (state);

    suppressPresetWatch.fetch_add (1);
    apvts.replaceState (state);
    guardNonFiniteParameters();
    // Audition priority resolve runs inside the suppressed region
    // (review 3.1): its turn-off notifications must not clear
    // ignoreNextProgramZeroAfterRestore.
    resolveAuditionPriority();
    suppressPresetWatch.fetch_sub (1);

    // A/B restore. A slot tree of the wrong type is treated as
    // never-stored. With no A/B data (v1 / property-less), the
    // slots are empty: slot A starts from the restored
    // parameters, slot B is seeded on the first switch.
    abSlotA = (restoredA.isValid() && restoredA.hasType (apvts.state.getType()))
        ? restoredA : juce::ValueTree();
    abSlotB = (restoredB.isValid() && restoredB.hasType (apvts.state.getType()))
        ? restoredB : juce::ValueTree();
    abActiveSlot = restoredActiveSlot;
    if (! hasAbSlot (0) && ! hasAbSlot (1))
    {
        abActiveSlot = 0;
        storeCurrentToSlot (0);
    }
    else if (! hasAbSlot (abActiveSlot))
    {
        storeCurrentToSlot (abActiveSlot);
    }

    // The stored preset index is clamped once and the clamped
    // value drives both the saved index and the restore-echo
    // guard (review 3.8-(1)): an out-of-range stored index (e.g.
    // -5) is Custom after clamping, so the guard must be set.
    const int clampedPresetIndex = juce::jlimit (-1, getNumPresets() - 1, presetIndex);
    savedPresetIndex.store (clampedPresetIndex);
    ignoreNextProgramZeroAfterRestore.store (clampedPresetIndex == -1);
}

// This creates new instances of the plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SDVoiceAudioProcessor();
}
