// SD-Voice processor end-to-end tests (JUCE console app + CTest).
// Covers: null tests (Mix 0%, all-off, settled de-esser null),
// latency reporting + impulse delay (44.1 kHz and 192 kHz),
// preset application (lookahead / delta not overwritten), Custom
// guard after state restore, state save/restore (schemaVersion
// 2 with A/B slots, v1 compatibility, non-finite state guard),
// A/B slot round-trip / copy / lookahead+delta exclusion, all
// 45 parameters' wiring, preset completeness (spec 7 tables),
// host bypass (passthrough, delayed dry, transition without
// stale audio or stale GR), parameter text formatting, knob
// double-click return values, resonance / presence / leveler
// wiring, non-finite input guard, editor creation (21 knobs).
#include <juce_audio_utils/juce_audio_utils.h>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
#include <vector>

#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "BinaryData.h"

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
constexpr double kPi = 3.141592653589793;

void setParam (SDVoiceAudioProcessor& proc, const char* id, float plainVal)
{
    auto* p = proc.getAPVTS().getParameter (id);
    CHECK (p != nullptr);
    p->setValueNotifyingHost (p->convertTo0to1 (plainVal));
}

void setChoice (SDVoiceAudioProcessor& proc, const char* id, int index)
{
    auto* p = proc.getAPVTS().getParameter (id);
    CHECK (p != nullptr);
    p->setValueNotifyingHost (p->convertTo0to1 (static_cast<float> (index)));
}

float getPlain (SDVoiceAudioProcessor& proc, const char* id)
{
    auto* p = proc.getAPVTS().getParameter (id);
    CHECK (p != nullptr);
    return p->convertFrom0to1 (p->getValue());
}

int getChoice (SDVoiceAudioProcessor& proc, const char* id)
{
    auto* p = proc.getAPVTS().getParameter (id);
    CHECK (p != nullptr);
    return static_cast<int> (std::round (p->convertFrom0to1 (p->getValue())));
}

juce::String getText (SDVoiceAudioProcessor& proc, const char* id)
{
    auto* p = proc.getAPVTS().getParameter (id);
    CHECK (p != nullptr);
    return p->getText (p->getValue(), 32);
}

void checkNear (float actual, float expected, float tol, const char* what)
{
    if (std::abs (actual - expected) > tol)
    {
        std::cerr << "FAILED: " << what << " actual=" << actual
                  << " expected=" << expected << " tol=" << tol << std::endl;
        std::exit (1);
    }
}

void fillSine (juce::AudioBuffer<float>& buffer, float amp, double freq)
{
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int n = 0; n < buffer.getNumSamples(); ++n)
            buffer.getWritePointer (ch)[n] = amp * static_cast<float> (
                std::sin (2.0 * kPi * freq * n / kSampleRate));
}

// Continuous-phase sine: sample index continues across blocks.
void fillSineCont (juce::AudioBuffer<float>& buffer, float amp, double freq,
                   long long startSample, double sampleRate = kSampleRate)
{
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int n = 0; n < buffer.getNumSamples(); ++n)
            buffer.getWritePointer (ch)[n] = amp * static_cast<float> (
                std::sin (2.0 * kPi * freq * static_cast<double> (startSample + n) / sampleRate));
}

float maxAbsDiff (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b,
                  int fromSample = 0)
{
    float m = 0.0f;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        for (int n = fromSample; n < a.getNumSamples(); ++n)
            m = std::max (m, std::abs (a.getReadPointer (ch)[n] - b.getReadPointer (ch)[n]));
    return m;
}

float peakOf (const juce::AudioBuffer<float>& b, int fromSample = 0)
{
    float p = 0.0f;
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        for (int n = fromSample; n < b.getNumSamples(); ++n)
            p = std::max (p, std::abs (b.getReadPointer (ch)[n]));
    return p;
}

double blockRms (const juce::AudioBuffer<float>& b, int ch = 0)
{
    double sum = 0.0;
    for (int n = 0; n < b.getNumSamples(); ++n)
    {
        const double v = b.getReadPointer (ch)[n];
        sum += v * v;
    }
    return std::sqrt (sum / std::max (1, b.getNumSamples()));
}

void disableResonancePresence (SDVoiceAudioProcessor& proc)
{
    setParam (proc, "resonance", 0.0f);
    setParam (proc, "presence", 0.0f);
    setParam (proc, "leveler", 0.0f);
}

void testNullMixZero()
{
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    setParam (proc, "mix", 0.0f);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::AudioBuffer<float> input (2, 512);
    juce::MidiBuffer midi;
    fillSine (input, 0.5f, 1000.0);
    buffer.makeCopyOf (input);
    proc.processBlock (buffer, midi);
    const float d = maxAbsDiff (buffer, input);
    std::cout << "nullMixZero: max|out-in| = " << d << "\n";
    CHECK (d == 0.0f);
    std::cout << "  [OK] Mix 0% null\n";
}

void testNullDeesserSettled()
{
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    disableResonancePresence (proc);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    // 2 s of a sub-threshold 1 kHz sine; the settled tail must be
    // bit-identical (the detector starts at zero and can briefly
    // engage on the first milliseconds).
    juce::AudioBuffer<float> tailIn (2, 512);
    juce::AudioBuffer<float> tailOut (2, 512);
    for (int b = 0; b < 172; ++b) // ~2 s at 512 samples/block
    {
        fillSine (buffer, 0.1f, 1000.0);
        if (b == 171)
            tailIn.makeCopyOf (buffer);
        proc.processBlock (buffer, midi);
        if (b == 171)
            tailOut.makeCopyOf (buffer);
    }
    const float d = maxAbsDiff (tailOut, tailIn);
    std::cout << "nullDeesserSettled: max|out-in| (last block) = " << d
              << ", GR=" << proc.getGainReductionDb() << " dB\n";
    CHECK (d == 0.0f);
    CHECK (proc.getGainReductionDb() == 0.0f);
    std::cout << "  [OK] de-esser settled null\n";
}

void testLatency()
{
    SDVoiceAudioProcessor proc;
    setChoice (proc, "deesser_lookahead", 2); // 5 ms
    proc.prepareToPlay (kSampleRate, 512);
    CHECK (proc.getLatencySamples() == 220);
    std::cout << "latency: getLatencySamples() = " << proc.getLatencySamples()
              << " (expected 220)\n";

    // Impulse through the processor with every stage identity:
    // the peak must land 220 samples late. The buffer is 512
    // samples because the processor was prepared for 512 (the
    // engine ignores blocks larger than the prepared size).
    setParam (proc, "deesser", 0.0f);
    disableResonancePresence (proc);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    buffer.clear();
    buffer.getWritePointer (0)[100] = 1.0f;
    buffer.getWritePointer (1)[100] = 1.0f;
    proc.processBlock (buffer, midi);
    int peakPos = -1;
    float peak = 0.0f;
    for (int n = 0; n < 512; ++n)
    {
        if (std::abs (buffer.getReadPointer (0)[n]) > peak)
        {
            peak = std::abs (buffer.getReadPointer (0)[n]);
            peakPos = n;
        }
    }
    std::cout << "latency: impulse peak at " << peakPos << " (expected 320)\n";
    CHECK (peakPos == 320);
    CHECK (peak == 1.0f);

    // Back to Off: latency returns to 0.
    setChoice (proc, "deesser_lookahead", 0);
    juce::AudioBuffer<float> buffer2 (2, 512);
    buffer2.clear();
    proc.processBlock (buffer2, midi);
    CHECK (proc.getLatencySamples() == 0);
    std::cout << "  [OK] latency 220 / impulse / back to 0\n";
}

void testLatency192k()
{
    // 192 kHz, 5 ms lookahead: reported latency 960 samples and
    // the impulse lands 960 samples late (the stage-1 512-sample
    // ring wrapped the tap here and offset the PDC by 512).
    SDVoiceAudioProcessor proc;
    setChoice (proc, "deesser_lookahead", 2); // 5 ms
    proc.prepareToPlay (192000.0, 2048);
    CHECK (proc.getLatencySamples() == 960);
    setParam (proc, "deesser", 0.0f);
    disableResonancePresence (proc);
    juce::AudioBuffer<float> buffer (2, 2048);
    juce::MidiBuffer midi;
    buffer.clear();
    buffer.getWritePointer (0)[100] = 1.0f;
    buffer.getWritePointer (1)[100] = 1.0f;
    proc.processBlock (buffer, midi);
    int peakPos = -1;
    float peak = 0.0f;
    for (int n = 0; n < 2048; ++n)
    {
        if (std::abs (buffer.getReadPointer (0)[n]) > peak)
        {
            peak = std::abs (buffer.getReadPointer (0)[n]);
            peakPos = n;
        }
    }
    std::cout << "latency192k: getLatencySamples()=960, impulse peak at "
              << peakPos << " (expected 1060), peak=" << peak << "\n";
    CHECK (peakPos == 1060);
    CHECK (peak == 1.0f);
    std::cout << "  [OK] 192 kHz latency 960\n";
}

void testParameterText()
{
    // Display formatting: fixed decimals per parameter (the
    // stage-1 build printed "6500.0000000") with the unit
    // appended (review 2.3).
    SDVoiceAudioProcessor proc;
    const auto freq = getText (proc, "deesser_freq");
    const auto gain = getText (proc, "input_gain");
    const auto sens = getText (proc, "deesser_sensitivity");
    const auto release = getText (proc, "deesser_release");
    const auto threshold = getText (proc, "resonance_threshold");
    const auto presGain = getText (proc, "presence_gain");
    std::cout << "parameterText: deesser_freq=\"" << freq << "\", input_gain=\"" << gain
              << "\", sensitivity=\"" << sens << "\", release=\"" << release
              << "\", res_threshold=\"" << threshold << "\", presence_gain=\"" << presGain
              << "\"\n";
    CHECK (freq == "6500 Hz");
    CHECK (gain == "0.0 dB");
    CHECK (sens == "40.0 %");
    CHECK (release == "80 ms");
    CHECK (threshold == "-12.0 dB");
    CHECK (presGain == "2.0 dB");
    std::cout << "  [OK] parameter text formatting\n";
}

void testVersionString()
{
    // P1-3: the ProcessorTest target defines JucePlugin_VersionString
    // from the project VERSION, so the editor badge and the build
    // cannot drift apart.
    // NOTE: the expected value below is intentionally hard-coded:
    // it is the check that the macro matches the release version.
    // Update it together with the project VERSION in CMakeLists.txt
    // when the version is raised.
#ifdef JucePlugin_VersionString
    const juce::String v = JucePlugin_VersionString;
    std::cout << "versionString: JucePlugin_VersionString=\"" << v << "\"\n";
    CHECK (v == "0.2.4");
    std::cout << "  [OK] JucePlugin_VersionString = " << v << "\n";
#else
    std::cerr << "FAILED: JucePlugin_VersionString is not defined\n";
    std::exit (1);
#endif
}

