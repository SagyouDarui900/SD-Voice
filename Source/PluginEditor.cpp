#include "PluginEditor.h"
#include "BinaryData.h"

namespace
{
// Shared Y2K typefaces (review 2.8-(b)): one creation each,
// shared by the knob/button LookAndFeels and the editor's own
// drawn text. Function-local statics: created on first use
// (message thread) and never destroyed before shutdown.
juce::Typeface::Ptr sharedDisplayTypeface()
{
    static juce::Typeface::Ptr t = juce::Typeface::createSystemTypefaceFor (
        BinaryData::AudiowideRegular_ttf, BinaryData::AudiowideRegular_ttfSize);
    return t;
}

juce::Typeface::Ptr sharedMonoTypeface()
{
    static juce::Typeface::Ptr t = juce::Typeface::createSystemTypefaceFor (
        BinaryData::ShareTechMonoRegular_ttf, BinaryData::ShareTechMonoRegular_ttfSize);
    return t;
}
} // namespace

SDVoiceAudioProcessorEditor::KnobLookAndFeel::KnobLookAndFeel()
{
}

juce::Font SDVoiceAudioProcessorEditor::KnobLookAndFeel::getLabelFont (juce::Label& label)
{
    // Knob value box: mono Y2K face, sized to the box height
    // with the SD-series 10.5 px floor.
    const float h = juce::jmax (10.5f, static_cast<float> (label.getHeight()) * 0.85f);
    return juce::Font (juce::FontOptions (sharedMonoTypeface()).withHeight (h));
}

// Text-box layout (review 2.1 / 2.8-(d)): the box is 64 * sc
// wide and max(12, 12 * sc) high, centred below the 44 * sc
// rotary. The component is 64 * sc wide (see layoutControls),
// so the box fits inside it; the size is computed here from
// scaleFactor so setTextBoxStyle is called once (in setupKnob)
// instead of on every resize.
juce::Slider::SliderLayout SDVoiceAudioProcessorEditor::KnobLookAndFeel::getSliderLayout (juce::Slider& slider)
{
    juce::Slider::SliderLayout layout;
    const auto bounds = slider.getLocalBounds();
    const float sc = scaleFactor;
    const int tbW = static_cast<int> (std::round (64.0f * sc));
    const int tbH = std::max (12, static_cast<int> (std::round (12.0f * sc)));
    layout.textBoxBounds.setBounds ((bounds.getWidth() - tbW) / 2,
                                    bounds.getHeight() - tbH, tbW, tbH);
    // Rotary area: the 44 * sc square centred above the box.
    const int knobW = static_cast<int> (std::round (44.0f * sc));
    layout.sliderBounds.setBounds ((bounds.getWidth() - knobW) / 2, 0,
                                   knobW, bounds.getHeight() - tbH);
    return layout;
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
    // tick marker. The rotary is drawn as a 44 * sc square
    // centred in the 64 * sc-wide slider bounds (the extra width
    // is the value box, see getSliderLayout).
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
    const float side = std::min (static_cast<float> (width), static_cast<float> (height));
    const float kx = static_cast<float> (x) + (static_cast<float> (width) - side) * 0.5f;
    const float ky = static_cast<float> (y) + (static_cast<float> (height) - side) * 0.5f;
    sd::ui::drawKnob (g, juce::Rectangle<float> { kx, ky, side, side },
                      sliderPosProportional,
                      slider.isMouseOverOrDragging(), slider.isMouseButtonDown(),
                      slider.isEnabled(), bipolar, bipolarCenter, renderScale);
}

SDVoiceAudioProcessorEditor::ButtonLookAndFeel::ButtonLookAndFeel()
{
}

juce::Font SDVoiceAudioProcessorEditor::ButtonLookAndFeel::getComboBoxFont (juce::ComboBox& cb)
{
    return juce::Font (juce::FontOptions (sharedMonoTypeface()).withHeight (
        juce::jlimit (10.5f, 14.0f * scaleFactor, static_cast<float> (cb.getHeight()) * 0.68f)));
}

juce::Font SDVoiceAudioProcessorEditor::ButtonLookAndFeel::getPopupMenuFont()
{
    return juce::Font (juce::FontOptions (sharedMonoTypeface()).withHeight (13.0f * popupScale));
}

namespace
{
// Abbreviates a toggle-button label when the measured width
// does not fit the text rect (review 2.1): the map covers the
// labels known to overflow at the minimum editor size.
juce::String abbreviateToggleLabel (const juce::String& text)
{
    if (text == "Resonance") return "Res.";
    if (text == "Mono Low") return "Mono";
    if (text == "Presence") return "Pres.";
    return text;
}
} // namespace

