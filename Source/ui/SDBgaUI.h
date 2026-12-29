#pragma once

// SD-Voice Y2K / early-2000s BGA / Flash style UI primitives.
// Kept strictly separate from SDCommonUI.h (which is the shared
// master header synced across the SD series plugins).
//
// Design rules:
// - Opaque solid fills only (no withAlpha() on normal fills)
// - Sharp rectangles (no border radius), no shadows/gradients
// - #FFFFFF background, #FF8C00 accent, #141414 black ink
// - Text on #FF8C00 fills uses #141414 black (never white)
// - Text on #141414 fills uses #FFFFFF or #FF8C00 / #FFCC80

#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>

namespace sd::bga
{
// ---------------------------------------------------------------------------
// Palette (opaque solid colours only)
// ---------------------------------------------------------------------------
struct Palette
{
    juce::Colour bgBase    { 0xFFFFFFFF }; // #FFFFFF
    juce::Colour accent    { 0xFFFF8C00 }; // #FF8C00
    juce::Colour accent2   { 0xFFFFA726 }; // #FFA726
    juce::Colour accent3   { 0xFFFFCC80 }; // #FFCC80
    juce::Colour accent4   { 0xFFFFE0B2 }; // #FFE0B2
    juce::Colour accentPb  { 0xFFFFB74D }; // #FFB74D (Plosive / Breath GR)
    juce::Colour inkBlack  { 0xFF141414 }; // #141414
    juce::Colour lineMuted { 0xFFD8D8D8 }; // #D8D8D8
    juce::Colour lineLight { 0xFFEFEFEF }; // #EFEFEF
    juce::Colour textMuted { 0xFF999999 }; // #999999 (disabled controls)
    juce::Colour textSub   { 0xFF5A5A5A }; // #5A5A5A (readable secondary labels)
    juce::Colour hexCenter { 0xFFFFF4E5 }; // #FFF4E5 (subtle warm tint for RES center)
    juce::Colour dimBg     { 0xFFF2F2F2 }; // #F2F2F2
};

inline const Palette kPalette;

// ---------------------------------------------------------------------------
// Base geometry constants (800 x 520 px, outer border 2 px solid #141414)
// ---------------------------------------------------------------------------
inline constexpr float kBaseW = 800.0f;
inline constexpr float kBaseH = 520.0f;
inline constexpr float kBorderW = 2.0f;
inline constexpr float kMinFont = 9.2f;

inline constexpr float kKnobStartAngle = juce::MathConstants<float>::pi * 1.25f;
inline constexpr float kKnobEndAngle   = juce::MathConstants<float>::pi * 2.75f;
inline constexpr float kKnobSweep      = kKnobEndAngle - kKnobStartAngle;

inline constexpr int kWaveCols = 163;          // ~636 px waveform / ~3.9 px per column
inline constexpr float kWaveWindowSec = 2.4f;  // 2.4 s history window

// Module rects (base 800 x 520 coordinates)
inline constexpr float kMod01X = 10.0f,  kMod01Y = 230.0f, kMod01W = 166.0f, kMod01H = 136.0f;
inline constexpr float kMod02X = 192.0f, kMod02Y = 230.0f, kMod02W = 200.0f, kMod02H = 136.0f;
inline constexpr float kMod03X = 408.0f, kMod03Y = 230.0f, kMod03W = 382.0f, kMod03H = 136.0f;
inline constexpr float kMod04X = 10.0f,  kMod04Y = 376.0f, kMod04W = 378.0f, kMod04H = 136.0f;
inline constexpr float kMod05X = 404.0f, kMod05Y = 376.0f, kMod05W = 256.0f, kMod05H = 136.0f;
inline constexpr float kMod06X = 676.0f, kMod06Y = 376.0f, kMod06W = 114.0f, kMod06H = 136.0f;

// Visualizer band rects (base 800 x 520 coordinates)
inline constexpr float kVizY = 44.0f, kVizH = 176.0f;
inline constexpr float kWaveX = 10.0f, kWaveW = 636.0f;
inline constexpr float kRulerTopH = 18.0f;
inline constexpr float kWaveCanvasH = 122.0f;
inline constexpr float kRulerBotH = 16.0f;
inline constexpr float kSummaryBarH = 20.0f;

inline constexpr float kRightVizX = 652.0f, kRightVizW = 138.0f;
inline constexpr float kHexAreaH = 122.0f;
inline constexpr float kIoBoxY = 44.0f + 126.0f;
inline constexpr float kIoBoxH = 50.0f;

// Guarded font height for high-density 2-row BGA layout.
inline float fontPx (float basePx, float sc) noexcept
{
    return std::max (kMinFont, basePx * sc);
}

inline float zeroRounded (float v) noexcept
{
    return std::abs (v) < 0.05f ? 0.0f : v;
}

// ---------------------------------------------------------------------------
// Compact knob value formatting & direct-input parsing
// ---------------------------------------------------------------------------
enum class ValueFormat
{
    FreqHzK,        // 6500 -> "6.5kHz"
    HzInt,          // 120 -> "120Hz"
    MsInt,          // 80 -> "80ms"
    Percent1,       // 40.0 -> "40.0%"
    Percent0,       // 100.0 -> "100%"
    Db1,            // -12.0 -> "-12.0dB"
    Db0,            // -12.0 -> "-12dB"
    Db1Signed,      // 2.0 -> "+2.0dB", 0.0 -> "0.0dB"
    Q1,             // 1.0 -> "1.0Q"
    SemitonesSigned // 0.5 -> "+0.5st"
};

inline juce::String formatCompactValue (double value, ValueFormat fmt)
{
    switch (fmt)
    {
        case ValueFormat::FreqHzK:
            return juce::String (value / 1000.0, 1) + "kHz";
        case ValueFormat::HzInt:
        {
            const double z = std::abs (value) < 0.5 ? 0.0 : value;
            return juce::String (static_cast<int> (std::round (z))) + "Hz";
        }
        case ValueFormat::MsInt:
        {
            const double z = std::abs (value) < 0.5 ? 0.0 : value;
            return juce::String (static_cast<int> (std::round (z))) + "ms";
        }
        case ValueFormat::Percent1:
        {
            const double z = std::abs (value) < 0.05 ? 0.0 : value;
            return juce::String (z, 1) + "%";
        }
        case ValueFormat::Percent0:
        {
            const double z = std::abs (value) < 0.5 ? 0.0 : value;
            return juce::String (static_cast<int> (std::round (z))) + "%";
        }
        case ValueFormat::Db1:
        {
            const double z = std::abs (value) < 0.05 ? 0.0 : value;
            return juce::String (z, 1) + "dB";
        }
        case ValueFormat::Db0:
        {
            const double z = std::abs (value) < 0.5 ? 0.0 : value;
            return juce::String (static_cast<int> (std::round (z))) + "dB";
        }
        case ValueFormat::Db1Signed:
        {
            const double z = std::abs (value) < 0.05 ? 0.0 : value;
            const juce::String sign = (z > 0.0) ? "+" : "";
            return sign + juce::String (z, 1) + "dB";
        }
        case ValueFormat::Q1:
        {
            const double z = std::abs (value) < 0.05 ? 0.0 : value;
            return juce::String (z, 1) + "Q";
        }
        case ValueFormat::SemitonesSigned:
        {
            const double z = std::abs (value) < 0.05 ? 0.0 : value;
            const juce::String sign = (z > 0.0) ? "+" : "";
            return sign + juce::String (z, 1) + "st";
        }
    }
    return juce::String (value, 1);
}

// Strict compact-value parsing (review P1-1). This intentionally
// duplicates the host-side copy in Source/PluginProcessor.cpp
// (anonymous namespace): the processor must not gain a direct
// dependency on this GUI header. Keep the two in sync; the sync is
// covered by tests, not by sharing code -- testStrictCompactParse()
// in Tests/ProcessorTest.cpp checks this copy and
// testHostValueFromText() checks the host-side copy with the same
// invalid inputs.
// No noexcept: trim()/toLowerCase()/substring() allocate via
// juce::String, and noexcept would turn an allocation failure into
// std::terminate instead of letting the exception propagate to a
// caller that already allocates (the editor knob entry and the
// host text callback both run through JUCE text paths).
inline bool tryParseCompactValue (const juce::String& raw, double& outValue)
{
    juce::String s = raw.trim().toLowerCase();

    // Strip at most one trailing unit suffix (longest first, so
    // "dbfs" is removed as one unit and not as "db" + "fs").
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
    // containing at least one digit. No exponents, commas,
    // spaces or other characters are accepted.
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

inline double parseCompactValue (const juce::String& raw)
{
    // Lenient wrapper kept for callers that want 0.0 on invalid
    // input. The editor knob entry uses tryParseCompactValue()
    // instead, so an invalid entry keeps the current value
    // (review P1-1). Note this wrapper is now strict too:
    // "1.2.3" used to read as 1.2 and now yields 0.0.
    double v = 0.0;
    return tryParseCompactValue (raw, v) ? v : 0.0;
}

// ---------------------------------------------------------------------------
// Rotary knob drawing (flat BGA style, opaque disabled colours,
// strictly bounded bipolar centre marker inside bounds)
// ---------------------------------------------------------------------------
inline void drawRotaryKnob (juce::Graphics& g,
                            juce::Rectangle<float> bounds,
                            float posNorm,
                            bool hovered,
                            bool dragging,
                            bool enabled,
                            bool bipolar,
                            float bipolarCenterNorm,
                            float renderScale = 1.0f)
{
    const auto& p = kPalette;
    const float rs = juce::jmax (1.0f, renderScale);
    const float minDim = std::min (bounds.getWidth(), bounds.getHeight());
    if (minDim <= 4.0f)
        return;

    // Snap centre to physical pixel grid for symmetric dots & pointer.
    const float cx = (std::floor (bounds.getCentreX() * rs) + 0.5f) / rs;
    const float cy = (std::floor (bounds.getCentreY() * rs) + 0.5f) / rs;

    const float scale = minDim / 42.0f;
    const float arcR  = 14.5f * scale;
    const float dotR  = 18.2f * scale;
    const float dotRad = std::max (0.9f, 1.25f * scale);
    const float capR  = 10.6f * scale;
    const float arcW  = std::max (1.5f, 2.5f * scale);

    const float norm = juce::jlimit (0.0f, 1.0f, posNorm);
    const float origin = bipolar ? juce::jlimit (0.0f, 1.0f, bipolarCenterNorm) : 0.0f;
    const float ang = kKnobStartAngle + norm * kKnobSweep;
    const float originAng = kKnobStartAngle + origin * kKnobSweep;

    // 9 outer indicator dots
    for (int i = 0; i < 9; ++i)
    {
        const float t = static_cast<float> (i) / 8.0f;
        const float a = kKnobStartAngle + t * kKnobSweep;
        const bool lit = bipolar
            ? (t >= std::min (origin, norm) - 0.01f && t <= std::max (origin, norm) + 0.01f)
            : (t <= norm + 0.01f);
        const float dx = cx + std::sin (a) * dotR;
        const float dy = cy - std::cos (a) * dotR;
        g.setColour ((enabled && lit) ? p.accent : p.lineMuted);
        g.fillEllipse (dx - dotRad, dy - dotRad, dotRad * 2.0f, dotRad * 2.0f);
    }

    // Track arc
    {
        juce::Path track;
        track.addCentredArc (cx, cy, arcR, arcR, 0.0f, kKnobStartAngle, kKnobEndAngle, true);
        g.setColour (p.lineMuted);
        g.strokePath (track, juce::PathStrokeType (arcW, juce::PathStrokeType::mitered,
                                                   juce::PathStrokeType::butt));
    }

    // Active value arc
    if (std::abs (norm - origin) > 0.005f)
    {
        const float a0 = std::min (originAng, ang);
        const float a1 = std::max (originAng, ang);
        juce::Path valArc;
        valArc.addCentredArc (cx, cy, arcR, arcR, 0.0f, a0, a1, true);
        g.setColour (enabled ? p.accent : p.lineMuted);
        g.strokePath (valArc, juce::PathStrokeType (arcW, juce::PathStrokeType::mitered,
                                                    juce::PathStrokeType::butt));
    }

    // Bipolar centre tick (strictly clamped within minDim * 0.5f - 1.0f)
    if (bipolar)
    {
        const float ma = kKnobStartAngle + origin * kKnobSweep;
        const float maxR = std::max (arcR + 1.0f, minDim * 0.5f - 1.0f);
        const float rIn = std::min (16.0f * scale, maxR - 2.0f * scale);
        const float rOut = std::min (20.0f * scale, maxR);
        const float x0 = cx + std::sin (ma) * rIn;
        const float y0 = cy - std::cos (ma) * rIn;
        const float x1 = cx + std::sin (ma) * rOut;
        const float y1 = cy - std::cos (ma) * rOut;
        g.setColour (enabled ? p.inkBlack : p.lineMuted);
        g.drawLine (x0, y0, x1, y1, std::max (1.1f, 1.5f * scale));
    }

    // Cap
    g.setColour (enabled ? p.bgBase : p.dimBg);
    g.fillEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
    const juce::Colour capStroke = ! enabled ? p.lineMuted
                                 : (hovered || dragging) ? p.accent
                                 : p.inkBlack;
    g.setColour (capStroke);
    g.drawEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, std::max (1.1f, 1.5f * scale));

    // Pivot & pointer
    const float pivR = std::max (1.1f, 1.5f * scale);
    g.setColour (enabled ? p.inkBlack : p.lineMuted);
    g.fillEllipse (cx - pivR, cy - pivR, pivR * 2.0f, pivR * 2.0f);
    const float ptrLen = 9.0f * scale;
    g.drawLine (cx, cy, cx + std::sin (ang) * ptrLen, cy - std::cos (ang) * ptrLen,
                std::max (1.1f, 1.5f * scale));
}

// ---------------------------------------------------------------------------
// Module header (black index badge + bold title + double orange underline)
// ---------------------------------------------------------------------------
inline void drawModuleHeader (juce::Graphics& g,
                              float x, float y, float w, float sc,
                              const juce::String& indexText,
                              const juce::String& titleText,
                              const juce::Font& indexFont,
                              const juce::Font& titleFont,
                              const juce::String& rightMicro = {})
{
    const auto& p = kPalette;
    const float hdrH = 20.0f * sc;

    // Index badge
    const float idxW = 18.0f * sc;
    const float idxH = 16.0f * sc;
    const float idxY = y + (hdrH - idxH) * 0.5f - 1.0f * sc;
    g.setColour (p.inkBlack);
    g.fillRect (x, idxY, idxW, idxH);
    g.setColour (p.bgBase);
    g.setFont (indexFont);
    g.drawText (indexText, juce::Rectangle<float> (x, idxY, idxW, idxH),
                juce::Justification::centred, false);

    // Module title
    g.setColour (p.inkBlack);
    g.setFont (titleFont);
    g.drawText (titleText,
                juce::Rectangle<float> (x + idxW + 5.0f * sc, y - 1.0f * sc,
                                        w - idxW - 5.0f * sc, hdrH),
                juce::Justification::centredLeft, false);

    // Optional right micro-label
    if (rightMicro.isNotEmpty())
    {
        g.setColour (p.textSub);
        g.setFont (indexFont.withHeight (fontPx (8.8f, sc)));
        g.drawText (rightMicro,
                    juce::Rectangle<float> (x, y - 1.0f * sc, w, hdrH),
                    juce::Justification::centredRight, false);
    }

    // Double orange underline (1.5 px + 1.0 px)
    const float line1Y = y + hdrH - 1.5f * sc;
    const float line2Y = y + hdrH + 2.5f * sc;
    g.setColour (p.accent);
    g.fillRect (x, line1Y, w, std::max (1.0f, 1.5f * sc));
    g.fillRect (x, line2Y, w, std::max (0.8f, 1.0f * sc));
}

// ---------------------------------------------------------------------------
// 7-cell flat-top black honeycomb cluster (122 x 122 base area)
// ---------------------------------------------------------------------------
struct HoneycombCellInfo
{
    int index = 0; // 0..4 = bands, 5 = center RES, 6 = Q trigger
    juce::Point<float> centre;
    float radius = 0.0f;
    juce::Path poly;
};

inline std::array<HoneycombCellInfo, 7> buildHoneycombCells (float ox, float oy, float sc)
{
    std::array<HoneycombCellInfo, 7> cells;
    const float r = 20.0f * sc;
    const float gap = 2.5f * sc;
    const float d = std::sqrt (3.0f) * r + gap;
    const float cx = ox + kRightVizW * 0.5f * sc;
    const float cy = oy + 61.0f * sc;
    const float cos30 = std::cos (juce::MathConstants<float>::pi / 6.0f);

    const std::array<juce::Point<float>, 7> centres { {
        { cx,             cy - d },         // 0: 350
        { cx + d * cos30, cy - d * 0.5f },  // 1: 800
        { cx + d * cos30, cy + d * 0.5f },  // 2: 1.8k
        { cx - d * cos30, cy + d * 0.5f },  // 3: 4k
        { cx - d * cos30, cy - d * 0.5f },  // 4: 11k
        { cx,             cy },             // 5: RES center
        { cx,             cy + d }          // 6: Q trigger
    } };

    for (int i = 0; i < 7; ++i)
    {
        auto& c = cells[static_cast<size_t> (i)];
        c.index = i;
        c.centre = centres[static_cast<size_t> (i)];
        c.radius = r;
        for (int v = 0; v < 6; ++v)
        {
            const float a = static_cast<float> (v) * juce::MathConstants<float>::pi / 3.0f;
            const float px = c.centre.x + std::cos (a) * r;
            const float py = c.centre.y + std::sin (a) * r;
            if (v == 0) c.poly.startNewSubPath (px, py);
            else        c.poly.lineTo (px, py);
        }
        c.poly.closeSubPath();
    }
    return cells;
}

inline void drawHoneycombCluster (juce::Graphics& g,
                                  const std::array<HoneycombCellInfo, 7>& cells,
                                  const std::array<float, 5>& bandGrDb,
                                  float maxResGrDb,
                                  float qValue,
                                  bool resOn,
                                  float sc,
                                  const juce::Font& monoTop,
                                  const juce::Font& monoVal)
{
    const auto& p = kPalette;
    static const char* kBandLabels[5] = { "350", "800", "1.8k", "4k", "11k" };
    const float strokeW = std::max (1.2f, 1.8f * sc);

    for (int i = 0; i < 7; ++i)
    {
        const auto& c = cells[static_cast<size_t> (i)];
        const bool isBand = (i < 5);
        const bool isCenter = (i == 5);
        const bool isQ = (i == 6);

        // Clean light background cohesive with the white/orange/black UI
        g.setColour (isCenter ? p.hexCenter : (resOn || isQ ? p.bgBase : p.dimBg));
        g.fillPath (c.poly);

        float frac = 0.0f;
        float gr = 0.0f;
        if (isBand)
        {
            gr = resOn ? std::max (0.0f, bandGrDb[static_cast<size_t> (i)]) : 0.0f;
            frac = juce::jlimit (0.0f, 1.0f, gr / 12.0f);
            if (frac > 0.005f)
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (c.poly);
                const float fh = c.radius * 2.0f * frac;
                g.setColour (p.accent);
                g.fillRect (c.centre.x - c.radius, c.centre.y + c.radius - fh,
                            c.radius * 2.0f, fh);
            }
        }
        else if (isCenter)
        {
            gr = resOn ? std::max (0.0f, maxResGrDb) : 0.0f;
            frac = juce::jlimit (0.0f, 1.0f, gr / 12.0f);
            if (frac > 0.005f)
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (c.poly);
                const float fh = c.radius * 2.0f * frac;
                g.setColour (p.accent2);
                g.fillRect (c.centre.x - c.radius, c.centre.y + c.radius - fh,
                            c.radius * 2.0f, fh);
            }
        }

