#pragma once

#include <JuceHeader.h>
#include "UiText.h"
#include <cmath>

namespace loudness::ui
{
class EditorRenderRoot : public juce::Component
{
public:
    bool isLiveResizing() const noexcept { return liveResize; }

protected:
    bool liveResize = false;
};

// Temporary paint quality is local to the editor. Layout and palette still
// follow the actual Simple GUI preference.
inline bool useFlatRendering(const juce::Component& component)
{
    if (UiPreferences::simpleGui()) return true;
    const auto* editor = component.findParentComponentOfClass<EditorRenderRoot>();
    return editor != nullptr && editor->isLiveResizing();
}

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
    enum class Style { headerBold, headerRegular, headerVersion, regular, numeric };

    struct LanguageFaces
    {
        LanguageFaces();
        juce::Typeface::Ptr japanese, simplifiedChinese;
    };

    juce::Typeface::Ptr headerBold, headerRegular, headerVersion, regular;
    juce::SharedResourcePointer<LanguageFaces> languageFaces;

    const juce::Typeface::Ptr getTypeface(Style style, UiLanguage language) const
    {
        switch (style)
        {
            case Style::headerBold:       return headerBold;
            case Style::headerRegular:    return headerRegular;
            case Style::headerVersion:    return headerVersion;
            case Style::regular:
                switch (language)
                {
                    case UiLanguage::japanese:          return languageFaces->japanese;
                    case UiLanguage::simplifiedChinese: return languageFaces->simplifiedChinese;
                    default: break;
                }
                break;
            case Style::numeric: break;
        }
        return regular;
    }

    juce::Font make(float height, Style style = Style::regular,
                    UiLanguage language = resolvedUiLanguage(UiPreferences::language())) const
    {
       const auto& face = getTypeface(style, language);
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

// Local to this editor, including the JUCE menus it opens.
class EditorLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    explicit EditorLookAndFeel(const Fonts& f) : fonts(f) {}
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return fonts.make(17.0f); }
    juce::Font getComboBoxFont(juce::ComboBox& box) override
    {
        return box.getName() == tr(text::dspVersion) ? versionFont() : fonts.make(16.0f);
    }
    juce::Font getAlertWindowTitleFont() override { return fonts.make(19.0f); }
    juce::Font getAlertWindowMessageFont() override { return fonts.make(16.0f); }
    juce::Font getPopupMenuFont() override
    {
        if (versionMenu) return versionFont();
        return menuLanguage == UiLanguage::system ? fonts.make(16.0f)
            : fonts.make(16.0f, Fonts::Style::regular, menuLanguage);
    }

    void drawPopupMenuItemWithOptions(juce::Graphics& g, const juce::Rectangle<int>& area,
                                      bool highlighted, const juce::PopupMenu::Item& item,
                                      const juce::PopupMenu::Options& options) override
    {
        // Both native names must render even when the surrounding menu is Latin.
        UiLanguage language = UiLanguage::system;
        const auto* combo = dynamic_cast<juce::ComboBox*>(options.getTargetComponent());
        const juce::ScopedValueSetter<bool> useVersionFont(versionMenu, combo != nullptr && combo->getName() == tr(text::dspVersion));
        if (combo != nullptr && !versionMenu)
            for (const auto& option : languageOptions)
                if (item.itemID == static_cast<int>(option.id) && item.text == juce::String::fromUTF8(option.nativeName))
                    language = option.id;
        const juce::ScopedValueSetter<UiLanguage> useItemLanguage(menuLanguage, language);
        LookAndFeel_V4::drawPopupMenuItemWithOptions(g, area, highlighted, item, options);
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool down) override
    {
        g.setFont(fonts.make(15.0f));
        LookAndFeel_V4::drawToggleButton(g, button, highlighted, down);
    }

private:
    juce::Font versionFont() const
    {
        auto font = fonts.make(16.0f, Fonts::Style::numeric);
        const auto language = resolvedUiLanguage(UiPreferences::language());
        if (language == UiLanguage::japanese || language == UiLanguage::simplifiedChinese)
            if (auto face = fonts.getTypeface(Fonts::Style::regular, language))
                font.setPreferredFallbackFamilies({ face->getName() });
        return font;
    }

