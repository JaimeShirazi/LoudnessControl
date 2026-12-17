#include <hb-subset.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>

namespace
{
namespace fs = std::filesystem;

template <auto release>
struct Deleter
{
    template <class T>
    void operator()(T* value) const { release(value); }
};

template <auto release, class T>
auto own(T* value)
{
    return std::unique_ptr<T, Deleter<release>>(value);
}

auto makeSet() { return own<hb_set_destroy>(hb_set_create()); }

std::ifstream readFile(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read " + path.u8string());
    return input;
}

std::string trim(const std::string& text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    return first == std::string::npos ? std::string{} : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

void addText(hb_set_t* characters, const std::string& text)
{
    static const std::regex placeholders(R"(\{(version|value|label|email|control|warning|direction|ms|threshold)\})");
    const auto display = std::regex_replace(text, placeholders, "");
    const auto buffer = own<hb_buffer_destroy>(hb_buffer_create());
    hb_buffer_add_utf8(buffer.get(), display.data(), static_cast<int>(display.size()), 0, -1);
    unsigned length = 0;
    const auto* glyphs = hb_buffer_get_glyph_infos(buffer.get(), &length);
    for (unsigned i = 0; i < length; ++i)
        if (glyphs[i].codepoint >= 32) hb_set_add(characters, glyphs[i].codepoint);
}

struct Characters
{
    decltype(makeSet()) regular = makeSet(), heading = makeSet(), version = makeSet();
    std::map<std::string, decltype(makeSet())> languages;

    void addCatalog(const fs::path& path)
    {
        auto input = readFile(path);
        std::map<std::string, std::string> entries;
        for (std::string line; std::getline(input, line);)
        {
            if (line.compare(0, 3, "\xef\xbb\xbf") == 0) line.erase(0, 3);
            const auto separator = line.find('=');
            if (separator == std::string::npos) continue;
            const auto key = trim(line.substr(0, separator));
            auto value = line.substr(separator + 1);
            if (!value.empty() && value.back() == '\r') value.pop_back();
            if (!key.empty() && key.front() != '#' && !trim(value).empty())
                entries.insert_or_assign(key, std::move(value));
        }
        if (entries.count("name") == 0) return;

        const auto font = trim(entries["font"]);
        hb_set_t* local = nullptr;
        if (!font.empty())
        {
            auto& characters = languages[font];
            if (characters == nullptr) characters = makeSet();
            local = characters.get();
        }

        for (const auto& [key, value] : entries)
        {
            if (key != "font" && key != "systemLocales" && key != "wrapByCharacter")
            {
                addText(regular.get(), value);
                if (local != nullptr) addText(local, value);
            }
            if (key == "ui.productTitle") addText(heading.get(), value);
            if (key == "ui.versionFormat") addText(version.get(), value);
        }
    }
};

void renameFont(hb_subset_input_t* input, const std::string& family, const std::string& style)
{
    // Carry over the original copyright and licence records and replace the identifying names.
    auto* names = hb_subset_input_set(input, HB_SUBSET_SETS_NAME_ID);
    hb_set_clear(names);
    for (const auto id : { 0u, 5u, 7u, 8u, 9u, 11u, 12u, 13u, 14u }) hb_set_add(names, id);
    auto* languages = hb_subset_input_set(input, HB_SUBSET_SETS_NAME_LANG_ID);
    hb_set_clear(languages);
    hb_set_invert(languages);

    const auto fullName = family + " " + style;
    auto postscript = family + "-" + style;
    postscript.erase(std::remove(postscript.begin(), postscript.end(), ' '), postscript.end());
    const auto addName = [&](unsigned id, const std::string& name)
    {
        // HarfBuzz converts the UTF-8 name to the platform's name-table encoding.
        if (!hb_subset_input_override_name_table(input, id, 3, 1, 0x409,
                                                  name.data(), static_cast<int>(name.size())))
            throw std::runtime_error("Cannot assign the subset font name");
    };
    addName(1, family);
    addName(2, style);
    addName(3, postscript);
    addName(4, fullName);
    addName(6, postscript);
}

void writeSubset(const fs::path& source, const fs::path& output, const hb_set_t* characters,
                 const std::string& family, const std::string& style, hb_set_t* regularCoverage, bool regular)
{
    auto file = readFile(source);
    const std::string data{ std::istreambuf_iterator<char>(file), {} };
    const auto blob = own<hb_blob_destroy>(hb_blob_create(data.data(), static_cast<unsigned>(data.size()),
                                                         HB_MEMORY_MODE_READONLY, nullptr, nullptr));
    const auto face = own<hb_face_destroy>(hb_face_create(blob.get(), 0));
    const auto input = own<hb_subset_input_destroy>(hb_subset_input_create_or_fail());
    if (hb_face_get_glyph_count(face.get()) == 0 || input == nullptr)
        throw std::runtime_error("Cannot read font " + source.u8string());

    auto* unicode = hb_subset_input_unicode_set(input.get());
    hb_set_union(unicode, characters);
    hb_set_add(unicode, ' '); // Keep a valid face if its language is absent.
    auto* features = hb_subset_input_set(input.get(), HB_SUBSET_SETS_LAYOUT_FEATURE_TAG);
    hb_set_clear(features);
    hb_set_invert(features);
    renameFont(input.get(), family, style);

    const auto subset = own<hb_face_destroy>(hb_subset_or_fail(face.get(), input.get()));
    if (subset == nullptr) throw std::runtime_error("Cannot subset " + source.u8string());

    const auto coverage = makeSet();
    hb_face_collect_unicodes(face.get(), coverage.get());
    hb_set_intersect(coverage.get(), unicode);
    const auto retained = makeSet();
    hb_face_collect_unicodes(subset.get(), retained.get());
    if (!hb_set_is_subset(coverage.get(), retained.get()))
        throw std::runtime_error("Subset lost requested glyphs for " + source.u8string());
    if (regular) hb_set_union(regularCoverage, retained.get());

    const auto result = own<hb_blob_destroy>(hb_face_reference_blob(subset.get()));
    unsigned size = 0;
    const auto* bytes = hb_blob_get_data(result.get(), &size);
    std::ofstream destination(output, std::ios::binary);
    if (size != 0) destination.write(bytes, size);
    destination.close();
    if (size == 0 || !destination)
        throw std::runtime_error("Cannot write " + output.u8string());
    std::cout << output.filename().u8string() << ": " << data.size() << " -> " << size << " bytes\n";
}

int run(const fs::path& fontDir, const fs::path& outputDir, const fs::path& manifest)
{
    auto inputs = readFile(manifest);
    std::string version, email, changelogs;
    std::getline(inputs, version);
    std::getline(inputs, email);
    std::getline(inputs, changelogs);

    Characters characters;
    for (std::string path; std::getline(inputs, path);)
        if (!trim(path).empty()) characters.addCatalog(fs::u8path(trim(path)));
    // Interpolated meter and control values can contain every digit and a sign or decimal point.
    addText(characters.regular.get(), "0123456789+-." + trim(version) + trim(email));
    addText(characters.version.get(), trim(version));
    if (trim(changelogs) == "ON")
    {
        hb_set_add_range(characters.regular.get(), 0x20, 0x7e);     // Printable ASCII
        hb_set_add_range(characters.regular.get(), 0xa0, 0x17f);    // Latin accents and symbols
        hb_set_add_range(characters.regular.get(), 0x2000, 0x206f); // General punctuation
    }

    fs::create_directories(outputDir);
    const auto regularCoverage = makeSet();
    auto config = readFile(fontDir / "subsets.txt");
    for (std::string line; std::getline(config, line);)
    {
        if (line.empty() || line.front() == '#') continue;
        std::istringstream row(line);
        std::string path, family, style, role;
        if (!std::getline(row, path, '|') || !std::getline(row, family, '|')
            || !std::getline(row, style, '|') || !std::getline(row, role))
            throw std::runtime_error("Invalid subset definition: " + line);

        role = trim(role);
        const auto name = fs::u8path(path).filename();
        const auto kept = makeSet();
        if (role == "regular") hb_set_union(kept.get(), characters.regular.get());
        else if (role == "heading") hb_set_union(kept.get(), characters.heading.get());
        else if (role == "version") hb_set_union(kept.get(), characters.version.get());
        else if (role == "language")
        {
            const auto found = characters.languages.find(name.u8string());
            if (found != characters.languages.end()) hb_set_union(kept.get(), found->second.get());
            hb_set_subtract(kept.get(), regularCoverage.get());
        }
        else throw std::runtime_error("Unknown subset role: " + role);
        writeSubset(fontDir / fs::u8path(path), outputDir / name, kept.get(), family, style,
                    regularCoverage.get(), role == "regular");
    }
    return 0;
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t* argv[])
#else
int main(int argc, char* argv[])
#endif
{
    try
    {
        if (argc != 4) throw std::runtime_error("Expected the font directory, output directory and input manifest");
        return run(argv[1], argv[2], argv[3]);
    }
    catch (const std::exception& error)
    {
        std::cerr << "Font subsets: " << error.what() << '\n';
        return 1;
    }
}
