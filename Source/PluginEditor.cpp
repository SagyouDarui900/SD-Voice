#include "PluginEditor.h"
#include "BinaryData.h"

SDVoiceAudioProcessorEditor::KnobLookAndFeel::KnobLookAndFeel()
{
    monoTypeface = juce::Typeface::createSystemTypefaceFor (
        BinaryData::ShareTechMonoRegular_ttf, BinaryData::ShareTechMonoRegular_ttfSize);
}

juce::Font SDVoiceAudioProcessorEditor::KnobLookAndFeel::getLabelFont (juce::Label& label)
{
    // Knob value box: mono Y2K face, sized to the box height
    // with the SD-series 10.5 px floor.
    const float h = juce::jmax (10.5f, static_cast<float> (label.getHeight()) * 0.85f);
    return juce::Font (juce::FontOptions (monoTypeface).withHeight (h));
}

void SDVoiceAudioProcessorEditor::KnobLookAndFeel::drawRotarySlider (
    juce::Graphics& g, int x, int y, int width, int height,
    float sliderPosProportional, float, float, juce::Slider& slider)
{
    // The knob centre is snapped to a physical pixel centre via
    // drawKnob's renderScale argument (SDCommonUI), so the dot
    // ring and pointer stay symmetric at non-integer display
    // scales. Bipolar knobs (Input Gain, Presence Gain, Output
    // Gain) light from their zero position and get the centre
    // tick marker.
    const float renderScale = juce::jmax (1.0f,
        juce::Component::getApproximateScaleFactorForComponent (&slider));
    const auto id = slider.getComponentID();
    const bool bipolar = id == SDVoiceAudioProcessor::paramInputGain
        || id == SDVoiceAudioProcessor::paramPresenceGain
        || id == SDVoiceAudioProcessor::paramOutputGain;
    // Normalised position of 0 dB: Input Gain -24..+24 -> 0.5,
    // Presence Gain -6..+6 -> 0.5, Output Gain -24..+12 -> 2/3.
    const float bipolarCenter = (id == SDVoiceAudioProcessor::paramOutputGain)
        ? (24.0f / 36.0f) : 0.5f;
    sd::ui::drawKnob (g, juce::Rectangle<float> { static_cast<float> (x),
                                                   static_cast<float> (y),
                                                   static_cast<float> (width),
                                                   static_cast<float> (height) },
                      sliderPosProportional,
                      slider.isMouseOverOrDragging(), slider.isMouseButtonDown(),
                      slider.isEnabled(), bipolar, bipolarCenter, renderScale);
}

SDVoiceAudioProcessorEditor::ButtonLookAndFeel::ButtonLookAndFeel()
{
    displayTypeface = juce::Typeface::createSystemTypefaceFor (
        BinaryData::AudiowideRegular_ttf, BinaryData::AudiowideRegular_ttfSize);
    monoTypeface = juce::Typeface::createSystemTypefaceFor (
        BinaryData::ShareTechMonoRegular_ttf, BinaryData::ShareTechMonoRegular_ttfSize);
}

juce::Font SDVoiceAudioProcessorEditor::ButtonLookAndFeel::getComboBoxFont (juce::ComboBox& cb)
{
    return juce::Font (juce::FontOptions (monoTypeface).withHeight (
        juce::jlimit (10.5f, 14.0f, static_cast<float> (cb.getHeight()) * 0.68f)));
}

juce::Font SDVoiceAudioProcessorEditor::ButtonLookAndFeel::getPopupMenuFont()
{
    return juce::Font (juce::FontOptions (monoTypeface).withHeight (13.0f));
}

void SDVoiceAudioProcessorEditor::ButtonLookAndFeel::drawToggleButton (
    juce::Graphics& g, juce::ToggleButton& button, bool, bool)
{
    // SD-series module switch: white face, mainAccent frame,
    // triangle marker in the top-right corner (filled = On,
    // outline = Off). A/B slot buttons are ToggleButtons with
    // the "abSlot" property and fill with the accent while
    // active instead.
    const auto& p = sd::ui::kPalette;
    const auto bounds = button.getLocalBounds().toFloat();
    const bool on = button.getToggleState();
    const bool enabled = button.isEnabled();
    const bool abSlot = static_cast<bool> (button.getProperties().getWithDefault ("abSlot", false));
    const float sc = juce::jmax (0.75f, bounds.getHeight() / 20.0f);

    if (abSlot && on)
    {
        g.setColour (p.mainAccent);
        g.fillRect (bounds);
        g.setColour (p.textInverted);
    }
    else
    {
        g.setColour (p.baseBg);
        g.fillRect (bounds);
        g.setColour (enabled ? p.mainAccent : p.borderLine);
        g.drawRect (bounds, sd::ui::kFrameLine);
        g.setColour (enabled ? p.textMain : p.textDisabled);
    }
    g.setFont (juce::Font (juce::FontOptions (displayTypeface)
        .withHeight (std::max (10.5f, 12.0f * sc))));
    g.drawText (button.getButtonText(), bounds, juce::Justification::centred, true);

    if (! abSlot)
    {
        // Top-right triangle marker (SD-series single-action /
        // state marker): right triangle in the corner pocket.
        const float m = 7.0f * sc;
        juce::Path tri;
        tri.startNewSubPath (bounds.getRight() - m, bounds.getY() + 1.0f);
        tri.lineTo (bounds.getRight() - 1.0f, bounds.getY() + 1.0f);
        tri.lineTo (bounds.getRight() - 1.0f, bounds.getY() + m);
        tri.closeSubPath();
        g.setColour (enabled ? p.mainAccent : p.borderLine);
        if (on)
            g.fillPath (tri);
        else
            g.strokePath (tri, juce::PathStrokeType (1.2f * sc));
    }
}