void SDVoiceAudioProcessorEditor::ButtonLookAndFeel::drawToggleButton (
    juce::Graphics& g, juce::ToggleButton& button, bool shouldDrawButtonAsHighlighted, bool)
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
        // Active A/B text is dark brown on the accent fill
        // (review 2.4, 5.61:1 by the WCAG relative-luminance
        // formula); white on orange was ~2.3:1.
        g.setColour (p.textMain);
    }
    else
    {
        g.setColour (p.baseBg);
        g.fillRect (bounds);
        g.setColour (enabled ? p.mainAccent : p.borderLine);
        g.drawRect (bounds, sd::ui::kFrameLine);
        g.setColour (enabled ? p.textMain : p.textDisabled);
    }
    // Hover feedback (review 2.4): a low-alpha accent tint
    // over the face. Applied after the base fill so it tints
    // both the white face and the active accent fill.
    if (shouldDrawButtonAsHighlighted && enabled)
    {
        g.setColour (p.mainAccent.withAlpha (0.15f));
        g.fillRect (bounds);
        g.setColour (abSlot && on ? p.textMain : (enabled ? p.textMain : p.textDisabled));
    }
    const juce::Font buttonFont (juce::FontOptions (sharedDisplayTypeface())
        .withHeight (std::max (10.5f, 12.0f * sc)));
    g.setFont (buttonFont);
    // The text rect trims the triangle marker area on the right
    // (review 2.1): the marker is 9 * sc wide plus a 2 * sc gap.
    // A/B slot buttons have no marker, so they keep the full rect.
    auto textBounds = bounds;
    if (! abSlot)
    {
        const float trim = 9.0f * sc + 2.0f * sc;
        textBounds.removeFromRight (trim);
    }
    juce::String text = button.getButtonText();
    if (! abSlot && buttonFont.getStringWidthFloat (text) > textBounds.getWidth())
        text = abbreviateToggleLabel (text);
    g.drawText (text, textBounds, juce::Justification::centred, true);

    if (! abSlot)
    {
        // Top-right triangle marker (SD-series single-action /
        // state marker): right triangle in the corner pocket.
        const float m = 9.0f * sc;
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
    juce::Graphics& g, juce::Button& button, const juce::Colour&, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    const auto& p = sd::ui::kPalette;
    const auto bounds = button.getLocalBounds().toFloat();
    const float sc = juce::jmax (0.75f, bounds.getHeight() / 22.0f);
    g.setColour (shouldDrawButtonAsDown ? p.subDecor : p.baseBg);
    g.fillRect (bounds);
    // Hover feedback (review 2.4): a low-alpha accent tint over
    // the face, matching drawToggleButton.
    if (shouldDrawButtonAsHighlighted && button.isEnabled())
    {
        g.setColour (p.mainAccent.withAlpha (0.15f));
        g.fillRect (bounds);
    }
    g.setColour (p.mainAccent);
    g.drawRect (bounds, sd::ui::kFrameLine);
    // Single-action marker: filled triangle in the top-right
    // corner (SD-Blast RND pattern).
    if (static_cast<bool> (button.getProperties().getWithDefault ("singleAction", false)))
    {
        const float m = 9.0f * sc;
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
    g.setFont (juce::Font (juce::FontOptions (sharedDisplayTypeface())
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
    // Set once here (review 2.8-(d)): the scaled box rect is
    // computed by KnobLookAndFeel::getSliderLayout, so the style
    // is not re-applied on every resize. The 64 x 12 values are
    // placeholders; the layout override uses scaleFactor.
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 12);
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

// Resonance Advanced overlay panel (review 2.7-(a)): an
// in-editor modal panel (not a separate DialogWindow, to avoid
// host window-management and lifetime issues in a plugin
// editor) with 10 linear sliders (5 bands x centre shift +
// threshold trim). The band labels carry the mapping, including
// the bridge-band min() notes (review 2.7-(b)); this also
// resolves 3.5-(5) (the centre frequencies are adjustable from
// the editor). Base size 560 x 320; resized() scales the layout
// from the panel's own size.
class ResonanceAdvancedPanel : public juce::Component
{
public:
    ResonanceAdvancedPanel (juce::AudioProcessorValueTreeState& apvts,
                            std::function<void()> onClose)
        : closeCallback (std::move (onClose))
    {
        setVisible (false);
        titleLabel.setText ("Resonance Advanced", juce::dontSendNotification);
        titleLabel.setFont (juce::Font (juce::FontOptions (sharedDisplayTypeface()).withHeight (15.0f)));
        titleLabel.setColour (juce::Label::textColourId, sd::ui::kPalette.textMain);
        addAndMakeVisible (titleLabel);
        noteLabel.setText ("Centre shift +/-12 st and threshold trim +/-12 dB per band.\n"
                           "Bands 2 and 4 are bridge bands: their caps use min() of the adjacent amounts.",
                           juce::dontSendNotification);
        noteLabel.setFont (juce::Font (juce::FontOptions (sharedMonoTypeface()).withHeight (10.5f)));
        noteLabel.setColour (juce::Label::textColourId, sd::ui::kPalette.textMain);
        addAndMakeVisible (noteLabel);

        static const char* kBandNames[5] = {
            "Band 1 · 350 Hz", "Band 2 · 800 Hz (bridge)", "Band 3 · 1.8 kHz",
            "Band 4 · 4 kHz (bridge)", "Band 5 · 11 kHz"
        };
        const juce::String freqIds[5] = {
            SDVoiceAudioProcessor::paramResBand1FreqSemitones,
            SDVoiceAudioProcessor::paramResBand2FreqSemitones,
            SDVoiceAudioProcessor::paramResBand3FreqSemitones,
            SDVoiceAudioProcessor::paramResBand4FreqSemitones,
            SDVoiceAudioProcessor::paramResBand5FreqSemitones
        };
        const juce::String trimIds[5] = {
            SDVoiceAudioProcessor::paramResBand1ThresholdTrim,
            SDVoiceAudioProcessor::paramResBand2ThresholdTrim,
            SDVoiceAudioProcessor::paramResBand3ThresholdTrim,
            SDVoiceAudioProcessor::paramResBand4ThresholdTrim,
            SDVoiceAudioProcessor::paramResBand5ThresholdTrim
        };
        for (int b = 0; b < 5; ++b)
        {
            auto& row = rows[static_cast<size_t> (b)];
            row.bandLabel.setText (kBandNames[b], juce::dontSendNotification);
            row.bandLabel.setFont (juce::Font (juce::FontOptions (sharedMonoTypeface()).withHeight (11.0f)));
            row.bandLabel.setColour (juce::Label::textColourId, sd::ui::kPalette.textMain);
            addAndMakeVisible (row.bandLabel);
            row.shiftCaption.setText ("Shift", juce::dontSendNotification);
            row.shiftCaption.setFont (juce::Font (juce::FontOptions (sharedMonoTypeface()).withHeight (10.5f)));
            row.shiftCaption.setColour (juce::Label::textColourId, sd::ui::kPalette.textMain);
            addAndMakeVisible (row.shiftCaption);
            row.trimCaption.setText ("Trim", juce::dontSendNotification);
            row.trimCaption.setFont (juce::Font (juce::FontOptions (sharedMonoTypeface()).withHeight (10.5f)));
            row.trimCaption.setColour (juce::Label::textColourId, sd::ui::kPalette.textMain);
            addAndMakeVisible (row.trimCaption);
            for (auto* s : { &row.freqSlider, &row.trimSlider })
            {
                s->setSliderStyle (juce::Slider::LinearHorizontal);
                s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 16);
                addAndMakeVisible (s);
            }
            // Sliders carry their parameter ID as component ID
            // (spec 6, like the main knobs); the editor test
            // checks double-click return against the parameter
            // default for every slider.
            row.freqSlider.setComponentID (freqIds[static_cast<size_t> (b)]);
            row.trimSlider.setComponentID (trimIds[static_cast<size_t> (b)]);
            row.freqSlider.setTooltip ("Centre-frequency shift for this band, -12..+12 semitones (0 = the default centre).");
            row.trimSlider.setTooltip ("Threshold trim for this band, -12..+12 dB (0 = the shared Resonance Threshold).");
            row.freqAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                apvts, freqIds[b], row.freqSlider);
            row.trimAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                apvts, trimIds[b], row.trimSlider);
        }

        closeButton.setButtonText ("Close");
        closeButton.onClick = [this] { if (closeCallback) closeCallback(); };
        addAndMakeVisible (closeButton);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = sd::ui::kPalette;
        g.fillAll (p.baseBg);
        g.setColour (p.mainAccent);
        g.drawRect (getLocalBounds(), 2);
    }

    void resized() override
    {
        const float sc = std::min (static_cast<float> (getWidth()) / 560.0f,
                                   static_cast<float> (getHeight()) / 320.0f);
        const float pad = 12.0f * sc;
        titleLabel.setBounds (static_cast<int> (pad), static_cast<int> (8.0f * sc),
                              static_cast<int> (300.0f * sc), static_cast<int> (22.0f * sc));
        noteLabel.setBounds (static_cast<int> (pad), static_cast<int> (32.0f * sc),
                             static_cast<int> (536.0f * sc), static_cast<int> (28.0f * sc));
        const float rowH = 40.0f * sc;
        const float rowGap = 6.0f * sc;
        float y = 68.0f * sc;
        for (int b = 0; b < 5; ++b)
        {
            auto& row = rows[static_cast<size_t> (b)];
            const int yi = static_cast<int> (y);
            const int hi = static_cast<int> (rowH);
            row.bandLabel.setBounds (static_cast<int> (pad), yi,
                                     static_cast<int> (150.0f * sc), hi);
            row.shiftCaption.setBounds (static_cast<int> (170.0f * sc), yi,
                                        static_cast<int> (36.0f * sc), hi);
            row.freqSlider.setBounds (static_cast<int> (206.0f * sc), yi,
                                      static_cast<int> (150.0f * sc), hi);
            row.trimCaption.setBounds (static_cast<int> (366.0f * sc), yi,
                                       static_cast<int> (36.0f * sc), hi);
            row.trimSlider.setBounds (static_cast<int> (402.0f * sc), yi,
                                      static_cast<int> (150.0f * sc), hi);
            y += rowH + rowGap;
        }
        closeButton.setBounds (static_cast<int> (static_cast<float> (getWidth()) - pad - 80.0f * sc),
                               static_cast<int> (static_cast<float> (getHeight()) - 34.0f * sc),
                               static_cast<int> (80.0f * sc), static_cast<int> (24.0f * sc));
    }

private:
    struct BandRow
    {
        juce::Label bandLabel;
        juce::Label shiftCaption;
        juce::Slider freqSlider;
        juce::Label trimCaption;
        juce::Slider trimSlider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> freqAttach;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> trimAttach;
    };
    std::array<BandRow, 5> rows;
    juce::Label titleLabel;
    juce::Label noteLabel;
    juce::TextButton closeButton;
    std::function<void()> closeCallback;
};

