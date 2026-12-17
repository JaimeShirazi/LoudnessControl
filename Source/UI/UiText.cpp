#include "UiText.h"
#include <BinaryData.h>
#include <map>
#include <string>

namespace loudness::ui
{
namespace
{
using Messages = std::map<std::string, juce::String, std::less<>>;
constexpr int firstLanguageId = static_cast<int>(UiLanguage::system) + 1;

juce::String localeTag(juce::String tag)
{
    return tag.trim().replaceCharacter('_', '-').toLowerCase();
}

struct Catalog
{
    std::vector<LanguageOption> options;
    std::vector<Messages> translations;
    UiLanguage english = UiLanguage::system;

    Catalog()
    {
        for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        {
            const juce::String filename(BinaryData::originalFilenames[i]);
            if (!filename.endsWith(".lang")) continue;

            const auto code = filename.dropLastCharacters(5);
            if (code.equalsIgnoreCase("system")) continue;

            int size = 0;
            const auto* data = BinaryData::getNamedResource(BinaryData::namedResourceList[i], size);
            if (data == nullptr) continue;

            Messages messages;
            juce::String name, font;
            juce::StringArray systemLocales;
            bool wrapByCharacter = false;
            for (const auto& line : juce::StringArray::fromLines(juce::String::createStringFromData(data, size)))
            {
                if (line.trimStart().startsWithChar('#')) continue;
                const int separator = line.indexOfChar('=');
                if (separator < 0) continue;
                const auto key = line.substring(0, separator).trim();
                const auto value = line.substring(separator + 1);
                if (key.isEmpty() || value.trim().isEmpty()) continue;

                if (key == "name") name = value.trim();
                else if (key == "font") font = value.trim();
                else if (key == "wrapByCharacter") wrapByCharacter = value.trim().equalsIgnoreCase("true");
                else if (key == "systemLocales")
                {
                    for (const auto& tag : juce::StringArray::fromTokens(value, ",", ""))
                        systemLocales.add(localeTag(tag));
                }
                else messages.insert_or_assign(key.toStdString(), value);
            }
            if (name.isEmpty()) continue;

            const auto id = static_cast<UiLanguage>(firstLanguageId + static_cast<int>(options.size()));
            if (code == "en") english = id;
            options.push_back({ id, code, name, font, systemLocales, wrapByCharacter });
            translations.push_back(std::move(messages));
        }
        jassert(english != UiLanguage::system);
    }

    int indexOf(UiLanguage language) const
    {
        const int index = static_cast<int>(language) - firstLanguageId;
        return juce::isPositiveAndBelow(index, static_cast<int>(options.size())) ? index : -1;
    }

    juce::String find(const char* key, UiLanguage language) const
    {
        const int index = indexOf(language);
        if (index < 0) return {};
        const auto& messages = translations[static_cast<std::size_t>(index)];
        const auto found = messages.find(key);
        return found != messages.end() ? found->second : juce::String{};
    }
};

const Catalog& catalog()
{
    static const Catalog data;
    return data;
}

UiLanguage systemLanguage()
{
    const auto& data = catalog();
    auto tag = localeTag(juce::SystemStats::getDisplayLanguage());
    while (tag.isNotEmpty())
    {
        for (const auto& option : data.options)
            if (tag.equalsIgnoreCase(option.code)) return option.id;
        for (const auto& option : data.options)
            if (option.systemLocales.contains(tag)) return option.id;
        const int separator = tag.lastIndexOfChar('-');
        if (separator < 0) break;
        tag = tag.substring(0, separator);
    }
    return data.english;
}
}

const std::vector<LanguageOption>& languageOptions()
{
    return catalog().options;
}

const LanguageOption* languageOption(UiLanguage language)
{
    const auto& data = catalog();
    const int index = data.indexOf(language);
    return index >= 0 ? &data.options[static_cast<std::size_t>(index)] : nullptr;
}

UiLanguage resolvedUiLanguage(UiLanguage choice)
{
    if (choice != UiLanguage::system) return choice;
    static const auto detected = systemLanguage();
    return detected;
}

bool wrapUiTextByCharacter()
{
    const auto* option = languageOption(resolvedUiLanguage(UiPreferences::language()));
    return option != nullptr && option->wrapByCharacter;
}

juce::String tr(const char* key, UiLanguage language)
{
    if (key == nullptr || *key == '\0') return {};
    const auto& data = catalog();
    const auto translated = data.find(key, language);
    if (translated.isNotEmpty()) return translated;

    const auto fallback = data.find(key, data.english);
    jassert(fallback.isNotEmpty());
    return fallback;
}
}