void SDVoiceAudioProcessorEditor::ButtonLookAndFeel::drawButtonBackground (
    juce::Graphics& g, juce::Button& button, const juce::Colour&, bool, bool shouldDrawButtonAsDown)
{
    const auto& p = sd::ui::kPalette;
    const auto bounds = button.getLocalBounds().toFloat();
    const float sc = juce::jmax (0.75f, bounds.getHeight() / 22.0f);
    g.setColour (shouldDrawButtonAsDown ? p.subDecor : p.baseBg);
    g.fillRect (bounds);
    g.setColour (p.mainAccent);
    g.drawRect (bounds, sd::ui::kFrameLine);
    // Single-action marker: filled triangle in the top-right
    // corner (SD-Blast RND pattern).
    if (static_cast<bool> (button.getProperties().getWithDefault ("singleAction", false)))
    {
        const float m = 7.0f * sc;
        juce::Path tri;
        tri.startNewSubPath (bounds.getRight() - m, bounds.getY() + 1.0f);
        tri.lineTo (bounds.getRight() - 1.0f, bounds.getY() + 1.0f);
        tri.lineTo (bounds.getRight() - 1.0f, bounds.getY() + m);
        tri.closeSubPath();
        g.setColour (p.mainAccent);
        g.fillPath (tri);
    }
}

void SDVoiceAudioProcessorEditor::ButtonLookAndFeel::drawButtonText (
    juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    const auto& p = sd::ui::kPalette;
    const float sc = juce::jmax (0.75f, static_cast<float> (button.getHeight()) / 22.0f);
    g.setColour (button.isEnabled() ? p.textMain : p.textDisabled);
    g.setFont (juce::Font (juce::FontOptions (displayTypeface)
        .withHeight (std::max (10.5f, 12.0f * sc))));
    g.drawText (button.getButtonText(), button.getLocalBounds(),
                juce::Justification::centred, true);
}

namespace
{
void setupKnob (juce::Slider& s)
{
    s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    s.setRotaryParameters (sd::ui::kKnobStartAngle, sd::ui::kKnobEndAngle, true);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 12);
}

// Attaches a knob to a parameter and enables double-click return
// to the parameter's default value (spec 6; SD-EQ pattern). The
// component ID carries the parameter ID so tests can map knobs
// back to parameters. Value text formatting comes from the
// parameter itself (SliderAttachment uses the parameter's
// getText), so no text suffix is set here.
std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
attachKnob (juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId,
            juce::Slider& knob)
{
    knob.setComponentID (paramId);
    auto attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        apvts, paramId, knob);
    if (auto* param = apvts.getParameter (paramId))
        knob.setDoubleClickReturnValue (
            true, param->convertFrom0to1 (param->getDefaultValue()));
    return attachment;
}

// Font size with the SD-series lower guard: no text renders
// below 10.5 px at any editor scale (UI review fix; extremely
// small fonts were raised across the series).
float guardedFontSize (float basePx, float sc) noexcept
{
    return std::max (10.5f, basePx * sc);
}

void drawSectionHeader (juce::Graphics& g, juce::Rectangle<float> bounds,
                        const juce::String& text, const juce::Font& font,
                        float sc, bool dimmed = false)
{
    const auto& p = sd::ui::kPalette;
    g.setColour (dimmed ? p.textDisabled : p.headerBandBg);
    g.fillRect (bounds);
    g.setColour (p.textInverted);
    g.setFont (font);
    g.drawText (text, bounds.reduced (8.0f * sc, 0.0f),
                juce::Justification::centredLeft, true);
}

// Section top positions (base 720x560 layout, scaled by sc).
constexpr float kSectionY[6] = { 30.0f, 116.0f, 202.0f, 288.0f, 374.0f, 460.0f };

// Leveler bipolar meter geometry (base layout, TONE & LEVEL):
// a vertical bar at the right edge of the section, -6 dB at the
// bottom, 0 in the middle, +6 dB at the top.
constexpr float kLevMeterX = 508.0f;   // offset from mainX
constexpr float kLevMeterW = 16.0f;
} // namespace