    const Fonts& fonts;
    bool versionMenu = false;
    UiLanguage menuLanguage = UiLanguage::system;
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

    inline juce::Path horizontalChevron(bool forwards)
    {
        const float direction = forwards ? 1.0f : -1.0f;
        juce::Path path;
        path.startNewSubPath(12.0f - 3.5f*direction, 4.0f);
        path.lineTo(12.0f + 3.5f*direction, 12.0f);
        path.lineTo(12.0f - 3.5f*direction, 20.0f);
        return outline(path, 2.8f);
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

    inline juce::Path key()
    {
        return juce::Drawable::parseSVGPath(
            "M8.72,13.72Q9.42,13.01 9.42,12T8.72,10.28T7,9.58T5.28,10.28T4.58,12"
            "t0.71,1.72T7,14.42t1.72-0.71Z"
            "M7,17.37q-2.25,0-3.81-1.56T1.63,12T3.19,8.19T7,6.63q1.86,0 3.24,1.05"
            "t1.85,2.56H20.8l1.73,1.73L19.55,15.3l-2.16-1.68l-1.91,1.72l-1.78-1.6h-1.6"
            "q-0.49,1.57-1.89,2.59T7,17.37Z");
    }

    inline juce::Path keyOff()
    {
        return juce::Drawable::parseSVGPath(
            "M19.79,21.91l-7.53-7.53H11.82q-0.6,1.28-1.88,2.13T7,17.37q-2.25,0-3.81-1.56"
            "T1.63,12q0-1.71 0.95-3.02T5,7.13L2.09,4.21L3.16,3.16l17.68,17.7l-1.05,1.05Z"
            "M20.8,10.25l1.73,1.73L19.23,15.3l-1.84-1.68l-0.54,0.41l-1.29-1.29l-0.73-0.73"
            "l-1.76-1.76H20.8Z"
            "M7,14.42q0.9,0 1.56-0.58t0.8-1.4q0-0.12-0.39-0.57T8.08,10.92T7.12,10.03T6.55,9.64"
            "Q5.67,9.78 5.12,10.46T4.58,12q0,1.01 0.71,1.72T7,14.42Z");
    }

    inline juce::Path bandwidthExtension()
    {
        juce::Path p;

        p.startNewSubPath(1.0145984f, 7.0f);
        p.lineTo(1.0f, 7.0f);
        p.lineTo(1.0f, 23.0f);
        p.lineTo(2.0f, 23.0f);
        p.cubicTo(6.999995f, 23.0f, 7.000005f, 10.0f, 12.0f, 10.0f);
        p.cubicTo(16.999995f, 10.0f, 17.000005f, 23.0f, 22.0f, 23.0f);
        p.lineTo(23.0f, 23.0f);
        p.lineTo(23.0f, 10.900038f);
        p.cubicTo(22.97893f, 10.903038f, 22.96172f, 10.904938f, 22.94922f, 10.906238f);
        p.cubicTo(22.390187f, 10.966148f, 20.921326f, 10.645624f, 20.085938f, 10.501941f);
        p.cubicTo(19.650679f, 11.229759f, 18.938656f, 12.552529f, 18.529298f, 12.937488f);
        p.cubicTo(18.440948f, 13.020568f, 18.02624f, 13.403232f, 17.427735f, 13.181629f);
        p.cubicTo(16.829277f, 12.960036f, 16.764878f, 12.399881f, 16.751954f, 12.279285f);
        p.cubicTo(16.692044f, 11.720252f, 17.012568f, 10.251391f, 17.156251f, 9.4160036f);
        p.cubicTo(16.428432f, 8.9807563f, 15.105662f, 8.2687331f, 14.720703f, 7.859375f);
        p.cubicTo(14.649356f, 7.7835054f, 14.357074f, 7.4669499f, 14.416283f, 7.0f);
        p.lineTo(12.0f, 7.0f);
        p.lineTo(8.6666073f, 7.0f);
        p.cubicTo(8.412663f, 7.078096f, 8.1772436f, 7.1507945f, 7.9824219f, 7.2148437f);
        p.cubicTo(7.8979458f, 8.1310254f, 7.8280285f, 9.8842063f, 7.609375f, 10.460938f);
        p.cubicTo(7.565018f, 10.577936f, 7.3677936f, 11.098345f, 6.734375f, 11.169922f);
        p.cubicTo(6.1009768f, 11.24151f, 5.7959339f, 10.77794f, 5.7265625f, 10.673828f);
        p.cubicTo(5.3847214f, 10.160797f, 4.9239014f, 8.4683451f, 4.6367187f, 7.59375f);
        p.cubicTo(3.7200315f, 7.5087913f, 1.9654075f, 7.4375974f, 1.3886719f, 7.21875f);
        p.cubicTo(1.3298679f, 7.1964363f, 1.1690662f, 7.1355661f, 1.0145984f, 7.0f);
        p.closeSubPath();
        p.startNewSubPath(23.0f, 8.6619362f);
        p.lineTo(23.0f, 7.0f);
        p.lineTo(21.276225f, 7.0f);
        p.cubicTo(21.237275f, 7.2081735f, 21.200955f, 7.4031933f, 21.171875f, 7.5722656f);
        p.cubicTo(21.666794f, 7.8682435f, 22.436821f, 8.2921982f, 23.0f, 8.6619362f);
        p.closeSubPath();

        p.startNewSubPath(10.5661682f, 5.2281259f);
        p.cubicTo(10.5911435f, 5.4491432f, 7.2219855f, 6.3239863f, 7.0833629f, 6.4979294f);
        p.cubicTo(6.9447403f, 6.6718724f, 6.8437982f, 10.1512958f, 6.6227809f, 10.1762711f);
        p.cubicTo(6.4017636f, 10.2012464f, 5.5269205f, 6.8320884f, 5.3529774f, 6.6934658f);
        p.cubicTo(5.1790344f, 6.5548432f, 1.699611f, 6.4539011f, 1.6746357f, 6.2328838f);
        p.cubicTo(1.6496604f, 6.0118665f, 5.0188184f, 5.1370234f, 5.157441f, 4.9630804f);
        p.cubicTo(5.2960636f, 4.7891373f, 5.3970057f, 1.30971396f, 5.618023f, 1.28473864f);
        p.cubicTo(5.8390403f, 1.25976332f, 6.7138834f, 4.6289213f, 6.8878265f, 4.7675439f);
        p.cubicTo(7.0617695f, 4.9061665f, 10.5411929f, 5.0071087f, 10.5661682f, 5.2281259f);
        p.closeSubPath();

        p.startNewSubPath(22.9135496f, 9.882978f);
        p.cubicTo(22.8438996f, 10.071083f, 19.7819566f, 9.358099f, 19.5996976f, 9.441861f);
        p.cubicTo(19.4174386f, 9.525621f, 17.9644396f, 12.313571f, 17.7763346f, 12.243923f);
        p.cubicTo(17.5882296f, 12.174273f, 18.3012136f, 9.11233f, 18.2174516f, 8.930071f);
        p.cubicTo(18.1336916f, 8.747812f, 15.3457416f, 7.294813f, 15.4153894f, 7.106708f);
        p.cubicTo(15.4850374f, 6.918603f, 18.5469826f, 7.631587f, 18.7292416f, 7.547825f);
        p.cubicTo(18.9115006f, 7.464065f, 20.3644996f, 4.676115f, 20.5526046f, 4.745763f);
        p.cubicTo(20.7407096f, 4.815413f, 20.0277256f, 7.877356f, 20.1114876f, 8.059615f);
        p.cubicTo(20.1952476f, 8.241874f, 22.9831976f, 9.694873f, 22.9135496f, 9.882978f);
        p.lineTo(22.9135496f, 9.882978f);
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
