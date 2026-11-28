#pragma once

#include "LoudnessEditorView.h"

namespace loudness::ui
{
// Optional drop-in AudioProcessorEditor for a generated JUCE plugin project.
// No processor parameter or audio processing changes are needed.
class PreviewEditor final : public juce::AudioProcessorEditor
{
public:
    explicit PreviewEditor(juce::AudioProcessor& processor, Fonts fonts = {})
        : juce::AudioProcessorEditor(processor), view(std::move(fonts))
    {
        addAndMakeVisible(view);
        setResizable(true, true);
        setResizeLimits(320, 260, 4096, 4096);
        setSize(1120, 780);
    }

    void resized() override { view.setBounds(getLocalBounds()); }
    LoudnessEditorView& getView() { return view; }

private:
    LoudnessEditorView view;
};
}