SDVoiceAudioProcessorEditor::SDVoiceAudioProcessorEditor (SDVoiceAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    // Y2K faces (SD-EQ pattern): Audiowide for display text,
    // ShareTechMono for values and labels. The ButtonLookAndFeel
    // is also the editor's LookAndFeel so combo boxes and popup
    // menus inherit the mono face.
    displayTypeface = juce::Typeface::createSystemTypefaceFor (
        BinaryData::AudiowideRegular_ttf, BinaryData::AudiowideRegular_ttfSize);
    monoTypeface = juce::Typeface::createSystemTypefaceFor (
        BinaryData::ShareTechMonoRegular_ttf, BinaryData::ShareTechMonoRegular_ttfSize);
    setLookAndFeel (&buttonLookAndFeel);

    setSize (720, 560);
    setResizable (true, true);
    setResizeLimits (540, 420, 1440, 1120);
    getConstrainer()->setFixedAspectRatio (720.0 / 560.0);

    auto& apvts = audioProcessor.getAPVTS();

    for (int i = 0; i < SDVoiceAudioProcessor::getNumPresets(); ++i)
        presetBox.addItem (SDVoiceAudioProcessor::getPresetName (i), i + 1);
    presetBox.addItem ("Custom", 8);
    presetBox.setItemEnabled (8, false);
    const int initialPreset = audioProcessor.getSavedPresetIndex();
    presetBox.setSelectedId (initialPreset >= 0 ? initialPreset + 1 : 8,
                             juce::dontSendNotification);
    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedItemIndex();
        if (idx >= 0 && idx < SDVoiceAudioProcessor::getNumPresets())
            audioProcessor.applyPresetByIndex (idx);
    };
    addAndMakeVisible (presetBox);

    // A/B comparison at the top (SD-Blast placement). The slots
    // live in the processor; clickingTogglesState is false so
    // re-clicking the active slot does not flicker Off before
    // the next timer tick.
    for (auto* b : { &abAButton, &abBButton })
    {
        b->setClickingTogglesState (false);
        b->getProperties().set ("abSlot", true);
        b->setLookAndFeel (&buttonLookAndFeel);
        addAndMakeVisible (b);
    }
    abAButton.onClick = [this]
    {
        audioProcessor.selectABSlot (0);
        abAButton.setToggleState (true, juce::dontSendNotification);
        abBButton.setToggleState (false, juce::dontSendNotification);
        abCopyButton.setButtonText ("Copy A>B");
    };
    abBButton.onClick = [this]
    {
        audioProcessor.selectABSlot (1);
        abAButton.setToggleState (false, juce::dontSendNotification);
        abBButton.setToggleState (true, juce::dontSendNotification);
        abCopyButton.setButtonText ("Copy B>A");
    };
    abCopyButton.getProperties().set ("singleAction", true);
    abCopyButton.setLookAndFeel (&buttonLookAndFeel);
    abCopyButton.onClick = [this] { audioProcessor.copyCurrentToOtherAB(); };
    addAndMakeVisible (abCopyButton);

    // Sync A/B button appearance immediately so opening the editor
    // never flashes both slots unselected for the first timer tick.
    const int initActive = audioProcessor.getAbActiveSlot();
    abAButton.setToggleState (initActive == 0, juce::dontSendNotification);
    abBButton.setToggleState (initActive == 1, juce::dontSendNotification);
    abCopyButton.setButtonText (initActive == 0 ? "Copy A>B" : "Copy B>A");

    pdcBadge.setText ("PDC", juce::dontSendNotification);
    pdcBadge.setJustificationType (juce::Justification::centred);
    pdcBadge.setColour (juce::Label::backgroundColourId, sd::ui::kPalette.subDecor);
    pdcBadge.setColour (juce::Label::outlineColourId, sd::ui::kPalette.mainAccent);
    pdcBadge.setColour (juce::Label::textColourId, sd::ui::kPalette.textMain);
    addAndMakeVisible (pdcBadge);

    for (auto* k : { &inputGainKnob, &monoLowFreqKnob,
                     &plosiveAmountKnob, &breathAmountKnob,
                     &deesserFreqKnob, &deesserSensitivityKnob,
                     &deesserMaxReductionKnob, &deesserReleaseKnob,
                     &resLowKnob, &resMidKnob, &resHighKnob, &resSharpnessKnob,
                     &resThresholdKnob, &resMaxReductionKnob, &resReleaseKnob,
                     &presenceFreqKnob, &presenceGainKnob,
                     &levelerStrengthKnob, &levelerMaxCorrectionKnob, &levelerSpillKnob,
                     &mixKnob, &outputGainKnob })
    {
        setupKnob (*k);
        k->setLookAndFeel (&knobLookAndFeel);
        addAndMakeVisible (k);
    }

    lookaheadBox.addItem ("Off", 1);
    lookaheadBox.addItem ("3 ms", 2);
    lookaheadBox.addItem ("5 ms", 3);
    addAndMakeVisible (lookaheadBox);

    deesserModeBox.addItem ("Peak", 1);
    deesserModeBox.addItem ("Shelf", 2);
    addAndMakeVisible (deesserModeBox);

    levelerModeBox.addItem ("Vocal", 1);
    levelerModeBox.addItem ("Fast", 2);
    addAndMakeVisible (levelerModeBox);

    monoLowButton.setButtonText ("Mono Low");
    plosiveButton.setButtonText ("Plosive");
    breathButton.setButtonText ("Breath");
    deltaButton.setButtonText ("Delta");
    deesserListenButton.setButtonText ("SC Listen");
    deesserButton.setButtonText ("Deesser");
    resonanceButton.setButtonText ("Resonance");
    resDeltaButton.setButtonText ("Delta");
    presenceButton.setButtonText ("Presence");
    levelerButton.setButtonText ("Leveler");
    for (auto* b : { &monoLowButton, &plosiveButton, &breathButton, &deltaButton,
                     &deesserListenButton, &deesserButton, &resonanceButton,
                     &resDeltaButton, &presenceButton, &levelerButton })
    {
        b->setLookAndFeel (&buttonLookAndFeel);
        addAndMakeVisible (b);
    }

    inputGainAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramInputGain, inputGainKnob);
    monoLowAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, SDVoiceAudioProcessor::paramMonoLow, monoLowButton);
    monoLowFreqAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramMonoLowFreq, monoLowFreqKnob);
    plosiveAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, SDVoiceAudioProcessor::paramPlosive, plosiveButton);
    plosiveAmountAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramPlosiveAmount, plosiveAmountKnob);
    breathAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, SDVoiceAudioProcessor::paramBreath, breathButton);
    breathAmountAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramBreathAmount, breathAmountKnob);
    deesserFreqAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramDeesserFreq, deesserFreqKnob);
    deesserSensitivityAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramDeesserSensitivity, deesserSensitivityKnob);
    deesserMaxReductionAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramDeesserMaxReduction, deesserMaxReductionKnob);
    deesserReleaseAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramDeesserRelease, deesserReleaseKnob);
    lookaheadAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        apvts, SDVoiceAudioProcessor::paramDeesserLookahead, lookaheadBox);
    deesserModeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        apvts, SDVoiceAudioProcessor::paramDeesserMode, deesserModeBox);
    deltaAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, SDVoiceAudioProcessor::paramDeesserDelta, deltaButton);
    deesserListenAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, SDVoiceAudioProcessor::paramDeesserListen, deesserListenButton);
    deesserAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, SDVoiceAudioProcessor::paramDeesser, deesserButton);
    resonanceAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, SDVoiceAudioProcessor::paramResonance, resonanceButton);
    resDeltaAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, SDVoiceAudioProcessor::paramResonanceDelta, resDeltaButton);
    resLowAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramResonanceLowAmount, resLowKnob);
    resMidAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramResonanceMidAmount, resMidKnob);
    resHighAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramResonanceHighAmount, resHighKnob);
    resSharpnessAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramResonanceSharpness, resSharpnessKnob);
    resThresholdAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramResonanceThreshold, resThresholdKnob);
    resMaxReductionAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramResonanceMaxReduction, resMaxReductionKnob);
    resReleaseAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramResonanceRelease, resReleaseKnob);
    presenceAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, SDVoiceAudioProcessor::paramPresence, presenceButton);
    presenceFreqAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramPresenceFreq, presenceFreqKnob);
    presenceGainAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramPresenceGain, presenceGainKnob);
    levelerAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, SDVoiceAudioProcessor::paramLeveler, levelerButton);
    levelerModeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        apvts, SDVoiceAudioProcessor::paramLevelerMode, levelerModeBox);
    levelerStrengthAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramLevelerStrength, levelerStrengthKnob);
    levelerMaxCorrectionAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramLevelerMaxCorrection, levelerMaxCorrectionKnob);
    levelerSpillAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramLevelerSpill, levelerSpillKnob);
    mixAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramMix, mixKnob);
    outputGainAttach = attachKnob (apvts, SDVoiceAudioProcessor::paramOutputGain, outputGainKnob);

    // Keep the three audition toggles mutually exclusive so the UI
    // always matches the single signal actually being monitored.
    auto makeAuditionExclusive = [&apvts] (juce::ToggleButton& self,
                                           const juce::String& otherIdA,
                                           const juce::String& otherIdB)
    {
        self.onClick = [&apvts, &self, otherIdA, otherIdB]
        {
            if (! self.getToggleState())
                return;
            if (auto* a = apvts.getParameter (otherIdA); a != nullptr && a->getValue() > 0.5f)
                a->setValueNotifyingHost (0.0f);
            if (auto* b = apvts.getParameter (otherIdB); b != nullptr && b->getValue() > 0.5f)
                b->setValueNotifyingHost (0.0f);
        };
    };
    makeAuditionExclusive (deesserListenButton,
                           SDVoiceAudioProcessor::paramDeesserDelta,
                           SDVoiceAudioProcessor::paramResonanceDelta);
    makeAuditionExclusive (deltaButton,
                           SDVoiceAudioProcessor::paramDeesserListen,
                           SDVoiceAudioProcessor::paramResonanceDelta);
    makeAuditionExclusive (resDeltaButton,
                           SDVoiceAudioProcessor::paramDeesserListen,
                           SDVoiceAudioProcessor::paramDeesserDelta);

    updateModuleStates();
    startTimerHz (30);
}

