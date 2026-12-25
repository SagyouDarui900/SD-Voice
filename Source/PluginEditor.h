#pragma once

#include "PluginProcessor.h"
#include "ui/SDBgaUI.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <memory>

// Resonance Advanced overlay panel (defined in PluginEditor.cpp).
class ResonanceAdvancedPanel;

// Y2K / early-2000s BGA / Flash style editor (800 x 520 base,
// fixed aspect resize 720 x 468 .. 1600 x 1040).
// - No left sidebar, no card boxes, no dropshadows/gradients,
//   no withAlpha() on normal fills.
// - Top bar: orange scanlines, outlined SD-VOICE logo, v0.2.2 tag,
//   preset box, A/B slots, Copy A>B / B>A button, PDC badge (always
//   visible), RES ADV. button. (No mockup RUN button.)
// - Visualizer band: 2.4 s Audacity-style vocal waveform monitor
//   fed by PluginProcessor's lock-free AbstractFifo, plus a 7-cell
//   flat-top light honeycomb (5 resonance bands + RES max + Q
//   trigger) and IN(P)/OUT peak-hold meters with clickable CLIP.
// - 6 flat modules with black index badges, double orange underlines
//   and 45-degree double parallel circuit traces / vias.
class SDVoiceAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer
{
public:
    explicit SDVoiceAudioProcessorEditor (SDVoiceAudioProcessor&);
    ~SDVoiceAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void layoutControls (float sc);
    bool updateModuleStates();
    void updatePdcBadge();
    void setAdvModalOpen (bool open);
    void drainWaveFifo();
    void paintTopBar (juce::Graphics& g, float sc);
    void paintWaveformMonitor (juce::Graphics& g, float sc);
    void paintRightViz (juce::Graphics& g, float sc);
    void paintModules (juce::Graphics& g, float sc);
    void paintKnobLabels (juce::Graphics& g, float sc);

    SDVoiceAudioProcessor& audioProcessor;
    juce::TooltipWindow tooltipWindow;

    // Flat BGA Rotary Knob LookAndFeel
    struct BgaKnobLookAndFeel : juce::LookAndFeel_V4
    {
        BgaKnobLookAndFeel();

        void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                               float sliderPosProportional, float rotaryStartAngle,
                               float rotaryEndAngle, juce::Slider&) override;
        juce::Font getLabelFont (juce::Label& label) override;
        juce::Slider::SliderLayout getSliderLayout (juce::Slider& slider) override;
        void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                               float sliderPos, float minSliderPos, float maxSliderPos,
                               const juce::Slider::SliderStyle, juce::Slider& slider) override;

        float scaleFactor = 1.0f;
    };
    BgaKnobLookAndFeel knobLookAndFeel;

    // Flat BGA Button / Toggle / ComboBox LookAndFeel (zero withAlpha fills)
    struct BgaButtonLookAndFeel : juce::LookAndFeel_V4
    {
        BgaButtonLookAndFeel();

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
        void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                           int buttonX, int buttonY, int buttonW, int buttonH,
                           juce::ComboBox& box) override;
        void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override;
        juce::Font getComboBoxFont (juce::ComboBox& comboBox) override;
        juce::Font getPopupMenuFont() override;
        void drawPopupMenuBackground (juce::Graphics& g, int width, int height) override;
        void drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area,
                                bool isSeparator, bool isActive, bool isHighlighted,
                                bool isTicked, bool hasSubMenu,
                                const juce::String& text,
                                const juce::String& shortcutKeyText,
                                const juce::Drawable* icon,
                                const juce::Colour* textColourToUse) override;

        float scaleFactor = 1.0f;
        float popupScale = 1.0f;
    };
    BgaButtonLookAndFeel buttonLookAndFeel;

    juce::Font displayFont (float height) const;
    juce::Font monoFont (float height) const;

    // Top bar controls
    juce::ComboBox presetBox;
    juce::ToggleButton abAButton { "A" };
    juce::ToggleButton abBButton { "B" };
    juce::TextButton abCopyButton { "Copy A>B" };
    juce::Label pdcBadge;
    juce::TextButton resAdvButton { "RES ADV." };
    std::unique_ptr<ResonanceAdvancedPanel> resAdvPanel;

    // Module controls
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
    juce::TextButton advInlineButton { "ADV. (10)" };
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

    // APVTS attachments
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

    // Live meter state
    float inLevelDb = -100.0f;
    float outLevelDb = -100.0f;
    float inPeakHold = -100.0f;
    float outPeakHold = -100.0f;
    bool outClipped = false;

    float grDb = 0.0f;
    float plosiveGrDb = 0.0f;
    float breathGrDb = 0.0f;
    std::array<float, 5> resBandGrDb { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    float maxResGrDb = 0.0f;
    float levelerGainDb = 0.0f;

    // Summary bar peak-hold readouts
    float pkDeessGr = 0.0f;
    float pkResGr = 0.0f;
    float pkPlosGr = 0.0f;
    float pkBreathGr = 0.0f;

    // Waveform history ring (2.4 s window, 163 columns)
    std::array<SDVoiceAudioProcessor::WaveFrame, sd::bga::kWaveCols> waveHistory {};
    int waveHead = 0;
    double lastTimerMs = 0.0;
    double copyFeedbackRemainingMs = 0.0;
    double silentDurationMs = 0.0;
    int currentTimerHz = 60;

    // Cached module state
    bool monoOnState = false;
    bool plosiveOnState = true;
    bool breathOnState = true;
    bool deesserOnState = true;
    bool resOnState = true;
    bool presenceOnState = true;
    bool levelerOnState = true;
    bool dDeltaState = false;
    bool scListenState = false;
    bool rDeltaState = false;
    int auditionMode = 0; // 0=none, 1=SC, 2=D-Delta, 3=R-Delta
    float lastDeessSens = -1.0f;
    int lastDeessMode = -1;
    float lastMonoFreq = -1.0f;
    float lastResSharp = -1.0f;
    uint32_t lastModuleStateMask = 0xFFFFFFFFu;

    // Cached honeycomb cells & clickable rects
    std::array<sd::bga::HoneycombCellInfo, 7> hexCells {};
    juce::Rectangle<float> clipBadgeRect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SDVoiceAudioProcessorEditor)
};
