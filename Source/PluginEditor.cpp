#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
#include <vector>

namespace
{
juce::Typeface::Ptr sharedDisplayTypeface()
{
    static juce::Typeface::Ptr t = juce::Typeface::createSystemTypefaceFor (
        BinaryData::AudiowideRegular_ttf, BinaryData::AudiowideRegular_ttfSize);
    return t;
}

// Share Tech Mono (Regular only) embedded as BinaryData (review §2,
// plan B). The previous bold came from the OS default fonts, which is
// why the UI looked heavy-handed; the embedded face is the intended
// Y2K look. Regular has no bold weight, so heights are raised by
// 0.5 pt to keep small labels legible (revisit on the real machine;
// plan A would swap the face instead).
constexpr float kShareTechMonoSizeBump = 0.5f;

juce::Typeface::Ptr sharedMonoTypeface()
{
    static juce::Typeface::Ptr t = juce::Typeface::createSystemTypefaceFor (
        BinaryData::ShareTechMonoRegular_ttf, BinaryData::ShareTechMonoRegular_ttfSize);
    return t;
}

juce::Font makeMonoBold (float height)
{
    return juce::Font (juce::FontOptions (sharedMonoTypeface())
        .withHeight (height + kShareTechMonoSizeBump));
}

juce::Font makeUiBold (float height)
{
    return juce::Font (juce::FontOptions (sharedMonoTypeface())
        .withHeight (height + kShareTechMonoSizeBump));
}

sd::bga::ValueFormat knobValueFormat (const juce::String& paramId) noexcept
{
    if (paramId == SDVoiceAudioProcessor::paramInputGain
        || paramId == SDVoiceAudioProcessor::paramPresenceGain
        || paramId == SDVoiceAudioProcessor::paramOutputGain)
        return sd::bga::ValueFormat::Db1Signed;
    if (paramId == SDVoiceAudioProcessor::paramDeesserFreq
        || paramId == SDVoiceAudioProcessor::paramPresenceFreq)
        return sd::bga::ValueFormat::FreqHzK;
    if (paramId == SDVoiceAudioProcessor::paramMonoLowFreq)
        return sd::bga::ValueFormat::HzInt;
    if (paramId == SDVoiceAudioProcessor::paramDeesserRelease
        || paramId == SDVoiceAudioProcessor::paramResonanceRelease)
        return sd::bga::ValueFormat::MsInt;
    if (paramId == SDVoiceAudioProcessor::paramResonanceThreshold
        || paramId == SDVoiceAudioProcessor::paramLevelerSpill)
        return sd::bga::ValueFormat::Db0;
    if (paramId == SDVoiceAudioProcessor::paramMix)
        return sd::bga::ValueFormat::Percent0;
    if (paramId == SDVoiceAudioProcessor::paramResonanceSharpness)
        return sd::bga::ValueFormat::Q1;
    if (paramId == SDVoiceAudioProcessor::paramDeesserMaxReduction
        || paramId == SDVoiceAudioProcessor::paramResonanceMaxReduction
        || paramId == SDVoiceAudioProcessor::paramLevelerMaxCorrection)
        return sd::bga::ValueFormat::Db1;
    return sd::bga::ValueFormat::Percent1;
}

void setupKnob (juce::Slider& s, const juce::String& paramId)
{
    s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    s.setRotaryParameters (sd::bga::kKnobStartAngle, sd::bga::kKnobEndAngle, true);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 50, 16);
    s.setMouseDragSensitivity (130);
    s.setComponentID (paramId);
}

std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
attachKnob (juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId,
            juce::Slider& knob, bool applyCompactFormat = true)
{
    auto attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        apvts, paramId, knob);
    if (auto* param = apvts.getParameter (paramId))
        knob.setDoubleClickReturnValue (
            true, param->convertFrom0to1 (param->getDefaultValue()));
    // SliderAttachment's constructor overwrites textFromValueFunction and
    // valueFromTextFunction with param.getText / getValueForText. Re-install
    // our compact BGA formatter and flexible parser AFTER creating it.
    if (applyCompactFormat)
    {
        const auto fmt = knobValueFormat (paramId);
        knob.textFromValueFunction = [fmt] (double v)
        {
            return sd::bga::formatCompactValue (v, fmt);
        };
        knob.valueFromTextFunction = [&knob] (const juce::String& text)
        {
            double v = 0.0;
            if (sd::bga::tryParseCompactValue (text, v))
                return v;
            return knob.getValue(); // invalid entry keeps the current value
        };
        knob.updateText();
    }
    return attachment;
}

void setupFlatButton (juce::Button& b, bool isToggle = false)
{
    b.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    if (isToggle)
        b.getProperties().set ("flatToggle", true);
}

void drawOutlinedLogo (juce::Graphics& g, float x, float y, float sc)
{
    const auto& p = sd::bga::kPalette;
    const juce::Font font (juce::FontOptions (sharedDisplayTypeface()).withHeight (20.0f * sc));
    juce::GlyphArrangement ga;
    ga.addLineOfText (font, "SD-VOICE", x, y + 18.0f * sc);
    juce::Path logoPath;
    ga.createPath (logoPath);
    g.setColour (p.accent);
    g.strokePath (logoPath, juce::PathStrokeType (std::max (2.0f, 3.6f * sc),
                                                    juce::PathStrokeType::mitered));
    g.setColour (p.bgBase);
    g.fillPath (logoPath);
}

void drawInlineGrBar (juce::Graphics& g, float x, float y, float w, float h,
                      float grDb, juce::Colour fillCol, float sc,
                      const juce::Font& monoF, float valW, bool showUnit)
{
    const auto& p = sd::bga::kPalette;
    const float border = std::max (0.8f, 1.0f * sc);
    g.setColour (p.dimBg);
    g.fillRect (x, y, w, h);
    const float frac = juce::jlimit (0.0f, 1.0f, grDb / 12.0f);
    if (frac > 0.005f)
    {
        g.setColour (fillCol);
        g.fillRect (x, y, w * frac, h);
    }
    g.setColour (p.inkBlack);
    g.drawRect (x, y, w, h, border);

    const float v = sd::bga::zeroRounded (std::max (0.0f, grDb));
    const juce::String txt = "-" + juce::String (v, 1) + (showUnit ? " dB" : "");
    g.setColour (p.inkBlack);
    g.setFont (monoF);
    g.drawText (txt, juce::Rectangle<float> (x + w + 3.0f * sc, y - 3.0f * sc, valW, h + 6.0f * sc),
                juce::Justification::centredRight, false);
}
} // namespace

// ---------------------------------------------------------------------------
// BgaKnobLookAndFeel
// ---------------------------------------------------------------------------
SDVoiceAudioProcessorEditor::BgaKnobLookAndFeel::BgaKnobLookAndFeel()
{
    const auto& p = sd::bga::kPalette;
    // CRITICAL: LookAndFeel_V4 defaults to dark-theme white text! Explicitly
    // set light-theme colours so knob value boxes and direct-edit TextEditors
    // are always crisp dark ink on white.
    setColour (juce::Slider::textBoxTextColourId, p.inkBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, p.bgBase);
    setColour (juce::Slider::textBoxOutlineColourId, p.lineMuted);
    setColour (juce::Slider::textBoxHighlightColourId, p.accent4);
    setColour (juce::Label::textColourId, p.inkBlack);
    setColour (juce::Label::backgroundColourId, p.bgBase);
    setColour (juce::Label::outlineColourId, p.lineMuted);
    setColour (juce::Label::textWhenEditingColourId, p.inkBlack);
    setColour (juce::Label::backgroundWhenEditingColourId, p.accent4);
    setColour (juce::Label::outlineWhenEditingColourId, p.inkBlack);
    setColour (juce::TextEditor::textColourId, p.inkBlack);
    setColour (juce::TextEditor::backgroundColourId, p.accent4);
    setColour (juce::TextEditor::outlineColourId, p.inkBlack);
    setColour (juce::TextEditor::focusedOutlineColourId, p.accent);
    setColour (juce::TextEditor::highlightColourId, p.accent3);
    setColour (juce::TextEditor::highlightedTextColourId, p.inkBlack);
    setColour (juce::CaretComponent::caretColourId, p.inkBlack);
}

juce::Font SDVoiceAudioProcessorEditor::BgaKnobLookAndFeel::getLabelFont (juce::Label& label)
{
    const float h = sd::bga::fontPx (9.8f, scaleFactor);
    juce::ignoreUnused (label);
    return makeMonoBold (h);
}

juce::Slider::SliderLayout SDVoiceAudioProcessorEditor::BgaKnobLookAndFeel::getSliderLayout (
    juce::Slider& slider)
{
    juce::Slider::SliderLayout layout;
    const auto bounds = slider.getLocalBounds();
    if (slider.getSliderStyle() != juce::Slider::RotaryVerticalDrag)
        return juce::LookAndFeel_V4::getSliderLayout (slider);

    const float sc = scaleFactor;
    const int tbW = std::min (bounds.getWidth(), std::max (38, static_cast<int> (std::round (50.0f * sc))));
    const int tbH = std::max (13, static_cast<int> (std::round (16.0f * sc)));
    const int rotaryH = std::max (16, bounds.getHeight() - tbH - static_cast<int> (std::round (2.0f * sc)));
    const int rotaryW = std::min (bounds.getWidth(), static_cast<int> (std::round (42.0f * sc)));

    layout.sliderBounds.setBounds ((bounds.getWidth() - rotaryW) / 2, 0, rotaryW, rotaryH);
    layout.textBoxBounds.setBounds ((bounds.getWidth() - tbW) / 2, bounds.getHeight() - tbH, tbW, tbH);
    return layout;
}

void SDVoiceAudioProcessorEditor::BgaKnobLookAndFeel::drawRotarySlider (
    juce::Graphics& g, int x, int y, int width, int height,
    float sliderPosProportional, float, float, juce::Slider& slider)
{
    const float renderScale = juce::jmax (1.0f,
        juce::Component::getApproximateScaleFactorForComponent (&slider));
    const auto id = slider.getComponentID();
    const bool bipolar = id == SDVoiceAudioProcessor::paramInputGain
        || id == SDVoiceAudioProcessor::paramPresenceGain
        || id == SDVoiceAudioProcessor::paramOutputGain;
    const float bipolarCenter = (id == SDVoiceAudioProcessor::paramOutputGain)
        ? (24.0f / 36.0f) : 0.5f;

    const float side = std::min (static_cast<float> (width), static_cast<float> (height));
    const float kx = static_cast<float> (x) + (static_cast<float> (width) - side) * 0.5f;
    const float ky = static_cast<float> (y) + (static_cast<float> (height) - side) * 0.5f;

    sd::bga::drawRotaryKnob (g, { kx, ky, side, side },
                             sliderPosProportional,
                             slider.isMouseOverOrDragging(),
                             slider.isMouseButtonDown(),
                             slider.isEnabled(),
                             bipolar, bipolarCenter, renderScale);
}

void SDVoiceAudioProcessorEditor::BgaKnobLookAndFeel::drawLinearSlider (
    juce::Graphics& g, int x, int y, int width, int height,
    float sliderPos, float, float,
    const juce::Slider::SliderStyle, juce::Slider& slider)
{
    const auto& p = sd::bga::kPalette;
    const float trackH = std::max (4.0f, 6.0f * scaleFactor);
    const float ty = static_cast<float> (y) + (static_cast<float> (height) - trackH) * 0.5f;
    const float fx = static_cast<float> (x);
    const float fw = static_cast<float> (width);

    // Track background
    g.setColour (p.dimBg);
    g.fillRect (fx, ty, fw, trackH);
    // Centre 0 marker
    const float midX = fx + fw * 0.5f;
    g.setColour (p.lineMuted);
    g.fillRect (midX - 0.5f, ty - 2.0f, 1.0f, trackH + 4.0f);
    // Active bar from centre to thumb
    const float clampedPos = juce::jlimit (fx, fx + fw, sliderPos);
    const float fillX = std::min (midX, clampedPos);
    const float fillW = std::abs (clampedPos - midX);
    g.setColour (slider.isEnabled() ? p.accent : p.lineMuted);
    g.fillRect (fillX, ty, fillW, trackH);
    // Track border
    g.setColour (slider.isEnabled() ? p.inkBlack : p.lineMuted);
    g.drawRect (fx, ty, fw, trackH, 1.0f);

    // Square flat thumb
    const float thumbW = std::max (6.0f, 8.0f * scaleFactor);
    const float thumbH = std::max (12.0f, 14.0f * scaleFactor);
    const float tx = clampedPos - thumbW * 0.5f;
    const float thY = static_cast<float> (y) + (static_cast<float> (height) - thumbH) * 0.5f;
    g.setColour (slider.isEnabled() ? p.inkBlack : p.lineMuted);
    g.fillRect (tx, thY, thumbW, thumbH);
    g.setColour (slider.isEnabled() ? p.accent : p.dimBg);
    g.drawRect (tx, thY, thumbW, thumbH, 1.0f);
}