SDVoiceAudioProcessorEditor::~SDVoiceAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
    for (auto* k : { &inputGainKnob, &monoLowFreqKnob,
                     &plosiveAmountKnob, &breathAmountKnob,
                     &deesserFreqKnob, &deesserSensitivityKnob,
                     &deesserMaxReductionKnob, &deesserReleaseKnob,
                     &resLowKnob, &resMidKnob, &resHighKnob, &resSharpnessKnob,
                     &resThresholdKnob, &resMaxReductionKnob, &resReleaseKnob,
                     &presenceFreqKnob, &presenceGainKnob,
                     &levelerStrengthKnob, &levelerMaxCorrectionKnob, &levelerSpillKnob,
                     &mixKnob, &outputGainKnob })
        k->setLookAndFeel (nullptr);
    for (auto* b : { &monoLowButton, &plosiveButton, &breathButton, &deltaButton,
                     &deesserListenButton, &deesserButton, &resonanceButton,
                     &resDeltaButton, &presenceButton, &levelerButton })
        b->setLookAndFeel (nullptr);
    abAButton.setLookAndFeel (nullptr);
    abBButton.setLookAndFeel (nullptr);
    abCopyButton.setLookAndFeel (nullptr);
}

juce::Font SDVoiceAudioProcessorEditor::displayFont (float height) const
{
    return juce::Font (juce::FontOptions (displayTypeface).withHeight (height));
}

juce::Font SDVoiceAudioProcessorEditor::monoFont (float height) const
{
    return juce::Font (juce::FontOptions (monoTypeface).withHeight (height));
}