void testStrictCompactParse()
{
    // P1-1: sd::bga::tryParseCompactValue (SDBgaUI.h, via
    // PluginEditor.h). Valid compact entries parse; anything
    // else fails so the caller can keep the current value.
    auto ok = [] (const char* text, double expected)
    {
        double v = 0.0;
        if (! sd::bga::tryParseCompactValue (text, v))
            return false;
        return std::abs (v - expected) < 1e-9;
    };
    auto bad = [] (const char* text)
    {
        double v = 0.0;
        return ! sd::bga::tryParseCompactValue (text, v);
    };
    CHECK (ok ("6.5kHz", 6500.0));
    CHECK (ok ("-6.5kHz", -6500.0));
    CHECK (ok ("6.5k", 6500.0));
    CHECK (ok ("6.5 kHz", 6500.0));
    CHECK (ok ("-12.0dB", -12.0));
    CHECK (ok ("+2.0st", 2.0));
    CHECK (ok ("80ms", 80.0));
    CHECK (ok ("40%", 40.0));
    CHECK (ok ("1.0Q", 1.0));
    CHECK (ok ("-12 dbfs", -12.0));
    CHECK (ok ("0", 0.0));
    CHECK (ok (".5", 0.5));
    CHECK (ok ("6500", 6500.0));
    CHECK (bad ("abc"));
    CHECK (bad ("--5"));
    CHECK (bad ("1.2.3"));
    CHECK (bad (""));
    CHECK (bad ("   "));
    CHECK (bad ("6.5kkHz"));
    CHECK (bad ("1e3"));
    CHECK (bad ("12abc"));
    CHECK (bad ("k"));
    CHECK (bad ("-"));
    // The lenient wrapper still parses valid input and yields
    // 0.0 on invalid input (its only previous caller now uses
    // tryParseCompactValue instead).
    CHECK (std::abs (sd::bga::parseCompactValue ("6.5kHz") - 6500.0) < 1e-9);
    CHECK (sd::bga::parseCompactValue ("abc") == 0.0);
    CHECK (sd::bga::parseCompactValue ("1.2.3") == 0.0);
    std::cout << "  [OK] strict compact parse (valid / invalid)\n";
}

void testHostValueFromText()
{
    // P1-2: the host generic editor parses through
    // withValueFromStringFunction, so "6.5k" reaches 6500 Hz
    // instead of 6.5 clamped to the 3000 Hz minimum. Invalid
    // input falls back to the parameter default (the host
    // callback has no current value to keep).
    SDVoiceAudioProcessor proc;
    auto* p = proc.getAPVTS().getParameter ("deesser_freq");
    CHECK (p != nullptr);
    checkNear (p->convertFrom0to1 (p->getValueForText ("6.5k")), 6500.0f, 1e-3f,
               "host text 6.5k -> 6500 Hz");
    checkNear (p->convertFrom0to1 (p->getValueForText ("6.5 kHz")), 6500.0f, 1e-3f,
               "host text 6.5 kHz -> 6500 Hz");
    checkNear (p->convertFrom0to1 (p->getValueForText ("-12.0dB")), 3000.0f, 1e-3f,
               "host text -12dB clamps to 3000 Hz minimum");
    checkNear (p->convertFrom0to1 (p->getValueForText ("abc")),
               p->convertFrom0to1 (p->getDefaultValue()), 1e-3f,
               "host text abc -> parameter default");
    checkNear (p->convertFrom0to1 (p->getValueForText ("1.2.3")),
               p->convertFrom0to1 (p->getDefaultValue()), 1e-3f,
               "host text 1.2.3 -> parameter default");
    // S-1: the host-side parser is a duplicate of
    // sd::bga::tryParseCompactValue(), so the same invalid inputs
    // that testStrictCompactParse() checks on the UI copy are
    // checked here too, to keep the two copies in sync.
    const char* invalidInputs[] = { "--5", "", "   ", "6.5kkHz", "1e3", "12abc", "k", "-" };
    for (const char* text : invalidInputs)
    {
        checkNear (p->convertFrom0to1 (p->getValueForText (text)),
                   p->convertFrom0to1 (p->getDefaultValue()), 1e-3f,
                   "host text invalid -> parameter default");
    }
    std::cout << "  [OK] host value-from-text (k suffix, invalid -> default)\n";
}

void testShareTechMonoWidths()
{
    // S-3 (review §3.1): the §3.1 box widths (clipBadgeRect 34,
    // tagW 38, drawInlineGrBar valW 28 / 42) were estimates. Check
    // them against the real Share Tech Mono Regular face at the
    // heights actually used (fontPx() at sc = 1.0, plus the 0.5 pt
    // bump from PluginEditor.cpp kShareTechMonoSizeBump), so a
    // future font or bump change fails here instead of clipping
    // text on the real machine. Measured widths are printed for
    // the record; the minimum-size (720x468) layout check on
    // Windows is still a manual step.
    // A-2: also check sc = 0.9 (720x468). fontPx() clamps the
    // height to kMinFont 9.2, so for the 7.5 / 8.0 / 9.2 bases
    // used here the height stays 9.7 pt from sc = 0.9 to about
    // 1.15 while the box widths shrink by * sc -- the ratio is
    // tightest at sc = 0.9, so sc = 1.0 passing does not imply
    // the minimum size passes. The 9.4 base (version badge) is
    // the exception: 9.9 pt at sc = 1.0, 9.7 pt at sc = 0.9.
    juce::Typeface::Ptr typeface = juce::Typeface::createSystemTypefaceFor (
        BinaryData::ShareTechMonoRegular_ttf, BinaryData::ShareTechMonoRegular_ttfSize);
    CHECK (typeface != nullptr);
    auto widthAt = [&] (const char* text, float basePx, float sc)
    {
        const float h = sd::bga::fontPx (basePx, sc) + 0.5f;
        const juce::Font font (juce::FontOptions (typeface).withHeight (h));
        return font.getStringWidthFloat (text);
    };
    const float clipW = widthAt ("CLIP", 8.0f, 1.0f);            // clipBadgeRect, 34 px
    const float tagW = widthAt ("D-DLT", 8.0f, 1.0f);            // rTag, 38 px (longest tag)
    const float tagScW = widthAt ("SC", 8.0f, 1.0f);
    const float scaleW = widthAt ("-40 -20  0 dBFS", 7.5f, 1.0f); // meter scale, 94 px
    const float grW = widthAt ("-12.0", 9.2f, 1.0f);             // GR bar, valW 28 px
    const float grUnitW = widthAt ("-12.0 dB", 9.2f, 1.0f);      // GR bar + unit, valW 42 px
    const float badgeW = widthAt ("v?", 9.4f, 1.0f);             // version badge fallback, 40 px
    const float badgeVerW = widthAt ("v0.2.4", 9.4f, 1.0f);     // version badge, normal text, 40 px
    std::cout << "shareTechMono widths (px at sc=1.0): CLIP=" << clipW
              << ", D-DLT=" << tagW << ", SC=" << tagScW
              << ", scale=" << scaleW << ", GR=" << grW
              << ", GR+dB=" << grUnitW << ", badge=" << badgeW
              << ", badge v0.2.4=" << badgeVerW << "\n";
    CHECK (clipW <= 34.0f);
    CHECK (tagW <= 38.0f);
    CHECK (tagScW <= 38.0f);
    CHECK (scaleW <= 94.0f);
    CHECK (grW <= 28.0f);
    CHECK (grUnitW <= 42.0f);
    CHECK (badgeW <= 40.0f);
    CHECK (badgeVerW <= 40.0f);
    // sc = 0.9 (720x468): the heights are unchanged at 9.7 pt
    // (fontPx clamp) except the 9.4-base badge (9.9 pt at sc =
    // 1.0, 9.7 pt at sc = 0.9), so the widths are the same as
    // at sc = 1.0 while each box is 0.9x as wide. Tightest case is the GR
    // value with unit: "-12.0 dB" is 37.18 px against a
    // 42 * 0.9 = 37.8 px box, a margin of only 0.62 px.
    const float clipW09 = widthAt ("CLIP", 8.0f, 0.9f);
    const float tagW09 = widthAt ("D-DLT", 8.0f, 0.9f);
    const float tagScW09 = widthAt ("SC", 8.0f, 0.9f);
    const float scaleW09 = widthAt ("-40 -20  0 dBFS", 7.5f, 0.9f);
    const float grW09 = widthAt ("-12.0", 9.2f, 0.9f);
    const float grUnitW09 = widthAt ("-12.0 dB", 9.2f, 0.9f);
    const float badgeW09 = widthAt ("v?", 9.4f, 0.9f);
    const float badgeVerW09 = widthAt ("v0.2.4", 9.4f, 0.9f);
    std::cout << "shareTechMono widths (px at sc=0.9): CLIP=" << clipW09
              << ", D-DLT=" << tagW09 << ", SC=" << tagScW09
              << ", scale=" << scaleW09 << ", GR=" << grW09
              << ", GR+dB=" << grUnitW09 << " (box 37.8, margin 0.62)"
              << ", badge=" << badgeW09 << ", badge v0.2.4=" << badgeVerW09 << "\n";
    CHECK (clipW09 <= 34.0f * 0.9f);
    CHECK (tagW09 <= 38.0f * 0.9f);
    CHECK (tagScW09 <= 38.0f * 0.9f);
    CHECK (scaleW09 <= 94.0f * 0.9f);
    CHECK (grW09 <= 28.0f * 0.9f);
    CHECK (grUnitW09 <= 42.0f * 0.9f);
    CHECK (badgeW09 <= 40.0f * 0.9f);
    CHECK (badgeVerW09 <= 40.0f * 0.9f);
    std::cout << "  [OK] Share Tech Mono widths fit §3.1 boxes\n";
}

void testPresetApply()
{
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    // Lookahead and Delta must survive a preset change.
    setChoice (proc, "deesser_lookahead", 2); // 5 ms
    setParam (proc, "deesser_delta", 1.0f);
    proc.applyPresetByIndex (6); // Dialogue Clean
    checkNear (getPlain (proc, "deesser_freq"), 5500.0f, 1e-3f, "Dialogue Clean freq");
    CHECK (getChoice (proc, "leveler_mode") == 1); // Fast
    checkNear (getPlain (proc, "presence_gain"), 1.5f, 1e-3f, "Dialogue Clean presence");
    CHECK (getChoice (proc, "deesser_lookahead") == 2);
    CHECK (getPlain (proc, "deesser_delta") > 0.5f);
    CHECK (proc.getSavedPresetIndex() == 6);
    std::cout << "  [OK] Dialogue Clean values; lookahead/delta preserved\n";

    // Lookahead and Delta are outside presets, so changing them
    // keeps the current preset index intact.
    setChoice (proc, "deesser_lookahead", 0);
    setParam (proc, "deesser_delta", 0.0f);
    CHECK (proc.getSavedPresetIndex() == 6);
    std::cout << "  [OK] lookahead/delta edit keeps preset index\n";

    // A manual edit turns the state Custom.
    setParam (proc, "deesser_sensitivity", 99.0f);
    CHECK (proc.getSavedPresetIndex() == -1);
    std::cout << "  [OK] manual edit -> Custom\n";
}

