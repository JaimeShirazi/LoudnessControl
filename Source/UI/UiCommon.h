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

        p.startNewSubPath(8.5526042f, 7.0f);
        p.lineTo(1.0f, 7.0f);
        p.lineTo(1.0f, 23.0f);
        p.lineTo(2.0f, 23.0f);
        p.cubicTo(6.999995f, 23.0f, 7.000005f, 10.0f, 12.0f, 10.0f);
        p.cubicTo(16.999995f, 10.0f, 17.000005f, 23.0f, 22.0f, 23.0f);
        p.lineTo(23.0f, 23.0f);
        p.lineTo(23.0f, 13.601132f);
        p.cubicTo(22.595222f, 13.734027f, 22.136885f, 13.744615f, 21.863281f, 13.773438f);
        p.cubicTo(21.650592f, 13.795838f, 21.43939f, 13.818518f, 21.259766f, 13.837888f);
        p.cubicTo(21.176906f, 13.998453f, 21.081961f, 14.186696f, 20.984375f, 14.37695f);
        p.cubicTo(20.740113f, 14.853164f, 20.306918f, 16.005511f, 19.355469f, 15.828122f);
        p.cubicTo(18.404478f, 15.650811f, 18.417364f, 14.420606f, 18.361328f, 13.888669f);
        p.cubicTo(18.338928f, 13.67598f, 18.316248f, 13.464778f, 18.296878f, 13.285153f);
        p.cubicTo(18.136312f, 13.202293f, 17.948069f, 13.107349f, 17.757815f, 13.009763f);
        p.cubicTo(17.281602f, 12.765501f, 16.129256f, 12.332306f, 16.306644f, 11.380856f);
        p.cubicTo(16.483947f, 10.429867f, 17.714159f, 10.442752f, 18.246097f, 10.386716f);
        p.cubicTo(18.458786f, 10.364306f, 18.669987f, 10.341636f, 18.849612f, 10.322266f);
        p.cubicTo(18.932469f, 10.1617f, 19.027414f, 9.9734571f, 19.125f, 9.7832031f);
        p.cubicTo(19.353996f, 9.3367528f, 19.749694f, 8.2946955f, 20.582031f, 8.3125f);
        p.cubicTo(20.637521f, 8.31369f, 20.694441f, 8.32094f, 20.753906f, 8.332031f);
        p.cubicTo(21.704897f, 8.5093415f, 21.692011f, 9.7395468f, 21.748047f, 10.2714837f);
        p.cubicTo(21.770447f, 10.4841737f, 21.793127f, 10.6953747f, 21.812497f, 10.8749997f);
        p.cubicTo(21.973063f, 10.9578597f, 22.161306f, 11.0528047f, 22.351559f, 11.1503907f);
        p.cubicTo(22.515063f, 11.2342507f, 22.75827f, 11.3403917f, 22.999997f, 11.4821297f);
        p.lineTo(22.999997f, 7.0f);
        p.lineTo(19.282697f, 7.0f);
        p.cubicTo(19.004658f, 7.019488f, 18.746188f, 7.037648f, 18.5332f, 7.056641f);
        p.cubicTo(18.240516f, 7.9118617f, 17.76695f, 9.5613082f, 17.423825f, 10.0625004f);
        p.cubicTo(17.353785f, 10.1648064f, 17.045845f, 10.6194724f, 16.414059f, 10.5429694f);
        p.cubicTo(15.782339f, 10.466476f, 15.592403f, 9.9500785f, 15.548828f, 9.8339844f);
        p.cubicTo(15.360462f, 9.3321267f, 15.288342f, 7.93913f, 15.219145f, 7.0f);
        p.lineTo(12.0f, 7.0f);
        p.lineTo(11.240265f, 7.0f);
        p.cubicTo(11.194235f, 7.1339796f, 11.145965f, 7.2758381f, 11.095703f, 7.421875f);
        p.cubicTo(10.899934f, 7.9906784f, 10.57216f, 9.3482056f, 9.5390625f, 9.1972656f);
        p.cubicTo(8.505638f, 9.0462778f, 8.5794773f, 7.6520066f, 8.5546875f, 7.0507812f);
        p.cubicTo(8.5539873f, 7.0337996f, 8.5532931f, 7.0168707f, 8.5526042f, 7.0f);
        p.closeSubPath();

        p.startNewSubPath(13.0641879f, 5.6864491f);
        p.cubicTo(13.0427057f, 5.833481f, 10.7163409f, 5.8148964f, 10.5971835f, 5.9036735f);
        p.cubicTo(10.478026f, 5.9924506f, 9.8302539f, 8.2268879f, 9.6832219f, 8.2054058f);
        p.cubicTo(9.53619f, 8.1839236f, 9.5547746f, 5.8575588f, 9.4659975f, 5.7384014f);
        p.cubicTo(9.3772204f, 5.619244f, 7.14278312f, 4.9714718f, 7.16426525f, 4.8244398f);
        p.cubicTo(7.18574738f, 4.6774079f, 9.5121122f, 4.6959925f, 9.6312696f, 4.6072154f);
        p.cubicTo(9.7504271f, 4.5184383f, 10.3981992f, 2.28400104f, 10.5452312f, 2.30548316f);
        p.cubicTo(10.6922631f, 2.32696529f, 10.6736785f, 4.6533301f, 10.7624556f, 4.7724875f);
        p.cubicTo(10.8512327f, 4.891645f, 13.08567f, 5.5394172f, 13.0641879f, 5.6864491f);
        p.closeSubPath();

        p.startNewSubPath(21.4319358f, 5.7111209f);
        p.cubicTo(21.4057202f, 5.92762f, 17.995638f, 6.0167513f, 17.8240128f, 6.1513021f);
        p.cubicTo(17.6523876f, 6.2858529f, 16.7519226f, 9.5761064f, 16.5354235f, 9.5498909f);
        p.cubicTo(16.3189244f, 9.5236753f, 16.2297931f, 6.1135931f, 16.0952423f, 5.9419679f);
        p.cubicTo(15.9606915f, 5.7703427f, 12.670438f, 4.8698778f, 12.6966535f, 4.6533786f);
        p.cubicTo(12.7228691f, 4.4368795f, 16.1329513f, 4.3477482f, 16.3045765f, 4.2131974f);
        p.cubicTo(16.4762017f, 4.0786466f, 17.3766667f, 0.78839308f, 17.5931658f, 0.81460863f);
        p.cubicTo(17.8096649f, 0.84082419f, 17.8987962f, 4.2509064f, 18.033347f, 4.4225316f);
        p.cubicTo(18.1678978f, 4.5941568f, 21.4581513f, 5.4946218f, 21.4319358f, 5.7111209f);
        p.closeSubPath();

        p.startNewSubPath(22.8197996f, 12.5949855f);
        p.cubicTo(22.7954696f, 12.7254775f, 20.7411786f, 12.8465225f, 20.6317036f, 12.9215905f);
        p.cubicTo(20.5222296f, 12.9966605f, 19.6690416f, 14.8693145f, 19.5385496f, 14.8449855f);
        p.cubicTo(19.4080576f, 14.8206555f, 19.2870126f, 12.7663645f, 19.2119446f, 12.6568895f);
        p.cubicTo(19.1368746f, 12.5474155f, 17.2642205f, 11.6942275f, 17.2885494f, 11.5637355f);
        p.cubicTo(17.3128784f, 11.4332435f, 19.3671706f, 11.3121985f, 19.4766456f, 11.2371305f);
        p.cubicTo(19.5861196f, 11.1620605f, 20.4393076f, 9.2894065f, 20.5697996f, 9.3137355f);
        p.cubicTo(20.7002916f, 9.3380655f, 20.8213366f, 11.3923565f, 20.8964046f, 11.5018315f);
        p.cubicTo(20.9714746f, 11.6113055f, 22.8441286f, 12.4644935f, 22.8197996f, 12.5949855f);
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