bool SDVoiceAudioProcessorEditor::updateModuleStates()
{
    // Off sections stay in fixed positions with dimmed
    // (disabled) controls; see the class comment for the
    // collapsed-form alternative left open by spec 10.
    auto& apvts = audioProcessor.getAPVTS();
    auto isOn = [&apvts] (const juce::String& id) {
        auto* p = apvts.getParameter (id);
        return p != nullptr && p->convertFrom0to1 (p->getValue()) > 0.5f;
    };
    const bool monoOn = isOn (SDVoiceAudioProcessor::paramMonoLow);
    const bool plosiveOn = isOn (SDVoiceAudioProcessor::paramPlosive);
    const bool breathOn = isOn (SDVoiceAudioProcessor::paramBreath);
    const bool deesserOn = isOn (SDVoiceAudioProcessor::paramDeesser);
    const bool resonanceOn = isOn (SDVoiceAudioProcessor::paramResonance);
    const bool presenceOn = isOn (SDVoiceAudioProcessor::paramPresence);
    const bool levelerOn = isOn (SDVoiceAudioProcessor::paramLeveler);

    const uint32_t mask = (monoOn ? 1u << 0 : 0u)
                        | (plosiveOn ? 1u << 1 : 0u)
                        | (breathOn ? 1u << 2 : 0u)
                        | (deesserOn ? 1u << 3 : 0u)
                        | (resonanceOn ? 1u << 4 : 0u)
                        | (presenceOn ? 1u << 5 : 0u)
                        | (levelerOn ? 1u << 6 : 0u);
    if (mask == lastModuleStateMask)
        return false;
    lastModuleStateMask = mask;

    monoLowFreqKnob.setEnabled (monoOn);
    plosiveAmountKnob.setEnabled (plosiveOn);
    breathAmountKnob.setEnabled (breathOn);
    for (auto* k : { &deesserFreqKnob, &deesserSensitivityKnob,
                     &deesserMaxReductionKnob, &deesserReleaseKnob })
        k->setEnabled (deesserOn);
    deesserModeBox.setEnabled (deesserOn);
    deltaButton.setEnabled (deesserOn);
    deesserListenButton.setEnabled (deesserOn);
    for (auto* k : { &resLowKnob, &resMidKnob, &resHighKnob, &resSharpnessKnob,
                     &resThresholdKnob, &resMaxReductionKnob, &resReleaseKnob })
        k->setEnabled (resonanceOn);
    resDeltaButton.setEnabled (resonanceOn);
    presenceFreqKnob.setEnabled (presenceOn);
    presenceGainKnob.setEnabled (presenceOn);
    levelerModeBox.setEnabled (levelerOn);
    for (auto* k : { &levelerStrengthKnob, &levelerMaxCorrectionKnob, &levelerSpillKnob })
        k->setEnabled (levelerOn);

    dimTransient = ! plosiveOn && ! breathOn;
    dimDeesser = ! deesserOn;
    dimResonance = ! resonanceOn;
    dimToneLevel = ! presenceOn && ! levelerOn;
    return true;
}

void SDVoiceAudioProcessorEditor::timerCallback()
{
    bool needsRepaint = false;
    auto updateVal = [&needsRepaint] (float& dst, float src)
    {
        if (std::abs (dst - src) > 1e-4f)
        {
            dst = src;
            needsRepaint = true;
        }
    };

    updateVal (inLevelDb, audioProcessor.getInPeakDb());
    updateVal (outLevelDb, audioProcessor.getOutPeakDb());
    updateVal (grDb, audioProcessor.getGainReductionDb());
    updateVal (plosiveGrDb, audioProcessor.getPlosiveGrDb());
    updateVal (breathGrDb, audioProcessor.getBreathGrDb());
    for (int b = 0; b < 5; ++b)
    {
        updateVal (resBandGrDb[static_cast<size_t> (b)], audioProcessor.getResonanceBandGrDb (b));
        updateVal (resBandLevelDb[static_cast<size_t> (b)], audioProcessor.getResonanceBandLevelDb (b));
    }
    updateVal (levelerGainDb, audioProcessor.getLevelerGainDb());

    const int saved = audioProcessor.getSavedPresetIndex();
    const int wantedId = saved >= 0 ? saved + 1 : 8;
    if (presetBox.getSelectedId() != wantedId)
        presetBox.setSelectedId (wantedId, juce::dontSendNotification);

    const int active = audioProcessor.getAbActiveSlot();
    if (abAButton.getToggleState() != (active == 0))
        abAButton.setToggleState (active == 0, juce::dontSendNotification);
    if (abBButton.getToggleState() != (active == 1))
        abBButton.setToggleState (active == 1, juce::dontSendNotification);
    const juce::String wantedCopy = active == 0 ? "Copy A>B" : "Copy B>A";
    if (abCopyButton.getButtonText() != wantedCopy)
        abCopyButton.setButtonText (wantedCopy);

    const bool pdc = audioProcessor.getLatencySamples() > 0;
    if (pdcBadge.isVisible() != pdc)
        pdcBadge.setVisible (pdc);

    if (updateModuleStates())
        needsRepaint = true;

    if (needsRepaint)
        repaint();
}