// ---------------------------------------------------------------------------
// BgaButtonLookAndFeel (zero withAlpha fills)
// ---------------------------------------------------------------------------
SDVoiceAudioProcessorEditor::BgaButtonLookAndFeel::BgaButtonLookAndFeel()
{
    const auto& p = sd::bga::kPalette;
    setColour (juce::Slider::textBoxTextColourId, p.inkBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, p.bgBase);
    setColour (juce::Slider::textBoxOutlineColourId, p.lineMuted);
    setColour (juce::Slider::textBoxHighlightColourId, p.accent4);
    setColour (juce::TextEditor::highlightedTextColourId, p.inkBlack);
    setColour (juce::ComboBox::backgroundColourId, p.bgBase);
    setColour (juce::ComboBox::textColourId, p.inkBlack);
    setColour (juce::ComboBox::outlineColourId, p.inkBlack);
    setColour (juce::ComboBox::arrowColourId, p.inkBlack);
    setColour (juce::PopupMenu::backgroundColourId, p.bgBase);
    setColour (juce::PopupMenu::textColourId, p.inkBlack);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, p.accent);
    setColour (juce::PopupMenu::highlightedTextColourId, p.inkBlack);
}

void SDVoiceAudioProcessorEditor::BgaButtonLookAndFeel::drawToggleButton (
    juce::Graphics& g, juce::ToggleButton& button,
    bool shouldDrawButtonAsHighlighted, bool)
{
    const auto& p = sd::bga::kPalette;
    const auto bounds = button.getLocalBounds().toFloat();
    const bool on = button.getToggleState();
    const bool enabled = button.isEnabled();
    const bool isAud = static_cast<bool> (button.getProperties().getWithDefault ("auditionBtn", false));
    const bool isAb = static_cast<bool> (button.getProperties().getWithDefault ("abSlot", false));

    juce::Colour bg = p.bgBase;
    juce::Colour fg = p.inkBlack;
    juce::Colour border = p.inkBlack;

    if (! enabled)
    {
        bg = p.dimBg;
        fg = p.textMuted;
        border = p.lineMuted;
    }
    else if (on)
    {
        if (isAud)
        {
            bg = p.inkBlack;
            fg = p.accent;
            border = p.inkBlack;
        }
        else
        {
            bg = p.accent;
            fg = p.inkBlack;
            border = p.inkBlack;
        }
    }
    else if (shouldDrawButtonAsHighlighted)
    {
        border = p.accent;
    }

    g.setColour (bg);
    g.fillRect (bounds);
    g.setColour (border);
    g.drawRect (bounds, 1.0f);

    const float baseH = isAb ? 11.0f : 9.8f;
    const auto font = isAb
        ? juce::Font (juce::FontOptions (sharedDisplayTypeface()).withHeight (sd::bga::fontPx (baseH, scaleFactor)))
        : makeUiBold (sd::bga::fontPx (baseH, scaleFactor));
    g.setFont (font);
    g.setColour (fg);
    g.drawFittedText (button.getButtonText(), button.getLocalBounds().reduced (2, 0),
                      juce::Justification::centred, 1, 0.88f);
}

void SDVoiceAudioProcessorEditor::BgaButtonLookAndFeel::drawButtonBackground (
    juce::Graphics& g, juce::Button& button, const juce::Colour&,
    bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    const auto& p = sd::bga::kPalette;
    const auto bounds = button.getLocalBounds().toFloat();
    const bool enabled = button.isEnabled();
    const bool activeOn = static_cast<bool> (button.getProperties().getWithDefault ("activeOn", false));

    juce::Colour bg = p.bgBase;
    juce::Colour border = p.inkBlack;

    if (! enabled)
    {
        bg = p.dimBg;
        border = p.lineMuted;
    }
    else if (activeOn || shouldDrawButtonAsDown)
    {
        bg = p.accent;
        border = p.inkBlack;
    }
    else if (shouldDrawButtonAsHighlighted)
    {
        border = p.accent;
    }

    g.setColour (bg);
    g.fillRect (bounds);
    g.setColour (border);
    g.drawRect (bounds, 1.0f);
}

void SDVoiceAudioProcessorEditor::BgaButtonLookAndFeel::drawButtonText (
    juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    const auto& p = sd::bga::kPalette;
    const bool enabled = button.isEnabled();
    g.setColour (enabled ? p.inkBlack : p.textMuted);
    g.setFont (makeUiBold (sd::bga::fontPx (9.8f, scaleFactor)));
    g.drawFittedText (button.getButtonText(), button.getLocalBounds().reduced (2, 0),
                      juce::Justification::centred, 1, 0.88f);
}

void SDVoiceAudioProcessorEditor::BgaButtonLookAndFeel::drawComboBox (
    juce::Graphics& g, int width, int height, bool,
    int, int, int, int, juce::ComboBox& box)
{
    const auto& p = sd::bga::kPalette;
    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f,
                                                static_cast<float> (width),
                                                static_cast<float> (height));
    const bool enabled = box.isEnabled();
    const bool hovered = box.isMouseOver (true);

    g.setColour (enabled ? p.bgBase : p.dimBg);
    g.fillRect (bounds);
    g.setColour (! enabled ? p.lineMuted : (hovered ? p.accent : p.inkBlack));
    g.drawRect (bounds, 1.0f);

    // Small crisp downward triangle arrow on the right
    const float aw = 5.0f * scaleFactor;
    const float ah = 3.5f * scaleFactor;
    const float ax = static_cast<float> (width) - aw - 4.0f * scaleFactor;
    const float ay = (static_cast<float> (height) - ah) * 0.5f;
    juce::Path tri;
    tri.startNewSubPath (ax, ay);
    tri.lineTo (ax + aw, ay);
    tri.lineTo (ax + aw * 0.5f, ay + ah);
    tri.closeSubPath();
    g.setColour (enabled ? p.inkBlack : p.textMuted);
    g.fillPath (tri);
}

void SDVoiceAudioProcessorEditor::BgaButtonLookAndFeel::positionComboBoxText (
    juce::ComboBox& box, juce::Label& label)
{
    const int arrowSpace = std::max (10, static_cast<int> (std::round (13.0f * scaleFactor)));
    label.setBounds (3, 1, std::max (4, box.getWidth() - arrowSpace - 2), std::max (4, box.getHeight() - 2));
    label.setFont (getComboBoxFont (box));
    label.setMinimumHorizontalScale (0.75f);
}

juce::Font SDVoiceAudioProcessorEditor::BgaButtonLookAndFeel::getComboBoxFont (juce::ComboBox& cb)
{
    const float h = sd::bga::fontPx (cb.getHeight() > 19.0f * scaleFactor ? 10.6f : 9.8f, scaleFactor);
    return makeUiBold (h);
}

juce::Font SDVoiceAudioProcessorEditor::BgaButtonLookAndFeel::getPopupMenuFont()
{
    return makeUiBold (std::max (10.0f, 11.5f * popupScale));
}

void SDVoiceAudioProcessorEditor::BgaButtonLookAndFeel::drawPopupMenuBackground (
    juce::Graphics& g, int width, int height)
{
    const auto& p = sd::bga::kPalette;
    g.fillAll (p.bgBase);
    g.setColour (p.inkBlack);
    g.drawRect (0, 0, width, height, 1);
}

void SDVoiceAudioProcessorEditor::BgaButtonLookAndFeel::drawPopupMenuItem (
    juce::Graphics& g, const juce::Rectangle<int>& area,
    bool isSeparator, bool isActive, bool isHighlighted,
    bool isTicked, bool,
    const juce::String& text, const juce::String&,
    const juce::Drawable*, const juce::Colour*)
{
    const auto& p = sd::bga::kPalette;
    if (isSeparator)
    {
        g.setColour (p.lineMuted);
        g.fillRect (area.getX() + 4, area.getCentreY(), area.getWidth() - 8, 1);
        return;
    }

    if (isHighlighted && isActive)
    {
        g.setColour (p.accent);
        g.fillRect (area);
    }
    else if (isTicked)
    {
        g.setColour (p.accent4);
        g.fillRect (area);
    }
    else
    {
        g.setColour (p.bgBase);
        g.fillRect (area);
    }

    g.setColour (! isActive ? p.textMuted : p.inkBlack);
    g.setFont (getPopupMenuFont());
    g.drawText (text, area.reduced (8, 0), juce::Justification::centredLeft, true);
}

// ---------------------------------------------------------------------------
// ResonanceAdvancedPanel (modal overlay, double frame 2px #141414 + 2px #FF8C00)
// All labels ASCII-only. All 10 sliders remain child components even when
// hidden so Tests/ProcessorTest.cpp counts 32 sliders with default return.
// ---------------------------------------------------------------------------
class ResonanceAdvancedPanel : public juce::Component
{
public:
    ResonanceAdvancedPanel (juce::AudioProcessorValueTreeState& apvtsRef,
                            juce::LookAndFeel& knobLaf,
                            juce::LookAndFeel& btnLaf,
                            std::function<void()> onClose)
        : apvts (apvtsRef), closeCallback (std::move (onClose))
    {
        setVisible (false);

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
        static const char* kGroupNotes[5] = {
            "LOW", "BRIDGE min(L,M)", "MID", "BRIDGE min(M,H)", "HIGH"
        };
        static constexpr float kBaseCenters[5] = { 350.0f, 800.0f, 1800.0f, 4000.0f, 11000.0f };

        for (int b = 0; b < 5; ++b)
        {
            auto& row = rows[static_cast<size_t> (b)];
            row.baseFreqHz = kBaseCenters[b];
            row.bandTitle = "BAND " + juce::String (b + 1) + " (" + juce::String (static_cast<int> (kBaseCenters[b])) + " Hz)";
            row.groupNote = kGroupNotes[b];

            row.freqSlider.setSliderStyle (juce::Slider::LinearHorizontal);
            row.freqSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            row.freqSlider.setComponentID (freqIds[b]);
            row.freqSlider.setLookAndFeel (&knobLaf);
            row.freqSlider.setTooltip ("Centre-frequency shift for this band (-12.0..+12.0 st).");
            row.freqSlider.onValueChange = [this] { repaint(); };
            addAndMakeVisible (row.freqSlider);

            row.trimSlider.setSliderStyle (juce::Slider::LinearHorizontal);
            row.trimSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            row.trimSlider.setComponentID (trimIds[b]);
            row.trimSlider.setLookAndFeel (&knobLaf);
            row.trimSlider.setTooltip ("Threshold trim for this band (-12.0..+12.0 dB).");
            row.trimSlider.onValueChange = [this] { repaint(); };
            addAndMakeVisible (row.trimSlider);

            row.freqAttach = attachKnob (apvts, freqIds[b], row.freqSlider, false);
            row.trimAttach = attachKnob (apvts, trimIds[b], row.trimSlider, false);
        }

        resetButton.setButtonText ("RESET ALL");
        resetButton.setLookAndFeel (&btnLaf);
        setupFlatButton (resetButton);
        resetButton.onClick = [this]
        {
            // One gesture block for the whole reset (review P2-1):
            // same procedure as applyParamsInOneGesture() in
            // PluginProcessor.cpp, so the host records a single
            // Undo step instead of up to 10.
            std::vector<juce::RangedAudioParameter*> changed;
            for (int b = 0; b < 5; ++b)
            {
                auto& row = rows[static_cast<size_t> (b)];
                if (auto* pf = apvts.getParameter (row.freqSlider.getComponentID()))
                    if (std::abs (pf->getValue() - pf->getDefaultValue()) > 1e-7f)
                        changed.push_back (pf);
                if (auto* pt = apvts.getParameter (row.trimSlider.getComponentID()))
                    if (std::abs (pt->getValue() - pt->getDefaultValue()) > 1e-7f)
                        changed.push_back (pt);
            }
            for (auto* p : changed)
                p->beginChangeGesture();
            for (auto* p : changed)
                p->setValueNotifyingHost (p->getDefaultValue());
            for (auto* p : changed)
                p->endChangeGesture();
            repaint();
        };
        addAndMakeVisible (resetButton);

        closeButton.setButtonText ("CLOSE");
        closeButton.getProperties().set ("activeOn", true);
        closeButton.setLookAndFeel (&btnLaf);
        setupFlatButton (closeButton);
        closeButton.onClick = [this] { if (closeCallback) closeCallback(); };
        addAndMakeVisible (closeButton);
    }