void testStateSaveRestore()
{
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    proc.applyPresetByIndex (3); // Whisper
    setParam (proc, "deesser_sensitivity", 77.0f); // -> Custom
    CHECK (proc.getSavedPresetIndex() == -1);

    juce::MemoryBlock state;
    proc.getStateInformation (state);

    SDVoiceAudioProcessor proc2;
    proc2.prepareToPlay (kSampleRate, 512);
    proc2.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    checkNear (getPlain (proc2, "deesser_sensitivity"), 77.0f, 1e-3f, "restored sensitivity");
    checkNear (getPlain (proc2, "presence_gain"), 4.0f, 1e-3f, "restored Whisper presence");
    CHECK (getPlain (proc2, "breath") < 0.5f); // Whisper: breath Off
    CHECK (proc2.getSavedPresetIndex() == -1);
    // Custom guard: the host echoing getCurrentProgram() == 0 must
    // not re-apply Default.
    proc2.setCurrentProgram (0);
    checkNear (getPlain (proc2, "deesser_sensitivity"), 77.0f, 1e-3f,
               "Custom guard: sensitivity kept after setCurrentProgram(0)");
    std::cout << "  [OK] state save/restore + Custom guard\n";
}

void testDuplicateABSlotHoldersRemoved()
{
    // P2-2: a damaged state tree with two ABSlotA / two ABSlotB
    // holders must load cleanly; setStateInformation removes
    // every holder of each name, not just the first.
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    setParam (proc, "deesser_sensitivity", 33.0f);
    proc.selectABSlot (1); // seeds B with Default, stores A (33)
    setParam (proc, "deesser_sensitivity", 77.0f); // B value

    juce::MemoryBlock state;
    proc.getStateInformation (state);

    juce::MemoryInputStream in (state.getData(), static_cast<size_t> (state.getSize()), false);
    auto tree = juce::ValueTree::readFromStream (in);
    CHECK (tree.isValid());
    auto countHolders = [] (const juce::ValueTree& t, const char* name)
    {
        int n = 0;
        for (int i = 0; i < t.getNumChildren(); ++i)
            if (t.getChild (i).hasType (name))
                ++n;
        return n;
    };
    CHECK (countHolders (tree, "ABSlotA") == 1);
    CHECK (countHolders (tree, "ABSlotB") == 1);
    tree.appendChild (tree.getChildWithName ("ABSlotA").createCopy(), nullptr);
    tree.appendChild (tree.getChildWithName ("ABSlotB").createCopy(), nullptr);
    CHECK (countHolders (tree, "ABSlotA") == 2);
    CHECK (countHolders (tree, "ABSlotB") == 2);

    juce::MemoryBlock dupState;
    {
        juce::MemoryOutputStream out (dupState, true);
        tree.writeToStream (out);
    }

    SDVoiceAudioProcessor proc2;
    proc2.prepareToPlay (kSampleRate, 512);
    proc2.setStateInformation (dupState.getData(), static_cast<int> (dupState.getSize()));
    checkNear (getPlain (proc2, "deesser_sensitivity"), 77.0f, 1e-3f,
               "duplicate-holder state restores sensitivity");

    // Re-saving must show exactly one holder of each name: any
    // leftover duplicate would survive in the APVTS state and be
    // written out again alongside the fresh slot.
    juce::MemoryBlock state2;
    proc2.getStateInformation (state2);
    juce::MemoryInputStream in2 (state2.getData(), static_cast<size_t> (state2.getSize()), false);
    auto tree2 = juce::ValueTree::readFromStream (in2);
    CHECK (tree2.isValid());
    CHECK (countHolders (tree2, "ABSlotA") == 1);
    CHECK (countHolders (tree2, "ABSlotB") == 1);
    std::cout << "  [OK] duplicate ABSlot holders removed on restore\n";
}

void testBypass()
{
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    fillSine (buffer, 0.5f, 1000.0);
    juce::AudioBuffer<float> input (2, 512);
    input.makeCopyOf (buffer);
    proc.processBlockBypassed (buffer, midi);
    const float d = maxAbsDiff (buffer, input);
    std::cout << "bypass: max|out-in| = " << d << "\n";
    CHECK (d == 0.0f);

    // Bypass with 5 ms lookahead: the output is the input delayed
    // by 220 samples (first block is zeros, second block carries
    // the first block's tail at the right offset).
    setChoice (proc, "deesser_lookahead", 2);
    proc.prepareToPlay (kSampleRate, 512);
    juce::AudioBuffer<float> b2 (2, 512);
    fillSine (b2, 0.5f, 1000.0);
    proc.processBlockBypassed (b2, midi);
    CHECK (std::abs (b2.getReadPointer (0)[0]) == 0.0f);
    CHECK (std::abs (b2.getReadPointer (0)[219]) == 0.0f);
    // Sample 220 of the second block is the first sample of the
    // first block (sine starts at 0, so check sample 221 instead:
    // sin(2*pi*1000/44100) * 0.5).
    juce::AudioBuffer<float> b3 (2, 512);
    fillSine (b3, 0.5f, 1000.0);
    proc.processBlockBypassed (b3, midi);
    const float expected = 0.5f * static_cast<float> (
        std::sin (2.0 * kPi * 1000.0 * 1.0 / kSampleRate));
    checkNear (b3.getReadPointer (0)[221], expected, 1e-6f,
               "bypass delayed sample");
    std::cout << "  [OK] bypass passthrough + 220-sample delay\n";
}

void testBypassTransition()
{
    // Bypass entry is seamless (the bypass ring is fed during
    // normal processing) and un-bypass emits no stale audio or
    // stale GR (the engine state persists across bypass and its
    // delay rings are fed while bypassed).
    SDVoiceAudioProcessor proc;
    setChoice (proc, "deesser_lookahead", 2); // 5 ms = 220 samples
    proc.prepareToPlay (kSampleRate, 512);
    juce::MidiBuffer midi;

    auto sineAt = [] (long long idx) {
        return 0.5f * static_cast<float> (std::sin (2.0 * kPi * 1000.0
                                                    * static_cast<double> (idx) / kSampleRate));
    };

    // 4 blocks of normal processing with a continuous sine.
    long long pos = 0;
    for (int b = 0; b < 4; ++b)
    {
        juce::AudioBuffer<float> buffer (2, 512);
        fillSineCont (buffer, 0.5f, 1000.0, pos);
        proc.processBlock (buffer, midi);
        pos += 512;
    }

    // Bypass entry: output must equal the input delayed by 220
    // samples across the boundary (no silence gap, no stale
    // audio from a previous bypass episode).
    {
        juce::AudioBuffer<float> buffer (2, 512);
        fillSineCont (buffer, 0.5f, 1000.0, pos);
        proc.processBlockBypassed (buffer, midi);
        float maxErr = 0.0f;
        for (int n = 0; n < 512; ++n)
            maxErr = std::max (maxErr, std::abs (buffer.getReadPointer (0)[n]
                                                 - sineAt (pos + n - 220)));
        std::cout << "bypassTransition: entry max|out - delayed in| = " << maxErr << "\n";
        CHECK (maxErr < 1e-6f);
        pos += 512;
    }

    // Two bypassed blocks of silence, then un-bypass with
    // silence. The engine state persists across bypass (review
    // 3.3-(b): no reset at bypass start), so the first block
    // carries filter ring-out from before the bypass; it must
    // decay to exact silence within a few blocks, and must never
    // replay the delayed sine (0.5 amplitude).
    for (int b = 0; b < 2; ++b)
    {
        juce::AudioBuffer<float> buffer (2, 512);
        buffer.clear();
        proc.processBlockBypassed (buffer, midi);
    }
    {
        juce::AudioBuffer<float> buffer (2, 512);
        buffer.clear();
        proc.processBlock (buffer, midi);
        std::cout << "bypassTransition: un-bypass silence peak = " << peakOf (buffer)
                  << ", GR=" << proc.getGainReductionDb() << " dB\n";
        CHECK (peakOf (buffer) < 0.1f); // ring-out only, not the 0.5 sine
        CHECK (proc.getGainReductionDb() < 1.0f);
        float peaks[4] = {};
        for (int b = 0; b < 4; ++b)
        {
            juce::AudioBuffer<float> silence (2, 512);
            silence.clear();
            proc.processBlock (silence, midi);
            peaks[b] = peakOf (silence);
            std::cout << "bypassTransition: silence block " << b << " peak = "
                      << peaks[b] << "\n";
        }
        // The ring-out is real filter state carried across the
        // bypass (review 3.3-(b): no reset at bypass start), so
        // the first silence block is non-zero; it decays below
        // 1e-9 within a few blocks. The exact block where GR
        // reaches exactly 0 depends on floating-point rounding,
        // so the last two blocks use a < 1e-9 threshold instead
        // of exact 0 (check A-1). Measured (48 kHz, 512):
        // 3.4e-08, 2.0e-14, 0, 0.
        CHECK (peaks[0] > 1e-9f);   // state persisted across bypass
        CHECK (peaks[1] < peaks[0]); // decaying
        CHECK (peaks[2] < 1e-9f);    // silence reached
        CHECK (peaks[3] < 1e-9f);
    }

    // Stale GR: engage the de-esser, bypass with silence, and
    // confirm the GR meter is reset and stays 0 after un-bypass.
    {
        juce::AudioBuffer<float> buffer (2, 512);
        for (int b = 0; b < 86; ++b) // ~1 s of 6.5 kHz sine
        {
            fillSineCont (buffer, 0.25f, 6500.0, pos);
            proc.processBlock (buffer, midi);
            pos += 512;
        }
        CHECK (proc.getGainReductionDb() > 3.0f);
        juce::AudioBuffer<float> silence (2, 512);
        silence.clear();
        proc.processBlockBypassed (silence, midi);
        CHECK (proc.getGainReductionDb() == 0.0f);
        // Un-bypass: the first silence block carries filter
        // ring-out (review 3.3-(b): no reset at bypass start);
        // it must decay below 1e-9 within a few blocks.
        juce::AudioBuffer<float> silence2 (2, 512);
        silence2.clear();
        proc.processBlock (silence2, midi);
        std::cout << "bypassTransition: stale-GR un-bypass peak = " << peakOf (silence2)
                  << ", GR=" << proc.getGainReductionDb() << " dB\n";
        CHECK (peakOf (silence2) < 0.1f);
        // The stale-GR ring-out decays like the first part, but
        // is far smaller: the de-esser was engaged, so the
        // filters were already attenuating. Symmetric with the
        // first part: the persistence threshold is scaled to the
        // measured magnitude (1e-13 vs 3.7e-12, ~37x margin, cf.
        // part 1's 1e-9 vs 3.4e-08). Measured (48 kHz, 512):
        // 3.7e-12, 2.2e-17, 0, 0.
        float stalePeaks[4] = {};
        for (int b = 0; b < 4; ++b)
        {
            juce::AudioBuffer<float> s (2, 512);
            s.clear();
            proc.processBlock (s, midi);
            stalePeaks[b] = peakOf (s);
            std::cout << "bypassTransition: stale-GR silence block " << b << " peak = "
                      << stalePeaks[b] << ", GR=" << proc.getGainReductionDb() << " dB\n";
        }
        CHECK (stalePeaks[0] > 1e-13f); // ring-out persisted
        CHECK (stalePeaks[1] < stalePeaks[0]); // decaying
        CHECK (stalePeaks[2] < 1e-9f); // silence reached
        CHECK (stalePeaks[3] < 1e-9f);
        // The GR decays naturally once the detector's RMS windows
        // fall below the -60 dBFS gate (~50 ms) and the 80 ms
        // release runs out; with no reset at bypass start
        // (review 3.3-(b)) it is not instantly 0. One second of
        // silence settles it exactly.
        for (int b = 0; b < 86; ++b)
        {
            juce::AudioBuffer<float> s (2, 512);
            s.clear();
            proc.processBlock (s, midi);
        }
        CHECK (proc.getGainReductionDb() == 0.0f);
        CHECK (proc.getPlosiveGrDb() == 0.0f);
        CHECK (proc.getBreathGrDb() == 0.0f);
        std::cout << "  [OK] bypass entry seamless, un-bypass clean, GR reset\n";
    }
}

