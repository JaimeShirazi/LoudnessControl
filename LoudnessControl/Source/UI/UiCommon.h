#pragma once

#include <JuceHeader.h>
#include <cmath>

namespace loudness::ui
{
namespace colours
{
    inline const juce::Colour background { 0xff101720 };
    inline const juce::Colour panel      { 0xff1a2532 };
    inline const juce::Colour plot       { 0xff131e2a };
    inline const juce::Colour border     { 0xff344454 };
    inline const juce::Colour track      { 0xff364653 };
    inline const juce::Colour text       { 0xffe1e8ef };
    inline const juce::Colour target     { 0xff40c9f5 };
    inline const juce::Colour downward   { 0xffff667d };
    inline const juce::Colour upward     { 0xff60df92 };
    inline const juce::Colour pregain    { 0xffbd87ee };
    inline const juce::Colour silence    { 0xffe8c75a };
    inline const juce::Colour limiter    { 0xffffa064 };
    inline const juce::Colour neutral    { 0xffbdcbd9 };
}

// Pass embedded typefaces in the editor constructor; no global font state.
struct Fonts
{
    enum class Style { headerBold, headerRegular, headerVersion, regular };

    juce::Typeface::Ptr headerBold, headerRegular, headerVersion, regular;

    const juce::Typeface::Ptr getTypeface(Style style) const
    {
        switch (style)
        {
            case Style::headerBold:       return headerBold;
            case Style::headerRegular:    return headerRegular;
            case Style::headerVersion:    return headerVersion;
            default: case Style::regular: return regular;
        }
    }

    juce::Font make(float height, Style style = Style::regular) const
    {
       const auto& face = getTypeface(style);
       #if JUCE_MAJOR_VERSION >= 8
        if (face != nullptr)
            return juce::Font(juce::FontOptions(face).withHeight(height));
        return juce::Font(juce::FontOptions(height, juce::Font::plain));
       #else
        if (face != nullptr)
            return juce::Font(face).withHeight(height);
        return juce::Font(height, juce::Font::plain);
       #endif
    }
};

namespace icons
{
    // The public icon format is a filled Path. Convert outline artwork to a
    // filled path first, so arbitrary icons can use the same button renderer.
    inline juce::Path outline(const juce::Path& path, float width = 1.8f)
    {
        juce::Path result;
        juce::PathStrokeType(width, juce::PathStrokeType::curved,
                            juce::PathStrokeType::rounded).createStrokedPath(result, path);
        return result;
    }

    inline juce::Path power()
    {
        juce::Path p;
        p.addCentredArc(12.0f, 12.0f, 8.0f, 8.0f, 0.0f,
                        0.62f, juce::MathConstants<float>::twoPi - 0.62f, true);
        p.startNewSubPath(12.0f, 2.0f);
        p.lineTo(12.0f, 12.0f);
        return outline(p);
    }

    inline juce::Path link()
    {
        juce::Path p;
        p.addRoundedRectangle(1.5f, 8.0f, 12.0f, 8.0f, 4.0f);
        p.addRoundedRectangle(10.5f, 8.0f, 12.0f, 8.0f, 4.0f);
        p.applyTransform(juce::AffineTransform::rotation(-0.65f, 12.0f, 12.0f));
        return outline(p);
    }

    inline juce::Path gear()
    {
        juce::Path p;
        constexpr auto tau = juce::MathConstants<float>::twoPi;
        for (int i = 0; i < 32; ++i)
        {
            const auto angle = tau * static_cast<float>(i) / 32.0f;
            const auto radius = (i % 4 == 1 || i % 4 == 2) ? 11.0f : 8.5f;
            const auto x = 12.0f + std::sin(angle) * radius;
            const auto y = 12.0f - std::cos(angle) * radius;
            if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
        }
        p.closeSubPath();
        p.addEllipse(8.0f, 8.0f, 8.0f, 8.0f);
        p.setUsingNonZeroWinding(false);
        return p;
    }
}
}
