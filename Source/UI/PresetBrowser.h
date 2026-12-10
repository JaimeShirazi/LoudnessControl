#pragma once

#include "DropdownMenu.h"
#include "../Parameters.h"

namespace loudness::ui
{
class PresetBrowser final : public DropdownMenu
{
public:
    explicit PresetBrowser(const Fonts& fonts) : DropdownMenu(fonts, true),
        footer(fonts), presetsFolder(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                                        .getChildFile("LoudnessControl").getChildFile("Presets"))
    {
        refreshLanguage(fonts);
        setFooter(footer);
        footer.add.onClick = [this] { saveFromFooter(); };
        footer.name.onReturnKey = [this] { saveFromFooter(); };
        footer.name.onEscapeKey = [this]
        {
            if (renameTarget.existsAsFile()) clearFooter();
            else close();
        };
    }

    void bind(GroupBase::HeaderButton& button, juce::Component& parent,
              std::function<juce::String()> capture, std::function<bool(const juce::String&)> restore)
    {
        anchor = &button;
        surface = &parent;
        capturePreset = std::move(capture);
        restorePreset = std::move(restore);
        updateCaption();
        button.onClick = [this] { show(); };
        button.onContext = [this]
        {
            if (isUserPreset(selectedFile)) contextMenu(selectedFile, *anchor);
        };
    }

    void refreshLanguage(const Fonts& fonts)
    {
        footer.name.applyFontToAllText(fonts.make(16.0f));
        footer.name.setTitle(tr(text::presetName));
        footer.name.setTextToShowWhenEmpty(tr(text::presetName), colours::neutral);
        footer.add.setButtonText(renameTarget == juce::File() ? "+" : tr(text::confirmRename));
        updateCaption();
        if (isShowing()) rebuild();
    }

    void cycle(bool forwards)
    {
        std::vector<Row> choices;
        for (const auto& preset : factory)
            addFactory(choices, preset.title, preset.down, preset.up, preset.tonal);
        appendUserChoices(choices, presetsFolder);
        if (choices.empty()) return;
        const auto selected = std::find_if(choices.begin(), choices.end(), [](const Row& row) { return row.selected; });
        if (selected == choices.end())
        {
            (forwards ? choices.front() : choices.back()).choose();
            return;
        }
        const auto index = static_cast<std::size_t>(selected - choices.begin());
        const auto step = forwards ? std::size_t{1} : choices.size() - 1;
        choices[(index + step) % choices.size()].choose();
    }

private:
    using MenuMark = GroupBase::HeaderButton::MenuMark;
    struct FactoryPreset { const char* title; float down, up, tonal; };
    static constexpr FactoryPreset factory[] {
        { text::presetDefault, 50.0f, 50.0f, 0.0f },
        { text::presetGentle, 25.0f, 20.0f, 0.0f },
        { text::presetTonal, 0.0f, 0.0f, 100.0f }
    };

    struct Footer : juce::Component
    {
        explicit Footer(const Fonts& fonts)
            : add({ "+", {}, GroupBase::ButtonMode::instant }, fonts)
        {
            name.setColour(juce::TextEditor::backgroundColourId, colours::display(colours::plot));
            name.setColour(juce::TextEditor::textColourId, colours::text);
            name.setInputRestrictions(80);
            addAndMakeVisible(name);
            addAndMakeVisible(add);
        }
        void resized() override
        {
            auto row = getLocalBounds().withTrimmedTop(5);
            add.setBounds(row.removeFromRight(40));
            row.removeFromRight(4);
            name.setBounds(row.reduced(0, 3));
        }
        juce::TextEditor name;
        GroupBase::HeaderButton add;
    };

    void show()
    {
        if (anchor == nullptr || surface == nullptr) return;
        clearFooter();
        rebuild();
        open(*anchor, *surface);
    }