    ~ResonanceAdvancedPanel() override
    {
        for (auto& row : rows)
        {
            row.freqSlider.setLookAndFeel (nullptr);
            row.trimSlider.setLookAndFeel (nullptr);
        }
        resetButton.setLookAndFeel (nullptr);
        closeButton.setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = sd::bga::kPalette;
        const float w = static_cast<float> (getWidth());
        const float h = static_cast<float> (getHeight());
        const float sc = std::min (w / 744.0f, h / 446.0f);

        // White background + outer 2px #141414 + inner 2px #FF8C00
        g.fillAll (p.bgBase);
        g.setColour (p.inkBlack);
        g.drawRect (0.0f, 0.0f, w, h, std::max (1.5f, 2.0f * sc));
        const float inset = 4.0f * sc;
        g.setColour (p.accent);
        g.drawRect (inset, inset, w - inset * 2.0f, h - inset * 2.0f, std::max (1.5f, 2.0f * sc));

        // Header strip
        const float hdrX = 18.0f * sc;
        const float hdrY = 16.0f * sc;
        const float hdrW = w - hdrX * 2.0f;
        const float hdrH = 28.0f * sc;
        g.setColour (p.inkBlack);
        g.fillRect (hdrX, hdrY, hdrW, hdrH);
        g.setColour (p.bgBase);
        g.setFont (makeMonoBold (sd::bga::fontPx (10.2f, sc)));
        g.drawText ("RESONANCE ADVANCED // 5-BAND FREQ SHIFT & THRESHOLD TRIM (10 PARAMS)",
                    juce::Rectangle<float> (hdrX + 10.0f * sc, hdrY, hdrW - 180.0f * sc, hdrH),
                    juce::Justification::centredLeft, true);

        // 5 band rows
        const float rowsTop = 56.0f * sc;
        const float rowsBot = h - 38.0f * sc;
        const float rowH = (rowsBot - rowsTop) / 5.0f;

        const auto dispF = juce::Font (juce::FontOptions (sharedDisplayTypeface()).withHeight (sd::bga::fontPx (11.5f, sc)));
        const auto monoF = makeMonoBold (sd::bga::fontPx (9.8f, sc));
        const auto microF = makeUiBold (sd::bga::fontPx (9.2f, sc));

        for (int b = 0; b < 5; ++b)
        {
            const auto& row = rows[static_cast<size_t> (b)];
            const float ry = rowsTop + static_cast<float> (b) * rowH;

            if (b < 4)
            {
                g.setColour (p.lineMuted);
                g.fillRect (hdrX, ry + rowH - 1.0f, hdrW, 1.0f);
            }

            // Left info column
            g.setColour (p.inkBlack);
            g.setFont (dispF);
            g.drawText (row.bandTitle, juce::Rectangle<float> (hdrX + 4.0f * sc, ry + 8.0f * sc, 184.0f * sc, 16.0f * sc),
                        juce::Justification::centredLeft, false);

            const float shiftSt = static_cast<float> (row.freqSlider.getValue());
            const float effHz = juce::jlimit (20.0f, 22000.0f, row.baseFreqHz * std::pow (2.0f, shiftSt / 12.0f));
            const juce::String effText = juce::String (static_cast<int> (row.baseFreqHz))
                + " -> " + juce::String (static_cast<int> (std::round (effHz))) + " Hz";
            g.setColour (p.accent);
            g.setFont (monoF);
            g.drawText (effText, juce::Rectangle<float> (hdrX + 4.0f * sc, ry + 26.0f * sc, 184.0f * sc, 14.0f * sc),
                        juce::Justification::centredLeft, false);

            g.setColour (p.textSub);
            g.setFont (microF);
            g.drawText (row.groupNote, juce::Rectangle<float> (hdrX + 4.0f * sc, ry + 42.0f * sc, 184.0f * sc, 14.0f * sc),
                        juce::Justification::centredLeft, false);

            // Slider headers & formatted readouts
            const float sCol1X = hdrX + 206.0f * sc;
            const float sCol2X = hdrX + 462.0f * sc;
            const float sColW = 240.0f * sc;
            const float capY = ry + 12.0f * sc;
            const float trimDb = static_cast<float> (row.trimSlider.getValue());

            g.setColour (p.inkBlack);
            g.setFont (monoF);
            g.drawText ("Freq Shift (st)", juce::Rectangle<float> (sCol1X, capY, sColW * 0.65f, 16.0f * sc),
                        juce::Justification::centredLeft, false);
            g.drawText (sd::bga::formatCompactValue (shiftSt, sd::bga::ValueFormat::SemitonesSigned),
                        juce::Rectangle<float> (sCol1X, capY, sColW, 16.0f * sc),
                        juce::Justification::centredRight, false);

            g.drawText ("Threshold Trim (dB)", juce::Rectangle<float> (sCol2X, capY, sColW * 0.68f, 16.0f * sc),
                        juce::Justification::centredLeft, false);
            g.drawText (sd::bga::formatCompactValue (trimDb, sd::bga::ValueFormat::Db1Signed),
                        juce::Rectangle<float> (sCol2X, capY, sColW, 16.0f * sc),
                        juce::Justification::centredRight, false);
        }

        // Footer
        g.setColour (p.lineMuted);
        g.fillRect (hdrX, h - 32.0f * sc, hdrW, 1.0f);
        g.setColour (p.textSub);
        g.setFont (microF);
        g.drawText ("BASE CENTERS: 350 / 800 / 1800 / 4000 / 11000 Hz (800 = min(Low,Mid), 4k = min(Mid,High))",
                    juce::Rectangle<float> (hdrX, h - 28.0f * sc, hdrW * 0.65f, 18.0f * sc),
                    juce::Justification::centredLeft, true);
        g.drawText ("SHIFT: -12.0..+12.0 st (0.5) / TRIM: -12.0..+12.0 dB (0.1)",
                    juce::Rectangle<float> (hdrX, h - 28.0f * sc, hdrW, 18.0f * sc),
                    juce::Justification::centredRight, true);
    }

    void resized() override
    {
        const float w = static_cast<float> (getWidth());
        const float h = static_cast<float> (getHeight());
        const float sc = std::min (w / 744.0f, h / 446.0f);
        const float hdrX = 18.0f * sc;
        const float hdrY = 16.0f * sc;
        const float hdrW = w - hdrX * 2.0f;

        resetButton.setBounds (static_cast<int> (hdrX + hdrW - 144.0f * sc),
                               static_cast<int> (hdrY + 3.0f * sc),
                               static_cast<int> (74.0f * sc),
                               static_cast<int> (22.0f * sc));
        closeButton.setBounds (static_cast<int> (hdrX + hdrW - 64.0f * sc),
                               static_cast<int> (hdrY + 3.0f * sc),
                               static_cast<int> (56.0f * sc),
                               static_cast<int> (22.0f * sc));

        const float rowsTop = 56.0f * sc;
        const float rowsBot = h - 38.0f * sc;
        const float rowH = (rowsBot - rowsTop) / 5.0f;
        const float sCol1X = hdrX + 206.0f * sc;
        const float sCol2X = hdrX + 462.0f * sc;
        const float sColW = 240.0f * sc;

        for (int b = 0; b < 5; ++b)
        {
            auto& row = rows[static_cast<size_t> (b)];
            const float ry = rowsTop + static_cast<float> (b) * rowH;
            row.freqSlider.setBounds (static_cast<int> (sCol1X),
                                      static_cast<int> (ry + 30.0f * sc),
                                      static_cast<int> (sColW),
                                      static_cast<int> (22.0f * sc));
            row.trimSlider.setBounds (static_cast<int> (sCol2X),
                                      static_cast<int> (ry + 30.0f * sc),
                                      static_cast<int> (sColW),
                                      static_cast<int> (22.0f * sc));
        }
    }

private:
    struct BandRow
    {
        float baseFreqHz = 1000.0f;
        juce::String bandTitle;
        juce::String groupNote;
        juce::Slider freqSlider;
        juce::Slider trimSlider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> freqAttach;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> trimAttach;
    };

    juce::AudioProcessorValueTreeState& apvts;
    std::array<BandRow, 5> rows;
    juce::TextButton resetButton;
    juce::TextButton closeButton;
    std::function<void()> closeCallback;
};

