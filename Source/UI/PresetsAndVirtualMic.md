# Presets and Windows standalone

The Presets title button opens a scrollable list. Click the disclosure arrows or folder names to expand Factory, User and nested folders. Click a preset to load it or enter a name next to **+** to save the current settings. The title-bar arrows cycle through factory presets first, then user presets in folder order, and wrap at both ends. Right-click a user preset row or its selected title button to overwrite, rename or delete it. Delete uses the operating system's trash operation.

User files are stored under the JUCE user application data directory at `LoudnessControl/Presets`. On Windows this is typically `%APPDATA%\LoudnessControl\Presets`. Files are XML with parameter IDs and values, using the same state migration path as host sessions. Missing parameters get their current defaults and IDs stay explicit for future migrations. Presets leave the DSP version selection and the shared GUI preferences alone. The `PresetBrowser::factory` list contains Default, Gentle levelling and Tonal balance.

The Windows standalone bar is attached to the bottom of the editor. Its input menu selects the physical microphone. **Virtual Mic** publishes the processed audio as a Windows capture device. Closing the standalone or turning off the button unplugs it. When the window loses focus with Virtual Mic enabled, the three visualisers pause and resume on return.

**Preview** defaults to off. Turning it on monitors the processed microphone through the current standalone output device, with a short fade. The app restores JUCE's previous input-mute setting once both Preview and Virtual Mic are off.

The latency value estimates delivery to a virtual capture client. Driver setup, timing details and the OBS sync check are in the [Windows virtual microphone guide](../../Windows/VirtualMic/README.md).