void testTransientWiring()
{
    // Stage 2b processor wiring: Mono Low, plosive and breath
    // parameters reach the signal and their GR atomics are fed.

    // Mono Low: 60 Hz pure Side (L = -R) is removed when on,
    // and passes when off.
    {
        SDVoiceAudioProcessor proc;
        proc.prepareToPlay (kSampleRate, 512);
        setParam (proc, "deesser", 0.0f);
        setParam (proc, "resonance", 0.0f);
        setParam (proc, "presence", 0.0f);
        setParam (proc, "plosive", 0.0f);
        setParam (proc, "breath", 0.0f);
        setParam (proc, "leveler", 0.0f);
        setParam (proc, "mono_low", 1.0f);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buffer (2, 512);
        long long pos = 0;
        double sumSq = 0.0;
        long long count = 0;
        auto fillSide60 = [&] {
            for (int n = 0; n < 512; ++n)
            {
                const double t = static_cast<double> (pos + n) / kSampleRate;
                buffer.getWritePointer (0)[n] = 0.3f * static_cast<float> (
                    std::sin (2.0 * kPi * 60.0 * t));
                buffer.getWritePointer (1)[n] = -buffer.getWritePointer (0)[n];
            }
        };
        for (int b = 0; b < 86; ++b)
        {
            fillSide60();
            proc.processBlock (buffer, midi);
            for (int n = 0; n < 512; ++n)
            {
                const double v = buffer.getReadPointer (0)[n];
                sumSq += v * v;
            }
            count += 512;
            pos += 512;
        }
        // RMS over the whole run: a single 512-sample block of a
        // 60 Hz sine covers only 0.7 periods, so its RMS varies
        // with phase by up to ~1 dB and cannot be compared with
        // the long-term RMS 0.3/sqrt(2).
        const double outRms = std::sqrt (sumSq / static_cast<double> (count));
        const double gainDb = 20.0 * std::log10 (outRms / 0.21213);
        std::cout << "transientWiring: mono 60Hz Side gain=" << gainDb
                  << " dB (expected < -20)\n";
        CHECK (gainDb < -20.0);

        setParam (proc, "mono_low", 0.0f);
        sumSq = 0.0;
        count = 0;
        for (int b = 0; b < 20; ++b)
        {
            fillSide60();
            proc.processBlock (buffer, midi);
            for (int n = 0; n < 512; ++n)
            {
                const double v = buffer.getReadPointer (0)[n];
                sumSq += v * v;
            }
            count += 512;
            pos += 512;
        }
        const double offRms = std::sqrt (sumSq / static_cast<double> (count));
        const double offDb = 20.0 * std::log10 (offRms / 0.21213);
        std::cout << "transientWiring: mono off gain=" << offDb << " dB (expected ~0)\n";
        CHECK (std::abs (offDb) < 0.5);
    }

    // Plosive: a 55 Hz decaying burst train engages the plosive
    // GR atomic; a steady 100 Hz vowel does not.
    {
        SDVoiceAudioProcessor proc;
        proc.prepareToPlay (kSampleRate, 512);
        setParam (proc, "deesser", 0.0f);
        setParam (proc, "resonance", 0.0f);
        setParam (proc, "presence", 0.0f);
        setParam (proc, "leveler", 0.0f);
        setParam (proc, "plosive_amount", 100.0f);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buffer (2, 512);
        long long pos = 0;
        float maxGr = 0.0f;
        for (int b = 0; b < 86; ++b)
        {
            for (int n = 0; n < 512; ++n)
            {
                const double t = static_cast<double> (pos + n) / kSampleRate;
                const double tb = std::fmod (t - 0.2, 0.4);
                const float v = (t < 0.2) ? 0.0f : 0.9f * static_cast<float> (
                    std::sin (2.0 * kPi * 55.0 * tb) * std::exp (-tb / 0.025));
                buffer.getWritePointer (0)[n] = v;
                buffer.getWritePointer (1)[n] = v;
            }
            proc.processBlock (buffer, midi);
            maxGr = std::max (maxGr, proc.getPlosiveGrDb());
            pos += 512;
        }
        std::cout << "transientWiring: plosive max GR=" << maxGr << " dB\n";
        CHECK (maxGr > 6.0f);

        // Steady 100 Hz vowel: no plosive or breath GR.
        juce::AudioBuffer<float> vowel (2, 512);
        for (int b = 0; b < 86; ++b)
        {
            fillSineCont (vowel, 0.2f, 100.0, pos);
            proc.processBlock (vowel, midi);
            pos += 512;
        }
        std::cout << "transientWiring: vowel plosive GR="
                  << proc.getPlosiveGrDb() << " dB, breath GR="
                  << proc.getBreathGrDb() << " dB\n";
        CHECK (proc.getPlosiveGrDb() < 0.1f);
        CHECK (proc.getBreathGrDb() < 0.1f);
    }

    // Breath: HF noise with a gentle envelope (0.2-0.5 s)
    // engages the breath GR atomic at Amount 100%.
    {
        SDVoiceAudioProcessor proc;
        proc.prepareToPlay (kSampleRate, 512);
        setParam (proc, "deesser", 0.0f);
        setParam (proc, "resonance", 0.0f);
        setParam (proc, "presence", 0.0f);
        setParam (proc, "leveler", 0.0f);
        setParam (proc, "breath_amount", 100.0f);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buffer (2, 512);
        long long pos = 0;
        uint32_t state = 0x12345678u;
        float prev = 0.0f;
        float maxGr = 0.0f;
        for (int b = 0; b < 86; ++b)
        {
            for (int n = 0; n < 512; ++n)
            {
                const double t = static_cast<double> (pos + n) / kSampleRate;
                state = state * 1664525u + 1013904223u;
                const float w = static_cast<float> ((state >> 9) & 0x7FFFFFu) / 4194304.0f - 1.0f;
                const float v = w - prev;
                prev = w;
                double env = 0.0;
                if (t >= 0.2 && t < 0.5)
                    env = 1.0 - std::exp (-(t - 0.2) / 0.040);
                else if (t >= 0.5)
                    env = std::exp (-(t - 0.5) / 0.030);
                const float x = static_cast<float> (v * 0.0122 * env);
                buffer.getWritePointer (0)[n] = x;
                buffer.getWritePointer (1)[n] = x;
            }
            proc.processBlock (buffer, midi);
            maxGr = std::max (maxGr, proc.getBreathGrDb());
            pos += 512;
        }
        std::cout << "transientWiring: breath max GR=" << maxGr << " dB\n";
        CHECK (maxGr > 6.0f);
        std::cout << "  [OK] transient wiring (mono low / plosive / breath)\n";
    }
}

void testResonancePresenceWiring()
{
    // Presence: +4 dB at 3.5 kHz raises a 3.5 kHz sine by about
    // +4 dB; Presence Off returns it to unity.
    {
        SDVoiceAudioProcessor proc;
        proc.prepareToPlay (kSampleRate, 512);
        setParam (proc, "deesser", 0.0f);
        setParam (proc, "resonance", 0.0f);
        setParam (proc, "leveler", 0.0f);
        setParam (proc, "presence_gain", 4.0f);
        setParam (proc, "presence_freq", 3500.0f);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buffer (2, 512);
        long long pos = 0;
        double inRms = 0.0, outRms = 0.0;
        for (int b = 0; b < 86; ++b)
        {
            fillSineCont (buffer, 0.25f, 3500.0, pos);
            inRms = blockRms (buffer);
            proc.processBlock (buffer, midi);
            outRms = blockRms (buffer);
            pos += 512;
        }
        const double gainDb = 20.0 * std::log10 (outRms / inRms);
        std::cout << "presenceWiring: 3.5kHz gain=" << gainDb << " dB (expected ~+4)\n";
        CHECK (gainDb > 3.5 && gainDb < 4.5);

        setParam (proc, "presence", 0.0f);
        for (int b = 0; b < 20; ++b)
        {
            fillSineCont (buffer, 0.25f, 3500.0, pos);
            inRms = blockRms (buffer);
            proc.processBlock (buffer, midi);
            outRms = blockRms (buffer);
            pos += 512;
        }
        const double offDb = 20.0 * std::log10 (outRms / inRms);
        std::cout << "presenceWiring: off gain=" << offDb << " dB (expected ~0)\n";
        CHECK (std::abs (offDb) < 0.1);
    }

    // Resonance: mid Amount 100% on a 1.8 kHz sine drives the
    // mid GR atomic and attenuates the output by about the GR.
    {
        SDVoiceAudioProcessor proc;
        proc.prepareToPlay (kSampleRate, 512);
        setParam (proc, "deesser", 0.0f);
        setParam (proc, "presence", 0.0f);
        setParam (proc, "leveler", 0.0f);
        setParam (proc, "resonance_low_amount", 0.0f);
        setParam (proc, "resonance_mid_amount", 100.0f);
        setParam (proc, "resonance_high_amount", 0.0f);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buffer (2, 512);
        long long pos = 0;
        double inRms = 0.0, outRms = 0.0;
        for (int b = 0; b < 86; ++b)
        {
            fillSineCont (buffer, 0.25f, 1800.0, pos);
            inRms = blockRms (buffer);
            proc.processBlock (buffer, midi);
            outRms = blockRms (buffer);
            pos += 512;
        }
        const float gr = proc.getResonanceBandGrDb (2);
        const double gainDb = 20.0 * std::log10 (outRms / inRms);
        std::cout << "resonanceWiring: GRmid=" << gr << " dB, output gain="
                  << gainDb << " dB\n";
        CHECK (gr > 6.0f);
        CHECK (std::abs (gainDb + gr) < 1.0);
    }

    // Preset values reach the signal: Shout (resonance amounts
    // 50%, threshold -14 dB, max reduction 10 dB) engages the
    // mid band on a 1.8 kHz sine.
    {
        SDVoiceAudioProcessor proc;
        proc.prepareToPlay (kSampleRate, 512);
        proc.applyPresetByIndex (4); // Shout
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buffer (2, 512);
        long long pos = 0;
        for (int b = 0; b < 86; ++b)
        {
            fillSineCont (buffer, 0.25f, 1800.0, pos);
            proc.processBlock (buffer, midi);
            pos += 512;
        }
        std::cout << "resonanceWiring: Shout GRmid=" << proc.getResonanceBandGrDb (2) << " dB\n";
        CHECK (proc.getResonanceBandGrDb (2) > 2.0f);
        std::cout << "  [OK] resonance / presence wiring + preset reaches signal\n";
    }
}