void SDVoiceAudioProcessorEditor::paint (juce::Graphics& g)
{
    const auto& p = sd::ui::kPalette;
    const float w = static_cast<float> (getWidth());
    const float h = static_cast<float> (getHeight());
    const float sc = std::min (w / 720.0f, h / 560.0f);
    const float sidebarW = sd::ui::kSidebarW * sc;

    g.fillAll (p.baseBg);

    // Sidebar.
    g.setColour (p.sidebarBg);
    g.fillRect (0.0f, 0.0f, sidebarW, h);
    g.setColour (p.textInverted);
    g.setFont (displayFont (guardedFontSize (26.0f, sc)));
    g.drawText ("SD-Voice", 10.0f * sc, 10.0f * sc, sidebarW - 20.0f * sc, 34.0f * sc,
                juce::Justification::centredLeft, true);
    g.setFont (monoFont (guardedFontSize (12.0f, sc)));
    g.drawText ("v0.2.0", 10.0f * sc, 44.0f * sc, sidebarW - 20.0f * sc, 18.0f * sc,
                juce::Justification::centredLeft, true);
    g.drawText ("SD-Audio", 10.0f * sc, 62.0f * sc, sidebarW - 20.0f * sc, 18.0f * sc,
                juce::Justification::centredLeft, true);

    // Sidebar meters: In / Out levels (-40..0 dBFS), then the GR
    // meters on their dedicated 0..-12 dB scale (spec 6):
    // de-esser, the five resonance bands, plosive and breath.
    // Below them, the filter-bank level strip shows the per-band
    // detector level (-60..0 dBFS) for the same 5 bands.
    auto meterBar = [&] (float y, const juce::String& label, float db, float minDb, float maxDb)
    {
        const float x = 10.0f * sc;
        const float bw = sidebarW - 20.0f * sc;
        const float bh = 10.0f * sc;
        g.setColour (p.textInverted);
        g.setFont (monoFont (guardedFontSize (11.0f, sc)));
        g.drawText (label, x, y, bw, 14.0f * sc, juce::Justification::centredLeft, true);
        g.setColour (juce::Colour (0xFF5A4636));
        g.fillRect (x, y + 15.0f * sc, bw, bh);
        const float frac = juce::jlimit (0.0f, 1.0f, (db - minDb) / (maxDb - minDb));
        g.setColour (p.textInverted);
        g.fillRect (x, y + 15.0f * sc, bw * frac, bh);
    };
    meterBar (100.0f * sc, "IN", inLevelDb, -40.0f, 0.0f);
    meterBar (140.0f * sc, "OUT", outLevelDb, -40.0f, 0.0f);
    // GR meters fill left-to-right as attenuation increases (0 dB = empty, 12 dB GR = full).
    meterBar (180.0f * sc, "DE-ESS GR", grDb, 0.0f, 12.0f);
    meterBar (212.0f * sc, "RES 350 GR", resBandGrDb[0], 0.0f, 12.0f);
    meterBar (242.0f * sc, "RES 800 GR", resBandGrDb[1], 0.0f, 12.0f);
    meterBar (272.0f * sc, "RES 1.8K GR", resBandGrDb[2], 0.0f, 12.0f);
    meterBar (302.0f * sc, "RES 4K GR", resBandGrDb[3], 0.0f, 12.0f);
    meterBar (332.0f * sc, "RES 11K GR", resBandGrDb[4], 0.0f, 12.0f);
    meterBar (368.0f * sc, "PLOSIVE GR", plosiveGrDb, 0.0f, 12.0f);
    meterBar (398.0f * sc, "BREATH GR", breathGrDb, 0.0f, 12.0f);

    // Filter-bank level strip (5 vertical bars, -60..0 dBFS):
    // the same detector bands as the GR meters, so a band that
    // is loud but not reducing is visible too. Base layout:
    // title 432, bars 448..472, Hz labels 474..486; the rosette
    // below moved to 510 to keep clearance (see resized()).
    {
        const float stripX = 10.0f * sc;
        const float stripW = sidebarW - 20.0f * sc;
        const float barTop = 448.0f * sc;
        const float barH = 24.0f * sc;
        const float gap = 4.0f * sc;
        const float barW = (stripW - 4.0f * gap) / 5.0f;
        g.setColour (p.textInverted);
        g.setFont (monoFont (guardedFontSize (11.0f, sc)));
        g.drawText ("RES LEVEL", stripX, 432.0f * sc, stripW, 14.0f * sc,
                    juce::Justification::centredLeft, true);
        static const char* kBandHz[5] = { "350", "800", "1.8k", "4k", "11k" };
        for (int b = 0; b < 5; ++b)
        {
            const float bx = stripX + static_cast<float> (b) * (barW + gap);
            g.setColour (juce::Colour (0xFF5A4636));
            g.fillRect (bx, barTop, barW, barH);
            const float frac = juce::jlimit (0.0f, 1.0f,
                (resBandLevelDb[static_cast<size_t> (b)] + 60.0f) / 60.0f);
            g.setColour (p.textInverted);
            g.fillRect (bx, barTop + barH * (1.0f - frac), barW, barH * frac);
            g.setFont (monoFont (guardedFontSize (10.5f, sc)));
            g.drawText (kBandHz[b], bx - 2.0f * sc, 474.0f * sc, barW + 4.0f * sc, 12.0f * sc,
                        juce::Justification::centred, true);
        }
    }

    // Honeycomb decoration in the sidebar's free space
    // (cached in resized() so 30 Hz repaints skip path rebuild).
    if (! rosetteFillPath.isEmpty())
    {
        g.setColour (p.textInverted);
        g.fillPath (rosetteFillPath);
        g.setColour (p.mainAccent);
        g.strokePath (rosetteStrokePath, sd::ui::decorStroke (rosetteStrokeW));
    }

    // Section headers.
    const float mainX = sidebarW + 8.0f * sc;
    const float mainW = w - mainX - 8.0f * sc;
    const juce::Font sectionFont = displayFont (guardedFontSize (13.0f, sc));
    drawSectionHeader (g, { mainX, kSectionY[0] * sc, mainW, 14.0f * sc }, "INPUT", sectionFont, sc);
    drawSectionHeader (g, { mainX, kSectionY[1] * sc, mainW, 14.0f * sc }, "TRANSIENT", sectionFont, sc, dimTransient);
    drawSectionHeader (g, { mainX, kSectionY[2] * sc, mainW, 14.0f * sc }, "DE-ESSER", sectionFont, sc, dimDeesser);
    drawSectionHeader (g, { mainX, kSectionY[3] * sc, mainW, 14.0f * sc }, "RESONANCE", sectionFont, sc, dimResonance);
    drawSectionHeader (g, { mainX, kSectionY[4] * sc, mainW, 14.0f * sc }, "TONE & LEVEL", sectionFont, sc, dimToneLevel);
    drawSectionHeader (g, { mainX, kSectionY[5] * sc, mainW, 14.0f * sc }, "OUTPUT", sectionFont, sc);

    // Leveler bipolar correction meter (-6..0..+6 dB) in
    // TONE & LEVEL: a vertical bar whose fill grows from the
    // centre tick, with a numeric readout below.
    {
        const float mx = mainX + kLevMeterX * sc;
        const float my = (kSectionY[4] + 15.0f) * sc;
        const float mw = kLevMeterW * sc;
        const float mh = 44.0f * sc;
        g.setColour (p.borderLine);
        g.fillRect (mx, my, mw, mh);
        const float centreY = my + mh * 0.5f;
        const float clamped = juce::jlimit (-6.0f, 6.0f, levelerGainDb);
        const float fillH = std::abs (clamped) / 6.0f * (mh * 0.5f);
        g.setColour (dimToneLevel ? p.borderLine : p.mainAccent);
        if (clamped >= 0.0f)
            g.fillRect (mx, centreY - fillH, mw, fillH);
        else
            g.fillRect (mx, centreY, mw, fillH);
        g.setColour (p.textMain);
        g.fillRect (mx - 2.0f * sc, centreY - 0.75f * sc, mw + 4.0f * sc, 1.5f * sc);
        g.setFont (monoFont (guardedFontSize (10.5f, sc)));
        g.setColour (dimToneLevel ? p.textDisabled : p.textMain);
        g.drawText ("+6", mx - 10.0f * sc, my - 13.0f * sc, mw + 20.0f * sc, 12.0f * sc,
                    juce::Justification::centred, true);
        g.drawText ("-6", mx - 10.0f * sc, my + mh + 1.0f * sc, mw + 20.0f * sc, 12.0f * sc,
                    juce::Justification::centred, true);
        const float shown = sd::ui::zeroRounded (levelerGainDb);
        g.drawText (juce::String::formatted ("%+.1f", shown),
                    mx - 12.0f * sc, my + mh + 13.0f * sc, mw + 24.0f * sc, 12.0f * sc,
                    juce::Justification::centred, true);
    }

    // Knob labels.
    g.setColour (p.textMain);
    g.setFont (monoFont (guardedFontSize (11.0f, sc)));
    auto label = [&] (juce::Component& c, const juce::String& t)
    {
        g.setColour (c.isEnabled() ? p.textMain : p.textDisabled);
        g.drawText (t, static_cast<int> (c.getX() - 6.0f * sc),
                    static_cast<int> (c.getY() + c.getHeight() - 1.0f * sc),
                    static_cast<int> (c.getWidth() + 12.0f * sc),
                    static_cast<int> (14.0f * sc),
                    juce::Justification::centred, true);
    };
    label (inputGainKnob, "Input Gain");
    label (monoLowFreqKnob, "Mono Freq");
    label (plosiveAmountKnob, "Amount");
    label (breathAmountKnob, "Amount");
    label (deesserFreqKnob, "Freq");
    label (deesserSensitivityKnob, "Sens.");
    label (deesserMaxReductionKnob, "Max Red.");
    label (deesserReleaseKnob, "Release");
    label (resLowKnob, "Low");
    label (resMidKnob, "Mid");
    label (resHighKnob, "High");
    label (resSharpnessKnob, "Sharp");
    label (resThresholdKnob, "Threshold");
    label (resMaxReductionKnob, "Max Red.");
    label (resReleaseKnob, "Release");
    label (presenceFreqKnob, "Freq");
    label (presenceGainKnob, "Gain");
    label (levelerStrengthKnob, "Strength");
    label (levelerMaxCorrectionKnob, "Max Corr.");
    label (levelerSpillKnob, "Spill");
    label (mixKnob, "Mix");
    label (outputGainKnob, "Output Gain");
}