        // Border stroke: dark black for RES center anchor, crisp orange for bands
        const juce::Colour borderCol = isCenter ? p.inkBlack
                                     : isQ ? p.inkBlack
                                     : (resOn ? p.accent : p.lineMuted);
        g.setColour (borderCol);
        g.strokePath (c.poly, juce::PathStrokeType (strokeW, juce::PathStrokeType::mitered));

        // Labels (dark #141414 on light/orange fills for maximum legibility)
        const float boxW = c.radius * 2.0f;
        const juce::Colour fg = (! resOn && ! isQ) ? p.textMuted : p.inkBlack;
        if (isQ)
        {
            g.setColour (p.inkBlack);
            g.setFont (monoTop);
            g.drawText ("Q " + juce::String (qValue, 1),
                        juce::Rectangle<float> (c.centre.x - c.radius, c.centre.y - 7.0f * sc,
                                                boxW, 14.0f * sc),
                        juce::Justification::centred, false);
        }
        else
        {
            const juce::String topTxt = isCenter ? juce::String ("RES") : juce::String (kBandLabels[i]);
            const float val = isCenter ? (resOn ? std::max (0.0f, maxResGrDb) : 0.0f) : gr;
            const juce::String valTxt = "-" + juce::String (zeroRounded (val), 1);

            g.setColour (fg);
            g.setFont (monoTop);
            g.drawText (topTxt,
                        juce::Rectangle<float> (c.centre.x - c.radius, c.centre.y - 11.0f * sc,
                                                boxW, 12.0f * sc),
                        juce::Justification::centred, false);

            g.setColour (fg);
            g.setFont (monoVal);
            g.drawText (valTxt,
                        juce::Rectangle<float> (c.centre.x - c.radius, c.centre.y + 0.5f * sc,
                                                boxW, 12.0f * sc),
                        juce::Justification::centred, false);
        }
    }
}