    void updateCaption()
    {
        if (anchor == nullptr) return;
        anchor->setDropdownCaption(selectedFile != juce::File() ? selectedFile.getFileNameWithoutExtension()
                                 : tr(selectedFactory != nullptr ? selectedFactory : text::presets));
    }

    static bool isExpanded(const juce::StringArray& expanded, const juce::File& folder)
    {
        return expanded.contains(folder.getFullPathName());
    }

    void addDirectory(std::vector<Row>& rows, juce::String label, juce::File folder, int depth)
    {
        const auto key = folder.getFullPathName();
        const auto expanded = isExpanded(openFolders, folder);
        rows.push_back({ std::move(label), depth, false, [this, key]
        {
            if (openFolders.contains(key)) openFolders.removeString(key);
            else openFolders.add(key);
            rebuild();
        }, {}, expanded ? MenuMark::open : MenuMark::closed });
        if (!expanded) return;
        for (const auto& child : directoryEntries(folder, true))
            if (!child.isSymbolicLink()) addDirectory(rows, child.getFileName(), child, depth + 1);
        for (const auto& file : directoryEntries(folder, false)) addUserPreset(rows, file, depth + 1);
    }

    static juce::Array<juce::File> directoryEntries(const juce::File& directory, bool folders)
    {
        auto files = directory.findChildFiles(folders ? juce::File::findDirectories : juce::File::findFiles,
                                              false, folders ? "*" : "*.xml", juce::File::FollowSymlinks::no);
        files.sort();
        return files;
    }

    void addUserPreset(std::vector<Row>& rows, const juce::File& file, int depth)
    {
        if (!isUserPreset(file)) return;
        rows.push_back({ file.getFileNameWithoutExtension(), depth, file == selectedFile,
            [this, file] { load(file.loadFileAsString(), nullptr, file); },
            [this, file](juce::Component& button) { contextMenu(file, button); } });
    }

    void appendUserChoices(std::vector<Row>& rows, const juce::File& directory)
    {
        for (const auto& child : directoryEntries(directory, true))
            if (!child.isSymbolicLink()) appendUserChoices(rows, child);
        for (const auto& file : directoryEntries(directory, false)) addUserPreset(rows, file, 0);
    }

    void rebuild()
    {
        std::vector<Row> rows;
        rows.push_back({ tr(text::factoryPresets), 0, false,
                         [this] { factoryExpanded = !factoryExpanded; rebuild(); }, {},
                         factoryExpanded ? MenuMark::open : MenuMark::closed });
        if (factoryExpanded)
        {
            for (const auto& preset : factory)
                addFactory(rows, preset.title, preset.down, preset.up, preset.tonal);
        }
        addDirectory(rows, tr(text::userPresets), presetsFolder, 0);
        replaceRows(std::move(rows));
    }

    void addFactory(std::vector<Row>& rows, const char* title, float down, float up, float tonal)
    {
        const auto name = tr(title);
        rows.push_back({ name, 1, selectedFactory == title,
                         [this, title, down, up, tonal]
        {
            using namespace parameters;
            juce::ValueTree tree("LoudnessControlParameters");
            tree.setProperty("continuousControls", 1, nullptr);
            const auto add = [&tree](const char* id, float value)
            {
                juce::ValueTree node("PARAM");
                node.setProperty("id", id, nullptr);
                node.setProperty("value", value, nullptr);
                tree.appendChild(node, nullptr);
            };
            for (const auto& dial : dials)
            {
                float value = dial.defaultValue;
                if (&dial == &spec(DialId::downward)) value = down;
                if (&dial == &spec(DialId::upward)) value = up;
                if (&dial == &spec(DialId::spectralIndependence)) value = tonal;
                add(dial.id, value);
            }
            for (const auto& control : toggles)
                add(control.id, control.defaultValue ? (control.isPercent ? 100.0f : 1.0f) : 0.0f);
            for (const auto& speed : speedControls) add(speed.id, defaultSpeedLane(speed));
            load(tree.createXml()->toString(), title, {});
        }, {} });
    }