void testNonFiniteInputGuard()
{
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    buffer.clear();
    buffer.getWritePointer (0)[10] = std::numeric_limits<float>::quiet_NaN();
    buffer.getWritePointer (1)[20] = std::numeric_limits<float>::infinity();
    proc.processBlock (buffer, midi);
    for (int ch = 0; ch < 2; ++ch)
        for (int n = 0; n < 512; ++n)
            CHECK (std::isfinite (buffer.getReadPointer (ch)[n]));
    std::cout << "  [OK] non-finite input guard\n";
}

void testEditor()
{
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    auto editor = std::unique_ptr<juce::AudioProcessorEditor> (proc.createEditor());
    CHECK (editor != nullptr);
    CHECK (editor->getWidth() == 800);
    CHECK (editor->getHeight() == 520);
    std::cout << "  [OK] editor created (800x520)\n";

    // Every knob has double-click return enabled, set to its
    // parameter's default value (spec 6). Knobs carry their
    // parameter ID as component ID.
    std::vector<juce::Slider*> sliders;
    std::function<void (juce::Component*)> walk = [&] (juce::Component* c) {
        for (int i = 0; i < c->getNumChildComponents(); ++i)
        {
            auto* child = c->getChildComponent (i);
            if (auto* s = dynamic_cast<juce::Slider*> (child))
                sliders.push_back (s);
            walk (child);
        }
    };
    walk (editor.get());
    std::cout << "editor: " << sliders.size() << " knobs found\n";
    // 22 main knobs + 10 Resonance Advanced panel sliders
    // (review 2.7-(a); the panel is a child component even while
    // hidden, so its sliders are counted here).
    CHECK (sliders.size() == 32);
    for (auto* s : sliders)
    {
        CHECK (s->isDoubleClickReturnEnabled());
        auto* p = proc.getAPVTS().getParameter (s->getComponentID());
        CHECK (p != nullptr);
        checkNear (static_cast<float> (s->getDoubleClickReturnValue()),
                   p->convertFrom0to1 (p->getDefaultValue()), 1e-4f,
                   "double-click return value = parameter default");
    }
    std::cout << "  [OK] all knobs double-click to parameter defaults\n";
}

// ---------------------------------------------------------------------------
// Stage 2c: leveler wiring, all-parameter wiring, A/B, state v2
// ---------------------------------------------------------------------------

struct MeterSnapshot
{
    float gr = 0.0f, plosive = 0.0f, breath = 0.0f;
    float res[3] = { 0.0f, 0.0f, 0.0f };
    float resBand[5] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    float lev = 0.0f;
    int latency = 0;
};

MeterSnapshot metersOf (SDVoiceAudioProcessor& proc)
{
    MeterSnapshot m;
    m.gr = proc.getGainReductionDb();
    m.plosive = proc.getPlosiveGrDb();
    m.breath = proc.getBreathGrDb();
    for (int b = 0; b < 5; ++b)
        m.resBand[b] = proc.getResonanceBandGrDb (b);
    // 3-group GR from the 5-band API (review 3.8-(6)): Low =
    // max(bands 0, 1), Mid = band 2, High = max(bands 3, 4).
    m.res[0] = std::max (m.resBand[0], m.resBand[1]);
    m.res[1] = m.resBand[2];
    m.res[2] = std::max (m.resBand[3], m.resBand[4]);
    m.lev = proc.getLevelerGainDb();
    m.latency = proc.getLatencySamples();
    return m;
}

enum class Sig
{
    Sine1k, Sine65k, Sine18k, Sine350, Sine11k, Sine35k, Sine4k,
    Side60, Side100, Burst, BreathNoise, Gated65k, Gated18k,
    LevelSteps, QuietSteps, VowelSib, Mix300_18k
};

float rmsDbAmp (float rmsDb)
{
    return std::pow (10.0f, rmsDb / 20.0f) * std::sqrt (2.0f);
}

void fillSignalBlock (Sig sig, juce::AudioBuffer<float>& buffer, long long pos,
                      uint32_t& noiseState, float& noisePrev)
{
    const int n = buffer.getNumSamples();
    auto sine = [&] (double freq, float amp) {
        for (int i = 0; i < n; ++i)
        {
            const float v = amp * static_cast<float> (
                std::sin (2.0 * kPi * freq * static_cast<double> (pos + i) / kSampleRate));
            buffer.getWritePointer (0)[i] = v;
            buffer.getWritePointer (1)[i] = v;
        }
    };
    switch (sig)
    {
        case Sig::Sine1k: sine (1000.0, 0.25f); break;
        case Sig::Sine65k: sine (6500.0, 0.25f); break;
        case Sig::Sine18k: sine (1800.0, 0.25f); break;
        case Sig::Sine350: sine (350.0, 0.25f); break;
        case Sig::Sine11k: sine (11000.0, 0.25f); break;
        case Sig::Sine35k: sine (3500.0, 0.25f); break;
        case Sig::Sine4k: sine (4000.0, 0.25f); break;
        case Sig::Side60:
        case Sig::Side100:
        {
            const double f = (sig == Sig::Side60) ? 60.0 : 100.0;
            for (int i = 0; i < n; ++i)
            {
                const float v = 0.3f * static_cast<float> (
                    std::sin (2.0 * kPi * f * static_cast<double> (pos + i) / kSampleRate));
                buffer.getWritePointer (0)[i] = v;
                buffer.getWritePointer (1)[i] = -v;
            }
            break;
        }
        case Sig::Burst:
            for (int i = 0; i < n; ++i)
            {
                const double t = static_cast<double> (pos + i) / kSampleRate;
                const double tb = std::fmod (t - 0.2, 0.4);
                const float v = (t < 0.2) ? 0.0f : 0.9f * static_cast<float> (
                    std::sin (2.0 * kPi * 55.0 * tb) * std::exp (-tb / 0.025));
                buffer.getWritePointer (0)[i] = v;
                buffer.getWritePointer (1)[i] = v;
            }
            break;
        case Sig::BreathNoise:
            for (int i = 0; i < n; ++i)
            {
                const double t = static_cast<double> (pos + i) / kSampleRate;
                noiseState = noiseState * 1664525u + 1013904223u;
                const float w = static_cast<float> ((noiseState >> 9) & 0x7FFFFFu) / 4194304.0f - 1.0f;
                const float v = w - noisePrev;
                noisePrev = w;
                double env = 0.0;
                if (t >= 0.2 && t < 0.5)
                    env = 1.0 - std::exp (-(t - 0.2) / 0.040);
                else if (t >= 0.5)
                    env = std::exp (-(t - 0.5) / 0.030);
                const float x = static_cast<float> (v * 0.0122 * env);
                buffer.getWritePointer (0)[i] = x;
                buffer.getWritePointer (1)[i] = x;
            }
            break;
        case Sig::Gated65k:
        case Sig::Gated18k:
        {
            const double f = (sig == Sig::Gated65k) ? 6500.0 : 1800.0;
            for (int i = 0; i < n; ++i)
            {
                const double t = static_cast<double> (pos + i) / kSampleRate;
                const float gate = (std::fmod (t, 0.5) < 0.25) ? 1.0f : 0.0f;
                const float v = gate * 0.25f * static_cast<float> (
                    std::sin (2.0 * kPi * f * static_cast<double> (pos + i) / kSampleRate));
                buffer.getWritePointer (0)[i] = v;
                buffer.getWritePointer (1)[i] = v;
            }
            break;
        }
        case Sig::LevelSteps:
        case Sig::QuietSteps:
        {
            const float db1 = (sig == Sig::LevelSteps) ? -15.0f : -30.0f;
            const float db2 = (sig == Sig::LevelSteps) ? -9.0f : -24.0f;
            for (int i = 0; i < n; ++i)
            {
                const double t = static_cast<double> (pos + i) / kSampleRate;
                const float amp = rmsDbAmp (t < 1.0 ? db1 : db2);
                const float v = amp * static_cast<float> (
                    std::sin (2.0 * kPi * 1000.0 * static_cast<double> (pos + i) / kSampleRate));
                buffer.getWritePointer (0)[i] = v;
                buffer.getWritePointer (1)[i] = v;
            }
            break;
        }
        case Sig::VowelSib:
            for (int i = 0; i < n; ++i)
            {
                const double t = static_cast<double> (pos + i) / kSampleRate;
                double v = 0.0;
                for (int k = 1; k <= 8; ++k)
                    v += (1.0 / k) * std::sin (2.0 * kPi * 220.0 * k * t);
                v /= std::sqrt (1.5274);
                const float x = static_cast<float> (
                    v * 0.1 + std::sin (2.0 * kPi * 6500.0 * t) * (0.1 / std::sqrt (3.0)));
                buffer.getWritePointer (0)[i] = x;
                buffer.getWritePointer (1)[i] = x;
            }
            break;
        case Sig::Mix300_18k:
            for (int i = 0; i < n; ++i)
            {
                const double t = static_cast<double> (pos + i) / kSampleRate;
                const float v = static_cast<float> (
                    0.4 * std::sin (2.0 * kPi * 300.0 * t)
                    + 0.15 * std::sin (2.0 * kPi * 1800.0 * t));
                buffer.getWritePointer (0)[i] = v;
                buffer.getWritePointer (1)[i] = v;
            }
            break;
    }
}