// ---------------------------------------------------------------------------
// SDVoiceAudioProcessorEditor
// ---------------------------------------------------------------------------
SDVoiceAudioProcessorEditor::SDVoiceAudioProcessorEditor (SDVoiceAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), tooltipWindow (this)
{
    setLookAndFeel (&buttonLookAndFeel);

    setSize (800, 520);
    setResizable (true, true);
    setResizeLimits (720, 468, 1600, 1040);
    getConstrainer()->setFixedAspectRatio (800.0 / 520.0);

    auto& apvts = audioProcessor.getAPVTS();

    // Presets (Custom ID = getNumPresets() + 1)
    for (int i = 0; i < SDVoiceAudioProcessor::getNumPresets(); ++i)
        presetBox.addItem (SDVoiceAudioProcessor::getPresetName (i), i + 1);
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

    // A/B ToggleButtons + Copy A>B / B>A
    for (auto* b : { &abAButton, &abBButton })
    {
        b->setClickingTogglesState (false);
        b->getProperties().set ("abSlot", true);
        b->setLookAndFeel (&buttonLookAndFeel);
        setupFlatButton (*b, true);
        addAndMakeVisible (b);
    }
    abAButton.onClick = [this]
    {
        audioProcessor.selectABSlot (0);
        abAButton.setToggleState (true, juce::dontSendNotification);
        abBButton.setToggleState (false, juce::dontSendNotification);
        if (copyFeedbackRemainingMs <= 0.0)
            abCopyButton.setButtonText ("Copy A>B");
        updateModuleStates();
        repaint();
    };
    abBButton.onClick = [this]
    {
        audioProcessor.selectABSlot (1);
        abAButton.setToggleState (false, juce::dontSendNotification);
        abBButton.setToggleState (true, juce::dontSendNotification);
        if (copyFeedbackRemainingMs <= 0.0)
            abCopyButton.setButtonText ("Copy B>A");
        updateModuleStates();
        repaint();
    };
    abCopyButton.setLookAndFeel (&buttonLookAndFeel);
    setupFlatButton (abCopyButton);
    abCopyButton.onClick = [this]
    {
        audioProcessor.copyCurrentToOtherAB();
        abCopyButton.setButtonText ("COPIED");
        copyFeedbackRemainingMs = 600.0;
    };
    addAndMakeVisible (abCopyButton);

    const int initActive = audioProcessor.getAbActiveSlot();
    abAButton.setToggleState (initActive == 0, juce::dontSendNotification);
    abBButton.setToggleState (initActive == 1, juce::dontSendNotification);
    abCopyButton.setButtonText (initActive == 0 ? "Copy A>B" : "Copy B>A");

    // PDC Badge (always visible!)
    pdcBadge.setJustificationType (juce::Justification::centred);
    pdcBadge.setTooltip ("Plugin Delay Compensation: lookahead latency reported to the host.");
    pdcBadge.setVisible (true);
    addAndMakeVisible (pdcBadge);
    updatePdcBadge();

    // RES ADV. button + inline ADV. (10) button + modal panel
    resAdvButton.setLookAndFeel (&buttonLookAndFeel);
    setupFlatButton (resAdvButton);
    resAdvButton.onClick = [this]
    {
        setAdvModalOpen (! resAdvPanel->isVisible());
    };
    addAndMakeVisible (resAdvButton);

    advInlineButton.setLookAndFeel (&buttonLookAndFeel);
    setupFlatButton (advInlineButton);
    advInlineButton.onClick = [this]
    {
        setAdvModalOpen (! resAdvPanel->isVisible());
    };
    addAndMakeVisible (advInlineButton);

    resAdvPanel = std::make_unique<ResonanceAdvancedPanel> (
        apvts, knobLookAndFeel, buttonLookAndFeel,
        [this] { setAdvModalOpen (false); });
    addChildComponent (resAdvPanel.get());

    // Setup all 22 rotary knobs
    struct KnobPair { juce::Slider* s; const juce::String* id; };
    const KnobPair knobPairs[22] = {
        { &inputGainKnob,             &SDVoiceAudioProcessor::paramInputGain },
        { &monoLowFreqKnob,           &SDVoiceAudioProcessor::paramMonoLowFreq },
        { &plosiveAmountKnob,         &SDVoiceAudioProcessor::paramPlosiveAmount },
        { &breathAmountKnob,          &SDVoiceAudioProcessor::paramBreathAmount },
        { &deesserFreqKnob,           &SDVoiceAudioProcessor::paramDeesserFreq },
        { &deesserSensitivityKnob,    &SDVoiceAudioProcessor::paramDeesserSensitivity },
        { &deesserMaxReductionKnob,   &SDVoiceAudioProcessor::paramDeesserMaxReduction },
        { &deesserReleaseKnob,        &SDVoiceAudioProcessor::paramDeesserRelease },
        { &resLowKnob,                &SDVoiceAudioProcessor::paramResonanceLowAmount },
        { &resMidKnob,                &SDVoiceAudioProcessor::paramResonanceMidAmount },
        { &resHighKnob,               &SDVoiceAudioProcessor::paramResonanceHighAmount },
        { &resSharpnessKnob,          &SDVoiceAudioProcessor::paramResonanceSharpness },
        { &resThresholdKnob,          &SDVoiceAudioProcessor::paramResonanceThreshold },
        { &resMaxReductionKnob,       &SDVoiceAudioProcessor::paramResonanceMaxReduction },
        { &resReleaseKnob,            &SDVoiceAudioProcessor::paramResonanceRelease },
        { &presenceFreqKnob,          &SDVoiceAudioProcessor::paramPresenceFreq },
        { &presenceGainKnob,          &SDVoiceAudioProcessor::paramPresenceGain },
        { &levelerStrengthKnob,       &SDVoiceAudioProcessor::paramLevelerStrength },
        { &levelerMaxCorrectionKnob,  &SDVoiceAudioProcessor::paramLevelerMaxCorrection },
        { &levelerSpillKnob,          &SDVoiceAudioProcessor::paramLevelerSpill },
        { &mixKnob,                   &SDVoiceAudioProcessor::paramMix },
        { &outputGainKnob,            &SDVoiceAudioProcessor::paramOutputGain }
    };
    for (const auto& kp : knobPairs)
    {
        setupKnob (*kp.s, *kp.id);
        kp.s->setLookAndFeel (&knobLookAndFeel);
        addAndMakeVisible (kp.s);
    }

    // ComboBoxes
    lookaheadBox.addItem ("LA: Off", 1);
    lookaheadBox.addItem ("LA: 3 ms", 2);
    lookaheadBox.addItem ("LA: 5 ms", 3);
    addAndMakeVisible (lookaheadBox);

    deesserModeBox.addItem ("Peak", 1);
    deesserModeBox.addItem ("Shelf", 2);
    addAndMakeVisible (deesserModeBox);

    levelerModeBox.addItem ("Vocal", 1);
    levelerModeBox.addItem ("Fast", 2);
    addAndMakeVisible (levelerModeBox);

    // Module & audition toggles
    monoLowButton.setButtonText ("Mono Low");
    plosiveButton.setButtonText ("Plos");
    breathButton.setButtonText ("Brth");
    deesserButton.setButtonText ("Deesser");
    deltaButton.setButtonText ("D-Delta");
    deesserListenButton.setButtonText ("SC Listen");
    resonanceButton.setButtonText ("Resonance");
    resDeltaButton.setButtonText ("R-Delta");
    presenceButton.setButtonText ("Presence");
    levelerButton.setButtonText ("Leveler");

    deltaButton.getProperties().set ("auditionBtn", true);
    deesserListenButton.getProperties().set ("auditionBtn", true);
    resDeltaButton.getProperties().set ("auditionBtn", true);

    for (auto* b : { &monoLowButton, &plosiveButton, &breathButton, &deltaButton,
                     &deesserListenButton, &deesserButton, &resonanceButton,
                     &resDeltaButton, &presenceButton, &levelerButton })
    {
        b->setLookAndFeel (&buttonLookAndFeel);
        setupFlatButton (*b, true);
        addAndMakeVisible (b);
    }

    // APVTS attachments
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

    // Tooltips
    deesserSensitivityKnob.setTooltip ("Deesser Sensitivity: sibilance HF/broadband ratio threshold, 0-100% (default 40%).");
    deesserMaxReductionKnob.setTooltip ("Deesser Max Reduction: deepest de-esser cut, 0-12 dB.");
    deesserListenButton.setTooltip ("SC Listen: monitor the de-esser HPF output (delay-aligned with the processed output).");
    deltaButton.setTooltip ("D-Delta: listen to the de-esser stage-internal removed component only.");
    resDeltaButton.setTooltip ("R-Delta: listen to the removed resonances only.");
    resLowKnob.setTooltip ("Resonance Low Amount: bands 1 (350 Hz) and 2 (800 Hz bridge, min of Low/Mid).");
    resMidKnob.setTooltip ("Resonance Mid Amount: bands 2 (800 Hz bridge), 3 (1.8 kHz) and 4 (4 kHz bridge).");
    resHighKnob.setTooltip ("Resonance High Amount: bands 4 (4 kHz bridge) and 5 (11 kHz).");
    resSharpnessKnob.setTooltip ("Resonance Sharpness (Q): detector and EQ bandwidth, 1.0-4.0.");
    resThresholdKnob.setTooltip ("Resonance Threshold: band/broadband ratio that starts reduction, -30-0 dB.");
    resMaxReductionKnob.setTooltip ("Resonance Max Reduction: deepest per-band cut, 0-12 dB (sum-capped).");
    resReleaseKnob.setTooltip ("Resonance Release: GR fall time, 30-400 ms.");
    levelerMaxCorrectionKnob.setTooltip ("Leveler Max Correction: leveler gain range, 0-6 dB.");
    levelerSpillKnob.setTooltip ("Leveler Spill: below this level the leveler holds its gain.");
    lookaheadBox.setTooltip ("Deesser Lookahead: discrete Off / 3 ms / 5 ms delay shared with Breath.");

    lastTimerMs = juce::Time::getMillisecondCounterHiRes();
    updateModuleStates();
    startTimerHz (60);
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
    advInlineButton.setLookAndFeel (nullptr);
}

juce::Font SDVoiceAudioProcessorEditor::displayFont (float height) const
{
    return juce::Font (juce::FontOptions (sharedDisplayTypeface()).withHeight (height));
}

juce::Font SDVoiceAudioProcessorEditor::monoFont (float height) const
{
    return makeMonoBold (height);
}

void SDVoiceAudioProcessorEditor::setAdvModalOpen (bool open)
{
    resAdvPanel->setVisible (open);
    resAdvButton.getProperties().set ("activeOn", open);
    advInlineButton.getProperties().set ("activeOn", open);
    resAdvButton.repaint();
    advInlineButton.repaint();
    if (open)
        resAdvPanel->toFront (true);
}

void SDVoiceAudioProcessorEditor::updatePdcBadge()
{
    const auto& p = sd::bga::kPalette;
    const int latency = audioProcessor.getLatencySamples();
    if (latency > 0)
    {
        const double sr = std::max (1.0, audioProcessor.getSampleRate());
        const int ms = static_cast<int> (std::round (static_cast<double> (latency) / sr * 1000.0));
        const juce::String text = juce::String (ms) + "ms/" + juce::String (latency);
        if (pdcBadge.getText() != text)
            pdcBadge.setText (text, juce::dontSendNotification);
        pdcBadge.setColour (juce::Label::backgroundColourId, p.accent);
        pdcBadge.setColour (juce::Label::textColourId, p.inkBlack);
        pdcBadge.setColour (juce::Label::outlineColourId, p.inkBlack);
    }
    else
    {
        if (pdcBadge.getText() != "PDC 0")
            pdcBadge.setText ("PDC 0", juce::dontSendNotification);
        pdcBadge.setColour (juce::Label::backgroundColourId, p.dimBg);
        pdcBadge.setColour (juce::Label::textColourId, p.textSub);
        pdcBadge.setColour (juce::Label::outlineColourId, p.lineMuted);
    }
}

void SDVoiceAudioProcessorEditor::drainWaveFifo()
{
    SDVoiceAudioProcessor::WaveFrame frames[64];
    int n = 0;
    while ((n = audioProcessor.popWaveFrames (frames, 64)) > 0)
    {
        for (int i = 0; i < n; ++i)
        {
            waveHistory[static_cast<size_t> (waveHead)] = frames[i];
            waveHead = (waveHead + 1) % sd::bga::kWaveCols;
        }
    }
}

bool SDVoiceAudioProcessorEditor::updateModuleStates()
{
    auto& apvts = audioProcessor.getAPVTS();
    auto valOf = [&apvts] (const juce::String& id) -> float
    {
        auto* p = apvts.getParameter (id);
        return p != nullptr ? p->convertFrom0to1 (p->getValue()) : 0.0f;
    };
    auto isOn = [&valOf] (const juce::String& id) { return valOf (id) > 0.5f; };

    const bool monoOn      = isOn (SDVoiceAudioProcessor::paramMonoLow);
    const bool plosiveOn   = isOn (SDVoiceAudioProcessor::paramPlosive);
    const bool breathOn    = isOn (SDVoiceAudioProcessor::paramBreath);
    const bool deesserOn   = isOn (SDVoiceAudioProcessor::paramDeesser);
    const bool resOn       = isOn (SDVoiceAudioProcessor::paramResonance);
    const bool presenceOn  = isOn (SDVoiceAudioProcessor::paramPresence);
    const bool levelerOn   = isOn (SDVoiceAudioProcessor::paramLeveler);
    const bool dDeltaOn    = deesserOn && isOn (SDVoiceAudioProcessor::paramDeesserDelta);
    const bool scListenOn  = deesserOn && isOn (SDVoiceAudioProcessor::paramDeesserListen);
    const bool rDeltaOn    = resOn && isOn (SDVoiceAudioProcessor::paramResonanceDelta);

    const float deessSens  = valOf (SDVoiceAudioProcessor::paramDeesserSensitivity);
    const int deessMode    = static_cast<int> (std::round (valOf (SDVoiceAudioProcessor::paramDeesserMode)));
    const float monoFreq   = valOf (SDVoiceAudioProcessor::paramMonoLowFreq);
    const float resSharp   = valOf (SDVoiceAudioProcessor::paramResonanceSharpness);

    const uint32_t mask = (monoOn ? 1u << 0 : 0u)
                        | (plosiveOn ? 1u << 1 : 0u)
                        | (breathOn ? 1u << 2 : 0u)
                        | (deesserOn ? 1u << 3 : 0u)
                        | (resOn ? 1u << 4 : 0u)
                        | (presenceOn ? 1u << 5 : 0u)
                        | (levelerOn ? 1u << 6 : 0u)
                        | (dDeltaOn ? 1u << 7 : 0u)
                        | (scListenOn ? 1u << 8 : 0u)
                        | (rDeltaOn ? 1u << 9 : 0u);

    const bool readoutChanged = (std::abs (deessSens - lastDeessSens) > 0.05f)
                             || (deessMode != lastDeessMode)
                             || (std::abs (monoFreq - lastMonoFreq) > 0.4f)
                             || (std::abs (resSharp - lastResSharp) > 0.05f);

    if (mask == lastModuleStateMask && ! readoutChanged)
        return false;

    lastModuleStateMask = mask;
    lastDeessSens = deessSens;
    lastDeessMode = deessMode;
    lastMonoFreq = monoFreq;
    lastResSharp = resSharp;

    monoOnState = monoOn;
    plosiveOnState = plosiveOn;
    breathOnState = breathOn;
    deesserOnState = deesserOn;
    resOnState = resOn;
    presenceOnState = presenceOn;
    levelerOnState = levelerOn;
    dDeltaState = dDeltaOn;
    scListenState = scListenOn;
    rDeltaState = rDeltaOn;

    // Priority order matches engine: SC Listen > D-Delta > R-Delta
    auditionMode = scListenOn ? 1 : (dDeltaOn ? 2 : (rDeltaOn ? 3 : 0));

    monoLowFreqKnob.setEnabled (monoOn);
    plosiveAmountKnob.setEnabled (plosiveOn);
    breathAmountKnob.setEnabled (breathOn);
    for (auto* k : { &deesserFreqKnob, &deesserSensitivityKnob,
                     &deesserMaxReductionKnob, &deesserReleaseKnob })
        k->setEnabled (deesserOn);
    deesserModeBox.setEnabled (deesserOn);
    deltaButton.setEnabled (deesserOn);
    deesserListenButton.setEnabled (deesserOn);
    // Lookahead is shared by De-esser and Breath
    lookaheadBox.setEnabled (deesserOn || breathOn);
    for (auto* k : { &resLowKnob, &resMidKnob, &resHighKnob, &resSharpnessKnob,
                     &resThresholdKnob, &resMaxReductionKnob, &resReleaseKnob })
        k->setEnabled (resOn);
    resDeltaButton.setEnabled (resOn);
    presenceFreqKnob.setEnabled (presenceOn);
    presenceGainKnob.setEnabled (presenceOn);
    levelerModeBox.setEnabled (levelerOn);
    for (auto* k : { &levelerStrengthKnob, &levelerMaxCorrectionKnob, &levelerSpillKnob })
        k->setEnabled (levelerOn);

    return true;
}