SDVoiceAudioProcessorEditor::SDVoiceAudioProcessorEditor (SDVoiceAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), tooltipWindow (this)
{
    // Y2K faces (SD-EQ pattern): Audiowide for display text,
    // ShareTechMono for values and labels. The ButtonLookAndFeel
    // is also the editor's LookAndFeel so combo boxes and popup
    // menus inherit the mono face. The typefaces themselves are
    // shared single instances (review 2.8-(b)).
    setLookAndFeel (&buttonLookAndFeel);

    setSize (720, 560);
    setResizable (true, true);
    setResizeLimits (540, 420, 1440, 1120);
    getConstrainer()->setFixedAspectRatio (720.0 / 560.0);

    auto& apvts = audioProcessor.getAPVTS();

    for (int i = 0; i < SDVoiceAudioProcessor::getNumPresets(); ++i)
        presetBox.addItem (SDVoiceAudioProcessor::getPresetName (i), i + 1);
    // Custom is one past the last preset (review 2.7-(f)):
    // getNumPresets() + 1, not a hardcoded id.
    presetBox.addItem ("Custom", SDVoiceAudioProcessor::getNumPresets() + 1);
    presetBox.setItemEnabled (SDVoiceAudioProcessor::getNumPresets() + 1, false);
    const int initialPreset = audioProcessor.getSavedPresetIndex();
    presetBox.setSelectedId (initialPreset >= 0 ? initialPreset + 1
                                                : SDVoiceAudioProcessor::getNumPresets() + 1,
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
        // Apply the slot state to the dimming immediately instead
        // of waiting for the next timer tick (review 2.7-(g)).
        updateModuleStates();
        repaint();
    };
    abBButton.onClick = [this]
    {
        audioProcessor.selectABSlot (1);
        abAButton.setToggleState (false, juce::dontSendNotification);
        abBButton.setToggleState (true, juce::dontSendNotification);
        abCopyButton.setButtonText ("Copy B>A");
        updateModuleStates();
        repaint();
    };
    abCopyButton.getProperties().set ("singleAction", true);
    abCopyButton.setLookAndFeel (&buttonLookAndFeel);
    abCopyButton.onClick = [this]
    {
        audioProcessor.copyCurrentToOtherAB();
        // "Copied!" feedback for ~700 ms (review 2.7-(g)); the
        // timer counts it down and restores the Copy text.
        abCopyButton.setButtonText ("Copied!");
        copyFeedbackTicks = 21;
    };
    addAndMakeVisible (abCopyButton);

    // Resonance Advanced panel (review 2.7-(a)): opened from
    // the OUTPUT section button below; hidden until then.
    resAdvButton.setLookAndFeel (&buttonLookAndFeel);
    resAdvButton.onClick = [this]
    {
        resAdvPanel->setVisible (true);
        resAdvPanel->toFront (true);
    };
    addAndMakeVisible (resAdvButton);
    resAdvPanel = std::make_unique<ResonanceAdvancedPanel> (apvts, [this]
    {
        resAdvPanel->setVisible (false);
    });
    addChildComponent (resAdvPanel.get());

    // Sync A/B button appearance immediately so opening the editor
    // never flashes both slots unselected for the first timer tick.
    const int initActive = audioProcessor.getAbActiveSlot();
    abAButton.setToggleState (initActive == 0, juce::dontSendNotification);
    abBButton.setToggleState (initActive == 1, juce::dontSendNotification);
    abCopyButton.setButtonText (initActive == 0 ? "Copy A>B" : "Copy B>A");

    // PDC badge (review 2.2): hidden until a lookahead latency
    // is active; the timer sets the "PDC 3ms" / "PDC 5ms" text.
    // The mono Y2K font is set in layoutControls (it scales).
    pdcBadge.setJustificationType (juce::Justification::centred);
    pdcBadge.setColour (juce::Label::backgroundColourId, sd::ui::kPalette.subDecor);
    pdcBadge.setColour (juce::Label::outlineColourId, sd::ui::kPalette.mainAccent);
    pdcBadge.setColour (juce::Label::textColourId, sd::ui::kPalette.textMain);
    pdcBadge.setTooltip ("Plugin Delay Compensation: the lookahead latency reported to the host.");
    pdcBadge.setVisible (false);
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
    // The two Delta buttons are renamed (review 2.7-(d)) so it is
    // visible which module each belongs to.
    deltaButton.setButtonText ("D-Delta");
    deesserListenButton.setButtonText ("SC Listen");
    deesserButton.setButtonText ("Deesser");
    resonanceButton.setButtonText ("Resonance");
    resDeltaButton.setButtonText ("R-Delta");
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

    // Tooltips (review 2.7-(e)): shown by the TooltipWindow
    // member. The resonance knobs carry the band mapping; the
    // bridge bands use min() of the adjacent amounts.
    deesserSensitivityKnob.setTooltip ("Deesser Sensitivity: sibilance HF/broadband ratio threshold, 0-100% (default 40%).");
    deesserMaxReductionKnob.setTooltip ("Deesser Max Reduction: deepest de-esser cut, 0-12 dB.");
    deesserListenButton.setTooltip ("SC Listen: monitor the de-esser HPF output (delay-aligned with the processed output) to dial in Deesser Freq.");
    deltaButton.setTooltip ("D-Delta: listen to the de-esser stage-internal removed component only (filter input - output).");
    resDeltaButton.setTooltip ("R-Delta: listen to the removed resonances only (de-esser output - resonance output).");
    resLowKnob.setTooltip ("Resonance Low Amount: bands 1 (350 Hz) and 2 (800 Hz bridge, min of Low/Mid).");
    resMidKnob.setTooltip ("Resonance Mid Amount: bands 2 (800 Hz bridge, min of Low/Mid), 3 (1.8 kHz) and 4 (4 kHz bridge, min of Mid/High).");
    resHighKnob.setTooltip ("Resonance High Amount: bands 4 (4 kHz bridge, min of Mid/High) and 5 (11 kHz).");
    resSharpnessKnob.setTooltip ("Resonance Sharpness (Q): detector and EQ bandwidth, 1.0-4.0. Higher Q narrows the bands.");
    resThresholdKnob.setTooltip ("Resonance Threshold: band/broadband ratio that starts reduction, -30-0 dB.");
    resMaxReductionKnob.setTooltip ("Resonance Max Reduction: deepest per-band cut, 0-12 dB. The serial sum is capped at this value (no centre exceeds it).");
    resReleaseKnob.setTooltip ("Resonance Release: GR fall time, 30-400 ms.");
    levelerMaxCorrectionKnob.setTooltip ("Leveler Max Correction: leveler gain range, 0-6 dB.");
    levelerSpillKnob.setTooltip ("Leveler Spill: below this level the leveler holds its gain instead of tracking.");
    lookaheadBox.setTooltip ("Deesser Lookahead: discrete Off / 3 ms / 5 ms delay shared by the de-esser and the breath gain. Shared with Breath: the box stays enabled while Breath is on.");

    // Audition exclusivity lives in the processor now (review
    // 3.1): the editor no longer turns the other toggles off
    // itself, so host automation and the generic editor get the
    // same behaviour.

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
    resAdvButton.setLookAndFeel (nullptr);
}