// Runs 2 s of a signal through a fresh processor; returns all
// output samples (L then R interleaved per block) and the final
// meter snapshot.
std::pair<std::vector<float>, MeterSnapshot> runWiringCase (
    Sig sig, const std::function<void (SDVoiceAudioProcessor&)>& setup,
    const std::function<void (SDVoiceAudioProcessor&)>& alt)
{
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    if (setup) setup (proc);
    if (alt) alt (proc);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    std::vector<float> out;
    out.reserve (172 * 512 * 2);
    uint32_t noiseState = 0x12345678u;
    float noisePrev = 0.0f;
    long long pos = 0;
    for (int b = 0; b < 172; ++b)
    {
        fillSignalBlock (sig, buffer, pos, noiseState, noisePrev);
        proc.processBlock (buffer, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                out.push_back (buffer.getReadPointer (ch)[i]);
        pos += 512;
    }
    return { out, metersOf (proc) };
}

void testAllParamsWiring()
{
    // Plan 3.3 test 7: every one of the 45 parameters changes
    // the output or a meter value when moved from its default.
    struct Case
    {
        const char* id;
        float alt;
        bool isChoice;
        Sig sig;
        std::function<void (SDVoiceAudioProcessor&)> setup;
    };
    auto setP = [] (const char* id, float v) {
        return [id, v] (SDVoiceAudioProcessor& p) { setParam (p, id, v); };
    };
    auto both = [] (std::function<void (SDVoiceAudioProcessor&)> a,
                    std::function<void (SDVoiceAudioProcessor&)> b) {
        return [a, b] (SDVoiceAudioProcessor& p) { a (p); b (p); };
    };
    auto all3 = [] (std::function<void (SDVoiceAudioProcessor&)> a,
                    std::function<void (SDVoiceAudioProcessor&)> b,
                    std::function<void (SDVoiceAudioProcessor&)> c) {
        return [a, b, c] (SDVoiceAudioProcessor& p) { a (p); b (p); c (p); };
    };
    const std::vector<Case> cases = {
        { "input_gain", 6.0f, false, Sig::Sine1k, nullptr },
        { "mono_low", 1.0f, false, Sig::Side60, nullptr },
        { "mono_low_freq", 40.0f, false, Sig::Side100, setP ("mono_low", 1.0f) },
        { "plosive", 0.0f, false, Sig::Burst, setP ("plosive_amount", 100.0f) },
        { "plosive_amount", 100.0f, false, Sig::Burst, nullptr },
        { "breath", 0.0f, false, Sig::BreathNoise, setP ("breath_amount", 100.0f) },
        { "breath_amount", 100.0f, false, Sig::BreathNoise, nullptr },
        { "deesser", 0.0f, false, Sig::Sine65k, nullptr },
        { "deesser_freq", 3000.0f, false, Sig::Sine4k, nullptr },
        { "deesser_sensitivity", 100.0f, false, Sig::VowelSib, nullptr },
        { "deesser_max_reduction", 12.0f, false, Sig::Sine65k, nullptr },
        { "deesser_release", 200.0f, false, Sig::Gated65k, nullptr },
        { "deesser_lookahead", 2.0f, true, Sig::Sine1k, nullptr },
        { "deesser_mode", 1.0f, true, Sig::Sine11k, nullptr },
        { "deesser_delta", 1.0f, false, Sig::Sine65k, nullptr },
        { "deesser_listen", 1.0f, false, Sig::Sine1k, nullptr },
        { "resonance", 0.0f, false, Sig::Sine18k,
          both (setP ("resonance_mid_amount", 100.0f), setP ("deesser", 0.0f)) },
        { "resonance_low_amount", 100.0f, false, Sig::Sine350, setP ("deesser", 0.0f) },
        { "resonance_mid_amount", 100.0f, false, Sig::Sine18k, setP ("deesser", 0.0f) },
        { "resonance_high_amount", 100.0f, false, Sig::Sine11k, setP ("deesser", 0.0f) },
        { "resonance_sharpness", 4.0f, false, Sig::Mix300_18k,
          both (setP ("resonance_mid_amount", 100.0f), setP ("deesser", 0.0f)) },
        { "resonance_threshold", 0.0f, false, Sig::Mix300_18k,
          both (setP ("resonance_mid_amount", 100.0f), setP ("deesser", 0.0f)) },
        { "resonance_max_reduction", 12.0f, false, Sig::Sine18k,
          both (setP ("resonance_mid_amount", 100.0f), setP ("deesser", 0.0f)) },
        { "resonance_release", 400.0f, false, Sig::Gated18k,
          both (setP ("resonance_mid_amount", 100.0f), setP ("deesser", 0.0f)) },
        { "resonance_delta", 1.0f, false, Sig::Sine18k,
          both (setP ("resonance_mid_amount", 100.0f), setP ("deesser", 0.0f)) },
        // Resonance Advanced (audit fix 2026-12-22). Frequency
        // shifts move the band off (or onto) its centre sine, so
        // the GR changes; the amounts are at 100% so the 8 dB cap
        // does not mask the shift. Threshold trims are tested with
        // the shared threshold at 0 dB: a pure sine sits at ~0 dB
        // ratio, so the default trim gives ~0 GR and a -12 dB trim
        // gives the cap-limited GR.
        { "resonance_band1_freq_semitones", -12.0f, false, Sig::Sine350,
          both (setP ("resonance_low_amount", 100.0f), setP ("deesser", 0.0f)) },
        { "resonance_band2_freq_semitones", -12.0f, false, Sig::Sine1k,
          all3 (setP ("resonance_low_amount", 100.0f), setP ("resonance_mid_amount", 100.0f), setP ("deesser", 0.0f)) },
        { "resonance_band3_freq_semitones", 12.0f, false, Sig::Sine35k,
          both (setP ("resonance_mid_amount", 100.0f), setP ("deesser", 0.0f)) },
        { "resonance_band4_freq_semitones", -12.0f, false, Sig::Sine4k,
          all3 (setP ("resonance_mid_amount", 100.0f), setP ("resonance_high_amount", 100.0f), setP ("deesser", 0.0f)) },
        { "resonance_band5_freq_semitones", -12.0f, false, Sig::Sine11k,
          both (setP ("resonance_high_amount", 100.0f), setP ("deesser", 0.0f)) },
        { "resonance_band1_threshold_trim", -12.0f, false, Sig::Sine350,
          both (setP ("resonance_threshold", 0.0f), setP ("deesser", 0.0f)) },
        { "resonance_band2_threshold_trim", -12.0f, false, Sig::Sine1k,
          both (setP ("resonance_threshold", 0.0f), setP ("deesser", 0.0f)) },
        { "resonance_band3_threshold_trim", -12.0f, false, Sig::Sine18k,
          both (setP ("resonance_threshold", 0.0f), setP ("deesser", 0.0f)) },
        { "resonance_band4_threshold_trim", -12.0f, false, Sig::Sine4k,
          both (setP ("resonance_threshold", 0.0f), setP ("deesser", 0.0f)) },
        { "resonance_band5_threshold_trim", -12.0f, false, Sig::Sine11k,
          both (setP ("resonance_threshold", 0.0f), setP ("deesser", 0.0f)) },
        { "presence", 0.0f, false, Sig::Sine35k, nullptr },
        { "presence_freq", 2000.0f, false, Sig::Sine35k, nullptr },
        { "presence_gain", -6.0f, false, Sig::Sine35k, nullptr },
        { "leveler", 0.0f, false, Sig::LevelSteps,
          both (setP ("leveler_strength", 100.0f), setP ("leveler_max_correction", 6.0f)) },
        { "leveler_mode", 1.0f, true, Sig::LevelSteps,
          both (setP ("leveler_strength", 100.0f), setP ("leveler_max_correction", 6.0f)) },
        { "leveler_strength", 100.0f, false, Sig::LevelSteps,
          setP ("leveler_max_correction", 6.0f) },
        { "leveler_max_correction", 0.0f, false, Sig::LevelSteps,
          setP ("leveler_strength", 100.0f) }, // 0 dB caps all correction,
          // so the output must differ from the 4 dB default cap
        { "leveler_spill", -18.0f, false, Sig::QuietSteps,
          both (setP ("leveler_strength", 100.0f), setP ("leveler_max_correction", 6.0f)) },
        { "mix", 50.0f, false, Sig::Sine65k, nullptr },
        { "output_gain", 6.0f, false, Sig::Sine1k, nullptr },
    };
    CHECK (cases.size() == 45);
    for (const auto& c : cases)
    {
        auto applyAlt = [&c] (SDVoiceAudioProcessor& p) {
            if (c.isChoice)
                setChoice (p, c.id, static_cast<int> (c.alt));
            else
                setParam (p, c.id, c.alt);
        };
        const auto base = runWiringCase (c.sig, c.setup, nullptr);
        const auto alt = runWiringCase (c.sig, c.setup, applyAlt);
        float maxDiff = 0.0f;
        for (size_t i = 0; i < base.first.size(); ++i)
            maxDiff = std::max (maxDiff, std::abs (base.first[i] - alt.first[i]));
        const auto& mb = base.second;
        const auto& ma = alt.second;
        float meterDiff = std::abs (mb.gr - ma.gr);
        meterDiff = std::max (meterDiff, std::abs (mb.plosive - ma.plosive));
        meterDiff = std::max (meterDiff, std::abs (mb.breath - ma.breath));
        meterDiff = std::max (meterDiff, std::abs (mb.lev - ma.lev));
        for (int b = 0; b < 3; ++b)
            meterDiff = std::max (meterDiff, std::abs (mb.res[b] - ma.res[b]));
        for (int b = 0; b < 5; ++b)
            meterDiff = std::max (meterDiff, std::abs (mb.resBand[b] - ma.resBand[b]));
        const bool changed = maxDiff > 1e-3f || meterDiff > 0.05f
            || mb.latency != ma.latency;
        std::cout << "wiring " << c.id << ": maxDiff=" << maxDiff
                  << ", meterDiff=" << meterDiff
                  << ", latency " << mb.latency << "->" << ma.latency << "\n";
        if (! changed)
        {
            std::cerr << "FAILED: parameter " << c.id << " appears unwired\n";
            std::exit (1);
        }
    }
    std::cout << "  [OK] all 45 parameters wired\n";
}

void testLevelerWiring()
{
    // Leveler-only processor path: correction engages on a
    // level step, is bounded by Max Correction, and Leveler
    // Off / Strength 0% null exactly.
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    setParam (proc, "deesser", 0.0f);
    setParam (proc, "resonance", 0.0f);
    setParam (proc, "presence", 0.0f);
    setParam (proc, "plosive", 0.0f);
    setParam (proc, "breath", 0.0f);
    setParam (proc, "leveler_strength", 100.0f);
    setParam (proc, "leveler_max_correction", 4.0f);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer (2, 512);
    uint32_t noiseState = 0x12345678u;
    float noisePrev = 0.0f;
    long long pos = 0;
    float maxAbsGain = 0.0f;
    for (int b = 0; b < 172; ++b)
    {
        fillSignalBlock (Sig::LevelSteps, buffer, pos, noiseState, noisePrev);
        proc.processBlock (buffer, midi);
        maxAbsGain = std::max (maxAbsGain, std::abs (proc.getLevelerGainDb()));
        pos += 512;
    }
    std::cout << "levelerWiring: final gain=" << proc.getLevelerGainDb()
              << " dB, max|gain|=" << maxAbsGain << " dB\n";
    CHECK (proc.getLevelerGainDb() < -1.0f); // -15 -> -9 step corrected down
    CHECK (maxAbsGain <= 4.0f + 1e-4f);

    // Strength 0%: exact null on the same material.
    SDVoiceAudioProcessor proc2;
    proc2.prepareToPlay (kSampleRate, 512);
    setParam (proc2, "deesser", 0.0f);
    setParam (proc2, "resonance", 0.0f);
    setParam (proc2, "presence", 0.0f);
    setParam (proc2, "plosive", 0.0f);
    setParam (proc2, "breath", 0.0f);
    setParam (proc2, "leveler_strength", 0.0f);
    float maxDiff = 0.0f;
    pos = 0;
    for (int b = 0; b < 172; ++b)
    {
        fillSignalBlock (Sig::LevelSteps, buffer, pos, noiseState, noisePrev);
        juce::AudioBuffer<float> input (2, 512);
        input.makeCopyOf (buffer);
        proc2.processBlock (buffer, midi);
        maxDiff = std::max (maxDiff, maxAbsDiff (buffer, input));
        pos += 512;
    }
    std::cout << "levelerWiring: strength 0 null max|out-in| = " << maxDiff << "\n";
    CHECK (maxDiff == 0.0f);
    CHECK (proc2.getLevelerGainDb() == 0.0f);
    std::cout << "  [OK] leveler wiring + strength-0 null\n";
}

void testABSlots()
{
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    CHECK (proc.getAbActiveSlot() == 0);
    CHECK (! proc.hasAbSlot (0));
    CHECK (! proc.hasAbSlot (1));

    // Slot A state, with lookahead/delta set.
    setParam (proc, "deesser_sensitivity", 33.0f);
    setChoice (proc, "deesser_lookahead", 2);
    setParam (proc, "deesser_delta", 1.0f);

    // First switch to B seeds B with the Default preset
    // (review 3.8-(3)), not with the current state.
    proc.selectABSlot (1);
    CHECK (proc.getAbActiveSlot() == 1);
    CHECK (proc.hasAbSlot (0));
    CHECK (proc.hasAbSlot (1));
    checkNear (getPlain (proc, "deesser_sensitivity"), 40.0f, 1e-3f, "B seeded with Default");

    // Edit B; lookahead/delta edits are outside the A/B target
    // set and must survive switches as current values.
    setParam (proc, "deesser_sensitivity", 77.0f);
    setChoice (proc, "deesser_lookahead", 0);
    setParam (proc, "deesser_delta", 0.0f);

    proc.selectABSlot (0);
    checkNear (getPlain (proc, "deesser_sensitivity"), 33.0f, 1e-3f, "back to A value");
    CHECK (getChoice (proc, "deesser_lookahead") == 0); // current kept, not A's stored 2
    CHECK (getPlain (proc, "deesser_delta") < 0.5f);    // current kept, not A's stored 1

    proc.toggleAB();
    CHECK (proc.getAbActiveSlot() == 1);
    checkNear (getPlain (proc, "deesser_sensitivity"), 77.0f, 1e-3f, "toggle to B value");

    // Copy: current (B, 77) into A, then A recalls 77.
    proc.copyCurrentToOtherAB();
    proc.selectABSlot (0);
    checkNear (getPlain (proc, "deesser_sensitivity"), 77.0f, 1e-3f, "copy B->A");
    std::cout << "  [OK] A/B round-trip, lookahead/delta exclusion, copy\n";
}

void testAuditionExclusivity()
{
    // Review 3.1: audition-mode exclusivity is enforced by the
    // processor, not only by the editor. Priority is Listen >
    // D-Delta > R-Delta. Turning one on turns the others off.
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);

    setParam (proc, "deesser_delta", 1.0f);
    CHECK (getPlain (proc, "deesser_delta") > 0.5f);
    setParam (proc, "resonance_delta", 1.0f);
    CHECK (getPlain (proc, "resonance_delta") > 0.5f);
    CHECK (getPlain (proc, "deesser_delta") < 0.5f);

    setParam (proc, "deesser_listen", 1.0f);
    CHECK (getPlain (proc, "deesser_listen") > 0.5f);
    CHECK (getPlain (proc, "resonance_delta") < 0.5f);

    setParam (proc, "deesser_delta", 1.0f);
    CHECK (getPlain (proc, "deesser_delta") > 0.5f);
    CHECK (getPlain (proc, "deesser_listen") < 0.5f);
    std::cout << "  [OK] audition exclusivity (processor side)\n";
}