void SDVoiceAudioProcessorEditor::timerCallback()
{
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    const float dt = static_cast<float> (juce::jlimit (0.004, 0.25, (nowMs - lastTimerMs) * 0.001));
    lastTimerMs = nowMs;

    const int beforeHead = waveHead;
    drainWaveFifo();
    bool waveChanged = (waveHead != beforeHead);

    bool metersChanged = false;
    auto updateVal = [&metersChanged] (float& dst, float src)
    {
        if (std::abs (dst - src) > 1e-3f)
        {
            dst = src;
            metersChanged = true;
        }
    };

    const float rawIn = std::max (audioProcessor.consumeInPeakDb(), audioProcessor.getInPeakDb());
    const float rawOut = std::max (audioProcessor.consumeOutPeakDb(), audioProcessor.getOutPeakDb());
    updateVal (inLevelDb, rawIn);
    updateVal (outLevelDb, rawOut);

    const float nextInPeak = std::max (-100.0f, std::max (rawIn, inPeakHold - dt * 10.0f));
    const float nextOutPeak = std::max (-100.0f, std::max (rawOut, outPeakHold - dt * 10.0f));
    updateVal (inPeakHold, nextInPeak);
    updateVal (outPeakHold, nextOutPeak);

    if (rawOut >= 0.0f && ! outClipped)
    {
        outClipped = true;
        metersChanged = true;
    }

    updateVal (grDb, audioProcessor.getGainReductionDb());
    updateVal (plosiveGrDb, audioProcessor.getPlosiveGrDb());
    updateVal (breathGrDb, audioProcessor.getBreathGrDb());
    float maxR = 0.0f;
    for (int b = 0; b < 5; ++b)
    {
        const float rgr = audioProcessor.getResonanceBandGrDb (b);
        updateVal (resBandGrDb[static_cast<size_t> (b)], rgr);
        maxR = std::max (maxR, rgr);
    }
    updateVal (maxResGrDb, maxR);
    updateVal (levelerGainDb, audioProcessor.getLevelerGainDb());

    // Summary bar peak-hold decays
    updateVal (pkDeessGr, std::max (grDb, std::max (0.0f, pkDeessGr - dt * 2.8f)));
    updateVal (pkResGr, std::max (maxResGrDb, std::max (0.0f, pkResGr - dt * 2.4f)));
    updateVal (pkPlosGr, std::max (plosiveGrDb, std::max (0.0f, pkPlosGr - dt * 2.8f)));
    updateVal (pkBreathGr, std::max (breathGrDb, std::max (0.0f, pkBreathGr - dt * 2.4f)));

    // Preset / A/B / Copy feedback sync
    const int saved = audioProcessor.getSavedPresetIndex();
    const int wantedId = saved >= 0 ? saved + 1 : SDVoiceAudioProcessor::getNumPresets() + 1;
    if (presetBox.getSelectedId() != wantedId)
        presetBox.setSelectedId (wantedId, juce::dontSendNotification);

    const int active = audioProcessor.getAbActiveSlot();
    if (abAButton.getToggleState() != (active == 0))
        abAButton.setToggleState (active == 0, juce::dontSendNotification);
    if (abBButton.getToggleState() != (active == 1))
        abBButton.setToggleState (active == 1, juce::dontSendNotification);

    if (copyFeedbackRemainingMs > 0.0)
    {
        copyFeedbackRemainingMs -= dt * 1000.0;
        if (copyFeedbackRemainingMs <= 0.0)
        {
            copyFeedbackRemainingMs = 0.0;
            abCopyButton.setButtonText (active == 0 ? "Copy A>B" : "Copy B>A");
        }
    }
    else
    {
        const juce::String wantedCopy = active == 0 ? "Copy A>B" : "Copy B>A";
        if (abCopyButton.getButtonText() != wantedCopy)
            abCopyButton.setButtonText (wantedCopy);
    }

    updatePdcBadge();
    const bool modulesChanged = updateModuleStates();

    // Adaptive timer rate: drop to 15 Hz after 1+ second of silence
    const bool isActiveSignal = (rawIn > -70.0f || rawOut > -70.0f
                                 || grDb > 0.05f || maxResGrDb > 0.05f
                                 || plosiveGrDb > 0.05f || breathGrDb > 0.05f
                                 || waveChanged || modulesChanged);
    if (isActiveSignal)
    {
        silentDurationMs = 0.0;
        if (currentTimerHz != 60)
        {
            currentTimerHz = 60;
            startTimerHz (60);
        }
    }
    else
    {
        silentDurationMs += dt * 1000.0;
        if (silentDurationMs > 1000.0 && currentTimerHz != 15)
        {
            currentTimerHz = 15;
            startTimerHz (15);
        }
    }

    if (modulesChanged)
    {
        repaint();
        return;
    }

    if (metersChanged || waveChanged)
    {
        const float sc = static_cast<float> (getWidth()) / sd::bga::kBaseW;
        // Partial repaints only:
        // 1) Visualizer band (waveform + honeycomb + IN/OUT meters)
        repaint (juce::Rectangle<float> (0.0f, 42.0f * sc,
                                         sd::bga::kBaseW * sc, 180.0f * sc).getSmallestIntegerContainer());
        // 2) [02] inline GR bars
        repaint (juce::Rectangle<float> (sd::bga::kMod02X * sc, (sd::bga::kMod02Y + 22.0f) * sc,
                                         sd::bga::kMod02W * sc, 26.0f * sc).getSmallestIntegerContainer());
        // 4) [03] header GR bar
        repaint (juce::Rectangle<float> ((sd::bga::kMod03X + 180.0f) * sc, sd::bga::kMod03Y * sc,
                                         202.0f * sc, 22.0f * sc).getSmallestIntegerContainer());
        // 5) [04] header max GR
        repaint (juce::Rectangle<float> ((sd::bga::kMod04X + 260.0f) * sc, sd::bga::kMod04Y * sc,
                                         118.0f * sc, 22.0f * sc).getSmallestIntegerContainer());
        // 6) [05] header bipolar Leveler meter
        repaint (juce::Rectangle<float> ((sd::bga::kMod05X + 145.0f) * sc, sd::bga::kMod05Y * sc,
                                         112.0f * sc, 22.0f * sc).getSmallestIntegerContainer());
    }
}

void SDVoiceAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    const auto pt = e.position;
    // Clickable CLIP badge resets clip latch & held peaks
    if (clipBadgeRect.contains (pt))
    {
        outClipped = false;
        inPeakHold = -100.0f;
        outPeakHold = -100.0f;
        repaint (juce::Rectangle<float> (sd::bga::kRightVizX * (static_cast<float> (getWidth()) / sd::bga::kBaseW),
                                         sd::bga::kIoBoxY * (static_cast<float> (getWidth()) / sd::bga::kBaseW),
                                         sd::bga::kRightVizW * (static_cast<float> (getWidth()) / sd::bga::kBaseW),
                                         sd::bga::kIoBoxH * (static_cast<float> (getWidth()) / sd::bga::kBaseW))
                     .getSmallestIntegerContainer());
        return;
    }

    // Honeycomb Q cell (index 6) opens Resonance Advanced modal
    if (hexCells[6].poly.contains (pt))
    {
        setAdvModalOpen (! resAdvPanel->isVisible());
        return;
    }
}

void SDVoiceAudioProcessorEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto pt = e.position;
    if (clipBadgeRect.contains (pt) || hexCells[6].poly.contains (pt))
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    else
        setMouseCursor (juce::MouseCursor::NormalCursor);
}

void SDVoiceAudioProcessorEditor::paint (juce::Graphics& g)
{
    const auto& p = sd::bga::kPalette;
    const float w = static_cast<float> (getWidth());
    const float h = static_cast<float> (getHeight());
    const float sc = w / sd::bga::kBaseW;

    g.fillAll (p.bgBase);

    // 45-degree double parallel circuit traces behind modules
    sd::bga::drawCircuitTraces (g, sc,
                                ! plosiveOnState && ! breathOnState,
                                ! deesserOnState,
                                ! resOnState,
                                ! presenceOnState && ! levelerOnState,
                                auditionMode);

    paintTopBar (g, sc);
    paintWaveformMonitor (g, sc);
    paintRightViz (g, sc);
    paintModules (g, sc);
    paintKnobLabels (g, sc);

    // Outer 2px solid #141414 border
    g.setColour (p.inkBlack);
    g.drawRect (0.0f, 0.0f, w, h, std::max (1.5f, sd::bga::kBorderW * sc));
}

void SDVoiceAudioProcessorEditor::paintTopBar (juce::Graphics& g, float sc)
{
    const auto& p = sd::bga::kPalette;
    const float w = static_cast<float> (getWidth());
    const float barH = 42.0f * sc;

    g.setColour (p.bgBase);
    g.fillRect (0.0f, 0.0f, w, barH);

    // Horizontal orange scanlines
    static const float kScanY[7] = { 6, 11, 16, 21, 26, 31, 36 };
    const juce::Colour kScanCols[7] = {
        p.accent4, p.accent3, p.accent2, p.accent, p.accent3, p.accent4, p.accent
    };
    const float lineH = std::max (1.0f, 1.0f * sc);
    for (int i = 0; i < 7; ++i)
    {
        g.setColour (kScanCols[i]);
        g.fillRect (0.0f, kScanY[i] * sc, w, lineH);
    }

    // Bottom 2px black border
    g.setColour (p.inkBlack);
    g.fillRect (0.0f, barH - 2.0f * sc, w, std::max (1.5f, 2.0f * sc));

    // Left: Outlined bold logo "SD-VOICE"
    drawOutlinedLogo (g, 12.0f * sc, 9.0f * sc, sc);

    // Version badge (single source: JucePlugin_VersionString,
    // defined from the project VERSION by CMake/JUCE).
    // Fallback when the macro is missing: show "v?" rather than a
    // hard-coded version, so a stale version string can never be
    // displayed after the project VERSION is raised.
#ifdef JucePlugin_VersionString
    const juce::String versionText = "v" + juce::String (JucePlugin_VersionString);
#else
    const juce::String versionText = "v?";
#endif
    const float vx = 148.0f * sc;
    const float vy = 13.0f * sc;
    const float vw = 40.0f * sc;
    const float vh = 15.0f * sc;
    g.setColour (p.inkBlack);
    g.fillRect (vx, vy, vw, vh);
    g.setColour (p.bgBase);
    g.setFont (monoFont (sd::bga::fontPx (9.4f, sc)));
    g.drawText (versionText, juce::Rectangle<float> (vx, vy, vw, vh),
                juce::Justification::centred, false);
}

