#pragma once

#include <JuceHeader.h>
#include "UiText.h"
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
    inline const juce::Colour tonal      { 0xffbd87ee };
    inline const juce::Colour spatial    { 0xfff58dcb };
    inline const juce::Colour bandwidth  { 0xff528bff };
    inline const juce::Colour trace      { 0xff9aa0a8 };
    inline const juce::Colour downward   { 0xffff667d };
    inline const juce::Colour upward     { 0xff60df92 };
    inline const juce::Colour pregain    { 0xffffffff };
    inline const juce::Colour silence    { 0xffe8c75a };
    inline const juce::Colour limiter    { 0xffffa064 };
    inline const juce::Colour neutral    { 0xffbdcbd9 };

    inline juce::Colour display(juce::Colour colour)
    {
        if (!UiPreferences::simpleGui()) return colour;
        if (colour == background) return juce::Colour(0xff090f1b);
        if (colour == panel)      return juce::Colour(0xff111b2a);
        if (colour == plot)       return juce::Colour(0xff0b1422);
        if (colour == border)     return juce::Colour(0xff687f9a);
        if (colour == track)      return juce::Colour(0xff435974);
        if (colour == text)       return juce::Colour(0xfff4f8ff);
        if (colour == target)     return juce::Colour(0xff37daf1);
        if (colour == bandwidth)  return juce::Colour(0xff619aff);
        if (colour == tonal)      return juce::Colour(0xffae8aff);
        if (colour == spatial)    return juce::Colour(0xffff78d0);
        if (colour == downward)   return juce::Colour(0xffff6170);
        if (colour == upward)     return juce::Colour(0xff58eb8c);
        if (colour == limiter)    return juce::Colour(0xffffa14a);
        if (colour == silence)    return juce::Colour(0xffffdb55);
        return colour;
    }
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

inline void drawTitleShadow(juce::Graphics& g, const juce::Font& font,
                            const juce::String& title, juce::Rectangle<float> bounds)
{
    constexpr int titleShadowRadius = 4;
    constexpr float titleShadowSpread = 3.0f;
    constexpr float titleShadowStrength = 1.0f;

    if (title.isEmpty() || bounds.isEmpty()) return;

    juce::GlyphArrangement glyphs;
    glyphs.addFittedText(
        font, title,
        bounds.getX(), bounds.getY(),
        bounds.getWidth(), bounds.getHeight(),
        juce::Justification::centred, 1);

    juce::Path path;
    glyphs.createPath(path);
    if (path.isEmpty()) return;

    // Leave room for both the spread and subsequent blur.
    const auto padding = static_cast<int>(
        std::ceil(titleShadowSpread)) + titleShadowRadius + 2;

    const auto maskBounds = path.getBounds()
        .getSmallestIntegerContainer().expanded(padding);

    juce::Image mask(
        juce::Image::SingleChannel,
        maskBounds.getWidth(), maskBounds.getHeight(),
        true, juce::SoftwareImageType());

    {
        juce::Graphics mg(mask);
        mg.setOrigin(-maskBounds.getX(), -maskBounds.getY());
        mg.setColour(juce::Colours::white);

        // Render the original glyphs.
        mg.fillPath(path);

        // Expand the silhouette equally in all directions.
        if (titleShadowSpread > 0.0f)
        {
            mg.strokePath(path, juce::PathStrokeType(
                titleShadowSpread * 2.0f,
                juce::PathStrokeType::curved,
                juce::PathStrokeType::rounded));
        }
    }

    // Blur the expanded silhouette.
    const juce::DropShadow shadow(
        juce::Colours::black.withAlpha(titleShadowStrength),
        titleShadowRadius,
        maskBounds.getPosition());

    shadow.drawForImage(g, mask);
}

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

    inline juce::Path ear()
    {
        juce::Path p;
        p.startNewSubPath(5.0f, 9.0f);
        p.cubicTo(5.0f, 0.0f, 20.0f, 0.0f, 20.0f, 9.0f);
        p.cubicTo(20.0f, 14.0f, 14.5f, 15.0f, 14.0f, 19.0f);
        p.cubicTo(13.5f, 23.0f, 7.0f, 23.0f, 7.0f, 18.5f);
        p.startNewSubPath(9.0f, 9.5f);
        p.cubicTo(9.0f, 5.0f, 16.0f, 5.0f, 16.0f, 9.5f);
        p.cubicTo(16.0f, 12.0f, 12.5f, 12.0f, 12.5f, 14.5f);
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

    inline juce::Path question()
    {
        juce::Path hook;
        hook.startNewSubPath(6.5f, 7.5f);
        hook.cubicTo(7.0f, 0.0f, 19.0f, 0.5f, 18.0f, 8.0f);
        hook.cubicTo(17.7f, 11.8f, 11.8f, 11.7f, 11.8f, 16.0f);
        auto p = outline(hook, 2.6f);
        p.addEllipse(10.2f, 19.0f, 3.2f, 3.2f);
        return p;
    }

    inline juce::Path bandwidthExtension()
    {
        juce::Path p;
        p.addRoundedRectangle(1.0f, 10.0f, 22.0f, 1.8f, 0.9f);
        p.startNewSubPath(2.0f, 11.7f);
        p.lineTo(22.0f, 11.7f);
        p.lineTo(22.0f, 21.0f);
        p.cubicTo(15.0f, 21.0f, 16.0f, 11.7f, 12.0f, 11.7f);
        p.cubicTo(8.0f, 11.7f, 9.0f, 21.0f, 2.0f, 21.0f);
        p.closeSubPath();

        const auto sparkle = [&p](float x, float y, float r)
        {
            p.startNewSubPath(x, y-r);
            p.lineTo(x+0.27f*r, y-0.27f*r); p.lineTo(x+r, y);
            p.lineTo(x+0.27f*r, y+0.27f*r); p.lineTo(x, y+r);
            p.lineTo(x-0.27f*r, y+0.27f*r); p.lineTo(x-r, y);
            p.lineTo(x-0.27f*r, y-0.27f*r); p.closeSubPath();
        };
        sparkle(9.0f, 4.8f, 3.5f);
        sparkle(17.0f, 5.5f, 2.6f);
        return p;
    }

    inline juce::Path splitDirections(bool separated)
    {
        juce::Path p;
        const float up = separated ? 7.5f : 12.0f;
        const float down = separated ? 16.5f : 12.0f;
        p.startNewSubPath(up, separated ? 16.0f : 21.0f);
        p.lineTo(up, 3.0f);
        p.startNewSubPath(up-4.0f, 7.0f); p.lineTo(up, 3.0f); p.lineTo(up+4.0f, 7.0f);
        if (separated) { p.startNewSubPath(down, 8.0f); p.lineTo(down, 21.0f); }
        p.startNewSubPath(down-4.0f, 17.0f); p.lineTo(down, 21.0f); p.lineTo(down+4.0f, 17.0f);
        return outline(p, 1.8f);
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