void testMonoBus()
{
    // Review 3.4: (mono, mono) buses are supported. With all
    // stages off, mono in/out is bit-identical, including the
    // bypass path.
    SDVoiceAudioProcessor proc;
    juce::AudioProcessor::BusesLayout mono;
    mono.inputBuses.add (juce::AudioChannelSet::mono());
    mono.outputBuses.add (juce::AudioChannelSet::mono());
    CHECK (proc.setBusesLayout (mono));
    proc.prepareToPlay (kSampleRate, 512);
    CHECK (proc.getTotalNumInputChannels() == 1);
    CHECK (proc.getTotalNumOutputChannels() == 1);

    setParam (proc, "deesser", 0.0f);
    setParam (proc, "resonance", 0.0f);
    setParam (proc, "presence", 0.0f);
    setParam (proc, "leveler", 0.0f);
    setParam (proc, "plosive", 0.0f);
    setParam (proc, "breath", 0.0f);
    setParam (proc, "mono_low", 0.0f);

    juce::AudioBuffer<float> buffer (1, 512);
    juce::MidiBuffer midi;
    fillSine (buffer, 0.25f, 1000.0);
    juce::AudioBuffer<float> input (1, 512);
    input.makeCopyOf (buffer);
    proc.processBlock (buffer, midi);
    CHECK (maxAbsDiff (buffer, input) == 0.0f);

    juce::AudioBuffer<float> bypassed (1, 512);
    bypassed.makeCopyOf (input);
    proc.processBlockBypassed (bypassed, midi);
    CHECK (maxAbsDiff (bypassed, input) == 0.0f);
    std::cout << "  [OK] mono bus (process + bypass, bit-identical)\n";
}

void testStateV2AndV1Compat()
{
    // v2 round-trip: slots and active slot survive save/load.
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    setParam (proc, "deesser_sensitivity", 33.0f);
    proc.selectABSlot (1);
    setParam (proc, "deesser_sensitivity", 77.0f);
    setParam (proc, "presence_gain", -3.0f);
    juce::MemoryBlock state;
    proc.getStateInformation (state);
    {
        juce::MemoryInputStream stream (state.getData(),
                                        static_cast<size_t> (state.getSize()), false);
        auto tree = juce::ValueTree::readFromStream (stream);
        CHECK (static_cast<int> (tree.getProperty ("schemaVersion", 0)) == 2);
    }

    SDVoiceAudioProcessor proc2;
    proc2.prepareToPlay (kSampleRate, 512);
    proc2.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (proc2.getAbActiveSlot() == 1);
    CHECK (proc2.hasAbSlot (0));
    CHECK (proc2.hasAbSlot (1));
    checkNear (getPlain (proc2, "deesser_sensitivity"), 77.0f, 1e-3f, "v2 restored B sensitivity");
    checkNear (getPlain (proc2, "presence_gain"), -3.0f, 1e-3f, "v2 restored B presence");
    proc2.selectABSlot (0);
    checkNear (getPlain (proc2, "deesser_sensitivity"), 33.0f, 1e-3f, "v2 restored A sensitivity");
    std::cout << "  [OK] schemaVersion 2 save/restore with A/B\n";

    // v1 compatibility: strip the v2 additions, mark
    // schemaVersion 1. Parameters restore; A/B loads empty
    // (slot A seeded from the restored parameters, slot B
    // never-stored, active slot A).
    {
        juce::MemoryInputStream stream (state.getData(),
                                        static_cast<size_t> (state.getSize()), false);
        auto tree = juce::ValueTree::readFromStream (stream);
        tree.setProperty ("schemaVersion", 1, nullptr);
        tree.removeProperty ("abActiveSlot", nullptr);
        if (auto h = tree.getChildWithName ("ABSlotA"); h.isValid())
            tree.removeChild (h, nullptr);
        if (auto h = tree.getChildWithName ("ABSlotB"); h.isValid())
            tree.removeChild (h, nullptr);
        juce::MemoryBlock v1;
        juce::MemoryOutputStream out (v1, true);
        tree.writeToStream (out);

        SDVoiceAudioProcessor proc3;
        proc3.prepareToPlay (kSampleRate, 512);
        proc3.setStateInformation (v1.getData(), static_cast<int> (v1.getSize()));
        checkNear (getPlain (proc3, "deesser_sensitivity"), 77.0f, 1e-3f, "v1 restored sensitivity");
        checkNear (getPlain (proc3, "presence_gain"), -3.0f, 1e-3f, "v1 restored presence");
        CHECK (proc3.getAbActiveSlot() == 0);
        CHECK (! proc3.hasAbSlot (1));
        proc3.selectABSlot (1);
        setParam (proc3, "deesser_sensitivity", 55.0f);
        proc3.selectABSlot (0);
        checkNear (getPlain (proc3, "deesser_sensitivity"), 77.0f, 1e-3f,
                   "v1: slot A holds restored parameters");
        std::cout << "  [OK] schemaVersion 1 compatibility (empty A/B)\n";
    }

    // Property-less state (no schemaVersion at all) also loads.
    {
        juce::MemoryInputStream stream (state.getData(),
                                        static_cast<size_t> (state.getSize()), false);
        auto tree = juce::ValueTree::readFromStream (stream);
        tree.removeProperty ("schemaVersion", nullptr);
        tree.removeProperty ("abActiveSlot", nullptr);
        if (auto h = tree.getChildWithName ("ABSlotA"); h.isValid())
            tree.removeChild (h, nullptr);
        if (auto h = tree.getChildWithName ("ABSlotB"); h.isValid())
            tree.removeChild (h, nullptr);
        juce::MemoryBlock bare;
        juce::MemoryOutputStream out (bare, true);
        tree.writeToStream (out);
        SDVoiceAudioProcessor proc4;
        proc4.prepareToPlay (kSampleRate, 512);
        proc4.setStateInformation (bare.getData(), static_cast<int> (bare.getSize()));
        checkNear (getPlain (proc4, "deesser_sensitivity"), 77.0f, 1e-3f,
                   "property-less state restored");
        std::cout << "  [OK] property-less state compatibility\n";
    }
}

