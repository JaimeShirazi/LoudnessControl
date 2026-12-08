# Presets and Windows standalone

The Presets title button opens a scrollable list. Click the disclosure arrows or folder names to expand Factory, User and nested folders. Click a preset to load it or enter a name next to **+** to save the current settings. The title-bar arrows cycle through factory presets first, then user presets in folder order, and wrap at both ends. Right-click a user preset row or its selected title button to overwrite, rename or delete it. Delete uses the operating system's trash operation.

User files are stored under the JUCE user application data directory at `LoudnessControl/Presets`. On Windows this is typically `%APPDATA%\LoudnessControl\Presets`. Files are XML with parameter IDs and values, using the same state migration path as host sessions. Missing parameters get their current defaults and IDs stay explicit for future migrations. Presets leave the DSP version selection and the shared GUI preferences alone. The `PresetBrowser::factory` list contains Default, Gentle levelling and Tonal balance.

The Windows standalone bar is attached to the bottom of the editor. Its input menu opens upward and selecting a device updates the active JUCE audio setup. The value alongside **Virtual Mic** estimates the capture path from reported input latency, Loudness Control's DSP delay and one buffer period standing in for future virtual-endpoint delivery. Help mode explains the readout. When virtual microphone mode is on and the window loses focus, the three visualisers pause and resume on return to the window.

**Preview** defaults to off. Turning it on monitors the processed microphone through the current standalone output device, with a short fade. The app restores JUCE's previous input-mute setting when Preview is turned off. Use headphones to avoid acoustic feedback.

Future virtual capture can sit behind this bar without changing the presets or the host plugin. When a virtual endpoint exists, replace the proxy buffer period with the endpoint's measured queue and delivery latency. The current implementation uses the existing standalone audio path throughout.