void SDVoiceAudioProcessorEditor::paintWaveformMonitor (juce::Graphics& g, float sc)
{
    const auto& p = sd::bga::kPalette;
    const float x = sd::bga::kWaveX * sc;
    const float y = sd::bga::kVizY * sc;
    const float W = sd::bga::kWaveW * sc;
    const float topRulerH = sd::bga::kRulerTopH * sc;
    const float canvasY = y + topRulerH;
    const float canvasH = sd::bga::kWaveCanvasH * sc;
    const float botRulerY = canvasY + canvasH;
    const float botRulerH = sd::bga::kRulerBotH * sc;
    const float sumY = botRulerY + botRulerH;
    const float sumH = sd::bga::kSummaryBarH * sc;

    // Outer light side borders
    g.setColour (p.bgBase);
    g.fillRect (x, y, W, sd::bga::kVizH * sc);
    g.setColour (p.lineMuted);
    g.fillRect (x, y, 1.0f, sd::bga::kVizH * sc);
    g.fillRect (x + W - 1.0f, y, 1.0f, sd::bga::kVizH * sc);

    // Top & bottom orange ruler baselines
    const float rLineW = std::max (1.0f, 1.5f * sc);
    g.setColour (p.accent);
    g.fillRect (x, canvasY - rLineW, W, rLineW);
    g.fillRect (x, botRulerY, W, rLineW);

    const auto rulerFont = monoFont (sd::bga::fontPx (8.5f, sc));
    g.setFont (rulerFont);
    const int steps = 48; // 2.4s / 0.05s minor ticks
    for (int i = 0; i <= steps; ++i)
    {
        const float tx = x + (static_cast<float> (i) / steps) * (W - 2.0f * sc) + 1.0f * sc;
        const bool major = (i % 12 == 0);
        const bool mid = (i % 6 == 0);
        const float tickW = major ? std::max (1.0f, 1.4f * sc) : std::max (0.8f, 1.0f * sc);

        const float tyTop = y + (major ? 9.0f : (mid ? 12.0f : 14.0f)) * sc;
        g.setColour (p.accent);
        g.fillRect (tx, tyTop, tickW, canvasY - tyTop);

        const float tyBotH = (major ? 9.0f : (mid ? 6.0f : 4.0f)) * sc;
        g.fillRect (tx, botRulerY, tickW, tyBotH);

        if (major)
        {
            const float sec = -2.4f + (static_cast<float> (i) / steps) * 2.4f;
            const juce::String lbl = juce::String (sec, 1) + "s";
            const auto just = (i == 0) ? juce::Justification::centredLeft
                            : (i == steps) ? juce::Justification::centredRight
                            : juce::Justification::centred;
            const float lx = (i == 0) ? (x + 3.0f * sc)
                           : (i == steps) ? (x + W - 40.0f * sc)
                           : (tx - 20.0f * sc);
            g.setColour (p.inkBlack);
            g.drawText (lbl, juce::Rectangle<float> (lx, y, 37.0f * sc, 9.0f * sc), just, false);
        }
    }

    // Center waveform canvas
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (juce::Rectangle<float> (x, canvasY, W, canvasH).getSmallestIntegerContainer());

        const float midY = canvasY + canvasH * 0.5f;
        const float maxH = canvasH * 0.46f;
        const float colW = W / static_cast<float> (sd::bga::kWaveCols);

        // Horizontal guides: +/-1.0, +/-0.5, 0.0
        const float guides[5] = { 1.0f, 0.5f, 0.0f, -0.5f, -1.0f };
        for (float gv : guides)
        {
            const float gy = std::round (midY - gv * maxH);
            g.setColour (gv == 0.0f ? p.lineMuted : p.lineLight);
            g.fillRect (x, gy, W, 1.0f);
        }

        if (auditionMode != 0)
        {
            // Audition mode: contiguous filled polygons (no vertical bar seams)
            juce::Path audOuter, audInner;
            for (int i = 0; i < sd::bga::kWaveCols; ++i)
            {
                const auto& f = waveHistory[static_cast<size_t> ((waveHead + i) % sd::bga::kWaveCols)];
                const float px = x + (static_cast<float> (i) + 0.5f) * colW;
                const float a = juce::jlimit (0.0f, 1.0f, f.auditionAmp) * maxH;
                const float ai = a * 0.58f;
                if (i == 0) { audOuter.startNewSubPath (px, midY - a); audInner.startNewSubPath (px, midY - ai); }
                else        { audOuter.lineTo (px, midY - a);         audInner.lineTo (px, midY - ai); }
            }
            for (int i = sd::bga::kWaveCols - 1; i >= 0; --i)
            {
                const auto& f = waveHistory[static_cast<size_t> ((waveHead + i) % sd::bga::kWaveCols)];
                const float px = x + (static_cast<float> (i) + 0.5f) * colW;
                const float a = juce::jlimit (0.0f, 1.0f, f.auditionAmp) * maxH;
                const float ai = a * 0.58f;
                audOuter.lineTo (px, midY + a);
                audInner.lineTo (px, midY + ai);
            }
            audOuter.closeSubPath();
            audInner.closeSubPath();
            g.setColour (p.inkBlack);
            g.fillPath (audOuter);
            g.setColour (p.accent);
            g.fillPath (audInner);

            // Audition banner
            const juce::String bannerText = (auditionMode == 1) ? "MODE: SC LISTEN"
                                          : (auditionMode == 2) ? "MODE: DE-ESS DELTA"
                                          : "MODE: RES DELTA";
            const float banX = x + 6.0f * sc;
            const float banY = canvasY + 4.0f * sc;
            const float banW = 126.0f * sc;
            const float banH = 15.0f * sc;
            g.setColour (p.inkBlack);
            g.fillRect (banX, banY, banW, banH);
            g.setColour (p.accent);
            g.drawRect (banX, banY, banW, banH, 1.0f);
            g.setFont (monoFont (sd::bga::fontPx (9.0f, sc)));
            g.drawText (bannerText, juce::Rectangle<float> (banX, banY, banW, banH),
                        juce::Justification::centred, false);
        }
        else
        {
            // 1 & 2. PRE (black) and POST (orange) waveforms as seamless filled polygons
            juce::Path prePoly, postPoly, preTop, preBot;
            bool hasAnyPre = false;
            for (int i = 0; i < sd::bga::kWaveCols; ++i)
            {
                const auto& f = waveHistory[static_cast<size_t> ((waveHead + i) % sd::bga::kWaveCols)];
                const float px = x + (static_cast<float> (i) + 0.5f) * colW;
                const float pyPre = (f.prePeak < 0.002f) ? 0.0f : juce::jlimit (0.0f, 1.04f, f.prePeak) * maxH;
                const float pyPost = (f.postPeak < 0.002f) ? 0.0f : juce::jlimit (0.0f, 1.04f, f.postPeak) * maxH;
                if (pyPre > 0.0f) hasAnyPre = true;
                if (i == 0)
                {
                    prePoly.startNewSubPath (px, midY - pyPre);
                    postPoly.startNewSubPath (px, midY - pyPost);
                    preTop.startNewSubPath (px, midY - pyPre);
                    preBot.startNewSubPath (px, midY + pyPre);
                }
                else
                {
                    prePoly.lineTo (px, midY - pyPre);
                    postPoly.lineTo (px, midY - pyPost);
                    preTop.lineTo (px, midY - pyPre);
                    preBot.lineTo (px, midY + pyPre);
                }
            }
            for (int i = sd::bga::kWaveCols - 1; i >= 0; --i)
            {
                const auto& f = waveHistory[static_cast<size_t> ((waveHead + i) % sd::bga::kWaveCols)];
                const float px = x + (static_cast<float> (i) + 0.5f) * colW;
                const float pyPre = (f.prePeak < 0.002f) ? 0.0f : juce::jlimit (0.0f, 1.04f, f.prePeak) * maxH;
                const float pyPost = (f.postPeak < 0.002f) ? 0.0f : juce::jlimit (0.0f, 1.04f, f.postPeak) * maxH;
                prePoly.lineTo (px, midY + pyPre);
                postPoly.lineTo (px, midY + pyPost);
            }
            prePoly.closeSubPath();
            postPoly.closeSubPath();

            g.setColour (p.inkBlack);
            g.fillPath (prePoly);
            g.setColour (p.accent);
            g.fillPath (postPoly);

            // 3. 1px #141414 PRE outline trace (so orange boost pops out clearly)
            if (hasAnyPre)
            {
                g.setColour (p.inkBlack);
                g.strokePath (preTop, juce::PathStrokeType (std::max (0.8f, 1.0f * sc)));
                g.strokePath (preBot, juce::PathStrokeType (std::max (0.8f, 1.0f * sc)));
            }

            // 4. Top-down GR overlay strips with contiguous integer bounds (no vertical seams)
            const float grScale = (36.0f * sc) / 12.0f;
            const float maxStripH = 36.0f * sc;
            for (int i = 0; i < sd::bga::kWaveCols; ++i)
            {
                const auto& f = waveHistory[static_cast<size_t> ((waveHead + i) % sd::bga::kWaveCols)];
                const float bx0 = std::floor (x + static_cast<float> (i) * colW);
                const float bx1 = std::floor (x + static_cast<float> (i + 1) * colW);
                const float bw = std::max (1.0f, bx1 - bx0);
                if (f.pbGr > 0.15f)
                {
                    g.setColour (p.accentPb);
                    g.fillRect (bx0, canvasY, bw, std::min (maxStripH, f.pbGr * grScale));
                }
                if (f.deessGr > 0.15f)
                {
                    g.setColour (p.accent);
                    g.fillRect (bx0, canvasY, bw, std::min (maxStripH, f.deessGr * grScale));
                }
                if (f.resMaxGr > 0.15f)
                {
                    g.setColour (p.inkBlack);
                    g.fillRect (bx0, canvasY, bw, std::min (26.0f * sc, f.resMaxGr * grScale * 0.72f));
                }
            }

            // 5. Leveler gain correction curve (+/-6 dB): white casing + black line
            juce::Path levPath;
            for (int i = 0; i < sd::bga::kWaveCols; ++i)
            {
                const auto& f = waveHistory[static_cast<size_t> ((waveHead + i) % sd::bga::kWaveCols)];
                const float px = x + (static_cast<float> (i) + 0.5f) * colW;
                const float py = midY - (juce::jlimit (-6.0f, 6.0f, f.levDb) / 6.0f) * (maxH * 0.65f);
                if (i == 0) levPath.startNewSubPath (px, py);
                else        levPath.lineTo (px, py);
            }
            g.setColour (p.bgBase);
            g.strokePath (levPath, juce::PathStrokeType (std::max (2.0f, 3.2f * sc)));
            g.setColour (p.inkBlack);
            g.strokePath (levPath, juce::PathStrokeType (std::max (1.0f, 1.6f * sc)));
        }
    }

    // Bottom GR summary bar
    g.setColour (p.bgBase);
    g.fillRect (x, sumY, W, sumH);
    g.setColour (p.inkBlack);
    g.fillRect (x, sumY, W, 1.0f);
    g.fillRect (x, sumY + sumH - 1.0f, W, 1.0f);

    const auto sumFont = monoFont (sd::bga::fontPx (8.8f, sc));
    g.setFont (sumFont);
    const float lv = levelerOnState ? sd::bga::zeroRounded (levelerGainDb) : 0.0f;
    const juce::String lvStr = (lv >= 0.0f ? "+" : "") + juce::String (lv, 1) + " dB";

    struct Chip { const char* lbl; juce::String val; float w; };
    const Chip chips[5] = {
        { "DE-ESS", "-" + juce::String (sd::bga::zeroRounded (pkDeessGr), 1) + " dB", 92.0f },
        { "RES",    "-" + juce::String (sd::bga::zeroRounded (pkResGr), 1) + " dB",   78.0f },
        { "PLOS",   "-" + juce::String (sd::bga::zeroRounded (pkPlosGr), 1) + " dB",  82.0f },
        { "BRTH",   "-" + juce::String (sd::bga::zeroRounded (pkBreathGr), 1) + " dB",82.0f },
        { "LVL",    lvStr,                                                             76.0f }
    };
    float cx = x + 6.0f * sc;
    for (const auto& c : chips)
    {
        g.setColour (p.textSub);
        const float lw = juce::GlyphArrangement::getStringWidth (sumFont, c.lbl) + 3.0f * sc;
        g.drawText (c.lbl, juce::Rectangle<float> (cx, sumY, lw, sumH),
                    juce::Justification::centredLeft, false);
        g.setColour (p.inkBlack);
        g.drawText (c.val, juce::Rectangle<float> (cx + lw, sumY, c.w * sc - lw, sumH),
                    juce::Justification::centredLeft, false);
        cx += (c.w + 8.0f) * sc;
    }

    // Legend at right end
    const float legX = x + W - 134.0f * sc;
    g.setColour (p.lineMuted);
    g.fillRect (legX - 6.0f * sc, sumY + 3.0f * sc, 1.0f, sumH - 6.0f * sc);
    g.setColour (p.inkBlack);
    g.setFont (monoFont (sd::bga::fontPx (9.2f, sc)));
    g.drawText ("PRE:BLK / POST:ORG", juce::Rectangle<float> (legX, sumY, 130.0f * sc, sumH),
                juce::Justification::centredRight, false);
}

