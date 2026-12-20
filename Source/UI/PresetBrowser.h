#pragma once

#include "DropdownMenu.h"
#include "IosPresetStorage.h"
#include <BinaryData.h>

namespace loudness::ui
{
class PresetBrowser final : public DropdownMenu
{
public:
    static constexpr float simpleScale = 1.375f;

    explicit PresetBrowser(const Fonts& fonts) : DropdownMenu(fonts, true, simpleScale) {}

    void bind(GroupBase::HeaderButton& button, juce::Component& parent,
              std::function<juce::String()> capture, std::function<bool(const juce::String&)> restore,
              std::function<void()> loaded)
    {
        anchor = &button;
        surface = &parent;
        capturePreset = std::move(capture);
        restorePreset = std::move(restore);
        onPresetLoaded = std::move(loaded);
        button.setSimpleTextScale(simpleScale);
        updateCaption();
        button.onClick = [this] { show(); };
        button.onContext = [this]
        {
            if (isUserPreset(selectedFile)) contextMenu(selectedFile, *anchor);
        };
    }

    void refreshLanguage()
    {
        updateCaption();
        if (isShowing()) rebuild();
    }

    void cycle(bool forwards)
    {
        migratePresets();
        std::vector<Row> choices;
        for (const auto& preset : factory)
            addFactory(choices, preset);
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
    struct FactoryPreset { const char* title; const char* xml; int size; };
    static inline const FactoryPreset factory[] {
        { text::presetGentlePolish, BinaryData::Gentle_Polish_xml, BinaryData::Gentle_Polish_xmlSize },
        { text::presetUnifyClips, BinaryData::Unify_Clips_xml, BinaryData::Unify_Clips_xmlSize },
        { text::presetFullySmashed, BinaryData::Fully_Smashed_xml, BinaryData::Fully_Smashed_xmlSize },
        { text::presetSafeguard, BinaryData::Safeguard_xml, BinaryData::Safeguard_xmlSize },
        { text::presetBalancer, BinaryData::Balancer_xml, BinaryData::Balancer_xmlSize },
        { text::presetBasicVoice, BinaryData::Basic_Voice_xml, BinaryData::Basic_Voice_xmlSize }
    };

    void show()
    {
        if (anchor == nullptr || surface == nullptr) return;
        migratePresets();
        rebuild();
        open(*anchor, *surface);
    }

    void migratePresets()
    {
       #if JUCE_IOS && defined(LOUDNESS_PRESET_APP_GROUP)
        if (!localPresetsMigrated)
            localPresetsMigrated = migrateLocalPresets(localPresetsFolder, sharedPresetsFolder);
       #endif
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
                addFactory(rows, preset);
        }
        addDirectory(rows, tr(text::userPresets), presetsFolder, 0);
        if (isExpanded(openFolders, presetsFolder))
            rows.push_back({ tr(text::createPresetFormat).replace("{label}", tr(text::createPreset)), 1, false, [this] { showNameDialog({}, {}); } });
        replaceRows(std::move(rows));
    }

    void addFactory(std::vector<Row>& rows, const FactoryPreset& preset)
    {
        rows.push_back({ tr(preset.title), 1, selectedFactory == preset.title, [this, preset]
        {
            load(juce::String::fromUTF8(preset.xml, preset.size), preset.title, {});
        }, {} });
    }

    void load(const juce::String& data, const char* factoryTitle, const juce::File& file)
    {
        if (!restorePreset || !restorePreset(data)) { showError(text::presetLoadError); return; }
        selectedFactory = factoryTitle;
        selectedFile = file;
        updateCaption();
        close();
        if (onPresetLoaded) onPresetLoaded();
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
        if (action == 2) { showNameDialog(file, file.getFileNameWithoutExtension()); return; }
        if (action != 1 && action != 3) return;
       #if JUCE_IOS && defined(LOUDNESS_PRESET_APP_GROUP)
        const PresetWriteLock lock(sharedPresetsFolder);
        if (!lock) { showError(action == 3 ? text::presetTrashError : text::presetSaveError); return; }
        if (!isUserPreset(file)) return;
       #endif
        if (action == 1 && !write(file)) showError(text::presetSaveError);
        if (action == 3)
        {
            if (!file.moveToTrash()) { showError(text::presetTrashError); return; }
            if (selectedFile == file)
            {
                selectedFile = juce::File();
                updateCaption();
            }
            rebuild();
        }
    }

    bool write(const juce::File& file)
    {
        const auto state = capturePreset ? capturePreset() : juce::String();
        if (state.isEmpty() || !file.replaceWithText(state)) return false;
        selectSaved(file);
        return true;
    }