juce::Font SDVoiceAudioProcessorEditor::displayFont (float height) const
{
    return juce::Font (juce::FontOptions (sharedDisplayTypeface()).withHeight (height));
}

juce::Font SDVoiceAudioProcessorEditor::monoFont (float height) const
{
    return juce::Font (juce::FontOptions (sharedMonoTypeface()).withHeight (height));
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
    // The lookahead delay line is shared by the de-esser and the
    // breath gain (review 2.7-(c)): the box stays enabled while
    // either module is on.
    lookaheadBox.setEnabled (deesserOn || breathOn);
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
    levelerOnState = levelerOn;
    return true;
}

void SDVoiceAudioProcessorEditor::timerCallback()
{
    // Meter values changed this tick (repaint the meter rects
    // only, review 2.8-(a)); module state changes need a full
    // repaint because the section headers and dimming change.
    bool metersChanged = false;
    bool modulesChanged = false;
    auto updateVal = [&metersChanged] (float& dst, float src)
    {
        if (std::abs (dst - src) > 1e-4f)
        {
            dst = src;
            metersChanged = true;
        }
    };
    // IN / OUT peak hold with decay (review 2.6): the held value
    // follows the latest block peak upward immediately and decays
    // at ~12 dB/s (0.4 dB per 30 Hz tick) otherwise, so short
    // transients stay visible for more than one tick.
    auto updatePeak = [&metersChanged] (float& dst, float src)
    {
        const float held = std::max (src, dst - 0.4f);
        const float next = std::max (-100.0f, held);
        if (std::abs (dst - next) > 1e-4f)
        {
            dst = next;
            metersChanged = true;
        }
    };

    const float rawOutPeak = audioProcessor.getOutPeakDb();
    updatePeak (inLevelDb, audioProcessor.getInPeakDb());
    updatePeak (outLevelDb, rawOutPeak);
    // OUT clip latch (review 2.6): above 0 dBFS lights "CLIP"
    // for ~1.5 s (45 ticks at 30 Hz).
    if (rawOutPeak > 0.0f)
    {
        if (outClipHoldTicks != 45)
            metersChanged = true;
        outClipHoldTicks = 45;
    }
    else if (outClipHoldTicks > 0)
    {
        --outClipHoldTicks;
        metersChanged = true;
    }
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
    const int wantedId = saved >= 0 ? saved + 1 : SDVoiceAudioProcessor::getNumPresets() + 1;
    if (presetBox.getSelectedId() != wantedId)
        presetBox.setSelectedId (wantedId, juce::dontSendNotification);

    const int active = audioProcessor.getAbActiveSlot();
    if (abAButton.getToggleState() != (active == 0))
        abAButton.setToggleState (active == 0, juce::dontSendNotification);
    if (abBButton.getToggleState() != (active == 1))
        abBButton.setToggleState (active == 1, juce::dontSendNotification);
    // The normal Copy text sync is skipped while the "Copied!"
    // feedback is showing (review 2.7-(g)).
    if (copyFeedbackTicks > 0)
    {
        if (--copyFeedbackTicks == 0)
            abCopyButton.setButtonText (active == 0 ? "Copy A>B" : "Copy B>A");
    }
    else
    {
        const juce::String wantedCopy = active == 0 ? "Copy A>B" : "Copy B>A";
        if (abCopyButton.getButtonText() != wantedCopy)
            abCopyButton.setButtonText (wantedCopy);
    }

    // PDC badge (review 2.2): visible only with a lookahead
    // latency, showing the actual compensation in ms.
    const int latency = audioProcessor.getLatencySamples();
    const bool pdc = latency > 0;
    if (pdcBadge.isVisible() != pdc)
        pdcBadge.setVisible (pdc);
    if (pdc)
    {
        const int ms = static_cast<int> (std::round (
            static_cast<double> (latency) / audioProcessor.getSampleRate() * 1000.0));
        const juce::String wantedText = "PDC " + juce::String (ms) + "ms";
        if (pdcBadge.getText() != wantedText)
            pdcBadge.setText (wantedText, juce::dontSendNotification);
    }

    if (updateModuleStates())
        modulesChanged = true;

    if (modulesChanged)
    {
        repaint();
    }
    else if (metersChanged)
    {
        // Repaint the meter areas only: the sidebar meters and
        // filter-bank strip, and the leveler meter in TONE &
        // LEVEL. Everything else in paint() is static.
        const float sc = std::min (static_cast<float> (getWidth()) / 720.0f,
                                   static_cast<float> (getHeight()) / 560.0f);
        const float sidebarW = sd::ui::kSidebarW * sc;
        repaint (juce::Rectangle<int> (0, static_cast<int> (100.0f * sc),
                                       static_cast<int> (sidebarW),
                                       static_cast<int> (386.0f * sc)));
        const float mainX = sidebarW + 8.0f * sc;
        const float mx = mainX + kLevMeterX * sc;
        const float my = (kSectionY[4] + 29.0f) * sc;
        const float mw = kLevMeterW * sc;
        const float mh = 32.0f * sc;
        repaint (juce::Rectangle<int> (static_cast<int> (mx - 12.0f * sc),
                                       static_cast<int> (my - 13.0f * sc),
                                       static_cast<int> (mw + 24.0f * sc),
                                       static_cast<int> (mh + 38.0f * sc)));
    }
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
    // Sidebar text is dark brown on the orange sidebar (review
    // 2.4, 6.08:1 by the WCAG relative-luminance formula); white
    // on orange was ~2.2:1. Meter bar fills stay white on the
    // dark bar background, and the rosette stays white.
    g.setColour (p.textMain);
    g.setFont (displayFont (guardedFontSize (26.0f, sc)));
    g.drawText ("SD-Voice", 10.0f * sc, 10.0f * sc, sidebarW - 20.0f * sc, 34.0f * sc,
                juce::Justification::centredLeft, true);
    g.setFont (monoFont (guardedFontSize (12.0f, sc)));
    g.drawText ("v0.2.1", 10.0f * sc, 44.0f * sc, sidebarW - 20.0f * sc, 18.0f * sc,
                juce::Justification::centredLeft, true);
    g.drawText ("SD-Audio", 10.0f * sc, 62.0f * sc, sidebarW - 20.0f * sc, 18.0f * sc,
                juce::Justification::centredLeft, true);

    // Sidebar meters: In / Out levels (-40..0 dBFS), then the GR
    // meters on their dedicated 0..-12 dB scale (spec 6):
    // de-esser, the five resonance bands, plosive and breath.
    // Below them, the filter-bank level strip shows the per-band
    // detector level (-60..0 dBFS) for the same 5 bands.
    // IN / OUT use a peak hold with decay (see timerCallback);
    // the label row carries the numeric dB readout, right
    // aligned (review 2.6). GR meters fill in 3 zones: 0-4 dB
    // white, 4-8 dB grMid, 8-12 dB grHigh.
    auto meterBar = [&] (float y, const juce::String& label, float db, float minDb, float maxDb,
                         bool grZones, bool showNumeric)
    {
        const float x = 10.0f * sc;
        const float bw = sidebarW - 20.0f * sc;
        const float bh = 10.0f * sc;
        const juce::Font labelFont = monoFont (guardedFontSize (11.0f, sc));
        g.setColour (p.textMain);
        g.setFont (labelFont);
        g.drawText (label, x, y, bw, 14.0f * sc, juce::Justification::centredLeft, true);
        if (showNumeric)
        {
            const juce::String num = juce::String::formatted ("%.1f", sd::ui::zeroRounded (db));
            g.drawText (num, x, y, bw, 14.0f * sc, juce::Justification::centredRight, true);
        }
        g.setColour (p.postFill);
        g.fillRect (x, y + 15.0f * sc, bw, bh);
        const float frac = juce::jlimit (0.0f, 1.0f, (db - minDb) / (maxDb - minDb));
        if (grZones)
        {
            // Segmented fill: each zone fills up to the current
            // GR (zone boundaries at 4 and 8 dB of the meter
            // scale, derived from minDb / maxDb).
            const float z1 = (4.0f - minDb) / (maxDb - minDb);
            const float z2 = (8.0f - minDb) / (maxDb - minDb);
            const float seg1 = juce::jlimit (0.0f, z1, frac);
            const float seg2 = juce::jlimit (0.0f, z2 - z1, frac - z1);
            const float seg3 = juce::jlimit (0.0f, 1.0f - z2, frac - z2);
            g.setColour (p.textInverted);
            g.fillRect (x, y + 15.0f * sc, bw * seg1, bh);
            g.setColour (p.grMid);
            g.fillRect (x + bw * z1, y + 15.0f * sc, bw * seg2, bh);
            g.setColour (p.grHigh);
            g.fillRect (x + bw * z2, y + 15.0f * sc, bw * seg3, bh);
        }
        else
        {
            g.setColour (p.textInverted);
            g.fillRect (x, y + 15.0f * sc, bw * frac, bh);
        }
    };
    meterBar (100.0f * sc, "IN Pre", inLevelDb, -40.0f, 0.0f, false, true);
    // While the clip latch holds, "CLIP" replaces the OUT numeric
    // readout in the same row (review 2.6).
    meterBar (140.0f * sc, "OUT", outLevelDb, -40.0f, 0.0f, false, outClipHoldTicks == 0);
    // OUT clip latch (review 2.6): "CLIP" in grHigh, right
    // aligned in the OUT label row, while the latch holds.
    if (outClipHoldTicks > 0)
    {
        g.setColour (p.grHigh);
        g.setFont (monoFont (guardedFontSize (11.0f, sc)));
        g.drawText ("CLIP", 10.0f * sc, 140.0f * sc, sidebarW - 20.0f * sc, 14.0f * sc,
                    juce::Justification::centredRight, true);
    }
    // GR meters fill left-to-right as attenuation increases (0 dB = empty, 12 dB GR = full).
    meterBar (180.0f * sc, "DE-ESS GR", grDb, 0.0f, 12.0f, true, false);
    meterBar (212.0f * sc, "RES 350 GR", resBandGrDb[0], 0.0f, 12.0f, true, false);
    meterBar (242.0f * sc, "RES 800 GR", resBandGrDb[1], 0.0f, 12.0f, true, false);
    meterBar (272.0f * sc, "RES 1.8K GR", resBandGrDb[2], 0.0f, 12.0f, true, false);
    meterBar (302.0f * sc, "RES 4K GR", resBandGrDb[3], 0.0f, 12.0f, true, false);
    meterBar (332.0f * sc, "RES 11K GR", resBandGrDb[4], 0.0f, 12.0f, true, false);
    meterBar (368.0f * sc, "PLOSIVE GR", plosiveGrDb, 0.0f, 12.0f, true, false);
    meterBar (398.0f * sc, "BREATH GR", breathGrDb, 0.0f, 12.0f, true, false);

    // Filter-bank level strip (5 vertical bars, -60..0 dBFS):
    // the same detector bands as the GR meters, so a band that
    // is loud but not reducing is visible too. Base layout:
    // title 432, bars 448..472, Hz labels 474..486; the rosette
    // below is centred at 522 with radius 9 (review 1.2), clear
    // of the 474-486 label band.
    {
        const float stripX = 10.0f * sc;
        const float stripW = sidebarW - 20.0f * sc;
        const float barTop = 448.0f * sc;
        const float barH = 24.0f * sc;
        const float gap = 4.0f * sc;
        const float barW = (stripW - 4.0f * gap) / 5.0f;
        g.setColour (p.textMain);
        g.setFont (monoFont (guardedFontSize (11.0f, sc)));
        g.drawText ("RES LEVEL", stripX, 432.0f * sc, stripW, 14.0f * sc,
                    juce::Justification::centredLeft, true);
        static const char* kBandHz[5] = { "350", "800", "1.8k", "4k", "11k" };
        for (int b = 0; b < 5; ++b)
        {
            const float bx = stripX + static_cast<float> (b) * (barW + gap);
            g.setColour (p.postFill);
            g.fillRect (bx, barTop, barW, barH);
            const float frac = juce::jlimit (0.0f, 1.0f,
                (resBandLevelDb[static_cast<size_t> (b)] + 60.0f) / 60.0f);
            g.setColour (p.textInverted);
            g.fillRect (bx, barTop + barH * (1.0f - frac), barW, barH * frac);
            g.setColour (p.textMain);
            g.setFont (monoFont (guardedFontSize (10.5f, sc)));
            // Widened rect (review 2.1): "1.8k" measures 22.7 px
            // at 10.5 px and overflowed the old 22.2 px rect at
            // sc = 0.75. Height has the 12 px floor.
            g.drawText (kBandHz[b], bx - 4.0f * sc, 474.0f * sc, barW + 8.0f * sc,
                        std::max (12.0f * sc, 12.0f),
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

    // Section headers (band height has the 13 px floor, review
    // 2.1: at sc = 0.75 the 14 * sc band would be 10.5 px, the
    // same as the font floor).
    const float mainX = sidebarW + 8.0f * sc;
    const float mainW = w - mainX - 8.0f * sc;
    const juce::Font sectionFont = displayFont (guardedFontSize (13.0f, sc));
    const float headerH = std::max (14.0f * sc, 13.0f);
    drawSectionHeader (g, { mainX, kSectionY[0] * sc, mainW, headerH }, "INPUT", sectionFont, sc);
    drawSectionHeader (g, { mainX, kSectionY[1] * sc, mainW, headerH }, "TRANSIENT", sectionFont, sc, dimTransient);
    drawSectionHeader (g, { mainX, kSectionY[2] * sc, mainW, headerH }, "DE-ESSER", sectionFont, sc, dimDeesser);
    drawSectionHeader (g, { mainX, kSectionY[3] * sc, mainW, headerH }, "RESONANCE", sectionFont, sc, dimResonance);
    drawSectionHeader (g, { mainX, kSectionY[4] * sc, mainW, headerH }, "TONE & LEVEL", sectionFont, sc, dimToneLevel);
    drawSectionHeader (g, { mainX, kSectionY[5] * sc, mainW, headerH }, "OUTPUT", sectionFont, sc);

    // Leveler bipolar correction meter (-6..0..+6 dB) in
    // TONE & LEVEL: a vertical bar whose fill grows from the
    // centre tick, with a numeric readout below. The meter sits
    // clear of the section header (review 1.3): my = 403, so
    // "+6" (390-402) clears the 374-388 header band and the
    // numeric (448-460) ends exactly at the next header (460).
    // The fill and +/-6 text dim on the leveler alone
    // (!levelerOn), not on dimToneLevel (which also covers
    // Presence).
    {
        const float mx = mainX + kLevMeterX * sc;
        const float my = (kSectionY[4] + 29.0f) * sc;
        const float mw = kLevMeterW * sc;
        const float mh = 32.0f * sc;
        const bool levOff = ! levelerOnState;
        g.setColour (p.borderLine);
        g.fillRect (mx, my, mw, mh);
        const float centreY = my + mh * 0.5f;
        const float clamped = juce::jlimit (-6.0f, 6.0f, levelerGainDb);
        const float fillH = std::abs (clamped) / 6.0f * (mh * 0.5f);
        g.setColour (levOff ? p.borderLine : p.mainAccent);
        if (clamped >= 0.0f)
            g.fillRect (mx, centreY - fillH, mw, fillH);
        else
            g.fillRect (mx, centreY, mw, fillH);
        g.setColour (p.textMain);
        g.fillRect (mx - 2.0f * sc, centreY - 0.75f * sc, mw + 4.0f * sc, 1.5f * sc);
        g.setFont (monoFont (guardedFontSize (10.5f, sc)));
        g.setColour (levOff ? p.textDisabled : p.textMain);
        g.drawText ("+6", mx - 6.0f * sc, my - 13.0f * sc, mw + 12.0f * sc, 12.0f * sc,
                    juce::Justification::centred, true);
        g.drawText ("-6", mx - 6.0f * sc, my + mh + 1.0f * sc, mw + 12.0f * sc, 12.0f * sc,
                    juce::Justification::centred, true);
        const float shown = sd::ui::zeroRounded (levelerGainDb);
        // "%+.0f" below sc = 0.9 (review 1.3): "%+.1f" does not
        // fit the 21 px rect at the minimum size.
        const juce::String numText = sc >= 0.9f
            ? juce::String::formatted ("%+.1f", shown)
            : juce::String::formatted ("%+.0f", shown);
        g.drawText (numText,
                    mx - 6.0f * sc, my + mh + 13.0f * sc, mw + 12.0f * sc, 12.0f * sc,
                    juce::Justification::centred, true);
    }

    // Knob labels. A label is abbreviated only when the measured
    // width (real font advances) exceeds its rect (review 2.1):
    // the rect starts exactly at the component bottom (no
    // overlap with the value box) and is 76 * sc wide (the
    // 64 * sc component plus 6 * sc each side).
    g.setColour (p.textMain);
    const juce::Font knobLabelFont = monoFont (guardedFontSize (11.0f, sc));
    g.setFont (knobLabelFont);
    auto label = [&] (juce::Component& c, const juce::String& t)
    {
        const float lx = static_cast<float> (c.getX()) - 6.0f * sc;
        const float lw = static_cast<float> (c.getWidth()) + 12.0f * sc;
        juce::String text = t;
        if (knobLabelFont.getStringWidthFloat (text) > lw)
        {
            // Known long labels and their short forms (measured
            // ShareTechMono advances at 10.5 px: "Thresh" 34.0,
            // "Output" 34.0, "MaxRed" 34.0, "MaxCor" 34.0,
            // "Str" 17.0, "In Gain" 39.7, "Mono Fq" 39.7).
            if (text == "Threshold") text = "Thresh";
            else if (text == "Output Gain") text = "Output";
            else if (text == "Max Red.") text = "MaxRed";
            else if (text == "Max Corr.") text = "MaxCor";
            else if (text == "Strength") text = "Str";
            else if (text == "Input Gain") text = "In Gain";
            else if (text == "Mono Freq") text = "Mono Fq";
        }
        g.setColour (c.isEnabled() ? p.textMain : p.textDisabled);
        g.drawText (text, static_cast<int> (lx),
                    static_cast<int> (c.getY() + c.getHeight()),
                    static_cast<int> (lw),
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
    // Rosette centre 522, radius 9 (review 1.2): the filter-bank
    // level strip occupies the sidebar down to y=486, so the
    // decoration shrinks and moves down to keep clearance (top
    // outer edge ~495.9, bottom ~548.1 at sc = 1.0). The earlier
    // centre-510 position left no margin below the strip.
    sd::ui::addRosette7 (rosetteFillPath, rosetteStrokePath,
                         sidebarW * 0.5f, 522.0f * sc, 9.0f * sc, 2.0f * sc);
    rosetteStrokeW = sd::ui::strokeWidth (sd::ui::kLineSub, sc);

    // Scale factors for the combo-box / popup-menu fonts
    // (review 2.8-(c)).
    buttonLookAndFeel.scaleFactor = sc;
    buttonLookAndFeel.popupScale = sc;

    layoutControls (sc);

    // Centre the Resonance Advanced panel over the editor
    // (review 2.7-(a)); it stays hidden until opened.
    if (resAdvPanel != nullptr)
    {
        const int pw = static_cast<int> (560.0f * sc);
        const int ph = static_cast<int> (320.0f * sc);
        resAdvPanel->setBounds ((getWidth() - pw) / 2, (getHeight() - ph) / 2, pw, ph);
    }
}

void SDVoiceAudioProcessorEditor::layoutControls (float sc)
{
    const float sidebarW = sd::ui::kSidebarW * sc;
    const float mainX = sidebarW + 8.0f * sc;
    const float mainW = static_cast<float> (getWidth()) - mainX - 8.0f * sc;
    const float knobSize = 44.0f * sc;
    // Knob component height: rotary + value box, whose height is
    // max(12, 12 * sc) (review 2.1).
    const float knobH = knobSize + std::max (12.0f * sc, 12.0f);
    const float rowY = 15.0f * sc;             // knob row offset in a section
    const float toggleW = 84.0f * sc;
    const float toggleH = 20.0f * sc;

    // The knob LookAndFeel needs the scale before the knobs are
    // positioned (getSliderLayout uses it).
    knobLookAndFeel.scaleFactor = sc;

    presetBox.setBounds (static_cast<int> (mainX), static_cast<int> (4.0f * sc),
                         static_cast<int> (200.0f * sc), static_cast<int> (22.0f * sc));
    abAButton.setBounds (static_cast<int> (mainX + 208.0f * sc), static_cast<int> (4.0f * sc),
                         static_cast<int> (30.0f * sc), static_cast<int> (22.0f * sc));
    abBButton.setBounds (static_cast<int> (mainX + 242.0f * sc), static_cast<int> (4.0f * sc),
                         static_cast<int> (30.0f * sc), static_cast<int> (22.0f * sc));
    abCopyButton.setBounds (static_cast<int> (mainX + 278.0f * sc), static_cast<int> (4.0f * sc),
                            static_cast<int> (84.0f * sc), static_cast<int> (22.0f * sc));
    // PDC badge (review 2.2): 64 * sc wide, mono Y2K font at the
    // current scale.
    pdcBadge.setBounds (static_cast<int> (mainX + 370.0f * sc), static_cast<int> (4.0f * sc),
                        static_cast<int> (64.0f * sc), static_cast<int> (22.0f * sc));
    pdcBadge.setFont (monoFont (guardedFontSize (11.0f, sc)));

    // Knob components are 64 * sc wide (review 2.1): the rotary
    // stays 44 * sc and centred, the 64 * sc value box fits
    // inside the component. x is the rotary's left edge; the
    // component extends 10 * sc each side, so rotary centres do
    // not move.
    auto knob = [&] (juce::Slider& s, float x, float y)
    {
        s.setBounds (static_cast<int> (x - 10.0f * sc), static_cast<int> (y),
                     static_cast<int> (64.0f * sc), static_cast<int> (knobH));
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

    // DE-ESSER (review 2.7-(c)): the Deesser toggle moves to the
    // left-top (like the other sections), the 4 knobs shift
    // right, and the control column splits into lookahead /
    // D-Delta (left) and mode / SC Listen (right).
    {
        const float y = kSectionY[2] * sc + rowY;
        toggle (deesserButton, mainX + 8.0f * sc, y);
        knob (deesserFreqKnob, mainX + 100.0f * sc, y);
        knob (deesserSensitivityKnob, mainX + 160.0f * sc, y);
        knob (deesserMaxReductionKnob, mainX + 220.0f * sc, y);
        knob (deesserReleaseKnob, mainX + 280.0f * sc, y);
        lookaheadBox.setBounds (static_cast<int> (mainX + 336.0f * sc), static_cast<int> (y),
                                static_cast<int> (100.0f * sc), static_cast<int> (toggleH));
        deltaButton.setBounds (static_cast<int> (mainX + 336.0f * sc), static_cast<int> (y + 24.0f * sc),
                               static_cast<int> (100.0f * sc), static_cast<int> (toggleH));
        deesserModeBox.setBounds (static_cast<int> (mainX + 444.0f * sc), static_cast<int> (y),
                                  static_cast<int> (96.0f * sc), static_cast<int> (toggleH));
        deesserListenButton.setBounds (static_cast<int> (mainX + 444.0f * sc), static_cast<int> (y + 24.0f * sc),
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

    // OUTPUT: Mix + Output Gain knobs, and the Resonance
    // Advanced button in the section's free area (review
    // 2.7-(a)).
    {
        const float y = kSectionY[5] * sc + rowY;
        knob (mixKnob, mainX + 8.0f * sc, y);
        knob (outputGainKnob, mainX + 68.0f * sc, y);
        resAdvButton.setBounds (static_cast<int> (mainX + 140.0f * sc), static_cast<int> (y),
                                static_cast<int> (170.0f * sc), static_cast<int> (toggleH));
    }
}