void testNonFiniteStateGuard()
{
    // A damaged state with NaN / Inf parameter values restores
    // those parameters to their defaults (SD-Tune F-05 pattern)
    // and keeps the other values.
    SDVoiceAudioProcessor proc;
    proc.prepareToPlay (kSampleRate, 512);
    setParam (proc, "deesser_sensitivity", 77.0f);
    juce::MemoryBlock state;
    proc.getStateInformation (state);

    juce::MemoryInputStream stream (state.getData(),
                                    static_cast<size_t> (state.getSize()), false);
    auto tree = juce::ValueTree::readFromStream (stream);
    int patched = 0;
    for (auto child : tree)
    {
        const auto id = child.getProperty ("id").toString();
        if (id == "input_gain")
        {
            child.setProperty ("value",
                               std::numeric_limits<double>::quiet_NaN(), nullptr);
            ++patched;
        }
        if (id == "presence_gain")
        {
            child.setProperty ("value",
                               std::numeric_limits<double>::infinity(), nullptr);
            ++patched;
        }
    }
    CHECK (patched == 2);
    juce::MemoryBlock damaged;
    juce::MemoryOutputStream out (damaged, true);
    tree.writeToStream (out);

    SDVoiceAudioProcessor proc2;
    proc2.prepareToPlay (kSampleRate, 512);
    proc2.setStateInformation (damaged.getData(), static_cast<int> (damaged.getSize()));
    checkNear (getPlain (proc2, "input_gain"), 0.0f, 1e-3f, "NaN input_gain -> default");
    checkNear (getPlain (proc2, "presence_gain"), 2.0f, 1e-3f, "Inf presence_gain -> default");
    checkNear (getPlain (proc2, "deesser_sensitivity"), 77.0f, 1e-3f, "finite values kept");
    std::cout << "  [OK] non-finite state guard\n";
}

void testPresetsComplete()
{
    // Plan 3.3 test 10: each preset sets the spec 7 table
    // values, unlisted parameters return to their defaults,
    // lookahead/delta are preserved, and the A/B slots are not
    // rewritten by preset application.
    struct Expect
    {
        std::vector<std::pair<const char*, float>> plain;
        std::vector<std::pair<const char*, int>> choice;
    };
    const std::vector<std::pair<const char*, float>> defaults = {
        { "input_gain", 0.0f }, { "mono_low", 0.0f }, { "mono_low_freq", 120.0f },
        { "plosive", 1.0f }, { "plosive_amount", 30.0f },
        { "breath", 1.0f }, { "breath_amount", 20.0f },
        { "deesser", 1.0f }, { "deesser_freq", 6500.0f },
        { "deesser_sensitivity", 40.0f }, { "deesser_max_reduction", 6.0f },
        { "deesser_release", 80.0f },
        { "resonance", 1.0f }, { "resonance_low_amount", 30.0f },
        { "resonance_mid_amount", 30.0f }, { "resonance_high_amount", 30.0f },
        { "resonance_threshold", -12.0f }, { "resonance_max_reduction", 8.0f },
        { "resonance_release", 150.0f },
        { "presence", 1.0f }, { "presence_freq", 3500.0f }, { "presence_gain", 2.0f },
        { "leveler", 1.0f }, { "leveler_strength", 30.0f },
        { "leveler_max_correction", 4.0f }, { "leveler_spill", -42.0f },
        { "mix", 100.0f }, { "output_gain", 0.0f },
    };
    const std::vector<Expect> presets = {
        { {}, { { "leveler_mode", 0 } } }, // Default: table == defaults
        { { { "deesser_sensitivity", 70.0f }, { "deesser_max_reduction", 10.0f },
            { "deesser_release", 70.0f }, { "resonance_high_amount", 50.0f },
            { "presence_gain", 1.0f } },
          { { "leveler_mode", 0 } } }, // Sibilance Strong
        { { { "breath_amount", 60.0f } },
          { { "leveler_mode", 0 } } }, // Breath Heavy
        { { { "breath", 0.0f }, { "breath_amount", 10.0f },
            { "deesser_freq", 6000.0f }, { "deesser_sensitivity", 35.0f },
            { "resonance_low_amount", 20.0f }, { "resonance_mid_amount", 20.0f },
            { "presence_gain", 4.0f }, { "leveler_strength", 50.0f },
            { "leveler_spill", -54.0f } },
          { { "leveler_mode", 0 } } }, // Whisper
        { { { "resonance_low_amount", 50.0f }, { "resonance_mid_amount", 50.0f },
            { "resonance_high_amount", 50.0f }, { "resonance_threshold", -14.0f },
            { "resonance_max_reduction", 10.0f }, { "resonance_release", 120.0f },
            { "plosive_amount", 60.0f }, { "deesser_freq", 7000.0f },
            { "deesser_sensitivity", 60.0f }, { "deesser_max_reduction", 8.0f },
            { "deesser_release", 70.0f }, { "presence_freq", 3000.0f },
            { "presence_gain", 1.0f }, { "leveler_strength", 60.0f },
            { "leveler_max_correction", 6.0f }, { "leveler_spill", -36.0f } },
          { { "leveler_mode", 0 } } }, // Shout
        { { { "deesser_sensitivity", 50.0f }, { "deesser_release", 45.0f },
            { "resonance_low_amount", 40.0f }, { "resonance_mid_amount", 40.0f },
            { "resonance_high_amount", 40.0f }, { "resonance_release", 80.0f },
            { "leveler_strength", 50.0f }, { "leveler_max_correction", 5.0f },
            { "leveler_spill", -40.0f }, { "plosive_amount", 40.0f },
            { "breath_amount", 30.0f } },
          { { "leveler_mode", 1 } } }, // YTPMV Fast
        { { { "deesser_freq", 5500.0f }, { "plosive_amount", 50.0f },
            { "presence_freq", 3000.0f }, { "presence_gain", 1.5f },
            { "breath_amount", 40.0f }, { "leveler_strength", 40.0f } },
          { { "leveler_mode", 1 } } }, // Dialogue Clean
    };
    CHECK (presets.size() == 7);
    for (int pi = 0; pi < 7; ++pi)
    {
        SDVoiceAudioProcessor proc;
        proc.prepareToPlay (kSampleRate, 512);
        // Junk values that the preset must overwrite, plus the
        // two preserved parameters.
        setParam (proc, "input_gain", 10.0f);
        setParam (proc, "mix", 50.0f);
        setParam (proc, "output_gain", -9.0f);
        setParam (proc, "mono_low", 1.0f);
        setChoice (proc, "deesser_lookahead", 2);
        setParam (proc, "deesser_delta", 1.0f);
        // A/B: slot B holds a distinctive value before the preset.
        setParam (proc, "deesser_sensitivity", 11.0f);
        proc.selectABSlot (1);
        setParam (proc, "deesser_sensitivity", 22.0f);
        proc.selectABSlot (0);

        proc.applyPresetByIndex (pi);

        std::vector<std::pair<const char*, float>> expected = defaults;
        for (auto& kv : presets[static_cast<size_t> (pi)].plain)
        {
            for (auto& e : expected)
                if (std::string (e.first) == kv.first)
                    e.second = kv.second;
        }
        for (auto& e : expected)
            checkNear (getPlain (proc, e.first), e.second, 1e-3f,
                       (std::string ("preset ") + std::to_string (pi) + " " + e.first).c_str());
        for (auto& c : presets[static_cast<size_t> (pi)].choice)
            CHECK (getChoice (proc, c.first) == c.second);
        CHECK (getChoice (proc, "deesser_lookahead") == 2);
        CHECK (getPlain (proc, "deesser_delta") > 0.5f);
        CHECK (proc.getSavedPresetIndex() == pi);
        // Preset application must not rewrite the A/B slots:
        // slot B still holds its pre-preset value.
        proc.selectABSlot (1);
        checkNear (getPlain (proc, "deesser_sensitivity"), 22.0f, 1e-3f,
                   "preset did not rewrite slot B");
        std::cout << "  [OK] preset " << pi << " complete\n";
    }
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI guiInit;
    std::cout << "Running ProcessorTest...\n";

    testNullMixZero();
    testNullDeesserSettled();
    testLatency();
    testLatency192k();
    testParameterText();
    testVersionString();
    testStrictCompactParse();
    testHostValueFromText();
    testShareTechMonoWidths();
    testPresetApply();
    testStateSaveRestore();
    testDuplicateABSlotHoldersRemoved();
    testBypass();
    testBypassTransition();
    testTransientWiring();
    testResonancePresenceWiring();
    testNonFiniteInputGuard();
    testEditor();
    testLevelerWiring();
    testAllParamsWiring();
    testABSlots();
    testAuditionExclusivity();
    testMonoBus();
    testStateV2AndV1Compat();
    testNonFiniteStateGuard();
    testPresetsComplete();

    // Defensive checks: invalid state inputs and larger-than-prepared blocks.
    {
        SDVoiceAudioProcessor proc;
        proc.prepareToPlay (kSampleRate, 512);
        proc.setStateInformation (nullptr, 0);
        proc.setStateInformation (nullptr, 16);
        int dummy = 0;
        proc.setStateInformation (&dummy, -4);
        CHECK (proc.getSavedPresetIndex() == 0);

        setParam (proc, "input_gain", 6.0f);
        setParam (proc, "deesser", 0.0f);
        setParam (proc, "resonance", 0.0f);
        setParam (proc, "presence", 0.0f);
        setParam (proc, "leveler", 0.0f);
        setParam (proc, "plosive", 0.0f);
        setParam (proc, "breath", 0.0f);
        juce::AudioBuffer<float> big (2, 1024);
        juce::MidiBuffer midi;
        fillSine (big, 0.25f, 1000.0);
        juce::AudioBuffer<float> bigIn (2, 1024);
        bigIn.makeCopyOf (big);
        proc.processBlock (big, midi);
        CHECK (maxAbsDiff (big, bigIn) > 0.1f);
        std::cout << "  [OK] invalid state inputs & oversized block\n";
    }

    std::cout << "All ProcessorTest checks PASSED.\n";
    return 0;
}