    void load(const juce::String& data, const char* factoryTitle, const juce::File& file)
    {
        if (!restorePreset || !restorePreset(data)) { showError(text::presetLoadError); return; }
        selectedFactory = factoryTitle;
        selectedFile = file;
        updateCaption();
        close();
    }

    bool isUserPreset(const juce::File& file) const
    {
        return file.isAChildOf(presetsFolder) && file.hasFileExtension("xml")
            && file.existsAsFile() && !file.isSymbolicLink();
    }

    void contextMenu(const juce::File& file, juce::Component& target)
    {
        juce::PopupMenu actions;
        actions.setLookAndFeel(&getLookAndFeel());
        actions.addItem(1, tr(text::overwritePreset));
        actions.addItem(2, tr(text::renamePreset));
        actions.addItem(3, tr(text::deletePreset));
        actions.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target),
            [safe = juce::Component::SafePointer<PresetBrowser>(this), file](int action)
            {
                if (safe != nullptr && safe->isUserPreset(file))
                    safe->applyContextAction(file, action);
            });
    }

    void applyContextAction(const juce::File& file, int action)
    {
        if (action == 1) write(file);
        if (action == 2)
        {
            if (!isVisible()) show();
            renameTarget = file;
            footer.add.setButtonText(tr(text::confirmRename));
            footer.name.setText(file.getFileNameWithoutExtension());
            footer.name.grabKeyboardFocus();
            footer.name.selectAll();
        }
        if (action == 3)
        {
            if (!file.moveToTrash()) { showError(text::presetTrashError); return; }
            if (selectedFile == file)
            {
                selectedFile = {};
                updateCaption();
            }
            if (renameTarget == file) clearFooter();
            rebuild();
        }
    }

    void write(const juce::File& file)
    {
        const auto state = capturePreset ? capturePreset() : juce::String();
        if (state.isEmpty() || !file.replaceWithText(state)) { showError(text::presetSaveError); return; }
        selectSaved(file);
    }

    void saveFromFooter()
    {
        const auto name = juce::File::createLegalFileName(footer.name.getText().trim()).trimCharactersAtEnd(". ").trim();
        if (name.isEmpty()) return;
        const bool rename = isUserPreset(renameTarget);
        const auto folder = rename ? renameTarget.getParentDirectory() : presetsFolder;
        const auto file = folder.getChildFile(name + ".xml");
        if (rename && file == renameTarget) { clearFooter(); return; }
        if (file.exists()) { showError(text::presetNameExists); return; }
        if (rename)
        {
            if (!renameTarget.moveFileTo(file)) { showError(text::presetSaveError); return; }
            if (selectedFile == renameTarget) selectSaved(file);
            else { clearFooter(); rebuild(); }
        }
        else if (folder.createDirectory().wasOk()) write(file);
        else showError(text::presetSaveError);
    }

    void selectSaved(const juce::File& file)
    {
        selectedFile = file;
        selectedFactory = nullptr;
        updateCaption();
        clearFooter();
        if (!isExpanded(openFolders, file.getParentDirectory()))
            openFolders.add(file.getParentDirectory().getFullPathName());
        rebuild();
    }

    void clearFooter()
    {
        renameTarget = {};
        footer.add.setButtonText("+");
        footer.name.clear();
    }

    void showError(const char* message)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                               tr(text::presets), tr(message), tr(text::confirmRename), this);
    }

    Footer footer;
    juce::File presetsFolder, selectedFile, renameTarget;
    const char* selectedFactory = nullptr;
    juce::StringArray openFolders { presetsFolder.getFullPathName() };
    bool factoryExpanded = true;
    GroupBase::HeaderButton* anchor = nullptr;
    juce::Component* surface = nullptr;
    std::function<juce::String()> capturePreset;
    std::function<bool(const juce::String&)> restorePreset;
};
}
