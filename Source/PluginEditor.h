#pragma once

#include "PluginProcessor.h"
#include "ui/SDCommonUI.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <memory>

// Stage-2c editor: all 45 parameters in the 6 spec sections
// (INPUT, TRANSIENT, DE-ESSER, RESONANCE, TONE & LEVEL, OUTPUT),
// preset selection and A/B comparison at the top, GR meters in
// the sidebar (0..-12 dB) plus the leveler's bipolar correction
// meter (-6..0..+6 dB) in TONE & LEVEL. The 10 Resonance
// Advanced parameters are reached through the "Resonance
// Advanced…" button in OUTPUT, which opens an in-editor modal
// overlay panel (5 bands x centre shift + threshold trim); they
// are also adjustable from the host generic editor.
// Y2K fonts (Audiowide / ShareTechMono, embedded as BinaryData)
// are used for the drawn text, buttons, combo boxes and knob
// value boxes (audit fix 2026-12-22).
//
// Off-section display: sections stay in fixed positions and
// their controls are dimmed (disabled) while the module is off.
// This fixed dimming is the default; spec 10 leaves open
// switching to a collapsed (header-only) form after a
// visibility check on the real display, so the layout code
// keeps section positions independent of module state.
// Resonance Advanced overlay panel (defined in
// PluginEditor.cpp): the 10 per-band fine-adjustment sliders.
class ResonanceAdvancedPanel;

class SDVoiceAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer
{
public:
    explicit SDVoiceAudioProcessorEditor (SDVoiceAudioProcessor&);
    ~SDVoiceAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void layoutControls (float sc);
    bool updateModuleStates();

    SDVoiceAudioProcessor& audioProcessor;
    // Shows tooltips for knobs / buttons with a setTooltip()
    // (review 2.7-(e)). Constructed with the editor as parent so
    // it displays over the editor.
    juce::TooltipWindow tooltipWindow;

    struct KnobLookAndFeel : juce::LookAndFeel_V4
    {
        KnobLookAndFeel();

        void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                               float sliderPosProportional, float rotaryStartAngle,
                               float rotaryEndAngle, juce::Slider&) override;
        // Knob value boxes use the mono Y2K face (SD-EQ pattern).
        juce::Font getLabelFont (juce::Label& label) override;
        // Text-box layout (review 2.1 / 2.8-(d)): the box is
        // 64 * sc wide and max(12, 12 * sc) high, centred below
        // the 44 * sc rotary. The component is 64 * sc wide (see
        // layoutControls), so the box fits inside it; the size is
        // computed here from scaleFactor so setTextBoxStyle is
        // called once (in setupKnob) instead of on every resize.
        juce::Slider::SliderLayout getSliderLayout (juce::Slider& slider) override;