void SDVoiceAudioProcessorEditor::paintRightViz (juce::Graphics& g, float sc)
{
    const auto& p = sd::bga::kPalette;
    const float ox = sd::bga::kRightVizX * sc;
    const float ow = sd::bga::kRightVizW * sc;

    // 7-cell flat-top white/orange honeycomb (enlarged & higher contrast)
    const float qVal = static_cast<float> (resSharpnessKnob.getValue());
    sd::bga::drawHoneycombCluster (g, hexCells, resBandGrDb, maxResGrDb, qVal, resOnState, sc,
                                   monoFont (sd::bga::fontPx (9.8f, sc)),
                                   monoFont (sd::bga::fontPx (9.2f, sc)));

    // IN(P) / OUT horizontal meter box
    const float iy = sd::bga::kIoBoxY * sc;
    g.setColour (p.inkBlack);
    g.fillRect (ox, iy, ow, 1.0f);

    const auto lblFont = monoFont (sd::bga::fontPx (9.2f, sc));
    const float trackX = ox + 34.0f * sc;
    const float trackW = ow - 34.0f * sc - 28.0f * sc - 14.0f * sc;
    const float trackH = 8.0f * sc;

    auto drawIoRow = [&] (float ry, const juce::String& label, float db, float peakDb, bool isOut)
    {
        g.setColour (p.inkBlack);
        g.setFont (lblFont);
        g.drawText (label, juce::Rectangle<float> (ox, ry - 2.0f * sc, 28.0f * sc, 12.0f * sc),
                    juce::Justification::centredLeft, false);

        g.setColour (p.dimBg);
        g.fillRect (trackX, ry, trackW, trackH);

        const float frac = juce::jlimit (0.0f, 1.0f, (db + 40.0f) / 40.0f);
        if (frac > 0.005f)
        {
            g.setColour (isOut ? p.accent : p.inkBlack);
            g.fillRect (trackX, ry, trackW * frac, trackH);
        }

        const float pkFrac = juce::jlimit (0.0f, 0.98f, (peakDb + 40.0f) / 40.0f);
        if (peakDb > -59.0f)
        {
            g.setColour (p.inkBlack);
            g.fillRect (trackX + trackW * pkFrac, ry, std::max (1.5f, 2.0f * sc), trackH);
        }

        g.setColour (p.inkBlack);
        g.drawRect (trackX, ry, trackW, trackH, 1.0f);

        const juce::String valStr = (db <= -59.0f) ? "-inf" : juce::String (static_cast<int> (std::round (db)));
        g.drawText (valStr, juce::Rectangle<float> (trackX + trackW + 2.0f * sc, ry - 2.0f * sc, 24.0f * sc, 12.0f * sc),
                    juce::Justification::centredRight, false);
    };

    drawIoRow (iy + 7.0f * sc, "IN(P)", inLevelDb, inPeakHold, false);
    drawIoRow (iy + 21.0f * sc, "OUT", outLevelDb, outPeakHold, true);

    // Scale + clickable CLIP badge
    g.setColour (p.textSub);
    g.setFont (monoFont (sd::bga::fontPx (7.5f, sc)));
    g.drawText ("-40 -20  0 dBFS", juce::Rectangle<float> (ox, iy + 35.0f * sc, ow - 44.0f * sc, 13.0f * sc),
                juce::Justification::centredLeft, false);

    clipBadgeRect = { ox + ow - 44.0f * sc, iy + 35.0f * sc, 34.0f * sc, 13.0f * sc };
    g.setColour (outClipped ? p.inkBlack : p.dimBg);
    g.fillRect (clipBadgeRect);
    g.setColour (outClipped ? p.inkBlack : p.lineMuted);
    g.drawRect (clipBadgeRect, 1.0f);
    g.setColour (outClipped ? p.accent : p.textMuted);
    g.setFont (monoFont (sd::bga::fontPx (8.0f, sc)));
    g.drawText ("CLIP", clipBadgeRect, juce::Justification::centred, false);

    // Vertical 4-ring stepped column
    sd::bga::drawVerticalRings (g, ox + ow - 5.0f * sc, iy + 10.0f * sc, 11.0f * sc, 3.2f * sc, std::max (1.2f, 1.8f * sc));
}

void SDVoiceAudioProcessorEditor::paintModules (juce::Graphics& g, float sc)
{
    const auto& p = sd::bga::kPalette;
    const auto idxFont = monoFont (sd::bga::fontPx (9.6f, sc));
    const auto titleFont = displayFont (sd::bga::fontPx (11.5f, sc));
    const auto microFont = monoFont (sd::bga::fontPx (9.0f, sc));
    const auto monoSm = monoFont (sd::bga::fontPx (9.2f, sc));

    // [01] INPUT
    sd::bga::drawModuleHeader (g, sd::bga::kMod01X * sc, sd::bga::kMod01Y * sc, sd::bga::kMod01W * sc,
                               sc, "01", "INPUT", idxFont, titleFont, "LR4 M/S");
    g.setColour (monoOnState ? p.inkBlack : p.textMuted);
    g.setFont (microFont);
    const juce::String monoStatus = monoOnState
        ? (juce::String (static_cast<int> (std::round (monoLowFreqKnob.getValue()))) + "Hz")
        : "BYPASS";
    g.drawText (monoStatus, juce::Rectangle<float> ((sd::bga::kMod01X + 66.0f) * sc,
                                                    (sd::bga::kMod01Y + 26.0f) * sc,
                                                    60.0f * sc, 18.0f * sc),
                juce::Justification::centredLeft, false);

    // [02] TRANSIENT + inline Plos / Brth GR bars
    sd::bga::drawModuleHeader (g, sd::bga::kMod02X * sc, sd::bga::kMod02Y * sc, sd::bga::kMod02W * sc,
                               sc, "02", "TRANSIENT", idxFont, titleFont, "PLOS / BRTH");
    drawInlineGrBar (g, (sd::bga::kMod02X + 40.0f) * sc, (sd::bga::kMod02Y + 32.0f) * sc,
                     28.0f * sc, 7.0f * sc, plosiveOnState ? plosiveGrDb : 0.0f,
                     plosiveOnState ? p.accentPb : p.lineMuted, sc, monoSm, 28.0f * sc, false);
    drawInlineGrBar (g, (sd::bga::kMod02X + 142.0f) * sc, (sd::bga::kMod02Y + 32.0f) * sc,
                     28.0f * sc, 7.0f * sc, breathOnState ? breathGrDb : 0.0f,
                     breathOnState ? p.accentPb : p.lineMuted, sc, monoSm, 28.0f * sc, false);

    // [03] DE-ESSER + header wide GR bar + right-side readout & rings
    sd::bga::drawModuleHeader (g, sd::bga::kMod03X * sc, sd::bga::kMod03Y * sc, sd::bga::kMod03W * sc,
                               sc, "03", "DE-ESSER", idxFont, titleFont);
    g.setColour (deesserOnState ? p.textSub : p.lineMuted);
    g.setFont (microFont);
    g.drawText ("GR", juce::Rectangle<float> ((sd::bga::kMod03X + 230.0f) * sc,
                                              sd::bga::kMod03Y * sc, 18.0f * sc, 18.0f * sc),
                juce::Justification::centredRight, false);
    drawInlineGrBar (g, (sd::bga::kMod03X + 252.0f) * sc, (sd::bga::kMod03Y + 6.0f) * sc,
                     82.0f * sc, 7.0f * sc, deesserOnState ? grDb : 0.0f,
                     deesserOnState ? p.accent : p.lineMuted, sc, monoSm, 42.0f * sc, true);

    // Right-side de-esser readout (uses sdvoice::deesserThresholdDb directly!)
    {
        const float sx = (sd::bga::kMod03X + 266.0f) * sc;
        const float sy = (sd::bga::kMod03Y + 54.0f) * sc;
        g.setColour (p.lineMuted);
        g.fillRect (sx, sy, 1.0f, 74.0f * sc);

        const float sensVal = static_cast<float> (deesserSensitivityKnob.getValue());
        const float thrDb = sdvoice::deesserThresholdDb (sensVal);
        const bool isShelf = (deesserModeBox.getSelectedItemIndex() == 1);

        auto kv = [&] (float ky, const char* k, const juce::String& v)
        {
            g.setColour (p.textSub);
            g.setFont (monoFont (sd::bga::fontPx (9.0f, sc)));
            g.drawText (k, juce::Rectangle<float> (sx + 8.0f * sc, ky, 80.0f * sc, 11.0f * sc),
                        juce::Justification::centredLeft, false);
            g.setColour (deesserOnState ? p.inkBlack : p.textMuted);
            g.setFont (monoFont (sd::bga::fontPx (9.6f, sc)));
            g.drawText (v, juce::Rectangle<float> (sx + 8.0f * sc, ky + 10.0f * sc, 80.0f * sc, 12.0f * sc),
                        juce::Justification::centredLeft, false);
        };
        kv (sy + 4.0f * sc,  "THRESHOLD", juce::String (thrDb, 1) + " dB");
        kv (sy + 27.0f * sc, "DETECTOR",  "HF / BB REL");
        kv (sy + 50.0f * sc, "MODE",      isShelf ? "SHELF" : "PEAK");

        sd::bga::drawVerticalRings (g, (sd::bga::kMod03X + sd::bga::kMod03W - 8.0f) * sc,
                                    sy + 11.0f * sc, 14.0f * sc, 4.0f * sc, std::max (1.2f, 2.0f * sc));
    }

    // [04] RESONANCE + header max GR
    sd::bga::drawModuleHeader (g, sd::bga::kMod04X * sc, sd::bga::kMod04Y * sc, sd::bga::kMod04W * sc,
                               sc, "04", "RESONANCE", idxFont, titleFont);
    g.setColour (p.textSub);
    g.setFont (microFont);
    g.drawText ("5-BAND // BRIDGE MIN", juce::Rectangle<float> ((sd::bga::kMod04X + 188.0f) * sc,
                                                                sd::bga::kMod04Y * sc, 138.0f * sc, 18.0f * sc),
                juce::Justification::centredRight, false);
    g.setColour (resOnState ? p.inkBlack : p.textMuted);
    g.setFont (monoSm);
    g.drawText ("-" + juce::String (sd::bga::zeroRounded (resOnState ? maxResGrDb : 0.0f), 1) + " dB",
                juce::Rectangle<float> ((sd::bga::kMod04X + 328.0f) * sc,
                                        sd::bga::kMod04Y * sc, 48.0f * sc, 18.0f * sc),
                juce::Justification::centredRight, false);
    g.setColour (p.textSub);
    g.setFont (microFont);
    g.drawText ("350 / 800 / 1.8k / 4k / 11k",
                juce::Rectangle<float> ((sd::bga::kMod04X + 196.0f) * sc,
                                        (sd::bga::kMod04Y + 26.0f) * sc, 180.0f * sc, 18.0f * sc),
                juce::Justification::centredRight, false);

    // [05] TONE & LEVEL + header bipolar Leveler meter (dimmed only when !levelerOn)
    sd::bga::drawModuleHeader (g, sd::bga::kMod05X * sc, sd::bga::kMod05Y * sc, sd::bga::kMod05W * sc,
                               sc, "05", "TONE & LEVEL", idxFont, titleFont);
    {
        const float lx = (sd::bga::kMod05X + 155.0f) * sc;
        const float ly = (sd::bga::kMod05Y + 5.0f) * sc;
        const float lw = 66.0f * sc;
        const float lh = 8.0f * sc;
        const bool levOff = ! levelerOnState;

        g.setColour (p.dimBg);
        g.fillRect (lx, ly, lw, lh);
        const float clamped = juce::jlimit (-6.0f, 6.0f, levOff ? 0.0f : levelerGainDb);
        const float fillW = (std::abs (clamped) / 6.0f) * (lw * 0.5f);
        if (fillW > 0.5f)
        {
            g.setColour (levOff ? p.lineMuted : p.accent);
            g.fillRect (clamped >= 0.0f ? (lx + lw * 0.5f) : (lx + lw * 0.5f - fillW),
                        ly, fillW, lh);
        }
        g.setColour (levOff ? p.lineMuted : p.inkBlack);
        g.drawRect (lx, ly, lw, lh, 1.0f);
        g.fillRect (lx + lw * 0.5f - 0.5f, ly - 1.0f, 1.0f, lh + 2.0f);

        const float shown = sd::bga::zeroRounded (levOff ? 0.0f : levelerGainDb);
        const juce::String txt = (shown >= 0.0f ? "+" : "") + juce::String (shown, 1);
        g.setColour (levOff ? p.textMuted : p.inkBlack);
        g.setFont (monoSm);
        g.drawText (txt, juce::Rectangle<float> (lx + lw + 3.0f * sc, ly - 3.0f * sc, 29.0f * sc, 14.0f * sc),
                    juce::Justification::centredRight, false);
    }

    // [06] OUTPUT + route tag & SIG label
    sd::bga::drawModuleHeader (g, sd::bga::kMod06X * sc, sd::bga::kMod06Y * sc, sd::bga::kMod06W * sc,
                               sc, "06", "OUTPUT", idxFont, titleFont);
    const juce::String rTag = (auditionMode == 1) ? "SC"
                            : (auditionMode == 2) ? "D-DLT"
                            : (auditionMode == 3) ? "R-DLT"
                            : "NORM";
    const juce::String rSig = (auditionMode == 1) ? "SIG: HPF TRIGGER"
                            : (auditionMode == 2) ? "SIG: DE-ESS CUT"
                            : (auditionMode == 3) ? "SIG: RES CUT"
                            : "SIG: MAIN CHAIN";
    const float tagW = 38.0f * sc;
    const float tagH = 15.0f * sc;
    const float tagX = (sd::bga::kMod06X + sd::bga::kMod06W) * sc - tagW;
    const float tagY = (sd::bga::kMod06Y + 2.0f) * sc;
    g.setColour (auditionMode != 0 ? p.inkBlack : p.dimBg);
    g.fillRect (tagX, tagY, tagW, tagH);
    g.setColour (p.inkBlack);
    g.drawRect (tagX, tagY, tagW, tagH, 1.0f);
    g.setColour (auditionMode != 0 ? p.accent : p.inkBlack);
    g.setFont (monoFont (sd::bga::fontPx (8.0f, sc)));
    g.drawText (rTag, juce::Rectangle<float> (tagX, tagY, tagW, tagH),
                juce::Justification::centred, false);

    g.setColour (p.inkBlack);
    g.setFont (monoFont (sd::bga::fontPx (8.0f, sc)));
    g.drawText (rSig, juce::Rectangle<float> (sd::bga::kMod06X * sc,
                                              (sd::bga::kMod06Y + 26.0f) * sc,
                                              sd::bga::kMod06W * sc, 18.0f * sc),
                juce::Justification::centredLeft, true);
}