// ---------------------------------------------------------------------------
// Vertical 4-ring stepped column (opaque stepped orange palette)
// ---------------------------------------------------------------------------
inline void drawVerticalRings (juce::Graphics& g,
                               float cx, float topY, float stepY,
                               float radius, float strokeW)
{
    const auto& p = kPalette;
    const std::array<juce::Colour, 4> cols { { p.accent, p.accent2, p.accent3, p.accent4 } };
    for (int i = 0; i < 4; ++i)
    {
        const float cy = topY + static_cast<float> (i) * stepY;
        g.setColour (cols[static_cast<size_t> (i)]);
        g.drawEllipse (cx - radius, cy - radius, radius * 2.0f, radius * 2.0f, strokeW);
    }
}

// ---------------------------------------------------------------------------
// 45-degree double parallel circuit traces, vias, bypass & audition lines
// Carefully routed so step-down [03]->[04] stays >= 3-4 px clear of
// [04]/[05] bypass lines and R-Delta stays inside y = 508..513 (inner edge).
// ---------------------------------------------------------------------------
inline void drawCircuitTraces (juce::Graphics& g, float sc,
                               bool transientOff, bool deesserOff,
                               bool resOff, bool toneLevOff,
                               int auditionMode /* 0=none, 1=SC, 2=D-Delta, 3=R-Delta */)
{
    const auto& p = kPalette;

    auto makePoly = [sc] (std::initializer_list<float> coords)
    {
        juce::Path path;
        const float* d = coords.begin();
        const int n = static_cast<int> (coords.size());
        if (n >= 2)
            path.startNewSubPath (d[0] * sc, d[1] * sc);
        for (int i = 2; i + 1 < n; i += 2)
            path.lineTo (d[i] * sc, d[i + 1] * sc);
        return path;
    };

    auto dbl = [&] (const juce::Path& p1, const juce::Path& p2,
                    juce::Colour c1, juce::Colour c2, float wBase = 1.4f)
    {
        const juce::PathStrokeType st (std::max (0.9f, wBase * sc), juce::PathStrokeType::mitered);
        g.setColour (c1);
        g.strokePath (p1, st);
        g.setColour (c2);
        g.strokePath (p2, st);
    };

    auto via = [&] (float vx, float vy, juce::Colour fill = kPalette.accent,
                    juce::Colour stroke = kPalette.inkBlack)
    {
        const float r = 2.6f * sc;
        g.setColour (fill);
        g.fillEllipse (vx * sc - r, vy * sc - r, r * 2.0f, r * 2.0f);
        g.setColour (stroke);
        g.drawEllipse (vx * sc - r, vy * sc - r, r * 2.0f, r * 2.0f, std::max (0.9f, 1.3f * sc));
    };

    // Upper row: 01 -> 02
    dbl (makePoly ({ 174, 239, 179, 239, 184, 234, 194, 234 }),
         makePoly ({ 174, 243, 181, 243, 186, 238, 194, 238 }),
         p.accent, p.accent3);
    via (184, 236);

    // Upper row: 02 -> 03
    dbl (makePoly ({ 390, 239, 395, 239, 400, 234, 410, 234 }),
         makePoly ({ 390, 243, 397, 243, 402, 238, 410, 238 }),
         p.accent, p.accent3);
    via (400, 236);

    // Right-edge step down: 03 -> 04 (clear of [04]/[05] bypass lines at y = 373..378)
    dbl (makePoly ({ 790, 240, 795, 245, 795, 362, 790, 367, 10, 367, 5, 372, 5, 386, 10, 386 }),
         makePoly ({ 790, 244, 792, 246, 792, 364, 787, 369,  9, 369, 4, 374, 4, 389, 10, 389 }),
         p.accent, p.accent4, 1.2f);

    // Lower row: 04 -> 05
    dbl (makePoly ({ 386, 385, 391, 385, 396, 380, 406, 380 }),
         makePoly ({ 386, 389, 393, 389, 398, 384, 406, 384 }),
         p.accent, p.accent3);
    via (396, 382);

    // Lower row: 05 -> 06
    dbl (makePoly ({ 658, 385, 663, 385, 668, 380, 678, 380 }),
         makePoly ({ 658, 389, 665, 389, 670, 384, 678, 384 }),
         p.accent, p.accent3);
    via (668, 382);

    // Bypass double lines (black + orange) when modules are OFF
    if (transientOff)
    {
        dbl (makePoly ({ 192, 227, 198, 223, 386, 223, 392, 227 }),
             makePoly ({ 192, 229, 198, 226, 386, 226, 392, 229 }),
             p.inkBlack, p.accent, 1.3f);
    }
    if (deesserOff)
    {
        dbl (makePoly ({ 408, 227, 414, 223, 784, 223, 790, 227 }),
             makePoly ({ 408, 229, 414, 226, 784, 226, 790, 229 }),
             p.inkBlack, p.accent, 1.3f);
    }
    if (resOff)
    {
        dbl (makePoly ({ 10, 376, 16, 373, 382, 373, 388, 376 }),
             makePoly ({ 10, 378, 16, 375, 382, 375, 388, 378 }),
             p.inkBlack, p.accent, 1.3f);
    }
    if (toneLevOff)
    {
        dbl (makePoly ({ 404, 376, 410, 373, 654, 373, 660, 376 }),
             makePoly ({ 404, 378, 410, 375, 654, 375, 660, 378 }),
             p.inkBlack, p.accent, 1.3f);
    }

    // Audition direct routing line to [06] OUTPUT (bold black + orange)
    if (auditionMode == 1 || auditionMode == 2) // SC Listen / D-Delta
    {
        dbl (makePoly ({ 730, 366, 730, 376 }),
             makePoly ({ 734, 366, 734, 376 }),
             p.inkBlack, p.accent, 2.2f);
        via (732, 371);
    }
    else if (auditionMode == 3) // R-Delta (kept strictly inside y = 508..513)
    {
        dbl (makePoly ({ 190, 509, 194, 513, 728, 513, 732, 509 }),
             makePoly ({ 190, 508, 195, 510, 727, 510, 732, 508 }),
             p.inkBlack, p.accent, 1.8f);
        via (732, 510);
    }
}
} // namespace sd::bga