        // Editor scale factor (set by layoutControls before the
        // knobs are positioned).
        float scaleFactor = 1.0f;
    };
    KnobLookAndFeel knobLookAndFeel;

    // SD-series button style: white face, mainAccent frame and a
    // triangle marker in the top-right corner. Module On/Off
    // toggles use it as state toggles (filled triangle = On);
    // the A/B slot buttons fill with the accent while active;
    // the Copy button is a single-action button (SD-Blast RND
    // pattern, marked with the "singleAction" property).
    struct ButtonLookAndFeel : juce::LookAndFeel_V4
    {
        ButtonLookAndFeel();

        void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override;
        void drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                   const juce::Colour& backgroundColour,
                                   bool shouldDrawButtonAsHighlighted,
                                   bool shouldDrawButtonAsDown) override;
        void drawButtonText (juce::Graphics& g, juce::TextButton& button,
                             bool shouldDrawButtonAsHighlighted,
                             bool shouldDrawButtonAsDown) override;
        // Combo boxes and popup menus (inherited by the editor's
        // children via the editor LookAndFeel) use the mono Y2K
        // face (SD-EQ RetroLookAndFeel pattern).
        juce::Font getComboBoxFont (juce::ComboBox& comboBox) override;
        juce::Font getPopupMenuFont() override;

        // Editor scale factors (set by the editor in resized()):
        // scaleFactor caps the combo-box font at 14 * sc, and
        // popupScale scales the popup-menu font (review 2.8-(c)).
        float scaleFactor = 1.0f;
        float popupScale = 1.0f;
    };
    ButtonLookAndFeel buttonLookAndFeel;

    // Y2K typefaces for the editor's own drawn text (paint):
    // shared single instances (review 2.8-(b)), see the
    // sharedDisplayTypeface() / sharedMonoTypeface() helpers in
    // PluginEditor.cpp.
    juce::Font displayFont (float height) const;
    juce::Font monoFont (float height) const;

    juce::ComboBox presetBox;
    juce::ToggleButton abAButton { "A" };
    juce::ToggleButton abBButton { "B" };
    juce::TextButton abCopyButton { "Copy" };
    juce::Label pdcBadge;
    juce::TextButton resAdvButton { "Resonance Advanced…" };
    std::unique_ptr<ResonanceAdvancedPanel> resAdvPanel;

    juce::Slider inputGainKnob;
    juce::ToggleButton monoLowButton;
    juce::Slider monoLowFreqKnob;

    juce::ToggleButton plosiveButton;
    juce::Slider plosiveAmountKnob;
    juce::ToggleButton breathButton;
    juce::Slider breathAmountKnob;

    juce::Slider deesserFreqKnob;
    juce::Slider deesserSensitivityKnob;
    juce::Slider deesserMaxReductionKnob;
    juce::Slider deesserReleaseKnob;
    juce::ComboBox lookaheadBox;
    juce::ComboBox deesserModeBox;
    juce::ToggleButton deltaButton;
    juce::ToggleButton deesserListenButton;
    juce::ToggleButton deesserButton;

    juce::ToggleButton resonanceButton;
    juce::ToggleButton resDeltaButton;
    juce::Slider resLowKnob;
    juce::Slider resMidKnob;
    juce::Slider resHighKnob;
    juce::Slider resSharpnessKnob;
    juce::Slider resThresholdKnob;
    juce::Slider resMaxReductionKnob;
    juce::Slider resReleaseKnob;

    juce::ToggleButton presenceButton;
    juce::Slider presenceFreqKnob;
    juce::Slider presenceGainKnob;

    juce::ToggleButton levelerButton;
    juce::ComboBox levelerModeBox;
    juce::Slider levelerStrengthKnob;
    juce::Slider levelerMaxCorrectionKnob;
    juce::Slider levelerSpillKnob;

    juce::Slider mixKnob;
    juce::Slider outputGainKnob;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> inputGainAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> monoLowAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> monoLowFreqAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> plosiveAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> plosiveAmountAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> breathAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> breathAmountAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> deesserFreqAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> deesserSensitivityAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> deesserMaxReductionAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> deesserReleaseAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> lookaheadAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> deesserModeAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> deltaAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> deesserListenAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> deesserAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> resonanceAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> resDeltaAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> resLowAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> resMidAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> resHighAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> resSharpnessAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> resThresholdAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> resMaxReductionAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> resReleaseAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> presenceAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> presenceFreqAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> presenceGainAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> levelerAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> levelerModeAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> levelerStrengthAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> levelerMaxCorrectionAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> levelerSpillAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outputGainAttach;

    float inLevelDb = -100.0f;
    float outLevelDb = -100.0f;
    // OUT clip latch (review 2.6): set to 45 ticks (~1.5 s at
    // 30 Hz) whenever the raw OUT peak exceeds 0 dBFS.
    int outClipHoldTicks = 0;
    // "Copied!" feedback countdown (review 2.7-(g)): 21 ticks
    // (~700 ms at 30 Hz); the normal Copy text sync is skipped
    // while this is > 0.
    int copyFeedbackTicks = 0;
    float grDb = 0.0f;
    float plosiveGrDb = 0.0f;
    float breathGrDb = 0.0f;
    // Per-band resonance GR (0..4 = 350 / 800 / 1800 / 4000 /
    // 11000 Hz) and per-band detector levels in dBFS for the
    // filter-bank level strip.
    std::array<float, 5> resBandGrDb { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, 5> resBandLevelDb { -120.0f, -120.0f, -120.0f, -120.0f, -120.0f };
    float levelerGainDb = 0.0f;

    // Section dimming (module off): header band + control enable
    // state, refreshed by the timer from the parameter values.
    bool dimTransient = false;
    bool dimDeesser = false;
    bool dimResonance = false;
    bool dimToneLevel = false;
    // Leveler on/off (review 1.3 / 2.6): the leveler meter dims
    // on this alone, not on dimToneLevel (which also covers
    // Presence).
    bool levelerOnState = true;
    uint32_t lastModuleStateMask = 0xFFFFFFFFu;

    // Cached static honeycomb rosette path (rebuilt in resized()).
    juce::Path rosetteFillPath;
    juce::Path rosetteStrokePath;
    float rosetteStrokeW = 1.4f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SDVoiceAudioProcessorEditor)
};