void SDVoiceAudioProcessorEditor::paintKnobLabels (juce::Graphics& g, float sc)
{
    const auto& p = sd::bga::kPalette;
    g.setFont (makeUiBold (sd::bga::fontPx (9.8f, sc)));
    auto lbl = [&] (juce::Slider& s, const char* text)
    {
        g.setColour (s.isEnabled() ? p.inkBlack : p.textMuted);
        g.drawFittedText (text,
                          s.getX() - 4, s.getBottom() + 1,
                          s.getWidth() + 8, std::max (12, static_cast<int> (std::round (13.0f * sc))),
                          juce::Justification::centred, 1, 0.88f);
    };

    lbl (inputGainKnob,            "In Gain");
    lbl (monoLowFreqKnob,          "Mono Freq");
    lbl (plosiveAmountKnob,        "Plos Amt");
    lbl (breathAmountKnob,         "Brth Amt");
    lbl (deesserFreqKnob,          "Freq");
    lbl (deesserSensitivityKnob,   "Sens.");
    lbl (deesserMaxReductionKnob,  "Max Red.");
    lbl (deesserReleaseKnob,       "Release");
    lbl (resLowKnob,               "Low");
    lbl (resMidKnob,               "Mid");
    lbl (resHighKnob,              "High");
    lbl (resSharpnessKnob,         "Sharp");
    lbl (resThresholdKnob,         "Thr.");
    lbl (resMaxReductionKnob,      "Max Red.");
    lbl (resReleaseKnob,           "Release");
    lbl (presenceFreqKnob,         "Freq");
    lbl (presenceGainKnob,         "Gain");
    lbl (levelerStrengthKnob,      "Str.");
    lbl (levelerMaxCorrectionKnob, "MaxC");
    lbl (levelerSpillKnob,         "Spill");
    lbl (mixKnob,                  "Mix");
    lbl (outputGainKnob,           "Out Gain");
}

void SDVoiceAudioProcessorEditor::resized()
{
    const float sc = static_cast<float> (getWidth()) / sd::bga::kBaseW;

    knobLookAndFeel.scaleFactor = sc;
    buttonLookAndFeel.scaleFactor = sc;
    buttonLookAndFeel.popupScale = sc;

    hexCells = sd::bga::buildHoneycombCells (sd::bga::kRightVizX * sc, sd::bga::kVizY * sc, sc);

    layoutControls (sc);

    if (resAdvPanel != nullptr)
    {
        resAdvPanel->setBounds (static_cast<int> (std::round (26.0f * sc)),
                                static_cast<int> (std::round (52.0f * sc)),
                                static_cast<int> (std::round (744.0f * sc)),
                                static_cast<int> (std::round (446.0f * sc)));
    }
}

void SDVoiceAudioProcessorEditor::layoutControls (float sc)
{
    // Top bar controls (y: 0..42, vertically centred at y=10)
    const int topY = static_cast<int> (std::round (9.0f * sc));
    const int topH = static_cast<int> (std::round (22.0f * sc));

    presetBox.setBounds (static_cast<int> (std::round (276.0f * sc)), topY,
                         static_cast<int> (std::round (138.0f * sc)), topH);
    abAButton.setBounds (static_cast<int> (std::round (418.0f * sc)), topY,
                         static_cast<int> (std::round (24.0f * sc)), topH);
    abBButton.setBounds (static_cast<int> (std::round (446.0f * sc)), topY,
                         static_cast<int> (std::round (24.0f * sc)), topH);
    abCopyButton.setBounds (static_cast<int> (std::round (474.0f * sc)), topY,
                            static_cast<int> (std::round (64.0f * sc)), topH);

    pdcBadge.setBounds (static_cast<int> (std::round (656.0f * sc)), topY,
                        static_cast<int> (std::round (64.0f * sc)), topH);
    pdcBadge.setFont (monoFont (sd::bga::fontPx (9.0f, sc)));

    resAdvButton.setBounds (static_cast<int> (std::round (724.0f * sc)), topY,
                            static_cast<int> (std::round (64.0f * sc)), topH);

    const float knobW = 50.0f * sc;
    const float knobH = 60.0f * sc; // 42 rotary + 2 gap + 16 value box
    auto placeKnob = [&] (juce::Slider& s, float x, float y)
    {
        s.setBounds (static_cast<int> (std::round (x)),
                     static_cast<int> (std::round (y)),
                     static_cast<int> (std::round (knobW)),
                     static_cast<int> (std::round (knobH)));
    };
    auto placeCtrl = [&] (juce::Component& c, float x, float y, float w, float h = 18.0f)
    {
        c.setBounds (static_cast<int> (std::round (x)),
                     static_cast<int> (std::round (y)),
                     static_cast<int> (std::round (w * sc)),
                     static_cast<int> (std::round (h * sc)));
    };

    // [01] INPUT (10, 230, 166, 136)
    {
        const float mx = sd::bga::kMod01X * sc;
        const float my = sd::bga::kMod01Y * sc;
        placeCtrl (monoLowButton, mx, my + 26.0f * sc, 60.0f);
        placeKnob (inputGainKnob,   mx + 22.0f * sc, my + 54.0f * sc);
        placeKnob (monoLowFreqKnob, mx + 96.0f * sc, my + 54.0f * sc);
    }

    // [02] TRANSIENT (192, 230, 200, 136)
    {
        const float mx = sd::bga::kMod02X * sc;
        const float my = sd::bga::kMod02Y * sc;
        placeCtrl (plosiveButton, mx,              my + 26.0f * sc, 36.0f);
        placeCtrl (breathButton,  mx + 102.0f * sc, my + 26.0f * sc, 36.0f);
        placeKnob (plosiveAmountKnob, mx + 26.0f * sc,  my + 54.0f * sc);
        placeKnob (breathAmountKnob,  mx + 126.0f * sc, my + 54.0f * sc);
    }

    // [03] DE-ESSER (408, 230, 382, 136)
    {
        const float mx = sd::bga::kMod03X * sc;
        const float my = sd::bga::kMod03Y * sc;
        placeCtrl (deesserButton,       mx,              my + 26.0f * sc, 54.0f);
        placeCtrl (lookaheadBox,        mx + 58.0f * sc, my + 26.0f * sc, 68.0f);
        placeCtrl (deesserModeBox,      mx + 130.0f * sc,my + 26.0f * sc, 54.0f);
        placeCtrl (deltaButton,         mx + 188.0f * sc,my + 26.0f * sc, 56.0f);
        placeCtrl (deesserListenButton, mx + 248.0f * sc,my + 26.0f * sc, 66.0f);

        placeKnob (deesserFreqKnob,         mx + 4.0f * sc,   my + 54.0f * sc);
        placeKnob (deesserSensitivityKnob,  mx + 70.0f * sc,  my + 54.0f * sc);
        placeKnob (deesserMaxReductionKnob, mx + 136.0f * sc, my + 54.0f * sc);
        placeKnob (deesserReleaseKnob,      mx + 202.0f * sc, my + 54.0f * sc);
    }

    // [04] RESONANCE (10, 376, 378, 136)
    {
        const float mx = sd::bga::kMod04X * sc;
        const float my = sd::bga::kMod04Y * sc;
        placeCtrl (resonanceButton, mx,               my + 26.0f * sc, 68.0f);
        placeCtrl (resDeltaButton,  mx + 72.0f * sc,  my + 26.0f * sc, 54.0f);
        placeCtrl (advInlineButton, mx + 130.0f * sc, my + 26.0f * sc, 62.0f);

        const float step = 54.5f * sc;
        placeKnob (resLowKnob,          mx + 0.0f * step, my + 54.0f * sc);
        placeKnob (resMidKnob,          mx + 1.0f * step, my + 54.0f * sc);
        placeKnob (resHighKnob,         mx + 2.0f * step, my + 54.0f * sc);
        placeKnob (resSharpnessKnob,    mx + 3.0f * step, my + 54.0f * sc);
        placeKnob (resThresholdKnob,    mx + 4.0f * step, my + 54.0f * sc);
        placeKnob (resMaxReductionKnob, mx + 5.0f * step, my + 54.0f * sc);
        placeKnob (resReleaseKnob,      mx + 6.0f * step, my + 54.0f * sc);
    }

    // [05] TONE & LEVEL (404, 376, 256, 136)
    {
        const float mx = sd::bga::kMod05X * sc;
        const float my = sd::bga::kMod05Y * sc;
        placeCtrl (presenceButton, mx,               my + 26.0f * sc, 62.0f);
        placeCtrl (levelerButton,  mx + 66.0f * sc,  my + 26.0f * sc, 56.0f);
        placeCtrl (levelerModeBox, mx + 126.0f * sc, my + 26.0f * sc, 58.0f);

        const float step = 51.5f * sc;
        placeKnob (presenceFreqKnob,         mx + 0.0f * step, my + 54.0f * sc);
        placeKnob (presenceGainKnob,         mx + 1.0f * step, my + 54.0f * sc);
        placeKnob (levelerStrengthKnob,      mx + 2.0f * step, my + 54.0f * sc);
        placeKnob (levelerMaxCorrectionKnob, mx + 3.0f * step, my + 54.0f * sc);
        placeKnob (levelerSpillKnob,         mx + 4.0f * step, my + 54.0f * sc);
    }

    // [06] OUTPUT (676, 376, 114, 136)
    {
        const float mx = sd::bga::kMod06X * sc;
        const float my = sd::bga::kMod06Y * sc;
        placeKnob (mixKnob,        mx + 3.0f * sc,  my + 54.0f * sc);
        placeKnob (outputGainKnob, mx + 60.0f * sc, my + 54.0f * sc);
    }
}
