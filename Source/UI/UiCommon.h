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

        p.startNewSubPath(13.812936f, 7.0f);
        p.lineTo(12.0f, 7.0f);
        p.lineTo(1.0f, 7.0f);
        p.lineTo(1.0f, 23.0f);
        p.lineTo(2.0f, 23.0f);
        p.cubicTo(6.999995f, 23.0f, 7.000005f, 10.0f, 12.0f, 10.0f);
        p.cubicTo(16.999995f, 10.0f, 17.000005f, 23.0f, 22.0f, 23.0f);
        p.lineTo(23.0f, 23.0f);
        p.lineTo(23.0f, 12.025766f);
        p.cubicTo(22.502942f, 12.169856f, 21.897097f, 12.123346f, 21.529297f, 12.121096f);
        p.cubicTo(21.240373f, 12.119296f, 20.969267f, 12.115196f, 20.738281f, 12.115196f);
        p.cubicTo(20.620266f, 12.313791f, 20.483898f, 12.549369f, 20.337891f, 12.79879f);
        p.cubicTo(20.015826f, 13.348965f, 19.441524f, 14.581947f, 18.488281f, 14.320275f);
        p.cubicTo(17.534995f, 14.058601f, 17.671841f, 12.705852f, 17.675781f, 12.068321f);
        p.cubicTo(17.677581f, 11.779398f, 17.681681f, 11.508292f, 17.681681f, 11.277306f);
        p.cubicTo(17.483085f, 11.159291f, 17.247508f, 11.022923f, 16.998087f, 10.876915f);
        p.cubicTo(16.674686f, 10.687601f, 16.116449f, 10.410405f, 15.763712f, 10.021446f);
        p.cubicTo(15.598598f, 10.167403f, 15.331427f, 10.317134f, 14.943399f, 10.263634f);
        p.cubicTo(14.313808f, 10.176881f, 14.133612f, 9.6624789f, 14.091797f, 9.546875f);
        p.cubicTo(13.927002f, 9.0912733f, 13.866103f, 7.905495f, 13.812936f, 7.0f);
        p.closeSubPath();
        p.startNewSubPath(23.0f, 9.8986483f);
        p.lineTo(23.0f, 7.0f);
        p.lineTo(21.532448f, 7.0f);
        p.cubicTo(21.618438f, 7.4502752f, 21.583988f, 7.9481612f, 21.582028f, 8.2675781f);
        p.cubicTo(21.580228f, 8.5565018f, 21.576128f, 8.827608f, 21.576128f, 9.0585938f);
        p.cubicTo(21.774723f, 9.1766086f, 22.010301f, 9.3129765f, 22.259722f, 9.4589844f);
        p.cubicTo(22.453526f, 9.572409f, 22.731975f, 9.7171188f, 23.0f, 9.8986483f);
        p.closeSubPath();
        p.startNewSubPath(19.228311f, 7.0f);
        p.lineTo(17.06551f, 7.0f);
        p.cubicTo(16.9407f, 7.3473365f, 16.790543f, 7.7863469f, 16.630859f, 8.2363281f);
        p.cubicTo(17.032714f, 8.1861081f, 17.449155f, 8.2131441f, 17.728516f, 8.2148441f);
        p.cubicTo(18.017439f, 8.2166441f, 18.288545f, 8.2207941f, 18.519531f, 8.2207041f);
        p.cubicTo(18.637546f, 8.0221093f, 18.773914f, 7.7865311f, 18.919922f, 7.5371104f);
        p.cubicTo(19.004662f, 7.3923493f, 19.106594f, 7.1998737f, 19.228311f, 7.0f);
        p.closeSubPath();

        p.startNewSubPath(19.9616947f, 5.5747472f);
        p.cubicTo(19.9324631f, 5.7867785f, 16.5864045f, 5.8355715f, 16.4158059f, 5.9648304f);
        p.cubicTo(16.2452072f, 6.0940894f, 15.2928389f, 9.3021236f, 15.0808076f, 9.2728921f);
        p.cubicTo(14.8687762f, 9.2436605f, 14.8199832f, 5.8976019f, 14.6907243f, 5.7270033f);
        p.cubicTo(14.5614653f, 5.5564047f, 11.3534311f, 4.6040363f, 11.3826626f, 4.392005f);
        p.cubicTo(11.4118942f, 4.1799736f, 14.7579528f, 4.1311807f, 14.9285514f, 4.0019217f);
        p.cubicTo(15.0991501f, 3.8726627f, 16.0515184f, 0.6646285f, 16.2635498f, 0.6938601f);
        p.cubicTo(16.4755811f, 0.7230916f, 16.5243741f, 4.0691502f, 16.653633f, 4.2397488f);
        p.cubicTo(16.782892f, 4.4103475f, 19.9909262f, 5.3627158f, 19.9616947f, 5.5747472f);
        p.closeSubPath();

        p.startNewSubPath(22.8169283f, 11.0428278f);
        p.cubicTo(22.7750783f, 11.1952888f, 20.3211563f, 11.0634378f, 20.1837563f, 11.1416478f);
        p.cubicTo(20.0463553f, 11.2198578f, 18.9068903f, 13.3971808f, 18.7544283f, 13.3553288f);
        p.cubicTo(18.6019673f, 13.3134788f, 18.7338183f, 10.8595568f, 18.6556083f, 10.7221568f);
        p.cubicTo(18.5773983f, 10.5847558f, 16.400075f, 9.4452908f, 16.4419272f, 9.2928288f);
        p.cubicTo(16.4837792f, 9.1403678f, 18.9376993f, 9.2722188f, 19.0750993f, 9.1940088f);
        p.cubicTo(19.2125003f, 9.1157988f, 20.3519653f, 6.9384758f, 20.5044273f, 6.9803278f);
        p.cubicTo(20.6568883f, 7.0221778f, 20.5250373f, 9.4760998f, 20.6032473f, 9.6134998f);
        p.cubicTo(20.6814573f, 9.7509008f, 22.8587803f, 10.8903658f, 22.8169283f, 11.0428278f);
        p.lineTo(22.8169283f, 11.0428278f);
        p.closeSubPath();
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