    void showNameDialog(const juce::File& renameTarget, const juce::String& initialName, const char* error = nullptr)
    {
        if (nameDialog != nullptr || anchor == nullptr || surface == nullptr) return;
        close();
        const auto title = tr(renameTarget == juce::File() ? text::createPreset : text::renamePreset);
        // On desktop, use a separate window so the host's editor shortcuts do not handle typing.
        nameDialog = std::make_unique<juce::AlertWindow>(title, error != nullptr ? tr(error) : juce::String(),
            error != nullptr ? juce::MessageBoxIconType::WarningIcon : juce::MessageBoxIconType::NoIcon);
        nameDialog->setLookAndFeel(&surface->getLookAndFeel());
        nameDialog->addTextEditor("name", initialName, tr(text::presetName));
        auto* nameEditor = nameDialog->getTextEditor("name");
        nameEditor->setTitle(tr(text::presetName));
        nameEditor->setInputRestrictions(80);
        nameDialog->addButton(tr(text::cancelPresetName), 0, juce::KeyPress(juce::KeyPress::escapeKey));
        nameDialog->addButton(tr(text::confirmRename), 1, juce::KeyPress(juce::KeyPress::returnKey));
       #if JUCE_IOS
        // AUv3 must present text input inside the editor view supplied by its host.
        nameDialog->removeFromDesktop();
        surface->addChildComponent(*nameDialog);
        // Keep the field and buttons high in the editor before UIKit shows the keyboard.
        constexpr int topMargin = 12;
        const auto bounds = surface->getLocalBounds();
        nameDialog->setTopLeftPosition(bounds.getCentreX() - nameDialog->getWidth() / 2,
            juce::jlimit(0, topMargin, bounds.getHeight() - nameDialog->getHeight()));
       #else
        nameDialog->centreAroundComponent(surface, nameDialog->getWidth(), nameDialog->getHeight());
       #endif
        nameDialog->enterModalState(true, juce::ModalCallbackFunction::create(
            [safe = juce::Component::SafePointer<PresetBrowser>(this), renameTarget](int result)
            {
                if (safe == nullptr || safe->nameDialog == nullptr) return;
                const auto name = safe->nameDialog->getTextEditorContents("name");
                safe->nameDialog.reset();
                if (result != 1) return;
                if (const auto* failure = safe->saveNamedPreset(renameTarget, name))
                    safe->showNameDialog(renameTarget, name, failure);
            }));
        nameEditor->grabKeyboardFocus();
    }

    const char* saveNamedPreset(const juce::File& renameTarget, const juce::String& enteredName)
    {
        const auto name = juce::File::createLegalFileName(enteredName.trim()).trimCharactersAtEnd(". ").trim();
        if (name.isEmpty()) return text::presetNameRequired;
        const bool rename = renameTarget != juce::File();
       #if JUCE_IOS && defined(LOUDNESS_PRESET_APP_GROUP)
        const PresetWriteLock lock(sharedPresetsFolder);
        if (!lock) return text::presetSaveError;
       #endif
        if (rename && !isUserPreset(renameTarget)) return text::presetSaveError;
        const auto folder = rename ? renameTarget.getParentDirectory() : presetsFolder;
        const auto file = folder.getChildFile(name + ".xml");
        if (rename && file == renameTarget) return nullptr;
        if (file.exists()) return text::presetNameExists;
        if (rename)
        {
            if (!renameTarget.moveFileTo(file)) return text::presetSaveError;
            if (selectedFile == renameTarget) selectSaved(file);
            else rebuild();
        }
        else if (folder.createDirectory().failed() || !write(file)) return text::presetSaveError;
        return nullptr;
    }

    void selectSaved(const juce::File& file)
    {
        selectedFile = file;
        selectedFactory = nullptr;
        updateCaption();
        if (!isExpanded(openFolders, file.getParentDirectory()))
            openFolders.add(file.getParentDirectory().getFullPathName());
        rebuild();
    }

    void showError(const char* message)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                               tr(text::presets), tr(message), tr(text::confirmRename), this);
    }

    const juce::File localPresetsFolder = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                                            .getChildFile("LoudnessControl").getChildFile("Presets");
   #if JUCE_IOS && defined(LOUDNESS_PRESET_APP_GROUP)
    const juce::File sharedPresetsFolder = sharedPresetFolder();
    const juce::File presetsFolder = sharedPresetsFolder == juce::File() ? localPresetsFolder : sharedPresetsFolder;
    bool localPresetsMigrated = false;
   #else
    const juce::File presetsFolder = localPresetsFolder;
   #endif
    juce::File selectedFile;
    const char* selectedFactory = nullptr;
    juce::StringArray openFolders { presetsFolder.getFullPathName() };
    bool factoryExpanded = true;
    GroupBase::HeaderButton* anchor = nullptr;
    juce::Component* surface = nullptr;
    std::function<juce::String()> capturePreset;
    std::function<bool(const juce::String&)> restorePreset;
    std::function<void()> onPresetLoaded;
    std::unique_ptr<juce::AlertWindow> nameDialog;
};
}