void SDVoiceAudioProcessorEditor::resized()
{
    const float sc = std::min (static_cast<float> (getWidth()) / 720.0f,
                               static_cast<float> (getHeight()) / 560.0f);
    const float sidebarW = sd::ui::kSidebarW * sc;
    rosetteFillPath.clear();
    rosetteStrokePath.clear();
    // Rosette centre 510 (was 490): the filter-bank level strip
    // now occupies the sidebar down to y=486, so the decoration
    // moves down to keep clearance.
    sd::ui::addRosette7 (rosetteFillPath, rosetteStrokePath,
                         sidebarW * 0.5f, 510.0f * sc, 13.0f * sc, 2.0f * sc);
    rosetteStrokeW = sd::ui::strokeWidth (sd::ui::kLineSub, sc);

    layoutControls (sc);
}

void SDVoiceAudioProcessorEditor::layoutControls (float sc)
{
    const float sidebarW = sd::ui::kSidebarW * sc;
    const float mainX = sidebarW + 8.0f * sc;
    const float mainW = static_cast<float> (getWidth()) - mainX - 8.0f * sc;
    const float knobSize = 44.0f * sc;
    const float knobH = knobSize + 12.0f * sc; // rotary + text box
    const float rowY = 15.0f * sc;             // knob row offset in a section
    const float toggleW = 84.0f * sc;
    const float toggleH = 20.0f * sc;

    presetBox.setBounds (static_cast<int> (mainX), static_cast<int> (4.0f * sc),
                         static_cast<int> (200.0f * sc), static_cast<int> (22.0f * sc));
    abAButton.setBounds (static_cast<int> (mainX + 208.0f * sc), static_cast<int> (4.0f * sc),
                         static_cast<int> (30.0f * sc), static_cast<int> (22.0f * sc));
    abBButton.setBounds (static_cast<int> (mainX + 242.0f * sc), static_cast<int> (4.0f * sc),
                         static_cast<int> (30.0f * sc), static_cast<int> (22.0f * sc));
    abCopyButton.setBounds (static_cast<int> (mainX + 278.0f * sc), static_cast<int> (4.0f * sc),
                            static_cast<int> (84.0f * sc), static_cast<int> (22.0f * sc));
    pdcBadge.setBounds (static_cast<int> (mainX + 370.0f * sc), static_cast<int> (4.0f * sc),
                        static_cast<int> (48.0f * sc), static_cast<int> (22.0f * sc));

    auto knob = [&] (juce::Slider& s, float x, float y)
    {
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false,
                           static_cast<int> (56.0f * sc),
                           static_cast<int> (12.0f * sc));
        s.setBounds (static_cast<int> (x), static_cast<int> (y),
                     static_cast<int> (knobSize), static_cast<int> (knobH));
    };
    auto toggle = [&] (juce::ToggleButton& b, float x, float y)
    {
        b.setBounds (static_cast<int> (x), static_cast<int> (y),
                     static_cast<int> (toggleW), static_cast<int> (toggleH));
    };

    // INPUT: Input Gain, Mono Low toggle + Freq.
    {
        const float y = kSectionY[0] * sc + rowY;
        knob (inputGainKnob, mainX + 8.0f * sc, y);
        toggle (monoLowButton, mainX + 80.0f * sc, y);
        knob (monoLowFreqKnob, mainX + 176.0f * sc, y);
    }

    // TRANSIENT: Plosive toggle + Amount, Breath toggle + Amount.
    {
        const float y = kSectionY[1] * sc + rowY;
        toggle (plosiveButton, mainX + 8.0f * sc, y);
        knob (plosiveAmountKnob, mainX + 104.0f * sc, y);
        toggle (breathButton, mainX + 176.0f * sc, y);
        knob (breathAmountKnob, mainX + 272.0f * sc, y);
    }

    // DE-ESSER: 4 knobs + a control column on the right
    // (lookahead combo, Deesser and Delta toggles).
    {
        const float y = kSectionY[2] * sc + rowY;
        const float pitch = 60.0f * sc;
        knob (deesserFreqKnob, mainX + 8.0f * sc, y);
        knob (deesserSensitivityKnob, mainX + 8.0f * sc + pitch, y);
        knob (deesserMaxReductionKnob, mainX + 8.0f * sc + 2.0f * pitch, y);
        knob (deesserReleaseKnob, mainX + 8.0f * sc + 3.0f * pitch, y);
        const float ctrlX = mainX + 260.0f * sc;
        lookaheadBox.setBounds (static_cast<int> (ctrlX), static_cast<int> (y),
                                static_cast<int> (110.0f * sc), static_cast<int> (toggleH));
        deesserButton.setBounds (static_cast<int> (ctrlX), static_cast<int> (y + 24.0f * sc),
                                 static_cast<int> (110.0f * sc), static_cast<int> (toggleH));
        deltaButton.setBounds (static_cast<int> (ctrlX), static_cast<int> (y + 48.0f * sc),
                               static_cast<int> (110.0f * sc), static_cast<int> (toggleH));
        const float ctrlX2 = mainX + 380.0f * sc;
        deesserModeBox.setBounds (static_cast<int> (ctrlX2), static_cast<int> (y),
                                  static_cast<int> (96.0f * sc), static_cast<int> (toggleH));
        deesserListenButton.setBounds (static_cast<int> (ctrlX2), static_cast<int> (y + 24.0f * sc),
                                       static_cast<int> (96.0f * sc), static_cast<int> (toggleH));
    }

    // RESONANCE: toggle + Delta + 7 knobs (Low, Mid, High, Sharp, Thr, Max, Rel).
    const float resKnobsX = mainX + 104.0f * sc;
    const float resGap = (mainW - 104.0f * sc - 8.0f * sc - 7.0f * knobSize) / 6.0f;
    {
        const float y = kSectionY[3] * sc + rowY;
        toggle (resonanceButton, mainX + 8.0f * sc, y);
        toggle (resDeltaButton, mainX + 8.0f * sc, y + 26.0f * sc);
        knob (resLowKnob, resKnobsX, y);
        knob (resMidKnob, resKnobsX + (knobSize + resGap), y);
        knob (resHighKnob, resKnobsX + 2.0f * (knobSize + resGap), y);
        knob (resSharpnessKnob, resKnobsX + 3.0f * (knobSize + resGap), y);
        knob (resThresholdKnob, resKnobsX + 4.0f * (knobSize + resGap), y);
        knob (resMaxReductionKnob, resKnobsX + 5.0f * (knobSize + resGap), y);
        knob (resReleaseKnob, resKnobsX + 6.0f * (knobSize + resGap), y);
    }

    // TONE & LEVEL: Presence toggle + 2 knobs, Leveler toggle +
    // Mode combo + 3 knobs, bipolar meter at the right edge
    // (drawn in paint at kLevMeterX).
    {
        const float y = kSectionY[4] * sc + rowY;
        const float pitch = 60.0f * sc;
        toggle (presenceButton, mainX + 8.0f * sc, y);
        knob (presenceFreqKnob, resKnobsX, y);
        knob (presenceGainKnob, resKnobsX + pitch, y);
        toggle (levelerButton, mainX + 236.0f * sc, y);
        levelerModeBox.setBounds (static_cast<int> (mainX + 236.0f * sc),
                                  static_cast<int> (y + 26.0f * sc),
                                  static_cast<int> (toggleW), static_cast<int> (toggleH));
        knob (levelerStrengthKnob, mainX + 332.0f * sc, y);
        knob (levelerMaxCorrectionKnob, mainX + 332.0f * sc + pitch, y);
        knob (levelerSpillKnob, mainX + 332.0f * sc + 2.0f * pitch, y);
    }

    // OUTPUT
    {
        const float y = kSectionY[5] * sc + rowY;
        knob (mixKnob, mainX + 8.0f * sc, y);
        knob (outputGainKnob, mainX + 68.0f * sc, y);
    }
}
